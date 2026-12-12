// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine host: it starts an engine, starts another when one dies (the
// status says so), fails calls while there is none, gives up after quick
// deaths in a row, and starts none after stop(); its engines' protocol
// problems reach its handlers (the app log's); every transport takes each
// of its handlers once; and an ending engine's kill, and the quit's wait
// for it, are held while its runs tell work (SLIDE-PAUSE-KEEP-WORK-PLAN D.7).

import { afterEach, describe, expect, it, vi } from 'vitest';

import type { SolveProgress } from '../../src/engine/api.generated.ts';
import type { ClientProblem } from '../../src/engine/client.ts';
import type { EngineStatus } from '../../src/engine/client-types.ts';
import { EngineError } from '../../src/engine/errors.ts';
import { EngineStartError } from '../../src/engine/spawn-failure.ts';
import { NodeTransport } from '../../src/engine/node-transport.ts';
import type { Transport } from '../../src/engine/transport.ts';
import { workMark } from '../../src/engine/work-mark.ts';
import { WasmTransport } from '../../src/demo/wasm-transport.ts';
import { EngineLines, logEngineProblems, teeStderr } from '../../src/main/app-log.ts';
import { EngineHost } from '../../src/main/engine-host.ts';
import { EngineStops } from '../../src/main/engine-stops.ts';
import { HeldDeadline, STOP_QUIET_MS, WorkWatch } from '../../src/main/stop-progress.ts';
import { FakeEngine } from '../../fake-engine/fake-engine.ts';
import { settle, ScriptedTransport } from '../helpers/scripted-transport.ts';

/** A host over scripted engines that greet at once. */
function host(options: Partial<ConstructorParameters<typeof EngineHost>[0]> = {}): {
  host: EngineHost;
  engines: ScriptedTransport[];
  statuses: EngineStatus[];
} {
  const engines: ScriptedTransport[] = [];
  const h = new EngineHost({
    start: () => {
      const t = new ScriptedTransport();
      engines.push(t);
      // greet once the client has sent engine.hello
      setImmediate(() => {
        t.greet();
      });
      return t;
    },
    restartDelayMs: () => 0,
    ...options,
  });
  const statuses: EngineStatus[] = [];
  h.onStatus((s) => statuses.push(s));
  return { host: h, engines, statuses };
}

async function until(cond: () => boolean): Promise<void> {
  for (let i = 0; i < 200 && !cond(); i++) {
    await settle(1);
  }
  expect(cond()).toBe(true);
}

describe('the engine host', () => {
  it('starts an engine and passes calls and events on', async () => {
    const { host: h, engines, statuses } = host();
    await h.start();
    expect(statuses).toEqual([{ state: 'running', version: '0.1.0', restarts: 0 }]);
    const seen: string[] = [];
    h.on('solve.state', (p) => seen.push(p.state));
    const call = h.call('settings.get');
    const t = engines[0];
    t?.reply(2, { undoDepth: 25, threads: 0, solver: 'classic' });
    t?.event('solve.state', { problem: 'p1', state: 'finished' });
    expect((await call).undoDepth).toBe(25);
    await until(() => seen.length === 1);
  });

  it('starts another engine when one dies, and tells the window', async () => {
    const { host: h, engines, statuses } = host();
    await h.start();
    const seen: string[] = [];
    h.on('solve.state', (p) => seen.push(p.state));
    const call = h.call('engine.info');
    engines[0]?.stderr('shapelogic_engine: oops\n');
    engines[0]?.exit({ code: null, signal: 'SIGKILL' });
    const e = (await call.catch((x: unknown) => x)) as EngineError;
    expect(e.errc).toBe('disconnected');
    // while there is no engine, calls fail at once
    expect(((await h.call('engine.info').catch((x: unknown) => x)) as EngineError).errc).toBe(
      'disconnected',
    );
    await until(() => statuses.length === 3);
    expect(statuses[1]).toEqual({
      state: 'exited',
      code: null,
      signal: 'SIGKILL',
      stderr: 'shapelogic_engine: oops',
    });
    expect(statuses[2]).toEqual({ state: 'running', version: '0.1.0', restarts: 1 });
    // the subscriptions carry over to the new engine
    engines[1]?.event('solve.state', { problem: 'p1', state: 'idle' });
    await until(() => seen.length === 1);
    const again = h.call('settings.get');
    engines[1]?.reply(2, { undoDepth: 1, threads: 0, solver: 'classic' });
    expect((await again).undoDepth).toBe(1);
  });

  it('fails calls while a new engine has not said hello yet', async () => {
    const engines: ScriptedTransport[] = [];
    const h = new EngineHost({
      start: () => {
        const t = new ScriptedTransport();
        engines.push(t);
        if (engines.length === 1) {
          setImmediate(() => {
            t.greet();
          });
        }
        return t;
      },
      restartDelayMs: () => 0,
    });
    await h.start();
    engines[0]?.exit({ code: null, signal: 'SIGKILL' });
    await until(() => engines.length === 2 && engines[1]?.sent.length === 1);
    const e = (await h.call('engine.info').catch((x: unknown) => x)) as EngineError;
    expect([e.errc, e.detail]).toEqual(['disconnected', 'the engine is restarting']);
    // nothing but its hello reached the new engine
    expect(engines[1]?.sent.map((m) => m.method)).toEqual(['engine.hello']);
    engines[1]?.greet();
    await until(() => h.status.state === 'running');
    const info = h.call('settings.get');
    engines[1]?.reply(2, { undoDepth: 25, threads: 0, solver: 'classic' });
    expect((await info).solver).toBe('classic');
  });

  it('gives up after quick deaths in a row', async () => {
    const { host: h, engines, statuses } = host({ maxQuickDeaths: 2 });
    await h.start();
    for (let i = 0; i < 2; i++) {
      await until(() => engines.length === i + 1 && h.client?.engine !== null);
      engines[i]?.exit({ code: 1, signal: null });
    }
    await until(() => statuses.at(-1)?.state === 'failed');
    // two quick deaths with a limit of two: no third engine
    await settle(5);
    expect(engines).toHaveLength(2);
    // with how the last one ended (cleanup item 2.2)
    expect(statuses.at(-1)).toMatchObject({
      state: 'failed',
      reason: 'the engine died 2 times in a row soon after starting',
      failure: { which: 'session', code: 'EXITED', exitCode: 1, signal: null },
    });
  });

  it('restarts even when a status handler throws', async () => {
    const { host: h, engines, statuses } = host();
    const problems: ClientProblem[] = [];
    h.onProblem((p) => problems.push(p));
    h.onStatus((s) => {
      if (s.state === 'exited') {
        throw new Error('window gone');
      }
    });
    await h.start();
    engines[0]?.exit({ code: null, signal: 'SIGKILL' });
    await until(() => statuses.length === 3 && statuses[2]?.state === 'running');
    expect(engines).toHaveLength(2);
    expect(problems.map((p) => p.reason)).toEqual(['handler']);
  });

  it('passes an event to every handler when one throws, and reports it (cleanup item 12.4)', async () => {
    const { host: h, engines } = host();
    const problems: ClientProblem[] = [];
    h.onProblem((p) => problems.push(p));
    const seen: string[] = [];
    h.on('solve.state', () => {
      throw new Error('a window gone');
    });
    h.on('solve.state', (p) => seen.push(`after ${p.state}`));
    h.onEvent((event) => seen.push(`any ${event}`));
    await h.start();
    engines[0]?.event('solve.state', { problem: 'p1', state: 'finished' });
    await until(() => seen.length === 2);
    expect(seen).toEqual(['after finished', 'any solve.state']);
    expect(problems).toEqual([
      { reason: 'handler', detail: 'a solve.state handler threw: Error: a window gone' },
    ]);
  });

  it('tells each engine its setup before the window may call it; a failed setup fails the start', async () => {
    const seen: string[] = [];
    const {
      host: h,
      engines,
      statuses,
    } = host({
      setup: async (client) => {
        seen.push('setup');
        await client.call('settings.set', { panexFolder: '/data/panex' });
        seen.push('set');
      },
    });
    const started = h.start();
    await until(() => engines[0]?.sent.some((m) => m.method === 'settings.set') === true);
    // not running until the setup is through
    expect(statuses).toEqual([]);
    const set = engines[0]?.sent.find((m) => m.method === 'settings.set');
    expect(set?.params).toEqual({ panexFolder: '/data/panex' });
    engines[0]?.reply(set?.id as number, { undoDepth: 25, threads: 0 });
    await started;
    expect(seen).toEqual(['setup', 'set']);
    expect(statuses).toEqual([{ state: 'running', version: '0.1.0', restarts: 0 }]);

    const bad = host({
      setup: () => Promise.reject(new Error('no folder')),
    });
    await expect(bad.host.start()).rejects.toThrow('no folder');
    expect(bad.statuses.at(-1)).toEqual({ state: 'failed', reason: 'no folder' });
  });

  it('starts one engine when start() is called twice', async () => {
    const engines: ScriptedTransport[] = [];
    const h = new EngineHost({
      start: async () => {
        await settle(1);
        const t = new ScriptedTransport();
        engines.push(t);
        setImmediate(() => {
          t.greet();
        });
        return t;
      },
    });
    await Promise.all([h.start(), h.start()]);
    expect(engines).toHaveLength(1);
    expect(h.status.state).toBe('running');
  });

  it('counts an engine that cannot start as a quick death', async () => {
    let starts = 0;
    const h = new EngineHost({
      start: () => {
        starts++;
        throw new Error('no such engine');
      },
      restartDelayMs: () => 0,
      maxQuickDeaths: 2,
    });
    const statuses: EngineStatus[] = [];
    h.onStatus((s) => statuses.push(s));
    await expect(h.start()).rejects.toThrow('no such engine');
    expect(statuses).toEqual([{ state: 'failed', reason: 'no such engine' }]);
    expect(starts).toBe(1);
  });

  it('starts no engine after stop()', async () => {
    const { host: h, engines, statuses } = host();
    await h.start();
    await h.stop();
    expect(engines[0]?.closedStdin).toBe(true);
    await settle(5);
    expect(engines).toHaveLength(1);
    expect(statuses.at(-1)?.state).toBe('exited');
    expect(((await h.call('engine.info').catch((x: unknown) => x)) as EngineError).errc).toBe(
      'disconnected',
    );
  });

  it('ends an engine that was being spawned when stop() was called', async () => {
    const engines: ScriptedTransport[] = [];
    const gate: { release: (() => void) | null } = { release: null };
    const h = new EngineHost({
      start: async () => {
        const t = new ScriptedTransport();
        engines.push(t);
        if (engines.length === 2) {
          // the second engine's --version check takes a while
          await new Promise<void>((resolve) => {
            gate.release = resolve;
          });
        }
        setImmediate(() => {
          // an engine stop() ended was never asked to say hello
          if (t.sent.length > 0) {
            t.greet();
          }
        });
        return t;
      },
      restartDelayMs: () => 0,
    });
    const statuses: EngineStatus[] = [];
    h.onStatus((s) => statuses.push(s));
    await h.start();
    engines[0]?.exit({ code: 1, signal: null });
    await until(() => gate.release !== null);
    const stopped = h.stop();
    await settle();
    gate.release?.();
    await stopped;
    await settle(5);
    expect(engines).toHaveLength(2);
    expect(engines[1]?.killed).toBe(true);
    expect(h.client).toBeNull();
    expect(statuses.map((s) => s.state)).toEqual(['running', 'exited']);
  });

  it('ends an engine that has not said hello when stop() is called', async () => {
    const engines: ScriptedTransport[] = [];
    const h = new EngineHost({
      start: () => {
        const t = new ScriptedTransport();
        engines.push(t);
        if (engines.length === 1) {
          setImmediate(() => {
            t.greet();
          });
        }
        return t;
      },
      restartDelayMs: () => 0,
    });
    await h.start();
    engines[0]?.exit({ code: 1, signal: null });
    await until(() => engines[1]?.sent.length === 1);
    await h.stop();
    expect(engines[1]?.killed).toBe(true);
    expect(h.client).toBeNull();
    expect(h.status.state).toBe('exited');
    await settle(5);
    expect(engines).toHaveLength(2);
  });

  it('ends an engine whose first start stop() interrupted', async () => {
    const engines: ScriptedTransport[] = [];
    const gate: { release: (() => void) | null } = { release: null };
    const h = new EngineHost({
      start: async () => {
        await new Promise<void>((resolve) => {
          gate.release = resolve;
        });
        const t = new ScriptedTransport();
        engines.push(t);
        setImmediate(() => {
          if (t.sent.length > 0) {
            t.greet();
          }
        });
        return t;
      },
    });
    const started = h.start();
    await until(() => gate.release !== null);
    const stopped = h.stop();
    gate.release?.();
    await started;
    await stopped;
    expect(engines[0]?.killed).toBe(true);
    expect(h.client).toBeNull();
    expect(h.status).toEqual({ state: 'failed', reason: 'not started' });
  });

  it('refuses an engine of another protocol and does not restart it', async () => {
    const engines: ScriptedTransport[] = [];
    const h = new EngineHost({
      start: () => {
        const t = new ScriptedTransport();
        engines.push(t);
        setImmediate(() => {
          t.greet(2);
        });
        return t;
      },
      restartDelayMs: () => 0,
    });
    await expect(h.start()).rejects.toThrow(/protocol/);
    await settle(5);
    expect(engines).toHaveLength(1);
    expect(engines[0]?.killed).toBe(true);
    expect(h.status.state).toBe('failed');
  });
  it('keeps every detail of a start the system refused (Windows: spawn UNKNOWN)', async () => {
    const h = new EngineHost({
      start: () => {
        // as NodeTransport.start rejects when execFile throws at once
        throw new EngineStartError('spawn UNKNOWN', {
          which: 'version',
          code: 'UNKNOWN',
          message: 'spawn UNKNOWN',
          errno: -4094,
          syscall: 'spawn',
          path: 'C:\\ShapeLogic\\resources\\shapelogic_engine.exe',
          afterMs: 12,
        });
      },
      restartDelayMs: () => 0,
    });
    await expect(h.start()).rejects.toThrow('spawn UNKNOWN');
    expect(h.status).toEqual({
      state: 'failed',
      reason: 'spawn UNKNOWN',
      failure: {
        which: 'version',
        code: 'UNKNOWN',
        message: 'spawn UNKNOWN',
        errno: -4094,
        syscall: 'spawn',
        path: 'C:\\ShapeLogic\\resources\\shapelogic_engine.exe',
        afterMs: 12,
      },
    });
  });

  it('says how an engine that ended before its hello ended', async () => {
    const h = new EngineHost({
      start: () => {
        const t = new ScriptedTransport();
        setImmediate(() => {
          t.stderr('a library is missing\n');
          // STATUS_DLL_NOT_FOUND, as Node gives it
          t.exit({ code: 3221225781, signal: null });
        });
        return t;
      },
      restartDelayMs: () => 0,
    });
    await expect(h.start()).rejects.toThrow();
    const s = h.status;
    expect(s.state).toBe('failed');
    expect(s.state === 'failed' ? s.failure : undefined).toMatchObject({
      which: 'session',
      code: 'EXITED',
      exitCode: 3221225781,
      signal: null,
      stderr: 'a library is missing',
    });
  });

  it('keeps the system fields of a spawn error the engine reported late', async () => {
    const h = new EngineHost({
      start: () => {
        const t = new ScriptedTransport();
        setImmediate(() => {
          t.exit({
            code: null,
            signal: null,
            error: 'spawn /x/engine EACCES',
            system: { code: 'EACCES', errno: -13, syscall: 'spawn /x/engine', path: '/x/engine' },
          });
        });
        return t;
      },
      restartDelayMs: () => 0,
    });
    await expect(h.start()).rejects.toThrow();
    const s = h.status;
    expect(s.state === 'failed' ? s.failure : undefined).toMatchObject({
      which: 'session',
      code: 'EACCES',
      errno: -13,
      path: '/x/engine',
      message: 'spawn /x/engine EACCES',
    });
  });

  it('gives up with how the last engine ended, and starts again when asked', async () => {
    let quick = true;
    const engines: ScriptedTransport[] = [];
    const h = new EngineHost({
      start: () => {
        const t = new ScriptedTransport();
        engines.push(t);
        setImmediate(() => {
          t.greet();
          if (quick) {
            setImmediate(() => {
              t.exit({ code: 3221225477, signal: null });
            });
          }
        });
        return t;
      },
      restartDelayMs: () => 0,
      maxQuickDeaths: 2,
    });
    const statuses: EngineStatus[] = [];
    h.onStatus((x) => statuses.push(x));
    await h.start();
    await until(() => statuses.at(-1)?.state === 'failed');
    const s = h.status;
    expect(s.state === 'failed' ? s.failure : undefined).toMatchObject({
      which: 'session',
      code: 'EXITED',
      exitCode: 3221225477,
    });
    const started = engines.length;
    // Try Again: the quick deaths are forgotten
    quick = false;
    await h.retry();
    expect(engines).toHaveLength(started + 1);
    expect(h.status).toMatchObject({ state: 'running' });
    // nothing to do while one runs
    await h.retry();
    expect(engines).toHaveLength(started + 1);
  });
});

describe('the protocol problems of its engines (cleanup item 7.2)', () => {
  it('reach the host’s handlers, the app log’s among them, and end the engine at a bad frame', async () => {
    const { host: h, engines, statuses } = host();
    const problems: ClientProblem[] = [];
    h.onProblem((p) => problems.push(p));
    const logged: string[] = [];
    logEngineProblems(
      h,
      {
        warn: (source, event, text) => {
          logged.push(`${source} ${event}: ${text}`);
        },
      },
      'window 1',
    );
    await h.start();
    // a frame announced with a size it cannot have: the stream cannot be followed
    engines[0]?.event('frame', { frame: 1, bytes: -1 });
    await until(() => statuses.some((s) => s.state === 'exited'));
    expect(problems.map((p) => p.reason)).toContain('bad-frame');
    expect(logged.some((l) => l.startsWith('window 1 Engine Problem: bad-frame: '))).toBe(true);
    expect(engines[0]?.killed).toBe(true);
    await until(() => statuses.at(-1)?.state === 'running');
  });
});

describe('a transport’s handlers (cleanup item 7.2)', () => {
  const twice = (t: Transport): void => {
    t.onData(() => undefined);
    expect(() => {
      t.onData(() => undefined);
    }).toThrow('onData is already set');
    t.onStderr?.(() => undefined);
    expect(() => {
      t.onStderr?.(() => undefined);
    }).toThrow('onStderr is already set');
    t.onExit(() => undefined);
    expect(() => {
      t.onExit(() => undefined);
    }).toThrow('onExit is already set');
  };

  it('are set once in every transport: a second would silently replace the client’s', () => {
    twice(new ScriptedTransport());
    twice(
      new FakeEngine({
        format: 'shapelogic_engine-recording',
        version: 1,
        engine: '',
        note: '',
        entries: [],
      }),
    );
    const wasm = new WasmTransport({
      _sl_start: () => undefined,
      _sl_write: () => undefined,
      _sl_poll: () => undefined,
      _sl_take: () => undefined,
      _sl_taken_data: () => 0,
      _sl_taken_size: () => 0,
      _sl_log_take: () => undefined,
      _sl_log_data: () => 0,
      _sl_log_size: () => 0,
      _malloc: () => 0,
      _free: () => undefined,
      HEAPU8: new Uint8Array(1),
    });
    twice(wasm);
    wasm.kill();
    // the log's tee passes the client's handlers on, once each too
    twice(teeStderr(new ScriptedTransport(), () => undefined));
  });

  it('are set once in the engine’s process transport', async () => {
    // any program will do: Node itself, reading a script from its stdin
    const t = new NodeTransport(process.execPath);
    const ended = new Promise<void>((done) => {
      t.onExit(() => {
        done();
      });
    });
    expect(() => {
      t.onExit(() => undefined);
    }).toThrow('onExit is already set');
    t.onData(() => undefined);
    expect(() => {
      t.onData(() => undefined);
    }).toThrow('onData is already set');
    t.close();
    await ended;
  });

  it('end the engine’s log lines before the client hears of the exit', () => {
    const inner = new ScriptedTransport();
    const order: string[] = [];
    const lines = new EngineLines((l) => order.push(`line ${l}`));
    const tee = teeStderr(
      inner,
      (c) => {
        lines.push(c);
      },
      () => {
        lines.end();
      },
    );
    tee.onStderr?.(() => undefined);
    tee.onExit(() => order.push('exit'));
    inner.stderr('Assertion failed: x\nlibc++abi: terminating');
    inner.exit({ code: null, signal: 'SIGABRT' });
    expect(order).toEqual(['line Assertion failed: x', 'line libc++abi: terminating', 'exit']);
  });
});

/** A host whose engine ends when the test says so. */
function slowHost(): {
  stop: () => Promise<void>;
  end: () => void;
  fail: () => void;
  stops: number;
} {
  let end: () => void = () => undefined;
  let fail: () => void = () => undefined;
  const h = {
    stops: 0,
    stop: (): Promise<void> => {
      h.stops++;
      return new Promise<void>((resolve, reject) => {
        end = resolve;
        fail = () => {
          reject(new Error('the stop failed'));
        };
      });
    },
    end: (): void => {
      end();
    },
    fail: (): void => {
      fail();
    },
  };
  return h;
}

describe('a quit waits for the engines being ended (cleanup item 15.1)', () => {
  it('holds the quit until every engine has ended, then asks for it once', async () => {
    let quits = 0;
    const stops = new EngineStops(() => quits++, 60_000);
    // no engine ending: the quit passes
    expect(stops.holdQuit()).toBe(false);
    const a = slowHost();
    const b = slowHost();
    stops.stop(a);
    stops.stop(b);
    expect([a.stops, b.stops, stops.size]).toEqual([1, 1, 2]);
    // both still pausing their solves: held, and held again when asked again
    expect(stops.holdQuit()).toBe(true);
    expect(stops.holdQuit()).toBe(true);
    a.end();
    await settle(1);
    expect([quits, stops.size]).toEqual([0, 1]);
    expect(stops.holdQuit()).toBe(true);
    // a stop that fails has ended too
    b.fail();
    await settle(1);
    expect([quits, stops.size]).toEqual([1, 0]);
    // the quit asked for passes, and so does a later one
    expect(stops.holdQuit()).toBe(false);
    expect(stops.holdQuit()).toBe(false);
    expect(quits).toBe(1);
  });

  it('asks for no quit when the engines end with none held (a window closed, the app stays)', async () => {
    let quits = 0;
    const stops = new EngineStops(() => quits++, 60_000);
    const a = slowHost();
    stops.stop(a);
    a.end();
    await settle(1);
    expect([quits, stops.size]).toEqual([0, 0]);
    expect(stops.holdQuit()).toBe(false);
  });

  it('lets the quit go after the cap, an engine still ending', async () => {
    let quits = 0;
    const stops = new EngineStops(() => quits++, 20);
    const hung = slowHost();
    stops.stop(hung);
    expect(stops.holdQuit()).toBe(true);
    expect(quits).toBe(0);
    await new Promise<void>((resolve) => setTimeout(resolve, 80));
    expect(quits).toBe(1);
    // that quit passes though the engine has not ended
    expect(stops.size).toBe(1);
    expect(stops.holdQuit()).toBe(false);
    // its late end asks for nothing more
    hung.end();
    await settle(1);
    expect(quits).toBe(1);
  });

  it('drops the held quit when the app goes on (a window opened meanwhile)', async () => {
    let quits = 0;
    const stops = new EngineStops(() => quits++, 20);
    const a = slowHost();
    stops.stop(a);
    expect(stops.holdQuit()).toBe(true);
    expect(stops.cancelQuit()).toBe(true);
    expect(stops.cancelQuit()).toBe(false);
    a.end();
    // past the cap: neither the engines' end nor the cap asks for the quit
    await new Promise<void>((resolve) => setTimeout(resolve, 80));
    expect(quits).toBe(0);
    // a later quit, no engine ending, passes
    expect(stops.holdQuit()).toBe(false);
  });
});

/** A solve.progress's params with the work told as `searched` and the stop's bytes, at `elapsedMs`. */
function progressOf(
  problem: string,
  work: { searched?: number; doneBytes?: number; flushDoneBytes?: number },
  elapsedMs = 0,
): unknown {
  return {
    problem,
    state: 'assembling',
    progress: {
      stage: 'stopping',
      elapsedMs,
      searched: work.searched ?? 0,
      slideStop: {
        saving: work.doneBytes !== undefined,
        doneBytes: work.doneBytes ?? 0,
        totalBytes: 1e9,
        flushing: work.flushDoneBytes !== undefined,
        flushDoneBytes: work.flushDoneBytes ?? 0,
        flushTotalBytes: 1e9,
        move: 179,
        dropped: false,
      },
    },
  };
}

/** An engine that ends only when killed: its input closed, it goes on writing. */
class StubbornTransport extends ScriptedTransport {
  override close(): void {
    this.closedStdin = true;
  }
}

describe('an ending engine given the time its work takes (SLIDE-PAUSE-KEEP-WORK-PLAN D.7)', () => {
  afterEach(() => {
    vi.useRealTimers();
  });

  it('counts as work a change of a run’s counters or bytes, never of its clock', () => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(1_000);
    const w = new WorkWatch();
    expect(w.lastWorkAt).toBe(null);
    w.seen('solve.state', { problem: 'p1', state: 'paused' });
    w.seen('solve.progress', { problem: 'p1' });
    expect(w.lastWorkAt).toBe(null);
    // the first progress of a run is its work so far
    w.seen('solve.progress', progressOf('p1', { flushDoneBytes: 0 }));
    expect(w.lastWorkAt).toBe(1_000);
    // the same work, later: none
    vi.setSystemTime(5_000);
    w.seen('solve.progress', progressOf('p1', { flushDoneBytes: 0 }, 4_000));
    expect(w.lastWorkAt).toBe(1_000);
    // bytes written; another run's work
    w.seen('solve.progress', progressOf('p1', { flushDoneBytes: 1e6 }, 4_000));
    expect(w.lastWorkAt).toBe(5_000);
    vi.setSystemTime(6_000);
    w.seen('solve.progress', progressOf('p2', { searched: 5 }));
    expect(w.lastWorkAt).toBe(6_000);
    vi.setSystemTime(7_000);
    w.seen('solve.progress', progressOf('p2', { searched: 5 }, 900));
    w.seen('solve.progress', progressOf('p1', { flushDoneBytes: 1e6 }, 5_000));
    expect(w.lastWorkAt).toBe(6_000);
    // the flush over, the save begun
    w.seen('solve.progress', progressOf('p1', { doneBytes: 0 }));
    expect(w.lastWorkAt).toBe(7_000);
  });

  it('marks every counter a phase may move alone, and none of the times (engine/work-mark.ts; Audit D’s M26c to M26e)', () => {
    const base = {
      stage: 'assembling',
      elapsedMs: 1000,
      usedMs: 5000,
      piece: 3,
      iterations: 10,
      assemblies: 1,
      solutions: 1,
      disasmCompleted: 4,
      searched: 100,
      searchDepth: 12,
      searchTraced: 2,
      prepare: { pass: 1, done: 5, total: 9, placements: 7, removed: 0, passMs: 30 },
      slideMove: {
        level: 12,
        part: 1,
        parts: 1,
        done: 50,
        runningMs: 400,
        leftMs: 900,
        lostMs: 400,
      },
      slidePhase: { part: 'visited', done: 20, total: 90 },
      slideRewrite: { written: 3 },
      slideStop: null,
    } as unknown as SolveProgress;
    const mark = workMark(base);
    // one counter moved, the rest as they were: work done
    const moved: Record<string, (p: Record<string, unknown>) => void> = {
      'slidePhase.done': (p) => {
        p.slidePhase = { part: 'visited', done: 21, total: 90 };
      },
      'slideMove.done': (p) => {
        p.slideMove = { ...(p.slideMove as object), done: 51 };
      },
      disasmCompleted: (p) => {
        p.disasmCompleted = 5;
      },
      iterations: (p) => {
        p.iterations = 11;
      },
      searched: (p) => {
        p.searched = 101;
      },
      'prepare.done': (p) => {
        p.prepare = { ...(p.prepare as object), done: 6 };
      },
      'slideRewrite.written': (p) => {
        p.slideRewrite = { written: 4 };
      },
    };
    for (const [name, move] of Object.entries(moved)) {
      const p = structuredClone(base) as unknown as Record<string, unknown>;
      move(p);
      expect(workMark(p as unknown as SolveProgress), name).not.toBe(mark);
    }
    // the clock alone: no work
    const later = structuredClone(base) as unknown as Record<string, unknown>;
    later.elapsedMs = 9000;
    later.usedMs = 13_000;
    later.slideMove = { ...(base.slideMove as object), runningMs: 8400, leftMs: 100, lostMs: 8400 };
    later.prepare = { ...(base.prepare as object), passMs: 8030 };
    expect(workMark(later as unknown as SolveProgress)).toBe(mark);
  });

  it('holds a deadline until STOP_QUIET_MS after the last work, and never past it', () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'Date'] });
    vi.setSystemTime(0);
    let last: number | null = null;
    let fired = 0;
    const d = new HeldDeadline(
      10_000,
      () => last,
      () => fired++,
    );
    expect(d.due).toBe(10_000);
    // no work told: at its grace
    vi.advanceTimersByTime(9_999);
    expect(fired).toBe(0);
    vi.advanceTimersByTime(1);
    expect(fired).toBe(1);

    // work told before the grace is over: held to 15 s after it, again and again
    vi.setSystemTime(100_000);
    fired = 0;
    last = 99_000;
    const held = new HeldDeadline(
      10_000,
      () => last,
      () => fired++,
    );
    expect(held.due).toBe(99_000 + STOP_QUIET_MS);
    vi.advanceTimersByTime(13_999);
    expect(fired).toBe(0);
    last = 113_000;
    vi.advanceTimersByTime(1);
    expect(fired).toBe(0);
    vi.advanceTimersByTime(STOP_QUIET_MS - 1_001);
    expect(fired).toBe(0);
    vi.advanceTimersByTime(1);
    expect(fired).toBe(1);
    vi.advanceTimersByTime(60_000);
    expect(fired).toBe(1);

    // canceled: never
    fired = 0;
    const gone = new HeldDeadline(
      10,
      () => null,
      () => fired++,
    );
    gone.cancel();
    vi.advanceTimersByTime(1_000);
    expect(fired).toBe(0);
  });

  it('holds the host’s kill while its engine tells work, and kills one that tells none', async () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'Date'] });
    vi.setSystemTime(0);
    const engines: StubbornTransport[] = [];
    const h = new EngineHost({
      start: () => {
        const t = new StubbornTransport();
        engines.push(t);
        setImmediate(() => {
          t.greet();
        });
        return t;
      },
      restartDelayMs: () => 0,
    });
    await h.start();
    const t = engines[0];
    if (t === undefined) {
      throw new Error('no engine');
    }
    t.event('solve.progress', progressOf('p1', { searched: 10 }));
    await settle(1);
    expect(h.lastWorkAt()).toBe(0);
    let ended = false;
    void h.stop(10_000).then(() => {
      ended = true;
    });
    await settle(2);
    expect(t.closedStdin).toBe(true);
    // the pause writes its move's work, told four times a second
    for (let s = 1; s <= 30; s++) {
      vi.advanceTimersByTime(1_000);
      t.event('solve.progress', progressOf('p1', { flushDoneBytes: s * 1e8 }, s * 1_000));
      await settle(1);
    }
    expect(h.lastWorkAt()).toBe(30_000);
    expect(t.killed).toBe(false);
    // then it hangs: the same progress, its clock alone going on
    for (let s = 31; s < 45; s++) {
      vi.advanceTimersByTime(1_000);
      t.event('solve.progress', progressOf('p1', { flushDoneBytes: 30e8 }, s * 1_000));
      await settle(1);
    }
    expect(t.killed).toBe(false);
    vi.advanceTimersByTime(1_000);
    await settle(2);
    expect(t.killed).toBe(true);
    expect(ended).toBe(true);
  });

  it('kills an engine that tells no work at its grace, as before', async () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'Date'] });
    vi.setSystemTime(0);
    const engines: StubbornTransport[] = [];
    const h = new EngineHost({
      start: () => {
        const t = new StubbornTransport();
        engines.push(t);
        setImmediate(() => {
          t.greet();
        });
        return t;
      },
      restartDelayMs: () => 0,
    });
    await h.start();
    void h.stop(10_000);
    await settle(2);
    vi.advanceTimersByTime(9_999);
    expect(engines[0]?.killed).toBe(false);
    vi.advanceTimersByTime(1);
    expect(engines[0]?.killed).toBe(true);
  });

  it('holds the quit’s cap while an engine still ending tells work', async () => {
    vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout', 'Date'] });
    vi.setSystemTime(0);
    let quits = 0;
    const stops = new EngineStops(() => quits++, 15_000);
    let last: number | null = null;
    const a = { ...slowHost(), lastWorkAt: () => last };
    const b = slowHost();
    stops.stop(a);
    stops.stop(b);
    expect(stops.holdQuit()).toBe(true);
    vi.advanceTimersByTime(14_000);
    last = 14_000;
    vi.advanceTimersByTime(1_000);
    expect(quits).toBe(0);
    vi.advanceTimersByTime(13_999);
    expect(quits).toBe(0);
    vi.advanceTimersByTime(1);
    expect(quits).toBe(1);
    expect(stops.holdQuit()).toBe(false);
    await settle(1);
  });
});
