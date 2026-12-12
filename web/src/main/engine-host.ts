// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine host: owns one shapelogic_engine (one per window, decision 0013) and
// starts it again when it dies. The window is told through the status
// (the renderer then offers the rescue copy: renderer/shell/rescue.ts); calls made while there is no
// engine fail as `disconnected` at once, never queued for the next engine,
// whose document is a new one.

import { EngineClient } from '../engine/client.ts';
import type { ClientOptions, ClientProblem } from '../engine/client.ts';
import type {
  CallArgs,
  EngineApi,
  EngineStatus,
  EventName,
  EventParams,
  MethodName,
  Reply,
} from '../engine/client-types.ts';
import { CLIENT_ERROR_CODE, EngineError } from '../engine/errors.ts';
import { EventHandlers, Listeners } from '../engine/handlers.ts';
import { EngineStartError, failureOf } from '../engine/spawn-failure.ts';
import type { SpawnFailure } from '../engine/spawn-failure.ts';
import type { ExitInfo, Transport } from '../engine/transport.ts';
import { HeldDeadline, WorkWatch } from './stop-progress.ts';

export interface EngineHostOptions {
  /** Starts an engine (NodeTransport.start in the app). */
  start: () => Transport | Promise<Transport>;
  client?: ClientOptions;
  /** An engine that dies sooner than this after its start counts as a quick death (default 10 s). */
  quickDeathMs?: number;
  /** Quick deaths in a row (failed starts among them) at which the host gives up (default 5). */
  maxQuickDeaths?: number;
  /** The wait before restart n (1, 2, ...); default none for the first, then 250 ms doubling to 5 s. */
  restartDelayMs?: (attempt: number) => number;
  /**
   * What the host tells each engine after its hello and before the window
   * may call it (the app's folders: settings.set {slideFolder, panexFolder}); a failure
   * fails the start.
   */
  setup?: (client: EngineClient) => Promise<void>;
}

const defaultDelay = (attempt: number): number =>
  attempt <= 1 ? 0 : Math.min(5000, 250 * 2 ** (attempt - 2));

/**
 * The grace an engine has to end its solves before it is ended by force
 * (`stop`), held while its runs tell work (stop-progress.ts: until
 * STOP_QUIET_MS after the last); the cache manager's Abort and Delete waits
 * as long for a run's end (main/cache-runs.ts).
 */
export const STOP_GRACE_MS = 10_000;

/** When the latest launch began, its engine was spawned and said hello (Date.now() times). */
export interface LaunchTimings {
  startedAt: number;
  spawnedAt: number | null;
  helloAt: number | null;
}

/** One engine for one window, restarted when it dies. */
export class EngineHost implements EngineApi {
  private readonly options: EngineHostOptions;
  private client_: EngineClient | null = null;
  private status_: EngineStatus = { state: 'failed', reason: 'not started' };
  private restarts = 0;
  private quickDeaths = 0;
  private startedAt = 0;
  /** Why the last launch failed, or how the last engine ended soon after it started. */
  private lastFailure: SpawnFailure | undefined;
  private timings_: LaunchTimings | null = null;
  private stopping = false;
  private restartTimer: ReturnType<typeof setTimeout> | null = null;
  /** The launch under way, while one is (start() joins it, stop() waits for it). */
  private launching: Promise<void> | null = null;
  /** The work the engine's runs told (made again at each launch): a stop's kill waits while it comes. */
  private work = new WorkWatch();
  // a handler that throws must not stop the host (a restart hangs on it),
  // nor keep the event from the other handlers (cleanup item 12.4)
  private readonly statusHandlers = new Listeners<EngineStatus>('a status handler', (detail) => {
    this.report({ reason: 'handler', detail });
  });
  private readonly eventHandlers = new EventHandlers((detail) => {
    this.report({ reason: 'handler', detail });
  });
  private readonly problemHandlers = new Listeners<ClientProblem>('a problem handler', (detail) => {
    console.error(`shapelogic_engine: ${detail}`);
  });

  constructor(options: EngineHostOptions) {
    this.options = options;
  }

  /** The engine's client while one runs. */
  get client(): EngineClient | null {
    return this.client_;
  }

  get status(): EngineStatus {
    return this.status_;
  }

  /** The latest launch's times, once one began. */
  get timings(): LaunchTimings | null {
    return this.timings_;
  }

  /**
   * Starts the first engine; fails when it cannot be started or refuses the
   * protocol. A second call while the first is under way joins it.
   */
  async start(): Promise<void> {
    if (this.client_ !== null) {
      return;
    }
    if (this.launching !== null) {
      await this.launching;
      return;
    }
    this.stopping = false;
    try {
      await this.launch();
    } catch (e) {
      if (this.stopped()) {
        // stop() came first and ended it: nothing to report
        return;
      }
      this.failed(e instanceof Error ? e.message : String(e), failureOf(e));
      throw e;
    }
  }

  /**
   * Starts again after the host gave up (the window's Try Again): the
   * quick deaths are forgotten. Nothing to do while an engine runs or one
   * is being started.
   */
  async retry(): Promise<void> {
    if (this.status_.state !== 'failed' || this.launching !== null) {
      return;
    }
    if (this.restartTimer !== null) {
      clearTimeout(this.restartTimer);
      this.restartTimer = null;
    }
    this.quickDeaths = 0;
    this.lastFailure = undefined;
    this.restarts++;
    await this.start();
  }

  /**
   * When the engine's runs last told work (stop-progress.ts; a Date.now()
   * time), null before any did: a quit waits for an ending engine while it
   * tells some (engine-stops.ts).
   */
  lastWorkAt(): number | null {
    return this.work.lastWorkAt;
  }

  /**
   * Ends the engine (its solves pause) and starts no other; kills it after
   * `graceMs`, or STOP_QUIET_MS after its runs last told work, whichever is
   * later (a sliding search's pause writes the work of its move for many
   * seconds: SLIDE-PAUSE-KEEP-WORK-PLAN D.7; one that hangs tells none). An
   * engine being started when this is called is ended too: one that has
   * not said hello at once, one still being spawned as soon as it exists.
   */
  async stop(graceMs = STOP_GRACE_MS): Promise<void> {
    this.stopping = true;
    if (this.restartTimer !== null) {
      clearTimeout(this.restartTimer);
      this.restartTimer = null;
    }
    if (this.launching !== null) {
      const greeting = this.client_;
      if (greeting !== null && greeting.engine === null) {
        greeting.kill();
      }
      await this.launching.catch(() => undefined);
    }
    const client = this.client_;
    if (client === null || client.closed) {
      return;
    }
    await new Promise<void>((resolve) => {
      const deadline = new HeldDeadline(
        graceMs,
        () => this.work.lastWorkAt,
        () => {
          client.kill();
        },
      );
      client.onExit(() => {
        deadline.cancel();
        resolve();
      });
      client.close();
    });
  }

  call<M extends MethodName>(method: M, ...args: CallArgs<M>): Promise<Reply<M>> {
    const client = this.client_;
    // not before the engine has said hello: a call made during a restart
    // would reach the new engine with the old document's ids
    if (client === null || client.closed || this.status_.state !== 'running') {
      return Promise.reject(
        new EngineError(
          CLIENT_ERROR_CODE,
          'disconnected',
          `the engine is ${this.status_.state === 'failed' ? 'not running' : 'restarting'}`,
          method,
        ),
      );
    }
    return client.call(method, ...args);
  }

  on<E extends EventName>(event: E, handler: (params: EventParams<E>) => void): () => void {
    return this.eventHandlers.on(event, handler);
  }

  onEvent(handler: (event: string, params: unknown) => void): () => void {
    return this.eventHandlers.onEvent(handler);
  }

  /** The engine started, ended, or could not be kept running. */
  onStatus(handler: (status: EngineStatus) => void): () => void {
    return this.statusHandlers.on(handler);
  }

  /** Protocol problems of every engine the host runs, and handlers that threw. */
  onProblem(handler: (p: ClientProblem) => void): () => void {
    return this.problemHandlers.on(handler);
  }

  // Read through a call: the checker takes `stopping` for unchanged across
  // the awaits of start() and launch(), where stop() sets it.
  private stopped(): boolean {
    return this.stopping;
  }

  private report(p: ClientProblem): void {
    if (this.problemHandlers.size === 0) {
      console.error(`shapelogic_engine: ${p.reason}: ${p.detail}`);
    }
    this.problemHandlers.emit(p);
  }

  private failed(reason: string, failure: SpawnFailure | undefined): void {
    if (failure !== undefined) {
      this.lastFailure = failure;
    }
    this.setStatus({
      state: 'failed',
      reason,
      ...(failure !== undefined ? { failure } : {}),
    });
  }

  private setStatus(status: EngineStatus): void {
    this.status_ = status;
    this.statusHandlers.emit(status);
  }

  private launch(): Promise<void> {
    const p = this.doLaunch();
    this.launching = p;
    return p.finally(() => {
      if (this.launching === p) {
        this.launching = null;
      }
    });
  }

  private async doLaunch(): Promise<void> {
    this.startedAt = Date.now();
    const timings: LaunchTimings = { startedAt: this.startedAt, spawnedAt: null, helloAt: null };
    this.timings_ = timings;
    const transport = await this.options.start();
    timings.spawnedAt = Date.now();
    if (this.stopped()) {
      transport.kill();
      throw new Error('the host was stopped while its engine started');
    }
    const client = new EngineClient(transport, this.options.client);
    const work = new WorkWatch();
    this.work = work;
    client.onEvent((event, params) => {
      work.seen(event, params);
      this.eventHandlers.emit(event, params);
    });
    client.onProblem((p) => {
      this.report(p);
    });
    client.onExit((info) => {
      this.died(client, info);
    });
    this.client_ = client;
    let hello;
    try {
      hello = await client.hello();
      timings.helloAt = Date.now();
    } catch (e) {
      client.kill();
      if (this.client_ === client) {
        this.client_ = null;
      }
      throw this.endedBeforeHello(client, e);
    }
    if (this.stopped()) {
      // stop() waits for this launch, then ends the engine as it would a running one
      throw new Error('the host was stopped while its engine started');
    }
    if (this.options.setup !== undefined) {
      try {
        await this.options.setup(client);
      } catch (e) {
        client.kill();
        if (this.client_ === client) {
          this.client_ = null;
        }
        throw e;
      }
      if (this.stopped()) {
        throw new Error('the host was stopped while its engine started');
      }
    }
    this.setStatus({ state: 'running', version: hello.version, restarts: this.restarts });
  }

  /**
   * The error of a hello that failed: an engine that ended before it (it
   * started, or the system refused it after all) as an EngineStartError
   * with its exit and stderr; any other (a refused protocol) as it is.
   */
  private endedBeforeHello(client: EngineClient, e: unknown): unknown {
    const exit = client.exit;
    if (exit === null) {
      return e;
    }
    const message = e instanceof Error ? e.message : String(e);
    const stderr = client.stderrTail(5);
    const sys = exit.system;
    return new EngineStartError(message, {
      which: 'session',
      code: sys?.code ?? 'EXITED',
      message: exit.error ?? message,
      ...(sys?.errno !== undefined ? { errno: sys.errno } : {}),
      ...(sys?.syscall !== undefined ? { syscall: sys.syscall } : {}),
      ...(sys?.path !== undefined ? { path: sys.path } : {}),
      afterMs: Date.now() - this.startedAt,
      exitCode: exit.code,
      signal: exit.signal,
      ...(stderr !== '' ? { stderr } : {}),
    });
  }

  private died(client: EngineClient, info: ExitInfo): void {
    if (this.client_ !== client) {
      return;
    }
    this.client_ = null;
    if (client.engine === null) {
      // it never agreed to the protocol: launch() fails and its caller reports
      return;
    }
    const stderr = client.stderrTail(5);
    const lived = Date.now() - this.startedAt;
    this.setStatus({
      state: 'exited',
      code: info.code,
      signal: info.signal,
      stderr: client.stderrTail(),
    });
    if (this.stopping) {
      return;
    }
    const quick = lived < (this.options.quickDeathMs ?? 10_000);
    this.quickDeaths = quick ? this.quickDeaths + 1 : 1;
    if (quick) {
      // an engine that keeps dying soon after its start: the host may give up with this
      this.lastFailure = {
        which: 'session',
        code: 'EXITED',
        message: `the engine ended ${String(lived)} ms after it started`,
        afterMs: lived,
        exitCode: info.code,
        signal: info.signal,
        ...(stderr !== '' ? { stderr } : {}),
      };
    }
    this.scheduleRestart();
  }

  private scheduleRestart(): void {
    if (this.quickDeaths >= (this.options.maxQuickDeaths ?? 5)) {
      this.failed(
        `the engine died ${String(this.quickDeaths)} times in a row soon after starting`,
        this.lastFailure,
      );
      return;
    }
    const delay = (this.options.restartDelayMs ?? defaultDelay)(this.quickDeaths);
    this.restartTimer = setTimeout(() => {
      this.restartTimer = null;
      if (this.stopping) {
        return;
      }
      this.restarts++;
      this.launch().catch((e: unknown) => {
        if (this.stopping) {
          return;
        }
        // could not start, or refused the protocol: a quick death too
        this.quickDeaths++;
        const failure = failureOf(e);
        if (failure !== undefined) {
          this.lastFailure = failure;
        }
        this.setStatus({ state: 'exited', code: null, signal: null, stderr: String(e) });
        this.scheduleRestart();
      });
    }, delay);
  }
}
