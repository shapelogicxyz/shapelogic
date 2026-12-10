// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Electron security checklist as data and pure functions (stage 8), so
// that a unit test checks what main/index.ts applies: the window's web
// preferences (sandboxed, context-isolated, no Node, no webview, no
// navigation by a drop), the page it loads (the app's own, on a scheme of
// its own, `sl-app://app/`, served from the renderer's directory and
// nowhere else; a dev server only when not packaged), the requests its
// session lets through (the app's files, and in development the dev
// server: no remote content), the permissions it grants (none), and the
// environment switches a packaged app keeps. Electron's types only.
//
// The page is not loaded from file: (the web stage 8 audit): on a file:
// page the CSP's 'self' matches every file: URL and Electron's
// grantFileProtocolExtraPrivileges fuse lets it fetch other files, so the
// request filter alone stood between markup in a puzzle file's names and a
// script loaded from disk. On its own scheme 'self' is the page's origin,
// the fuse is off, and the filter is the second check, not the only one.

import type { BrowserWindow, BrowserWindowConstructorOptions, WebPreferences } from 'electron';
import { isAbsolute, join, relative } from 'node:path';
import { fileURLToPath } from 'node:url';

/**
 * Beside the help links (app-bridge.ts's HELP_URLS, the renderer names
 * one), the only addresses the app hands the system's browser
 * (shell.openExternal): the page shown when WebGL2 is not available
 * (gpu-check.ts; the site has the page: site/tests/help-urls), and the
 * latest release's page, the update dialog's Download (updates.ts).
 */
export const SYSTEM_URLS = {
  linuxGraphics: 'https://shapelogic.xyz/docs/linux/',
  releases: 'https://github.com/shapelogicxyz/shapelogic/releases/latest',
} as const;

/** The scheme the renderer's page is served on: standard and secure, the app's own. */
export const APP_SCHEME = 'sl-app';
/** The one host of that scheme. */
export const APP_HOST = 'app';

/** The page's URL for a file of the renderer's directory, with a query. */
export function appUrl(file: string, query: Readonly<Record<string, string>> = {}): string {
  const u = new URL(`${APP_SCHEME}://${APP_HOST}/${file}`);
  for (const [k, v] of Object.entries(query)) {
    u.searchParams.set(k, v);
  }
  return u.toString();
}

/**
 * The file of the renderer's directory an app URL names, or null: another
 * scheme or host, a path that leaves the directory (`..`, encoded or not),
 * the directory itself. What `protocol.handle` serves.
 */
export function appFile(url: string, rendererDir: string): string | null {
  let u: URL;
  try {
    u = new URL(url);
  } catch {
    return null;
  }
  if (u.protocol !== `${APP_SCHEME}:` || u.host !== APP_HOST) {
    return null;
  }
  let rel: string;
  try {
    rel = decodeURIComponent(u.pathname);
  } catch {
    return null;
  }
  if (rel.includes('\0')) {
    return null;
  }
  const path = join(rendererDir, rel);
  const r = relative(rendererDir, path);
  return r !== '' && !r.startsWith('..') && !isAbsolute(r) ? path : null;
}

/** The renderer's web preferences, given the preload script's path (null: none). */
export function webPreferences(preload: string | null): WebPreferences {
  return {
    ...(preload !== null ? { preload } : {}),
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
    // the page needs no spelling and no autoplay: off is less to trust
    spellcheck: false,
    safeDialogs: true,
  };
}

/** A window's options: its size and place, its title, the web preferences. */
export function windowOptions(
  preload: string | null,
  title: string,
  bounds: { width: number; height: number; x?: number; y?: number },
): BrowserWindowConstructorOptions {
  return {
    ...bounds,
    title,
    show: false,
    webPreferences: webPreferences(preload),
  };
}

/**
 * Shows a window made hidden (windowOptions) when it is ready, in front
 * with the focus; with `background` (SHAPELOGIC_BACKGROUND) it stays hidden, so
 * nothing covers the app the user is working in. A window never shown
 * still draws (paintWhenInitiallyHidden), and Playwright drives the page
 * and tells it it has the focus whatever the window's. (showInactive
 * would leave the keyboard alone but put the window above every app.)
 */
export function showWindow(win: BrowserWindow, background: boolean): void {
  if (!background) {
    win.show();
  }
}

/** The switches the environment may set, as this run of the app takes them. */
export interface Switches {
  /** The engine to run (SHAPELOGIC_ENGINE); development only. */
  engine?: string;
  /** The app's data directory (SHAPELOGIC_USER_DATA, else the old BT_USER_DATA). */
  userData?: string;
  /** The file every call is logged to (SHAPELOGIC_CALL_LOG); development only. */
  callLog?: string;
  /** The Solver's autosave interval in seconds (SHAPELOGIC_AUTOSAVE_SECONDS); development only. */
  autosave?: string;
  /**
   * The work in seconds a sliding move must lose before Pause asks whether
   * to pause now or at the end of the move (SHAPELOGIC_PAUSE_ASK_SECONDS;
   * a minute without it); development only.
   */
  pauseAskAfter?: string;
  /**
   * How long in seconds a save point may be expected to take for File ▸
   * Save to ask an assembly run for one, and to wait for it
   * (SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS; 3 minutes without it); development only.
   */
  briefSavePoint?: string;
  /**
   * The Time used in seconds at which the Solver's notice of a long sliding
   * search comes first, five times that the second time
   * (SHAPELOGIC_LONG_SEARCH_SECONDS; 5 and 25 hours without it); development only.
   */
  longSearchAfter?: string;
  /** The dev server the renderer is loaded from (electron-vite's ELECTRON_RENDERER_URL); development only. */
  rendererUrl?: string;
  /**
   * Windows kept hidden and no Dock icon (SHAPELOGIC_BACKGROUND, set by the e2e
   * tests: the user goes on working in another app); development only.
   */
  background?: true;
}

/**
 * The environment's switches a run takes. A packaged app takes only
 * SHAPELOGIC_USER_DATA (where its own data goes; the smoke test keeps the user's
 * apart): the others run another program (SHAPELOGIC_ENGINE), load another page
 * into the window that has window.slApp (ELECTRON_RENDERER_URL) or write
 * a file (SHAPELOGIC_CALL_LOG), which nothing outside the app may ask of it.
 */
export function switches(
  packaged: boolean,
  env: Readonly<Record<string, string | undefined>>,
): Switches {
  const s: Switches = {};
  const take = (name: string): string | undefined => {
    const v = env[name];
    return v === undefined || v === '' ? undefined : v;
  };
  // BT_USER_DATA is the name it had up to v2.1, still read when the new one
  // is not set: it is the one switch a packaged app takes, every release
  // since v1.0 has it and the website names it, so a user who set it would
  // otherwise start with the default data folder, their settings and recent
  // files seemingly lost, and nothing would say why.
  const userData = take('SHAPELOGIC_USER_DATA') ?? take('BT_USER_DATA');
  if (userData !== undefined) {
    s.userData = userData;
  }
  if (packaged) {
    return s;
  }
  const engine = take('SHAPELOGIC_ENGINE');
  const callLog = take('SHAPELOGIC_CALL_LOG');
  const autosave = take('SHAPELOGIC_AUTOSAVE_SECONDS');
  const pauseAskAfter = take('SHAPELOGIC_PAUSE_ASK_SECONDS');
  const briefSavePoint = take('SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS');
  const longSearchAfter = take('SHAPELOGIC_LONG_SEARCH_SECONDS');
  const rendererUrl = take('ELECTRON_RENDERER_URL');
  const background = take('SHAPELOGIC_BACKGROUND');
  if (engine !== undefined) {
    s.engine = engine;
  }
  if (callLog !== undefined) {
    s.callLog = callLog;
  }
  if (autosave !== undefined) {
    s.autosave = autosave;
  }
  if (pauseAskAfter !== undefined) {
    s.pauseAskAfter = pauseAskAfter;
  }
  if (briefSavePoint !== undefined) {
    s.briefSavePoint = briefSavePoint;
  }
  if (longSearchAfter !== undefined) {
    s.longSearchAfter = longSearchAfter;
  }
  if (rendererUrl !== undefined) {
    s.rendererUrl = rendererUrl;
  }
  if (background !== undefined) {
    s.background = true;
  }
  return s;
}

/** Where the page comes from: the renderer's directory, or in development the dev server. */
export interface PageSource {
  /** The directory of the renderer's index.html (the app's scheme serves it; file: URLs are allowed only inside it). */
  rendererDir: string;
  /** The dev server's address (security.ts's switches; never when packaged). */
  rendererUrl?: string | undefined;
}

/**
 * Whether the window's session lets a request through: the renderer's own
 * files (the app's scheme naming a file inside its directory, and file:
 * URLs inside it, which the scheme's handler reads; no other file), what
 * Chromium makes itself (devtools:, and the data: and blob: URLs the page
 * made), and in development the dev server's origin (its page, its
 * modules, its hot-reload socket). Nothing remote.
 */
export function allowedRequest(url: string, source: PageSource): boolean {
  let u: URL;
  try {
    u = new URL(url);
  } catch {
    return false;
  }
  if (u.protocol === `${APP_SCHEME}:`) {
    return appFile(url, source.rendererDir) !== null;
  }
  if (u.protocol === 'file:') {
    let path: string;
    try {
      path = fileURLToPath(u);
    } catch {
      return false;
    }
    const r = relative(source.rendererDir, path);
    return r !== '' && !r.startsWith('..') && !isAbsolute(r);
  }
  if (['devtools:', 'data:', 'blob:'].includes(u.protocol)) {
    return true;
  }
  const rendererUrl = source.rendererUrl;
  if (rendererUrl === undefined) {
    return false;
  }
  const dev = new URL(rendererUrl);
  const host = (x: URL): string => `${x.hostname}:${x.port}`;
  return (
    host(u) === host(dev) &&
    (u.protocol === dev.protocol || (u.protocol === 'ws:' && dev.protocol === 'http:'))
  );
}

/** The permissions a page may be granted: none (it needs no camera, no notifications, no clipboard). */
const GRANTED: ReadonlySet<string> = new Set();

/** Whether the page may have a permission (Electron's permission handlers). */
export function permissionAllowed(permission: string): boolean {
  return GRANTED.has(permission);
}
