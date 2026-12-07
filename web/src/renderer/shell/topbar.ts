// SPDX-License-Identifier: GPL-3.0-or-later
//
// The top bar: the brand, the file's name (its path on hover, a mark when
// it has unsaved changes, the Play tab's games too; as wide as the bar lets it be) and the Settings
// button. From docs/mockup/index.html: `.top`. The window's title says the same (the
// name, a mark when changed). The temporary New…, Open… and Status…
// buttons of the earlier stages are the menus' items since stage 6
// (files.ts, menus.ts). A file another window owns is marked read-only,
// in the bar and the title (decision 0036).
//
// The mark is a button in the tab order: its tooltip names the first
// changes (document.changes asked on pointer enter and focus, the Play
// tab's games sent first, and asked again while it is held when the
// document changes, a game is answered or a solve finds solutions), and
// a click, Enter or Space opens the whole list (Files.listChanges). The
// bar's name is drawn anew only when it changes, so the mark keeps the
// focus and the pointer through the document's changes.

import './topbar.css';
import type { UnsavedChanges } from '../../engine/api.generated.ts';
import type { SlApp } from '../../engine/app-bridge.ts';
import type { Store } from '../state/store.ts';
import { MARK_LABEL, MARK_LIMIT, MARK_TIP, markTitle } from './changes-text.ts';
import { byId, esc } from './dom.ts';
import { setTitle } from './tooltip.ts';

/** The window holds its file read-only (another window owns it). */
let readOnly = false;

/** The name and read-only note drawn in the bar ("" before any: drawn anew). */
let drawn = '';

/** Shows the document's name and state; `mark` is the unsaved mark, put in or taken out. */
function render(store: Store, mark: HTMLButtonElement): void {
  const snap = store.snapshot;
  const el = byId('fname');
  const stage = byId('stage');
  if (snap === null) {
    el.textContent = '';
    drawn = '';
    el.removeAttribute('title');
    document.title = 'ShapeLogic';
    stage.dataset.dirty = '';
    return;
  }
  const name = store.documentName;
  const ro = readOnly && snap.path !== null;
  // the engine's changes, or the Play tab's games
  const dirty = store.unsaved;
  const html =
    esc(name) +
    (ro
      ? '<span class="ro" title="Open in another window: Save As keeps the changes under another name">(read-only)</span>'
      : '');
  if (html !== drawn) {
    el.innerHTML = html;
    drawn = html;
  }
  if (!dirty) {
    mark.remove();
    // what it said is not true of the next changes
    setTitle(mark, MARK_TIP);
  } else if (mark.parentElement !== el) {
    el.append(mark);
  }
  el.title = snap.path ?? name;
  document.title = `${dirty ? '• ' : ''}${name}${ro ? ' (read-only)' : ''} — ShapeLogic`;
  // what the page shows, readable from outside (the e2e tests)
  stage.dataset.dirty = dirty ? '1' : '0';
  stage.dataset.path = snap.path ?? '';
  stage.dataset.readOnly = ro ? '1' : '0';
}

/**
 * Lets the file's name use the bar's free space: up to about one tab
 * button's width short of the tabs centerd in the bar, or of the brand
 * when the tabs are at the left. The name's right end stays put (the
 * Settings button is right of it), so its room is that end less the edge.
 */
function fitName(): void {
  const el = byId('fname');
  let edge: number;
  if (document.documentElement.dataset.tabs === 'top') {
    const rail = byId('appRail');
    const button = rail.lastElementChild;
    edge = rail.getBoundingClientRect().right + (button?.getBoundingClientRect().width ?? 0);
  } else {
    edge = byId('brand').getBoundingClientRect().right + 24;
  }
  const room = Math.max(0, Math.round(el.getBoundingClientRect().right - edge));
  el.style.maxWidth = `${String(room)}px`;
}

/**
 * The unsaved mark: a button whose tooltip names the first changes while
 * the pointer or the focus is on it; a click (Enter, Space) calls
 * `showList`.
 */
function unsavedMark(store: Store, showList: () => void): HTMLButtonElement {
  const mark = document.createElement('button');
  mark.type = 'button';
  mark.className = 'dirty';
  mark.textContent = '●';
  mark.setAttribute('aria-label', MARK_LABEL);
  mark.title = MARK_TIP;
  let hovered = false;
  let focused = false;
  let asked = 0;
  let told = 0;
  const ask = async (flush: boolean): Promise<void> => {
    const seq = ++asked;
    let c: UnsavedChanges;
    try {
      // the Play tab's last moves reach the engine first, so its game's count is the board's
      if (flush) {
        await store.playSource?.flush();
      }
      c = await store.engine.call(
        'document.changes',
        { limit: MARK_LIMIT },
        // (a key of its own: the list's dialog asks with another limit)
        { coalesce: 'document.changes.mark' },
      );
    } catch {
      // superseded by a newer ask, or no engine: the title stays as it was
      return;
    }
    // an older answer never replaces a newer one; none once the mark is gone
    if (seq > told && mark.isConnected) {
      told = seq;
      setTitle(mark, markTitle(c));
    }
  };
  const held = (): boolean => (hovered || focused) && mark.isConnected && store.running;
  const begin = (): void => {
    if (held()) {
      void ask(true);
    }
  };
  mark.addEventListener('pointerenter', () => {
    hovered = true;
    begin();
  });
  mark.addEventListener('pointerleave', () => {
    hovered = false;
  });
  mark.addEventListener('focus', () => {
    focused = true;
    begin();
  });
  mark.addEventListener('blur', () => {
    focused = false;
  });
  mark.addEventListener('click', showList);
  // told again while held: an edit, a game the engine answered, solutions found
  const again = (): void => {
    if (held()) {
      void ask(false);
    }
  };
  store.subscribe((c) => {
    if (c.kind === 'changed' || c.kind === 'play') {
      again();
    }
  });
  store.engine.on('solve.solutionsAdded', again);
  return mark;
}

/** Wires the top bar to the store; `showList` opens the list of unsaved changes. */
export function installTopBar(store: Store, app: SlApp, showList: () => void): void {
  const mark = unsavedMark(store, showList);
  store.subscribe((c) => {
    if (c.kind === 'document' || c.kind === 'unsaved') {
      render(store, mark);
    }
  });
  app.onReadOnly((r) => {
    readOnly = r;
    render(store, mark);
  });
  render(store, mark);
  // the window's size, the density, the font size and where the tabs are
  // all change the size of one of these
  const fit = new ResizeObserver(fitName);
  for (const id of ['stage', 'appRail', 'brand', 'btnSettings']) {
    fit.observe(byId(id));
  }
}
