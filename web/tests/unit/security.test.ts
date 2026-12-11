// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Electron security checklist (stage 8), over what main/index.ts
// applies: the window's options (sandboxed, context-isolated, no Node, no
// webview, no navigation by a drop), the development switches a packaged
// app ignores, the requests its session lets through (the renderer's files
// only, nothing remote), the permissions (none), the CSP of the page as
// written and as built, the only addresses handed to the system's browser,
// the bridges the preload exposes; the files a window's engine may be given
// (only paths the main process handed it: its dialogs, a drop, a file
// opened with the app, the rescue record) and the exports' write grants;
// and the IPC handlers, with Electron replaced by a stand-in that records
// them: each answers only the app's windows and grants only what its
// dialog gave.

import { existsSync, mkdtempSync, readdirSync, readFileSync, readlinkSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve, sep } from 'node:path';
import { pathToFileURL } from 'node:url';

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import { APP_CHANNELS, HELP_URLS, helpUrl, isHelpLink } from '../../src/engine/app-bridge.ts';
import type { AppChannel, ChannelOf, HelpLink } from '../../src/engine/app-bridge.ts';
import type { BridgeMessage } from '../../src/engine/bridge.ts';
import { EngineError } from '../../src/engine/errors.ts';
import type { Errc } from '../../src/engine/api.generated.ts';
import { serveEngine } from '../../src/engine/serve.ts';
import { callPaths, PATH_METHODS, PathGrants } from '../../src/main/path-grants.ts';
import {
  allowedRequest,
  APP_SCHEME,
  appFile,
  appUrl,
  SYSTEM_URLS,
  permissionAllowed,
  switches,
  webPreferences,
  windowOptions,
} from '../../src/main/security.ts';

const WEB = resolve(import.meta.dirname, '../..');
const ROOT = resolve(WEB, '..');

/** Every .ts file (or every file of another ending) under a directory of web/src, with its text. */
function sources(dir: string, ext = '.ts'): { file: string; text: string }[] {
  const out: { file: string; text: string }[] = [];
  const walk = (d: string): void => {
    for (const e of readdirSync(d, { withFileTypes: true })) {
      const p = join(d, e.name);
      if (e.isDirectory()) {
        walk(p);
      } else if (e.name.endsWith(ext)) {
        out.push({
          file: p.slice(WEB.length + 1).replaceAll('\\', '/'),
          text: readFileSync(p, 'utf8'),
        });
      }
    }
  };
  walk(resolve(WEB, dir));
  return out;
}

const SRC = sources('src');
const occurrences = (needle: RegExp): string[] =>
  SRC.flatMap(({ file, text }) => [...text.matchAll(needle)].map(() => file));

describe('the window', () => {
  it('is sandboxed and isolated, without Node, webviews or navigation by a drop', () => {
    const p = webPreferences('/app/out/preload/index.cjs');
    expect(p).toMatchObject({
      preload: '/app/out/preload/index.cjs',
      sandbox: true,
      contextIsolation: true,
      nodeIntegration: false,
      nodeIntegrationInWorker: false,
      nodeIntegrationInSubFrames: false,
      webSecurity: true,
      allowRunningInsecureContent: false,
      experimentalFeatures: false,
      webviewTag: false,
      navigateOnDragDrop: false,
    });
    const w = windowOptions('/p.cjs', 'ShapeLogic', { width: 10, height: 20, x: 1, y: 2 });
    expect(w).toMatchObject({ width: 10, height: 20, x: 1, y: 2, show: false });
    expect(w.webPreferences).toEqual(webPreferences('/p.cjs'));
    // the WebGL2 check's window: the same options, no preload
    const probe = webPreferences(null);
    expect(probe).not.toHaveProperty('preload');
    expect(probe).toMatchObject({ sandbox: true, contextIsolation: true, nodeIntegration: false });
  });

  it('is made in one place, with those options, and nothing in src turns them off', () => {
    // the app's windows, the hidden one that checks WebGL2 at start-up
    // (gpu-check.ts), and the Play tab's goal window (goal-window.ts)
    expect(occurrences(/new BrowserWindow\(/g)).toEqual([
      'src/main/goal-window.ts',
      'src/main/index.ts',
      'src/main/index.ts',
    ]);
    const index = SRC.find((s) => s.file === 'src/main/index.ts')?.text ?? '';
    expect(index.match(/new BrowserWindow\(\{\s*\.\.\.windowOptions\(/g)).toHaveLength(2);
    // the goal window: the same options, no preload, its page opening and going nowhere
    const goal = SRC.find((s) => s.file === 'src/main/goal-window.ts')?.text ?? '';
    expect(goal).toMatch(/new BrowserWindow\(\{\s*\.\.\.windowOptions\(null,/);
    expect(goal).toContain("contents.on('will-navigate'");
    expect(goal).toContain("setWindowOpenHandler(() => ({ action: 'deny' }))");
    for (const bad of [
      /nodeIntegration\w*:\s*true/g,
      /contextIsolation:\s*false/g,
      /sandbox:\s*false/g,
      /webSecurity:\s*false/g,
      /allowRunningInsecureContent:\s*true/g,
      /webviewTag:\s*true/g,
      /experimentalFeatures:\s*true/g,
    ]) {
      expect(occurrences(bad), String(bad)).toEqual([]);
    }
    // navigation, new windows and webviews refused; the session filtered; no permission
    expect(index).toContain("contents.on('will-navigate'");
    expect(index).toContain("setWindowOpenHandler(() => ({ action: 'deny' }))");
    expect(index).toContain("'will-attach-webview'");
    expect(index).toContain('webRequest.onBeforeRequest');
    expect(index).toContain('setPermissionRequestHandler');
    expect(index).toContain('setPermissionCheckHandler');
  });

  it('loads its own page on the app’s scheme, and another only from a dev server, never when packaged', () => {
    // the loadURLs: the app's own page, the dev server's, which only an
    // unpackaged app takes, the WebGL2 check's blank page, and the goal
    // window's data: page (engine/app-bridge.ts's goalPage); nothing is
    // loaded from file:
    expect(occurrences(/\.loadURL\(/g)).toEqual([
      'src/main/goal-window.ts',
      'src/main/index.ts',
      'src/main/index.ts',
      'src/main/index.ts',
    ]);
    expect(occurrences(/\.loadFile\(/g)).toEqual([]);
    const index = SRC.find((s) => s.file === 'src/main/index.ts')?.text ?? '';
    expect(index).toContain("win.loadURL(appUrl('index.html', query))");
    expect(index).toContain('const devUrl = env.rendererUrl;');
    expect(index).toContain(".loadURL('about:blank')");
    const goal = SRC.find((s) => s.file === 'src/main/goal-window.ts')?.text ?? '';
    expect(goal).toContain('win.loadURL(`data:text/html;base64,${Buffer.from(goalPage(picture))');
    expect(occurrences(/process\.env\.ELECTRON_RENDERER_URL/g)).toEqual([]);
    // the scheme is registered before the app is ready and served from the renderer's directory only
    expect(index).toMatch(
      /^protocol\.registerSchemesAsPrivileged\(\[\s*\{ scheme: APP_SCHEME, privileges: \{ standard: true, secure: true/m,
    );
    expect(index).toContain('protocol.handle(APP_SCHEME, (request) => {');
    expect(index).toContain('const file = appFile(request.url, rendererDir);');
  });
});

describe('the app’s scheme', () => {
  const rendererDir = resolve('/app/out/renderer');

  it('names the page and its files, with a query', () => {
    expect(APP_SCHEME).toBe('sl-app');
    expect(appUrl('index.html')).toBe('sl-app://app/index.html');
    expect(appUrl('index.html', { autosave: '3' })).toBe('sl-app://app/index.html?autosave=3');
  });

  it('serves only files inside the renderer’s directory', () => {
    const inside = (p: string): string => join(rendererDir, p);
    expect(appFile('sl-app://app/index.html', rendererDir)).toBe(inside('index.html'));
    expect(appFile('sl-app://app/index.html?autosave=3', rendererDir)).toBe(inside('index.html'));
    expect(appFile('sl-app://app/assets/index-x.js', rendererDir)).toBe(
      inside('assets/index-x.js'),
    );
    expect(appFile('sl-app://app/assets/a%20b.css', rendererDir)).toBe(inside('assets/a b.css'));
    for (const bad of [
      'sl-app://app/',
      'sl-app://app',
      'sl-app://app/%2e%2e%2f%2e%2e%2fetc/passwd',
      'sl-app://app/assets%2f..%2f..%2fmain/index.js',
      'sl-app://app/x%00.js',
      'sl-app://other/index.html',
      'sl-app://app.evil/index.html',
      'sl-apps://app/index.html',
      'file:///app/out/renderer/index.html',
      'not a url',
    ]) {
      expect(appFile(bad, rendererDir), bad).toBeNull();
    }
    // a URL's own parsing resolves its dot segments (encoded too) before the
    // path is looked at, so these name files inside the directory (missing
    // ones: the handler's 404), as does a path that leaves and comes back
    expect(appFile('sl-app://app/../main/index.js', rendererDir)).toBe(inside('main/index.js'));
    expect(appFile('sl-app://app/%2e%2e/main/index.js', rendererDir)).toBe(inside('main/index.js'));
    expect(appFile('sl-app://app/assets/../../main/index.js', rendererDir)).toBe(
      inside('main/index.js'),
    );
    expect(appFile('sl-app://app/assets/../index.html', rendererDir)).toBe(inside('index.html'));
    expect(appFile('sl-app://app//etc/passwd', rendererDir)).toBe(inside('etc/passwd'));
  });
});

describe('the switches a packaged app takes', () => {
  const env = {
    SHAPELOGIC_ENGINE: '/tmp/other-engine',
    SHAPELOGIC_USER_DATA: '/tmp/data',
    SHAPELOGIC_CALL_LOG: '/tmp/calls.log',
    SHAPELOGIC_AUTOSAVE_SECONDS: '3',
    SHAPELOGIC_PAUSE_ASK_SECONDS: '0',
    SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS: '2',
    SHAPELOGIC_LONG_SEARCH_SECONDS: '4',
    ELECTRON_RENDERER_URL: 'http://localhost:5173/',
    SHAPELOGIC_BACKGROUND: '1',
  };

  it('only SHAPELOGIC_USER_DATA when packaged', () => {
    expect(switches(true, env)).toEqual({ userData: '/tmp/data' });
    expect(switches(true, {})).toEqual({});
  });

  it('all of them in development; empty ones as absent', () => {
    expect(switches(false, env)).toEqual({
      engine: '/tmp/other-engine',
      userData: '/tmp/data',
      callLog: '/tmp/calls.log',
      autosave: '3',
      pauseAskAfter: '0',
      briefSavePoint: '2',
      longSearchAfter: '4',
      rendererUrl: 'http://localhost:5173/',
      background: true,
    });
    expect(
      switches(false, {
        SHAPELOGIC_ENGINE: '',
        SHAPELOGIC_CALL_LOG: '',
        SHAPELOGIC_PAUSE_ASK_SECONDS: '',
        SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS: '',
        SHAPELOGIC_LONG_SEARCH_SECONDS: '',
        SHAPELOGIC_BACKGROUND: '',
      }),
    ).toEqual({});
  });

  it('the old BT_USER_DATA when SHAPELOGIC_USER_DATA is not set, packaged or not', () => {
    for (const packaged of [true, false]) {
      expect(switches(packaged, { BT_USER_DATA: '/tmp/old' })).toEqual({ userData: '/tmp/old' });
      expect(switches(packaged, { SHAPELOGIC_USER_DATA: '', BT_USER_DATA: '/tmp/old' })).toEqual({
        userData: '/tmp/old',
      });
    }
  });

  it('SHAPELOGIC_USER_DATA over BT_USER_DATA when both are set', () => {
    for (const packaged of [true, false]) {
      expect(
        switches(packaged, { SHAPELOGIC_USER_DATA: '/tmp/new', BT_USER_DATA: '/tmp/old' }),
      ).toEqual({
        userData: '/tmp/new',
      });
    }
  });

  it('are read through switches() only', () => {
    for (const name of [
      'SHAPELOGIC_ENGINE',
      'SHAPELOGIC_USER_DATA',
      'BT_USER_DATA',
      'SHAPELOGIC_CALL_LOG',
      'SHAPELOGIC_AUTOSAVE_SECONDS',
      'SHAPELOGIC_PAUSE_ASK_SECONDS',
      'SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS',
      'SHAPELOGIC_LONG_SEARCH_SECONDS',
      'SHAPELOGIC_BACKGROUND',
    ]) {
      expect(occurrences(new RegExp(`process\\.env\\.${name}\\b`, 'g')), name).toEqual([]);
    }
  });
});

describe('the requests the session lets through', () => {
  const rendererDir = resolve('/app/out/renderer');
  const inside = (p: string): string => pathToFileURL(join(rendererDir, p)).href;
  const built = { rendererDir };
  const dev = { rendererDir, rendererUrl: 'http://localhost:5173/' };

  it('the page’s own scheme inside the renderer’s directory, its files, devtools, data and blob URLs', () => {
    expect(allowedRequest('sl-app://app/index.html?autosave=3', built)).toBe(true);
    expect(allowedRequest('sl-app://app/assets/index-x.js', built)).toBe(true);
    expect(allowedRequest('sl-app://app/%2e%2e%2f%2e%2e%2fetc/passwd', built)).toBe(false);
    expect(allowedRequest('sl-app://other/index.html', built)).toBe(false);
    expect(allowedRequest('sl-app://app/', built)).toBe(false);
    expect(allowedRequest(inside('index.html'), built)).toBe(true);
    expect(allowedRequest(inside('assets/index-x.js'), built)).toBe(true);
    expect(allowedRequest(`${inside('index.html')}?autosave=3`, built)).toBe(true);
    expect(allowedRequest('devtools://devtools/bundled/devtools_app.html', built)).toBe(true);
    expect(allowedRequest('data:image/png;base64,AAAA', built)).toBe(true);
    expect(allowedRequest('blob:file:///0b6c1d2e', built)).toBe(true);
  });

  it('no other file, however named', () => {
    expect(allowedRequest('file:///etc/hosts', built)).toBe(false);
    expect(allowedRequest(pathToFileURL(resolve('/app/out/main/index.js')).href, built)).toBe(
      false,
    );
    expect(allowedRequest(pathToFileURL(rendererDir).href, built)).toBe(false);
    expect(allowedRequest(`${pathToFileURL(rendererDir).href}/../main/index.js`, built)).toBe(
      false,
    );
    expect(allowedRequest(`${pathToFileURL(rendererDir).href}/%2e%2e/main/index.js`, built)).toBe(
      false,
    );
    expect(allowedRequest(pathToFileURL(`${rendererDir}-other/x.js`).href, built)).toBe(false);
    expect(allowedRequest('file://server/share/x.js', built)).toBe(false);
  });

  it('nothing remote; the dev server only in development, on its own host and port', () => {
    for (const url of [
      'https://example.com/',
      'http://localhost:5173/',
      'ws://localhost:5173/',
      'https://shapelogic.xyz/gui-doc/toc.html',
      'not a url',
      'chrome-extension://abc/x.js',
    ]) {
      expect(allowedRequest(url, built), url).toBe(false);
    }
    expect(allowedRequest('http://localhost:5173/src/main.ts', dev)).toBe(true);
    expect(allowedRequest('ws://localhost:5173/', dev)).toBe(true);
    expect(allowedRequest('http://localhost:5174/', dev)).toBe(false);
    expect(allowedRequest('https://localhost:5173/', dev)).toBe(false);
    expect(allowedRequest('http://example.com:5173/', dev)).toBe(false);
  });

  it('no permission granted', () => {
    for (const p of [
      'media',
      'geolocation',
      'notifications',
      'clipboard-read',
      'fullscreen',
      'openExternal',
      'fileSystem',
    ]) {
      expect(permissionAllowed(p), p).toBe(false);
    }
  });
});

describe('the page', () => {
  // nothing but the bundle's own scripts, styles and images (and data: images:
  // the cursors), inline styles (the mockup's); no fetch, worker, frame,
  // plugin, media, <base> or form submission at all
  const CSP =
    "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; font-src 'self'; connect-src 'none'; worker-src 'none'; frame-src 'none'; object-src 'none'; media-src 'none'; base-uri 'none'; form-action 'none'";
  const cspOf = (html: string): string[] =>
    [...html.matchAll(/<meta\s+http-equiv="Content-Security-Policy"\s+content="([^"]*)"/g)].map(
      (m) => m[1] ?? '',
    );

  it('has one CSP, without eval or inline scripts, as written and as built', () => {
    const src = readFileSync(resolve(WEB, 'src/renderer/index.html'), 'utf8');
    expect(cspOf(src)).toEqual([CSP]);
    const built = resolve(WEB, 'out/renderer/index.html');
    if (existsSync(built)) {
      const html = readFileSync(built, 'utf8');
      expect(cspOf(html)).toEqual([CSP]);
      // its scripts and styles are the bundle's own files
      for (const m of html.matchAll(/\s(?:src|href)="([^"]*)"/g)) {
        expect(m[1], m[0]).toMatch(/^\.\/[\w./-]+$/);
      }
      expect(html).not.toMatch(/<script(?![^>]*\ssrc=)[^>]*>/);
    }
  });

  it('names nothing remote', () => {
    const renderer = sources('src/renderer').map((s) => s.text);
    const html = readFileSync(resolve(WEB, 'src/renderer/index.html'), 'utf8');
    // every sheet: styles.css and the modules' own (cleanup item 13.1)
    const sheets = sources('src/renderer', '.css');
    expect(sheets.map((s) => s.file)).toContain('src/renderer/styles.css');
    for (const text of [...renderer, html, ...sheets.map((s) => s.text)]) {
      const urls = [...text.matchAll(/https?:\/\/[^\s'"`)]+/g)].map((m) => m[0]);
      // only XML namespaces, which nothing loads
      expect(urls.filter((u) => !u.startsWith('http://www.w3.org/'))).toEqual([]);
    }
    expect(renderer.some((t) => /\bfetch\(|XMLHttpRequest|WebSocket\(/.test(t))).toBe(false);
  });

  it('gets window.sl and window.slApp from the preload, and nothing else', () => {
    expect(occurrences(/exposeInMainWorld\(/g)).toEqual([
      'src/preload/index.ts',
      'src/preload/index.ts',
    ]);
    const preload = SRC.find((s) => s.file === 'src/preload/index.ts')?.text ?? '';
    expect([...preload.matchAll(/exposeInMainWorld\('(\w+)'/g)].map((m) => m[1])).toEqual([
      'sl',
      'slApp',
    ]);
  });
});

describe('the addresses opened outside the app', () => {
  it('are the help links, https on the original guide or the releases, opened in one place', () => {
    const help = (Object.keys(HELP_URLS) as HelpLink[]).map((l) => helpUrl(l));
    for (const url of [...help, ...Object.values(SYSTEM_URLS)]) {
      const u = new URL(url);
      expect(u.protocol).toBe('https:');
      if (u.hostname === 'github.com') {
        // the update dialog's Download: the project's releases; the Log File
        // Manager's link to its issues; and the About page's link to the
        // author's page, nothing else there
        expect(
          u.pathname.startsWith('/shapelogicxyz/shapelogic/releases') ||
            u.pathname === '/shapelogicxyz/shapelogic/issues' ||
            u.pathname === '/hypnoz/',
        ).toBe(true);
      } else {
        expect(u.hostname).toBe('shapelogic.xyz');
      }
    }
    // the renderer's links and the update dialog's Download, and the start-up
    // page about WebGL2 (gpu-check.ts)
    expect(occurrences(/openExternal\(/g)).toEqual([
      'src/main/index.ts',
      'src/main/ipc/store.ts',
      'src/main/ipc/window.ts',
    ]);
    const text = (file: string): string => SRC.find((s) => s.file === file)?.text ?? '';
    expect(text('src/main/ipc/window.ts')).toContain('shell.openExternal(helpUrl(link))');
    expect(text('src/main/ipc/store.ts')).toContain('shell.openExternal(SYSTEM_URLS.releases)');
    const main = SRC.find((s) => s.file === 'src/main/index.ts')?.text ?? '';
    expect(main).toContain('shell.openExternal(SYSTEM_URLS.linuxGraphics)');
  });
});

describe('the files a window’s engine may be given', () => {
  it('callPaths finds the path of every schema method that takes one', () => {
    const withPath: string[] = [];
    for (const f of readdirSync(resolve(ROOT, 'api')).filter((n) => n.endsWith('.json'))) {
      const api = JSON.parse(readFileSync(resolve(ROOT, 'api', f), 'utf8')) as {
        methods?: Record<string, { params?: { properties?: Record<string, unknown> } }>;
      };
      for (const [name, m] of Object.entries(api.methods ?? {})) {
        if (m.params?.properties?.path !== undefined) {
          withPath.push(name);
        }
      }
    }
    expect([...PATH_METHODS].sort()).toEqual(withPath.sort());
    for (const method of PATH_METHODS) {
      expect(callPaths(method, { path: '/x/y.xmpuzzle', problem: 'p1' })).toEqual([
        '/x/y.xmpuzzle',
      ]);
      expect(callPaths(method, {})).toEqual([]);
    }
    expect(callPaths('document.get', { path: '/x' })).toEqual([]);
    expect(callPaths('document.open', null)).toEqual([]);
    expect(callPaths('document.open', { path: 3 })).toEqual([]);
    // the file a rescue copy stands for (cleanup item 10.11): a save writes there
    expect(callPaths('document.open', { path: '/r.xmpuzzle', as: '/x.xmpuzzle' })).toEqual([
      '/r.xmpuzzle',
      '/x.xmpuzzle',
    ]);
    expect(callPaths('document.open', { path: '/r.xmpuzzle', as: null })).toEqual(['/r.xmpuzzle']);
  });

  it('only what that window was handed', () => {
    const g = new PathGrants<object>();
    const a = {};
    const b = {};
    g.grant(a, '/docs/a.xmpuzzle');
    g.grant(a, '');
    expect(g.allows(a, '/docs/a.xmpuzzle')).toBe(true);
    expect(g.allows(b, '/docs/a.xmpuzzle')).toBe(false);
    expect(g.allows(a, '')).toBe(false);
    expect(g.refusal(a, 'document.open', { path: '/docs/a.xmpuzzle' })).toBeNull();
    // kept: a puzzle is opened, saved and opened again
    expect(g.refusal(a, 'document.save', { path: '/docs/a.xmpuzzle' })).toBeNull();
    expect(g.refusal(a, 'document.save', {})).toBeNull();
    expect(g.refusal(a, 'shape.list', {})).toBeNull();
    // a file opened as another (a rescue copy): both must have been handed
    expect(g.refusal(a, 'document.open', { path: '/docs/a.xmpuzzle', as: '/etc/x.xmpuzzle' })).toBe(
      'x.xmpuzzle was not chosen in a file dialog or dropped on the window',
    );
    expect(g.refusal(a, 'document.open', { path: '/docs/a.xmpuzzle', as: null })).toBeNull();
    expect(g.refusal(a, 'document.save', { path: '/docs/../docs/a.xmpuzzle' })).toBe(
      'a.xmpuzzle was not chosen in a file dialog or dropped on the window',
    );
    expect(g.refusal(b, 'solve.exportPaused', { problem: 'p1', path: '/etc/x.slsolve' })).toBe(
      'x.slsolve was not chosen in a file dialog or dropped on the window',
    );
  });

  it('a call refused is answered invalid_argument and never reaches the engine', async () => {
    const calls: string[] = [];
    const host = {
      status: { state: 'running', restarts: 0 } as const,
      call: (method: string): Promise<unknown> => {
        calls.push(method);
        return Promise.resolve({});
      },
      onEvent: () => () => undefined,
      onStatus: () => () => undefined,
    };
    const sent: BridgeMessage[] = [];
    const logged: unknown[] = [];
    const server = serveEngine(
      host as unknown as Parameters<typeof serveEngine>[0],
      (m) => sent.push(m),
      (o) => logged.push(o),
      (method, params) =>
        callPaths(method, params).every((p) => p === '/ok.xmpuzzle') ? null : 'no',
    );
    server.receive({
      kind: 'call',
      id: 1,
      method: 'document.open',
      params: { path: '/etc/passwd' },
    });
    server.receive({
      kind: 'call',
      id: 2,
      method: 'document.open',
      params: { path: '/ok.xmpuzzle' },
    });
    server.receive({ kind: 'call', id: 3, method: 'document.get' });
    await new Promise((r) => setTimeout(r, 0));
    expect(calls).toEqual(['document.open', 'document.get']);
    expect(sent.find((m) => m.kind === 'error')).toEqual({
      kind: 'error',
      id: 1,
      code: -32001,
      errc: 'invalid_argument',
      message: 'no',
    });
    expect(logged).toContainEqual({ id: 1, method: 'document.open', errc: 'invalid_argument' });
  });
});

// ---- the IPC handlers, with Electron's main-process modules stood in for ----

type Handler = (event: { sender: object; returnValue?: unknown }, ...args: unknown[]) => unknown;

const electron = vi.hoisted(() => ({
  on: new Map<string, Handler>(),
  handle: new Map<string, Handler>(),
  openPaths: [] as string[],
  savePath: '',
  opened: [] as string[],
}));

vi.mock('electron', () => ({
  app: { getPath: () => tmpdir() },
  ipcMain: {
    on: (channel: string, h: Handler) => electron.on.set(channel, h),
    handle: (channel: string, h: Handler) => electron.handle.set(channel, h),
  },
  dialog: {
    showOpenDialog: () =>
      Promise.resolve({ canceled: electron.openPaths.length === 0, filePaths: electron.openPaths }),
    showSaveDialog: () =>
      Promise.resolve({ canceled: electron.savePath === '', filePath: electron.savePath }),
    showMessageBox: () => Promise.resolve({ response: 1 }),
  },
  shell: {
    openExternal: (url: string) => {
      electron.opened.push(url);
      return Promise.resolve();
    },
  },
}));

describe('the IPC handlers', () => {
  let dir: string;
  const ours = { id: 1 };
  const foreign = { id: 2 };
  const paths = new PathGrants<object>();
  let rescueInfo: { path: string | null } | null = null;
  const recent: string[] = [];
  const rescued: { path: string | null }[] = [];
  const rescuedBases: string[] = [];
  const engineCalls: [string, unknown][] = [];
  let engineRefuses: Errc | null = null;
  // the windows (decision 0036): files claimed, New Window, settings sent to the others
  const claimed: [number, string][] = [];
  let newWindows = 0;
  const startOps: string[] = [];
  const updateOutcomes: string[] = [];
  const toOthers: [string, unknown][] = [];
  const prefsStored: unknown[] = [];
  const engineRequests: [object, unknown][] = [];
  // the update check: GitHub's latest release, and what Skip This Version stored
  let latestTag = 'v1.4';
  let skipped: string | undefined;

  beforeEach(async () => {
    dir = mkdtempSync(join(tmpdir(), 'sl-security-'));
    electron.on.clear();
    electron.handle.clear();
    electron.opened.length = 0;
    const { installAppIpc } = await import('../../src/main/app-ipc.ts');
    installAppIpc({
      store: {
        prefs: { a: 1 },
        layout: undefined,
        set: () => undefined,
        addRecent: (p: string) => recent.push(p),
        removeRecent: () => undefined,
        // where the next file dialog starts (ipc/register.ts)
        lastDir: undefined,
        setLastDir: () => undefined,
        get skipVersion() {
          return skipped;
        },
        setSkipVersion: (v: string) => {
          skipped = v;
        },
      },
      rescue: {
        of: () => ({
          file: join(dir, '__rescue.xmpuzzle'),
          record: join(dir, '__rescue.json'),
          read: () =>
            Promise.resolve(
              rescueInfo === null
                ? null
                : {
                    file: join(dir, '__rescue.xmpuzzle'),
                    info: { name: 'x', revision: 1, time: 0, path: rescueInfo.path },
                  },
            ),
          write: async (
            save: (file: string) => Promise<{ revision: number; base: string }>,
            info: { path: string | null },
          ) => {
            rescuedBases.push((await save(join(dir, '__rescue.xmpuzzle'))).base);
            rescued.push(info);
          },
          clear: () => undefined,
        }),
        all: () => [],
      },
      // the window's engine writes the rescue copy (cleanup item 10.11)
      engine: (sender: object) =>
        sender === ours
          ? {
              call: (method: string, params: { path: string; revision: number }) => {
                engineCalls.push([method, params]);
                return engineRefuses === null
                  ? Promise.resolve({ revision: params.revision, base: 'the base' })
                  : Promise.reject(new EngineError(-32010, engineRefuses, 'refused', method));
              },
            }
          : null,
      paths,
      // the save backups' folder (main/save-backups.ts): a file there is no window's own
      backups: { holds: (p: string) => p.startsWith(join(dir, 'save-backups') + sep) },
      owners: {
        claim: (id: number, path: string) => claimed.push([id, path]),
        // a window holds read-only a file it claimed twice (another owns it, in the test)
        readOnly: (id: number) => claimed.filter(([w]) => w === id).length > 1,
      },
      newWindow: () => {
        newWindows++;
      },
      others: () => [
        {
          send: (channel: string, value: unknown) => toOthers.push([channel, value]),
        },
      ],
      version: '1.3.0',
      packaged: true,
      fetch: () => Promise.resolve(Response.json({ tag_name: latestTag })),
      cliPath: join(dir, 'tool', 'shapelogic_cli'),
      cliLink: join(dir, 'bin', 'shapelogic_cli'),
      window: (sender: object) => (sender === ours ? {} : null),
      setMenu: () => undefined,
      closeTaken: () => undefined,
      closeWindow: () => undefined,
      cancelQuit: () => undefined,
      updateChecked: (text: string) => updateOutcomes.push(text),
      ready: () => startOps.push('ready'),
      retryEngine: () => startOps.push('retry'),
      commandHeld: (_s: object, c: string, dropped: boolean) =>
        startOps.push(`${dropped ? 'dropped' : 'held'} ${c}`),
      copyDiagnostics: () => Promise.resolve({ ok: true, bytes: 10 }),
      saveDiagnostics: () => Promise.resolve({ ok: false, canceled: true }),
      prefsChanged: (prefs: unknown) => prefsStored.push(prefs),
      engineCall: (sender: object, request: unknown) => engineRequests.push([sender, request]),
    } as unknown as Parameters<typeof installAppIpc>[0]);
  });

  afterEach(() => {
    rmSync(dir, { recursive: true, force: true });
  });

  // the channels by app-bridge.ts's table (cleanup item 12.2): a name it
  // lacks fails the type check
  const invoke = (channel: ChannelOf<'invoke'>, sender: object, ...args: unknown[]): unknown => {
    const h = electron.handle.get(channel);
    if (h === undefined) {
      throw new Error(`no handler ${channel}`);
    }
    return h({ sender }, ...args);
  };
  const on = (channel: ChannelOf<'send' | 'sync'>): Handler | undefined => electron.on.get(channel);

  it('register every channel of the table from the renderer, by its kind, and no other', () => {
    const want = (kinds: string[]): string[] =>
      (Object.keys(APP_CHANNELS) as AppChannel[])
        .filter((c) => kinds.includes(APP_CHANNELS[c]))
        .sort();
    expect([...electron.handle.keys()].sort()).toEqual(want(['invoke']));
    expect([...electron.on.keys()].sort()).toEqual(want(['send', 'sync']));
  });

  it('pass a window’s engine calls to its engine, only an app window’s', () => {
    engineRequests.length = 0;
    on('sl:call')?.({ sender: ours }, { kind: 'status' });
    on('sl:call')?.({ sender: foreign }, { kind: 'status' });
    expect(engineRequests).toEqual([[ours, { kind: 'status' }]]);
  });

  it('answer only the app’s windows', async () => {
    electron.openPaths = [join(dir, 'a.xmpuzzle')];
    electron.savePath = join(dir, 'b.xmpuzzle');
    rescueInfo = { path: join(dir, 'r.xmpuzzle') };
    expect(await invoke('sl:choose-open', foreign, 'puzzle')).toBeNull();
    expect(await invoke('sl:choose-save', foreign, 'puzzle', 'b')).toBeNull();
    expect(await invoke('sl:write-export', foreign, join(dir, 'x.png'), new Uint8Array(1))).toEqual(
      { ok: false, error: 'nothing to write' },
    );
    expect(await invoke('sl:load-state', foreign)).toBeNull();
    expect(await invoke('sl:rescue-read', foreign)).toBeNull();
    const info = { sender: foreign, returnValue: undefined as unknown };
    on('sl:app-info')?.(info);
    expect(info.returnValue).toBeNull();
    on('sl:dropped')?.({ sender: foreign }, join(dir, 'd.xmpuzzle'));
    on('sl:help')?.({ sender: foreign }, 'guide');
    on('sl:open-releases')?.({ sender: foreign });
    expect(electron.opened).toEqual([]);
    expect(await invoke('sl:check-updates', foreign, false)).toBeNull();
    on('sl:skip-update')?.({ sender: foreign }, 'v1.4');
    expect(skipped).toBeUndefined();
    // nor does a foreign window install the command line tool
    expect(await invoke('sl:cli-install', foreign)).toMatchObject({ ok: false });
    expect(existsSync(join(dir, 'bin'))).toBe(false);
    for (const p of ['a', 'b', 'r', 'd']) {
      expect(paths.allows(foreign, join(dir, `${p}.xmpuzzle`))).toBe(false);
      expect(paths.allows(ours, join(dir, `${p}.xmpuzzle`))).toBe(false);
    }
  });

  it('check for updates once at startup, and always when asked', async () => {
    latestTag = 'v1.4';
    skipped = undefined;
    expect(await invoke('sl:check-updates', ours, 'yes')).toBeNull();
    expect(await invoke('sl:check-updates', ours, true)).toEqual({
      status: 'newer',
      current: '1.3.0',
      latest: 'v1.4',
      notes: '',
    });
    // once a run, whichever window asks
    expect(await invoke('sl:check-updates', ours, true)).toBeNull();
    // the menu's check always answers, a skipped version too
    on('sl:skip-update')?.({ sender: ours }, 'not a version');
    expect(skipped).toBeUndefined();
    on('sl:skip-update')?.({ sender: ours }, 'v1.4');
    expect(skipped).toBe('v1.4');
    expect(await invoke('sl:check-updates', ours, false)).toMatchObject({ status: 'newer' });
    latestTag = 'v1.3';
    expect(await invoke('sl:check-updates', ours, false)).toMatchObject({ status: 'current' });
    // each check's outcome goes to the log (cleanup item 2.8)
    expect(updateOutcomes.at(-1)).toBe('HTTP 200; the latest release is v1.3');
    // the startup check and the two asked for (the second startup ask ran none)
    expect(updateOutcomes).toHaveLength(3);
    // Download opens the releases page, whatever the page passes
    on('sl:open-releases')?.({ sender: ours }, 'https://example.com/');
    expect(electron.opened).toEqual([
      'https://github.com/shapelogicxyz/shapelogic/releases/latest',
    ]);
  });

  it('install and remove the command line tool by its channel, never a path', async () => {
    const tool = join(dir, 'tool', 'shapelogic_cli');
    const link = join(dir, 'bin', 'shapelogic_cli');
    expect(await invoke('sl:cli-info', ours)).toEqual({
      ok: true,
      info: { path: tool, link, state: 'none' },
    });
    // a page cannot name what to link, or what to remove: extra arguments are not read
    expect(await invoke('sl:cli-install', ours, '/bin/ls', '/etc/passwd')).toEqual({
      ok: true,
      info: { path: tool, link, state: 'linked' },
    });
    expect(readlinkSync(link)).toBe(tool);
    expect(electron.handle.has('sl:cli-tool')).toBe(false);
    expect(await invoke('sl:cli-uninstall', ours, '/etc/passwd')).toEqual({
      ok: true,
      info: { path: tool, link, state: 'none' },
    });
    expect(() => readlinkSync(link)).toThrow();
  });
  it('grant the window what its dialogs, its rescue record and its drops gave', async () => {
    electron.openPaths = [join(dir, 'a.xmpuzzle')];
    expect(await invoke('sl:choose-open', ours, 'puzzle')).toBe(join(dir, 'a.xmpuzzle'));
    electron.openPaths = [join(dir, 'p.slsolve')];
    expect(await invoke('sl:choose-open', ours, 'paused')).toBe(join(dir, 'p.slsolve'));
    // the exports cannot be opened
    expect(await invoke('sl:choose-open', ours, 'image')).toBeNull();
    electron.savePath = join(dir, 'b');
    expect(await invoke('sl:choose-save', ours, 'puzzle', 'b')).toBe(join(dir, 'b.xmpuzzle'));
    rescueInfo = { path: join(dir, 'r.xmpuzzle') };
    await invoke('sl:rescue-read', ours);
    on('sl:dropped')?.({ sender: ours }, join(dir, 'd.xmpuzzle'));
    on('sl:dropped')?.({ sender: ours }, 42);
    for (const p of [
      'a.xmpuzzle',
      'p.slsolve',
      'b.xmpuzzle',
      'r.xmpuzzle',
      '__rescue.xmpuzzle',
      'd.xmpuzzle',
    ]) {
      expect(paths.allows(ours, join(dir, p)), p).toBe(true);
      expect(paths.allows(foreign, join(dir, p)), p).toBe(false);
    }
    // an export's path is the export's grant, not the engine's
    electron.savePath = join(dir, 'shot.png');
    expect(await invoke('sl:choose-save', ours, 'image', 'shot')).toBe(join(dir, 'shot.png'));
    expect(paths.allows(ours, join(dir, 'shot.png'))).toBe(false);
    // and is written once, only there
    expect(
      await invoke('sl:write-export', ours, join(dir, 'other.png'), new Uint8Array(1)),
    ).toEqual({
      ok: false,
      error: "other.png was not chosen in the export's dialog",
    });
    expect(
      await invoke('sl:write-export', ours, join(dir, 'shot.png'), new Uint8Array([1])),
    ).toEqual({
      ok: true,
    });
    expect(
      await invoke('sl:write-export', ours, join(dir, 'shot.png'), new Uint8Array([1])),
    ).toMatchObject({
      error: expect.stringContaining('was not chosen') as unknown,
    });
  });

  it('keep only handed files as recent files and as the rescue record’s', async () => {
    electron.openPaths = [join(dir, 'chosen.xmpuzzle')];
    await invoke('sl:choose-open', ours, 'puzzle');
    const add = on('sl:recent-add');
    add?.({ sender: ours }, join(dir, 'chosen.xmpuzzle'));
    add?.({ sender: ours }, '/etc/elsewhere.xmpuzzle');
    add?.({ sender: foreign }, join(dir, 'chosen.xmpuzzle'));
    // a save backup, handed to the window, is never listed: it opens only as a copy
    const backup = join(dir, 'save-backups', '0123456789abcdef', '20261210T153012Z-1.xmpuzzle');
    electron.openPaths = [backup];
    await invoke('sl:choose-open', ours, 'puzzle');
    add?.({ sender: ours }, backup);
    expect(recent).toEqual([join(dir, 'chosen.xmpuzzle')]);
    const info = (path: string | null): unknown => ({ path, name: 'n', revision: 1, time: 2 });
    engineCalls.length = 0;
    expect(await invoke('sl:rescue-write', ours, info(join(dir, 'chosen.xmpuzzle')))).toEqual({
      ok: true,
    });
    await invoke('sl:rescue-write', ours, info('/etc/elsewhere.xmpuzzle'));
    await invoke('sl:rescue-write', ours, info(null));
    expect(await invoke('sl:rescue-write', foreign, info(join(dir, 'chosen.xmpuzzle')))).toBe(null);
    expect(await invoke('sl:rescue-write', ours, 'not a record')).toBeNull();
    // the engine's refusal is the answer (the renderer keeps quiet on invalid_state)
    engineRefuses = 'invalid_state';
    expect(await invoke('sl:rescue-write', ours, info(null))).toEqual({
      ok: false,
      errc: 'invalid_state',
      message: 'refused',
    });
    engineRefuses = null;
    expect(rescued.map((r) => r.path)).toEqual([join(dir, 'chosen.xmpuzzle'), null, null]);
    // the engine's base goes on to the record
    expect(rescuedBases).toEqual(['the base', 'the base', 'the base']);
    engineCalls.splice(3);
    // the engine writes the copy, at the revision the window saw, to the copy's own file
    expect(engineCalls).toEqual(
      Array(3).fill([
        'document.saveRescue',
        { path: join(dir, '__rescue.xmpuzzle'), revision: 1 },
      ]) as unknown,
    );
  });

  it('let a window claim only a file it was handed, ask for a window, and share its settings', async () => {
    claimed.length = 0;
    toOthers.length = 0;
    newWindows = 0;
    electron.openPaths = [join(dir, 'mine.xmpuzzle')];
    await invoke('sl:choose-open', ours, 'puzzle');
    const claim = (sender: object, path: unknown): unknown => invoke('sl:claim-path', sender, path);
    // the answer: whether the window holds the file read-only (false for one not held)
    expect(await claim(ours, join(dir, 'mine.xmpuzzle'))).toBe(false);
    expect(await claim(ours, '/etc/elsewhere.xmpuzzle')).toBe(false);
    expect(await claim(ours, 42)).toBe(false);
    expect(await claim(foreign, join(dir, 'mine.xmpuzzle'))).toBe(false);
    expect(claimed).toEqual([[1, join(dir, 'mine.xmpuzzle')]]);
    expect(await claim(ours, join(dir, 'mine.xmpuzzle'))).toBe(true);
    // a save backup handed to the window: read-only, claimed by no window
    const backup = join(dir, 'save-backups', '0123456789abcdef', '20261210T153012Z-1.xmpuzzle');
    electron.openPaths = [backup];
    await invoke('sl:choose-open', ours, 'puzzle');
    claimed.length = 0;
    expect(await claim(ours, backup)).toBe(true);
    expect(claimed).toEqual([]);
    on('sl:new-window')?.({ sender: foreign });
    on('sl:new-window')?.({ sender: ours });
    expect(newWindows).toBe(1);
    // the start's messages and the diagnostics (cleanup items 2.3, 2.4, 2.7)
    on('sl:engine-retry')?.({ sender: foreign });
    on('sl:engine-ready')?.({ sender: ours });
    on('sl:engine-retry')?.({ sender: ours });
    const held = on('sl:command-held');
    held?.({ sender: ours }, 'open', false);
    held?.({ sender: ours }, 'new', true);
    held?.({ sender: ours }, 'not a command', false);
    held?.({ sender: ours }, 'open', 'yes');
    held?.({ sender: foreign }, 'open', false);
    expect(startOps).toEqual(['ready', 'retry', 'held open', 'dropped new']);
    expect(await invoke('sl:diagnostics-copy', foreign)).toBeNull();
    expect(await invoke('sl:diagnostics-copy', ours)).toEqual({ ok: true, bytes: 10 });
    expect(await invoke('sl:diagnostics-save', ours)).toEqual({ ok: false, canceled: true });
    const save = on('sl:save-state');
    save?.({ sender: ours }, 'prefs', { theme: 'Dark' });
    // a layout is the window's own
    save?.({ sender: ours }, 'layout', { focus: '3d' });
    save?.({ sender: foreign }, 'prefs', { theme: 'Light' });
    expect(toOthers).toEqual([['sl:prefs', { theme: 'Dark' }]]);
    // and the main process hears them (Debug logging follows them)
    expect(prefsStored.at(-1)).toEqual({ theme: 'Dark' });
  });

  it('open only the help links, by name', () => {
    const help = on('sl:help');
    help?.({ sender: ours }, 'guide');
    help?.({ sender: ours }, 'tutorial');
    help?.({ sender: ours }, 'https://example.com/');
    help?.({ sender: ours }, 'toString');
    help?.({ sender: ours }, '__proto__');
    expect(electron.opened).toEqual([
      'https://shapelogic.xyz/docs/',
      'https://shapelogic.xyz/docs/getting-started/',
    ]);
    // every link of the table, and nothing else (cleanup item 12.3: one table)
    for (const link of Object.keys(HELP_URLS)) {
      expect(isHelpLink(link)).toBe(true);
    }
    expect([isHelpLink('toString'), isHelpLink('constructor'), isHelpLink(3)]).toEqual([
      false,
      false,
      false,
    ]);
    // the demo's are its own site's pages, the others' the same addresses
    expect(helpUrl('guide', 'https://demo.example')).toBe('https://demo.example/docs/');
    expect(helpUrl('author', 'https://demo.example')).toBe(HELP_URLS.author);
  });
});
