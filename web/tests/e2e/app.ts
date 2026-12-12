// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app for the e2e tests: the build in out/ (or SHAPELOGIC_OUT_DIR, a folder
// under web/ of the run's own) launched by Playwright's Electron driver
// with the release engine (or SHAPELOGIC_ENGINE; global-setup.ts runs a copy of
// it, helpers/engine-path.ts), its window at a
// fixed size and its data (the stored settings, the rescue copy) in a
// directory of its own, and the UI actions the tests share (open a
// fixture as File ▸ Open Recent does, a new puzzle by File ▸ New, pick a
// shape, change the display, click a menu item, answer the file dialogs);
// `engineCall` asks the app's own engine through the page's bridge (what
// the engine holds, not what the UI shows), and `launch({ callLog })` has
// the main process log every call of the renderer with how it ended
// (SHAPELOGIC_CALL_LOG). `killEngine`, `killForOffer` and `rescued` kill
// the engine (and wait for the rescue copy's offer) and wait for the copy;
// `openInEngine` opens a saved file in an engine of its own; `saveBackups`
// reads the save backups an app kept in its data directory.

import { execFileSync, spawnSync } from 'node:child_process';
import { existsSync, mkdtempSync, readdirSync, readFileSync, realpathSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { isAbsolute, join, relative, resolve, sep } from 'node:path';

import { _electron as electron, expect } from '@playwright/test';
import type { ElectronApplication, Page } from '@playwright/test';

import type { Snapshot } from '../../src/engine/api.generated.ts';
import type { BackupRecord } from '../../src/engine/app-bridge.ts';
import { testEngine } from '../helpers/engine-path.ts';
import { fileName } from '../helpers/fixtures.ts';
import { fixturesRoot, ORIGINALS } from '../helpers/saved-fixtures.ts';

export const WEB = resolve(import.meta.dirname, '../..');
export const ROOT = resolve(WEB, '..');
/**
 * The fixtures the specs open: tests/data/puzzles as the run's engine saves
 * them (helpers/saved-fixtures.ts, made by the global setup), so each opens
 * clean with nothing to repair; ORIGINALS are the files themselves, for the
 * specs about what opening a file repairs.
 */
export const FIXTURES = fixturesRoot();
export { ORIGINALS };

/** The engine the app runs, or null (the tests are skipped). */
export const ENGINE: string | null = testEngine();

/**
 * The app's build: out/, or SHAPELOGIC_OUT_DIR (electron.vite.config.ts), so a run
 * can test a build of its own while another session builds out/.
 */
export const OUT_DIR = resolve(
  WEB,
  process.env.SHAPELOGIC_OUT_DIR !== undefined && process.env.SHAPELOGIC_OUT_DIR !== ''
    ? process.env.SHAPELOGIC_OUT_DIR
    : 'out',
);

/** The app's main script, the one every test launches. */
export const APP_MAIN = resolve(OUT_DIR, 'main/index.js');

/** Whether the app is built. */
export const BUILT = existsSync(APP_MAIN);

/** The window's content size of every test (screenshots depend on it). */
export const WINDOW = { width: 1500, height: 900 } as const;

export interface App {
  app: ElectronApplication;
  page: Page;
  /** The app's data directory (SHAPELOGIC_USER_DATA). */
  userData: string;
  close(): Promise<void>;
}

const apps = new WeakMap<Page, ElectronApplication>();

/** The app a page belongs to. */
export function appOf(page: Page): ElectronApplication {
  const app = apps.get(page);
  if (app === undefined) {
    throw new Error('the page was not launched by launch()');
  }
  return app;
}

/** The stylesheet that hides every scrollbar in the app under test. */
const NO_SCROLLBARS = '::-webkit-scrollbar{display:none}';

/**
 * Launches the app and waits for its engine to run; `callLog` is
 * SHAPELOGIC_CALL_LOG's file, `autosave` the Solver's autosave interval in seconds
 * (SHAPELOGIC_AUTOSAVE_SECONDS; without it solver/cadence.ts's, a minute at least),
 * `pauseAskAfter` the work in seconds a sliding move must lose before Pause
 * asks (SHAPELOGIC_PAUSE_ASK_SECONDS; without it a minute, 0 asks always),
 * `briefSavePoint` how long in seconds a save point File ▸ Save asks of an
 * assembly run may take, and is waited for (SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS;
 * without it 3 minutes), `longSearchAfter` the Time used in seconds at which
 * the notice of a long sliding search comes (SHAPELOGIC_LONG_SEARCH_SECONDS;
 * without it 5 hours),
 * `userData` the app's data directory (a new one, removed on close, unless
 * given: a restart keeps its settings in the one given), `args` the app's
 * command line after its
 * main script (a file to open), `scale` the device pixel ratio to draw at
 * whatever the display's (1 without: the guide's screenshots are taken at
 * 2, so a non-Retina monitor does not halve them), `engine` the engine to
 * run instead of the release build's (SHAPELOGIC_ENGINE: one that cannot start),
 * `waitForEngine` false to return as soon as the window is there, `env`
 * more of the app's environment, which its engines inherit (the engine's
 * SHAPELOGIC_TEST_SLIDE_FLUSH_MS, say).
 */
export async function launch(
  opts: {
    callLog?: string;
    autosave?: number;
    pauseAskAfter?: number;
    briefSavePoint?: number;
    longSearchAfter?: number;
    userData?: string;
    args?: string[];
    scale?: number;
    engine?: string;
    waitForEngine?: boolean;
    /** More of the app's environment, its engines' too (a test switch of the engine's, say). */
    env?: Record<string, string>;
  } = {},
): Promise<App> {
  // an editor's terminal may set ELECTRON_RUN_AS_NODE, which turns Electron into Node
  const env = Object.fromEntries(
    Object.entries(process.env).filter(
      (e): e is [string, string] => e[0] !== 'ELECTRON_RUN_AS_NODE' && e[1] !== undefined,
    ),
  );
  env.SHAPELOGIC_ENGINE = opts.engine ?? ENGINE ?? '';
  if (opts.callLog !== undefined) {
    env.SHAPELOGIC_CALL_LOG = opts.callLog;
  }
  if (opts.autosave !== undefined) {
    env.SHAPELOGIC_AUTOSAVE_SECONDS = String(opts.autosave);
  }
  if (opts.pauseAskAfter !== undefined) {
    env.SHAPELOGIC_PAUSE_ASK_SECONDS = String(opts.pauseAskAfter);
  }
  if (opts.briefSavePoint !== undefined) {
    env.SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS = String(opts.briefSavePoint);
  }
  if (opts.longSearchAfter !== undefined) {
    env.SHAPELOGIC_LONG_SEARCH_SECONDS = String(opts.longSearchAfter);
  }
  Object.assign(env, opts.env ?? {});
  const userData = opts.userData ?? mkdtempSync(join(tmpdir(), 'sl-e2e-data-'));
  env.SHAPELOGIC_USER_DATA = userData;
  // the windows stay hidden and the app has no Dock icon, so nothing
  // covers the app the user is working in (main/security.ts's showWindow);
  // SHAPELOGIC_BACKGROUND= (empty) in the shell shows them, to watch a run
  if (process.env.SHAPELOGIC_BACKGROUND === undefined) {
    env.SHAPELOGIC_BACKGROUND = '1';
  }
  // the reference screenshots are taken in sRGB and at one device pixel a
  // CSS pixel whatever display the window lands on (Playwright's own
  // Chromium does the same): the layout's fractional edges round with the
  // scale, so a Retina display drew the sliding board a pixel taller
  const scale = [`--force-device-scale-factor=${String(opts.scale ?? 1)}`];
  // a hidden window, or one behind the user's, keeps drawing and its
  // timers keep their pace: Chromium would stop the frames of a window
  // macOS reports covered and slow its timers
  const unthrottled = [
    '--disable-backgrounding-occluded-windows',
    '--disable-renderer-backgrounding',
    '--disable-background-timer-throttling',
  ];
  const app = await electron.launch({
    args: ['--force-color-profile=srgb', ...scale, ...unthrottled, APP_MAIN, ...(opts.args ?? [])],
    cwd: WEB,
    env,
  });
  // the tests run side by side (playwright.config.ts): a start can wait
  // behind the others' and anything else the machine is doing
  const page = await app.firstWindow({ timeout: 60_000 });
  apps.set(page, app);
  // an uncaught exception in the main process would show Electron's dialog
  // and hold the app, so a test would end in "the app did not quit" and say
  // nothing of the cause (the stage 6 audit's stall): recorded instead, and
  // reported by closeApp
  await app.evaluate(() => {
    const g = globalThis as unknown as { mainErrors?: string[] };
    g.mainErrors = [];
    process.on('uncaughtException', (e: unknown) => {
      g.mainErrors?.push(e instanceof Error ? (e.stack ?? e.message) : String(e));
    });
  });
  await app.evaluate(({ BrowserWindow }, size) => {
    BrowserWindow.getAllWindows()[0]?.setContentSize(size.width, size.height);
  }, WINDOW);
  // no scrollbars: macOS shows them taking room, or only while scrolling,
  // by its setting and whether a mouse is connected, so a page laid out
  // with them would depend on the host (every window, also those opened later)
  await app.evaluate(({ app, BrowserWindow }, css) => {
    const hide = (wc: Electron.WebContents): void => {
      void wc.insertCSS(css);
    };
    for (const w of BrowserWindow.getAllWindows()) {
      hide(w.webContents);
    }
    app.on('web-contents-created', (_e, wc) => {
      wc.on('dom-ready', () => {
        hide(wc);
      });
    });
  }, NO_SCROLLBARS);
  if (opts.waitForEngine !== false) {
    await expect(page.locator('#stage')).toHaveAttribute('data-engine', 'running');
    // the first document shown
    await expect(page.locator('#stage')).toHaveAttribute('data-revision', /\d/);
  }
  return {
    app,
    page,
    userData,
    close: async () => {
      await closeApp(app);
      if (opts.userData === undefined) {
        rmSync(userData, { recursive: true, force: true });
      }
    },
  };
}

/**
 * The page of a window the app opens after its first (File ▸ New Window, a
 * second start without a file: decision 0036), once `open` asked for it and
 * its first document is shown; the helpers take it as the first window's.
 */
export async function nextWindow(
  app: ElectronApplication,
  open: () => Promise<void>,
): Promise<Page> {
  const [page] = await Promise.all([app.waitForEvent('window', { timeout: 60_000 }), open()]);
  apps.set(page, app);
  await expect(page.locator('#stage')).toHaveAttribute('data-engine', 'running', {
    timeout: 60_000,
  });
  await expect(page.locator('#stage')).toHaveAttribute('data-revision', /\d/);
  return page;
}

/**
 * Ends the app without the question about unsaved changes (a test's
 * document is thrown away): the windows are destroyed, then the app closes.
 * An exception the main process did not catch (launch records them) fails
 * the test with its stack.
 */
export async function closeApp(app: ElectronApplication): Promise<void> {
  const errors = await app
    .evaluate(() => (globalThis as unknown as { mainErrors?: string[] }).mainErrors ?? [])
    .catch((): string[] => []);
  await app
    .evaluate(({ BrowserWindow }) => {
      for (const w of BrowserWindow.getAllWindows()) {
        w.destroy();
      }
    })
    .catch(() => undefined);
  // an app that does not quit is a failure of the test, said so, not a hang
  let timer: ReturnType<typeof setTimeout> | undefined;
  const quit = await Promise.race([
    app.close().then(() => true),
    new Promise<boolean>((done) => {
      timer = setTimeout(() => {
        done(false);
      }, 20_000);
    }),
  ]);
  clearTimeout(timer);
  if (!quit) {
    const pid = app.process().pid;
    if (pid !== undefined) {
      process.kill(pid, 'SIGKILL');
    }
    throw new Error(
      `the app did not quit within 20 s of its windows going${errors.length === 0 ? '' : `; the main process threw: ${errors.join('\n')}`}`,
    );
  }
  if (errors.length > 0) {
    throw new Error(`the main process threw: ${errors.join('\n')}`);
  }
}

/**
 * Sends the window a menu command (as Electron's menu does). A file to open,
 * `{ cmd: 'openPath', path }`, goes through the main process as a file the
 * system opens with the app does (macOS's open-file), so the window is
 * handed it (main/path-grants.ts) as Open Recent hands it.
 */
export async function command(page: Page, c: Record<string, unknown>): Promise<void> {
  await appOf(page).evaluate(({ app, BrowserWindow }, cmd) => {
    if (cmd.cmd === 'openPath') {
      app.emit('open-file', { preventDefault: () => undefined }, cmd.path);
      return;
    }
    BrowserWindow.getAllWindows()[0]?.webContents.send('sl:command', cmd);
  }, c);
}

/** Clicks a menu item by its id (main/menu.ts), as a user would. */
export async function menu(page: Page, id: string): Promise<void> {
  const found = await appOf(page).evaluate(({ Menu }, itemId) => {
    const item = Menu.getApplicationMenu()?.getMenuItemById(itemId);
    if (!item?.enabled) {
      return false;
    }
    (item.click as () => void)();
    return true;
  }, id);
  if (!found) {
    throw new Error(`no enabled menu item ${id}`);
  }
}

/** Whether a menu item is there and enabled, and its label. */
export async function menuItem(
  page: Page,
  id: string,
): Promise<{ enabled: boolean; label: string; checked: boolean } | null> {
  return appOf(page).evaluate(({ Menu }, itemId) => {
    const item = Menu.getApplicationMenu()?.getMenuItemById(itemId);
    return item === null || item === undefined
      ? null
      : { enabled: item.enabled, label: item.label, checked: item.checked };
  }, id);
}

/**
 * The file dialogs answer with these paths (null: canceled), as a user
 * would choose them, until they are answered again.
 */
export async function answerDialogs(
  page: Page,
  answers: { open?: string | null; save?: string | null },
): Promise<void> {
  await appOf(page).evaluate(({ dialog }, a) => {
    if (a.open !== undefined) {
      const path = a.open;
      dialog.showOpenDialog = () =>
        Promise.resolve({
          canceled: path === null,
          filePaths: path === null ? [] : [path],
        });
    }
    if (a.save !== undefined) {
      const path = a.save;
      dialog.showSaveDialog = () =>
        Promise.resolve({
          canceled: path === null,
          filePath: path ?? '',
        });
    }
  }, answers);
}

/**
 * The notice that an edit of shapes removed solutions (shell/dropped-
 * notice.ts): waited for, and answered Continue (the edit kept).
 */
export async function continueDropped(page: Page): Promise<void> {
  const notice = page.locator('#droppedNotice');
  await expect(notice).toBeVisible();
  await notice.locator('[data-x="continue"]').click();
  await expect(notice).toHaveCount(0);
}

/**
 * The question about unsaved changes, if the document has them: answered
 * Don't Save (a test's edits are thrown away when it opens another file).
 */
export async function dropChanges(page: Page): Promise<void> {
  if ((await page.locator('#stage').getAttribute('data-dirty')) === '1') {
    await page.click('#discard [data-x="drop"]');
  }
}

/** A path as the system names it (its links followed), or as it is when it is not there. */
function realOf(path: string): string {
  try {
    return realpathSync.native(path);
  } catch {
    return path;
  }
}

/**
 * The repository's folders no test opens a file in, as given and with
 * their links followed: a file opened by its path may be saved as it opens.
 */
const NEVER_OPENED = ['tests/data', 'site/public'].flatMap((f) => {
  const folder = resolve(ROOT, f);
  return [folder, realOf(folder)];
});

/** Whether `path` is inside `folder` (or is it). */
function inside(folder: string, path: string): boolean {
  const r = relative(folder, path);
  return r === '' || (r !== '..' && !r.startsWith(`..${sep}`) && !isAbsolute(r));
}

/**
 * A fixture's path: the run's saved copy of a file of tests/data/puzzles, or
 * a full path as it is (a file the test copied into its own folder). A
 * name that leaves the folder (`../…`), or any path inside the repository's
 * tests/data or site/public (the files themselves, by any spelling or link),
 * is refused: only the folder's own files are saved as copies, and a file
 * opened by its path whose repairs are all cleanups is saved as it opens
 * (FILE-REPAIRS-AND-BACKUPS-PLAN stage F), so such a file is copied by the
 * test first (ORIGINALS).
 */
export function fixturePath(name: string): string {
  const path = resolve(FIXTURES, name);
  const real = realOf(path);
  if (
    name.startsWith('..') ||
    NEVER_OPENED.some((folder) => inside(folder, path) || inside(folder, real))
  ) {
    throw new Error(
      `${name}: a file of tests/data or site/public is opened as a copy in the test's folder (it may be saved as it opens)`,
    );
  }
  return path;
}

/**
 * Opens a fixture of tests/data/puzzles (a path under it, as File ▸ Open
 * Recent does, unsaved changes given up; or a full path, fixturePath) and
 * waits for its first shape to be drawn, and for the cleanup save on open
 * of a file that needs one (the engine's `saveOnOpen` cleared by it).
 */
export async function openFixture(page: Page, name: string): Promise<void> {
  const before = await page.locator('#stage').getAttribute('data-generation');
  await command(page, { cmd: 'openPath', path: fixturePath(name) });
  await dropChanges(page);
  await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', before ?? '');
  await expect(page.locator('#fname')).toHaveText(fileName(name));
  await expect.poll(async () => (await docOf(page)).saveOnOpen).toBe(false);
  const first = page.locator(SHAPE_ROWS).first();
  await expect(first).toHaveClass(/sel/);
  const id = await first.getAttribute('data-id');
  await expect(page.locator('#vp')).toHaveAttribute('data-shown', new RegExp(`^${id ?? ''}:`));
}

/** Every shape's row: a sliding puzzle's Boards list, then the Shapes list. */
export const SHAPE_ROWS = '#boardList .row, #shapeList .row';

/** The shapes of the open document as the picker lists them: id and label. */
export async function shapes(page: Page): Promise<{ id: string; label: string }[]> {
  return page.$$eval(SHAPE_ROWS, (rows) =>
    rows.map((r) => ({
      id: (r as HTMLElement).dataset.id ?? '',
      label: r.querySelector('.chip')?.textContent ?? '',
    })),
  );
}

/** Shows a shape and waits until its mesh is drawn in the current style. */
export async function selectShape(page: Page, id: string): Promise<void> {
  const row = page.locator(`:is(#boardList, #shapeList) .row[data-id="${id}"]`);
  // a click whose row is drawn again between its press and its release
  // reaches the list, not the row (a loaded machine running the e2e apps
  // side by side): clicked again until the row is chosen (a second click on
  // a chosen row does nothing)
  await expect(async () => {
    if (!(await row.evaluate((r) => r.classList.contains('sel')))) {
      await row.locator('.chip').click();
    }
    await expect(row).toHaveClass(/\bsel\b/, { timeout: 2_000 });
  }).toPass({ timeout: 15_000 });
  await expect(page.locator('#vp')).toHaveAttribute('data-shown', new RegExp(`^${id}:`));
  await settle(page);
}

/** Chooses an item of the Display menu, and closes the menu. */
export async function display(page: Page, key: string): Promise<void> {
  await page.click('#bDisp');
  await page.click(`#pop [data-k="${key}"]`);
  await page.keyboard.press('Escape');
  await expect(page.locator('#pop')).toBeHidden();
}

/** The style the view draws now. */
export async function style(
  page: Page,
  s: 'drawing' | 'wireframe' | 'flat' | 'stl' | 'uniform',
): Promise<void> {
  await display(page, s);
  await expect(page.locator('#vp')).toHaveAttribute('data-shown', new RegExp(`:${s}$`));
  await settle(page);
}

/** Switches a setting of the settings dialog's 3D view page. */
export async function setting3d(page: Page, key: string): Promise<void> {
  await page.click('#btnSettings');
  await page.click('#setNav [data-p="view"]');
  await page.click(`#setPg .switch[data-k="${key}"]`);
  await page.keyboard.press('Escape');
  await expect(page.locator('#scrim')).not.toHaveClass(/show/);
}

/** Two animation frames of the page. */
async function frames(page: Page): Promise<void> {
  await page.evaluate(
    () =>
      new Promise<void>((done) => {
        requestAnimationFrame(() => {
          requestAnimationFrame(() => {
            done();
          });
        });
      }),
  );
}

/**
 * Waits until the camera rests and two frames were drawn after: frames
 * first, so a move just asked for has shown itself as moving.
 */
export async function settle(page: Page): Promise<void> {
  await frames(page);
  await expect(page.locator('#vp')).toHaveAttribute('data-moving', '0');
  await frames(page);
}

/** The camera's state: yaw, pitch, roll, zoom, px, py. */
export async function camera(page: Page): Promise<number[]> {
  const v = (await page.getAttribute('#vp', 'data-camera')) ?? '';
  return v.split(',').map(Number);
}

/** A call of the renderer as the main process logged it (SHAPELOGIC_CALL_LOG). */
export interface LoggedCall {
  id: number;
  method: string;
  errc: string | null;
}

/**
 * A refusal a test counts against the app: not the client's own superseded
 * reads, nor a playback's read
 * that reached the engine after another document had taken its document's
 * place (the engine drops every playback then; the player has not heard of
 * the new document yet and is quiet about it: solver/player.ts's `quiet`).
 * A test that opens a document a moment after a solve's end lands there:
 * the player opens the new solution's playback 50 to 100 ms after it.
 */
export function counted(c: LoggedCall): boolean {
  return (
    c.errc !== null &&
    c.errc !== 'superseded' &&
    !(c.method.startsWith('playback.') && c.errc === 'not_found')
  );
}

/** A folder of the test's own in the temp folder, and a call log's file in it (launch's callLog). */
export function tmpLog(): { dir: string; log: string } {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-'));
  return { dir, log: join(dir, 'calls.log') };
}

/** An element's attribute, '' when it has none. */
export async function attr(page: Page, sel: string, name: string): Promise<string> {
  return (await page.getAttribute(sel, name)) ?? '';
}

/** What the page's engine holds of its document (document.get). */
export function docOf(page: Page): Promise<Snapshot> {
  return engineCall<Snapshot>(page, 'document.get');
}

/**
 * Waits until the workspace's edits are done (data-busy 0) and the page
 * shows the engine's newest revision (or a newer one, should the engine
 * move on between the two reads).
 */
export async function settled(page: Page): Promise<void> {
  await expect(page.locator('#stage')).toHaveAttribute('data-busy', '0');
  await expect
    .poll(async () => {
      const snap = await docOf(page);
      return Number(await page.getAttribute('#stage', 'data-revision')) >= snap.revision;
    })
    .toBe(true);
}

/** The app's windows. */
export function windowCount(app: ElectronApplication): Promise<number> {
  return app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length);
}

/** The ids engineCall gives its calls, above any the page's proxy reaches. */
const BRIDGE_IDS = 1_000_000_000;

/** The calls of the app a call log holds (the test's own engineCall calls left out). */
export function readCallLog(path: string): LoggedCall[] {
  if (!existsSync(path)) {
    return [];
  }
  return readFileSync(path, 'utf8')
    .split('\n')
    .filter((l) => l !== '')
    .map((l) => JSON.parse(l) as LoggedCall)
    .filter((c) => c.id < BRIDGE_IDS);
}

let bridgeIds = BRIDGE_IDS;

/**
 * Calls the app's own engine through the page's bridge, with an id the
 * page's proxy never uses (its reply is ignored there; the events reach
 * the app as any other). Not for methods whose reply holds a frame.
 */
export async function engineCall<T = unknown>(
  page: Page,
  method: string,
  params?: unknown,
): Promise<T> {
  const id = bridgeIds++;
  return page.evaluate(
    ([id, method, params]) =>
      new Promise<T>((done, fail) => {
        const off = window.sl.onMessage((m) => {
          if ((m.kind === 'reply' || m.kind === 'error') && m.id === id) {
            off();
            if (m.kind === 'reply') {
              done(m.result as T);
            } else {
              fail(new Error(`${m.errc}: ${m.message}`));
            }
          }
        });
        window.sl.send({
          kind: 'call',
          id,
          method,
          ...(params === undefined ? {} : { params }),
        });
      }),
    [id, method, params] as const,
  );
}

/**
 * Opens an assembly explorer of the test's own through the page's bridge
 * and waits until the engine has prepared it (explore.openAssembly's reply
 * gives the handle at once; explore.ready tells when it can be used):
 * its handle.
 */
export async function engineOpenAssembly(page: Page, params: unknown): Promise<string> {
  const id = bridgeIds++;
  return page.evaluate(
    ([id, params]) =>
      new Promise<string>((done, fail) => {
        let handle: string | null = null;
        // an explore.ready that comes before the reply is looked at
        const ready = new Map<string, string | null>();
        const settle = (): void => {
          if (handle === null || !ready.has(handle)) {
            return;
          }
          off();
          const message = ready.get(handle) ?? null;
          if (message === null) {
            done(handle);
          } else {
            fail(new Error(message));
          }
        };
        const off = window.sl.onMessage((m) => {
          if (m.kind === 'error' && m.id === id) {
            off();
            fail(new Error(`${m.errc}: ${m.message}`));
          } else if (m.kind === 'reply' && m.id === id) {
            handle = (m.result as { handle: string }).handle;
            settle();
          } else if (m.kind === 'event' && m.event === 'explore.ready') {
            const r = m.params as { handle: string; ready: boolean; message: string | null };
            ready.set(r.handle, r.ready ? null : (r.message ?? 'not prepared'));
            settle();
          }
        });
        window.sl.send({ kind: 'call', id, method: 'explore.openAssembly', params });
      }),
    [id, params] as const,
  );
}

/** A new empty puzzle on a grid, by File ▸ New (unsaved changes given up). */
export async function newDocument(page: Page, grid: string): Promise<void> {
  const before = await page.locator('#stage').getAttribute('data-generation');
  await menu(page, 'new');
  await dropChanges(page);
  await page.click(`#newPuzzle [data-grid="${grid}"]`);
  await page.click('#newPuzzle [data-x="ok"]');
  await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', before ?? '');
  await expect(page.locator(SHAPE_ROWS)).toHaveCount(0);
}

/** The engines an app's main process runs (their pids). */
export function engines(mainPid: number): number[] {
  try {
    return execFileSync('pgrep', ['-P', String(mainPid), 'shapelogic_engine'], { encoding: 'utf8' })
      .split('\n')
      .filter((l) => l.trim() !== '')
      .map(Number);
  } catch {
    return [];
  }
}

/**
 * What a file holds as a second engine opens it (document.open's snapshot),
 * that engine's search folders in a temp folder of its own (no saved search
 * of the user's is read).
 */
export function openInEngine(file: string): Snapshot {
  const folders = mkdtempSync(join(tmpdir(), 'sl-e2e-open-'));
  try {
    const out = spawnSync(ENGINE ?? '', [], {
      input:
        JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'document.open', params: { path: file } }) +
        '\n',
      encoding: 'utf8',
      env: {
        ...process.env,
        SHAPELOGIC_SLIDE_DIR: join(folders, 'sliding'),
        SHAPELOGIC_PANEX_DIR: join(folders, 'panex'),
      },
    });
    const reply = JSON.parse(out.stdout.split('\n')[0] ?? '{}') as {
      result?: Snapshot;
      error?: { message: string };
    };
    if (reply.result === undefined) {
      throw new Error(`document.open ${file}: ${reply.error?.message ?? out.stderr}`);
    }
    return reply.result;
  } finally {
    rmSync(folders, { recursive: true, force: true });
  }
}

/** Kills the app's engine and waits for the next one its host starts. */
export async function killEngine(page: Page): Promise<void> {
  const main = appOf(page).process().pid ?? 0;
  const [pid] = engines(main);
  expect(pid).toBeDefined();
  process.kill(pid ?? 0, 'SIGKILL');
  await expect.poll(() => engines(main).some((p) => p !== pid), { timeout: 15_000 }).toBe(true);
}

/** Kills the engine and waits for the rescue copy's offer after its restart (newer than any shown). */
export async function killForOffer(page: Page): Promise<void> {
  await page.evaluate(() => {
    const shown = document.getElementById('rescueAsk');
    if (shown !== null) {
      shown.dataset.older = '1';
    }
  });
  await killEngine(page);
  await expect(page.locator('#rescueAsk:not([data-older])')).toBeVisible({ timeout: 15_000 });
}

/** Waits until the rescue copy holds the document's revision. */
export async function rescued(page: Page): Promise<number> {
  const rev = (await docOf(page)).revision;
  await expect(page.locator('#stage')).toHaveAttribute('data-rescued', String(rev), {
    timeout: 10_000,
  });
  return rev;
}

/**
 * The save backups in an app's data folder (main/save-backups.ts): each
 * file's (by its folder), its path, and its backups oldest first, each
 * with its record and bytes.
 */
export function saveBackups(
  userData: string,
): { path: string; backups: { file: string; record: BackupRecord; bytes: Buffer }[] }[] {
  const root = join(userData, 'save-backups');
  if (!existsSync(root)) {
    return [];
  }
  return readdirSync(root)
    .sort()
    .map((folder) => {
      const d = join(root, folder);
      const file = JSON.parse(readFileSync(join(d, 'file.json'), 'utf8')) as { path: string };
      const stems = readdirSync(d)
        .filter((n) => n.endsWith('.xmpuzzle'))
        .map((n) => n.slice(0, -'.xmpuzzle'.length))
        .sort((a, b) => a.localeCompare(b, undefined, { numeric: true }));
      return {
        path: file.path,
        backups: stems.map((stem) => ({
          file: join(d, `${stem}.xmpuzzle`),
          record: JSON.parse(readFileSync(join(d, `${stem}.json`), 'utf8')) as BackupRecord,
          bytes: readFileSync(join(d, `${stem}.xmpuzzle`)),
        })),
      };
    });
}
