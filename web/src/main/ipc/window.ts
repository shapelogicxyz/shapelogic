// SPDX-License-Identifier: GPL-3.0-or-later
//
// window.slApp's window (a group of ../app-ipc.ts, cleanup item 13.4): the
// menus' state, the window's close, New Window, which file the window
// opened (path-owners.ts: the first window to hold a file owns it,
// another holds it read-only; decision 0036; a save backup is held by no
// window and answers read-only: it is never a document's own file), the
// Play tab's goal picture in a window of its own (goal-window.ts), and the
// help links (app-bridge.ts's table: the renderer names a link, never a
// URL).

import { shell } from 'electron';
import type { WebContents } from 'electron';

import { helpUrl, isGoalPicture, isHelpLink, isMenuState } from '../../engine/app-bridge.ts';
import type { HelpLink, MenuState } from '../../engine/app-bridge.ts';
import { GoalWindows } from '../goal-window.ts';
import type { PathGrants } from '../path-grants.ts';
import type { PathOwners } from '../path-owners.ts';
import type { SaveBackups } from '../save-backups.ts';
import type { Registrar } from './register.ts';

/** Opens a help page in the system's browser. */
export function openHelp(link: HelpLink): void {
  void shell.openExternal(helpUrl(link));
}

/** What the window's channels need of the main process. */
export interface WindowIpc {
  setMenu(sender: WebContents, state: MenuState): void;
  /** File ▸ New Window: another window, with an empty puzzle. */
  newWindow(): void;
  /** The files each window was handed (a window claims only those). */
  paths: Pick<PathGrants<WebContents>, 'allows'>;
  /** Which window owns each file it holds, by the web contents' id. */
  owners: Pick<PathOwners<number>, 'claim' | 'readOnly'>;
  /** The save backups' folder: a file there is no window's to own. */
  backups: Pick<SaveBackups, 'holds'>;
  closeTaken(sender: WebContents): void;
  closeWindow(sender: WebContents): void;
  cancelQuit(sender: WebContents): void;
  /** The window's close waits for the end of a sliding move (window-closes.ts). */
  closeWaits(sender: WebContents): void;
  /** Whether windows are kept hidden (security.ts's SHAPELOGIC_BACKGROUND). */
  background: boolean;
}

/** Registers the window's channels. */
export function installWindowIpc(r: Registrar, h: WindowIpc): void {
  r.on('sl:menu-state', (e, _win, state) => {
    if (isMenuState(state)) {
      h.setMenu(e.sender, state);
    }
  });

  r.on('sl:new-window', () => {
    h.newWindow();
  });

  // the window opened this file: it holds it, owned or read-only (path-owners.ts);
  // the answer says which, after the read-only message the claim posted
  // (the cleanup save on open is not made where the file is read-only)
  r.handle('sl:claim-path', false, (e, _win, path) => {
    if (typeof path !== 'string' || !h.paths.allows(e.sender, path)) {
      return false;
    }
    if (h.backups.holds(path)) {
      // a save backup: never written over (no cleanup save on open either)
      return true;
    }
    h.owners.claim(e.sender.id, path);
    return h.owners.readOnly(e.sender.id);
  });

  r.on('sl:close-taken', (e) => {
    h.closeTaken(e.sender);
  });
  r.on('sl:close-window', (e) => {
    h.closeWindow(e.sender);
  });
  r.on('sl:close-canceled', (e) => {
    h.cancelQuit(e.sender);
  });
  r.on('sl:close-waits', (e) => {
    h.closeWaits(e.sender);
  });

  // the Play tab's goal picture in its own window (goal-window.ts)
  const goals = new GoalWindows(h.background);
  r.on('sl:goal-window', (_e, win, picture, raise) => {
    if (isGoalPicture(picture)) {
      goals.show(win, picture, raise === true);
    }
  });

  r.on('sl:help', (_e, _win, link) => {
    if (isHelpLink(link)) {
      openHelp(link);
    }
  });
}
