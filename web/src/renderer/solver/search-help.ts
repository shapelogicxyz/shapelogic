// SPDX-License-Identifier: GPL-3.0-or-later
//
// About the Search Types: a dialog that only explains (search-help-text.ts
// holds its words), with Close and, at its foot, the guide's section on
// choosing a search (app-bridge.ts's HELP_URLS, opened by the main
// process). Opened by any element marked `data-search-help`: the Solver
// card's link (run-card.ts), and the links at the foot of Choose Search
// Type and of the long search's notice, where it opens over the question,
// which stays open and unanswered (dialogs stack; Esc closes the newest).

import './search-help.css';
import { openDialog, topDialog } from '../shell/dialog.ts';
import { esc } from '../shell/dom.ts';
import {
  SEARCH_HELP_GUIDE,
  SEARCH_HELP_LINK,
  SEARCH_HELP_TITLE,
  searchHelpHtml,
} from './search-help-text.ts';

/** The dialog's element id (the tests find it by it). */
export const SEARCH_HELP_ID = 'searchHelp';

/** A link that opens the dialog, for a dialog's foot (its words, its tooltip). */
export function searchHelpLinkHtml(): string {
  return `<button type="button" class="dlg-more" data-search-help title="${esc(SEARCH_HELP_LINK.tip)}">${esc(SEARCH_HELP_LINK.label)}…</button>`;
}

/** Opens About the Search Types (once: a second open while it is the newest does nothing). */
export function openSearchHelp(): void {
  if (topDialog()?.id === SEARCH_HELP_ID) {
    return;
  }
  void openDialog({
    id: SEARCH_HELP_ID,
    title: SEARCH_HELP_TITLE,
    wide: true,
    body: searchHelpHtml(),
    foot: `<a href="#" data-help="${esc(SEARCH_HELP_GUIDE.link)}" title="Open the user guide in your browser">${esc(SEARCH_HELP_GUIDE.label)}</a>`,
    buttons: [{ key: 'close', label: 'Close', kind: 'pri', default: true }],
  });
  // the guide goes through the app's list of addresses, never a page of its own
  topDialog()
    ?.querySelector<HTMLAnchorElement>('a[data-help]')
    ?.addEventListener('click', (e) => {
      e.preventDefault();
      window.slApp.openHelp(SEARCH_HELP_GUIDE.link);
    });
}

let installed = false;

/** Makes every `data-search-help` element open the dialog (once, for the page). */
export function installSearchHelp(): void {
  if (installed) {
    return;
  }
  installed = true;
  document.addEventListener('click', (e) => {
    const t = e.target;
    if (t instanceof Element && t.closest('[data-search-help]') !== null) {
      e.preventDefault();
      openSearchHelp();
    }
  });
}
