// SPDX-License-Identifier: GPL-3.0-or-later
//
// The list of unsaved changes drawn into an element (the Unsaved changes
// question's, files.ts): document.changes asked once the Play tab's games
// are sent (the caller flushes them), its words from changes-text.ts. It
// never holds the question up: the element says "Listing the changes…"
// until the answer comes (after a moment, so an answer that comes at once
// does not flash it), and "The changes could not be listed." on an error
// or after LIST_WAIT_MS, which is final (the buttons do not move under the
// pointer later). While it is on screen, document.changed, a game the
// engine answered and solve.solutionsAdded ask again (coalesced), so a
// solve that runs meanwhile is told as it goes; an older answer never
// replaces a newer one. A query, so nothing of it waits for a revision.
// The repairs a failed cleanup save on open left (Store.unsavedRepairs),
// which the engine does not list, are put among the edits (open-text.ts).

import type { UnsavedChanges } from '../../engine/api.generated.ts';
import type { Store } from '../state/store.ts';
import { changesHtml, LIST_LIMIT, LIST_WAIT_MS } from './changes-text.ts';
import type { ListState } from './changes-text.ts';
import { withRepairs } from './open-text.ts';

/** How long the list stays blank before it says it is listing (ms). */
const QUIET_MS = 150;

/**
 * Draws the document's unsaved changes into `el` and keeps them current
 * while it is in the page; `onAnswer` hears each answer drawn (null: the
 * list could not be had). Returns what stops it (also stopped once `el`
 * leaves the page).
 */
export function showChanges(
  el: HTMLElement,
  store: Store,
  onAnswer: (c: UnsavedChanges | null) => void = () => undefined,
): () => void {
  let state: ListState = { kind: 'loading' };
  let asked = 0;
  let drawn = 0;
  let stopped = false;
  const offs: (() => void)[] = [];
  const stop = (): void => {
    if (stopped) {
      return;
    }
    stopped = true;
    window.clearTimeout(quiet);
    window.clearTimeout(wait);
    for (const off of offs) {
      off();
    }
  };
  const live = (): boolean => {
    if (!stopped && !el.isConnected) {
      stop();
    }
    return !stopped;
  };
  const draw = (loading: boolean): void => {
    el.innerHTML = changesHtml(state, loading);
    el.setAttribute('aria-busy', String(state.kind === 'loading'));
  };
  const ask = (coalesce: boolean): void => {
    const seq = ++asked;
    store.engine
      .call(
        'document.changes',
        { limit: LIST_LIMIT },
        coalesce ? { coalesce: 'document.changes' } : undefined,
      )
      .then(
        (answer) => {
          // an answer older than one drawn, or after the list was given up, is not drawn
          if (!live() || seq < drawn || state.kind === 'failed') {
            return;
          }
          const c = withRepairs(answer, store.unsavedRepairs);
          drawn = seq;
          state = { kind: 'answer', changes: c };
          window.clearTimeout(wait);
          draw(true);
          onAnswer(c);
        },
        () => {
          // a refresh that failed (superseded, the engine gone) keeps the list drawn
          if (live() && state.kind === 'loading') {
            fail();
          }
        },
      );
  };
  const fail = (): void => {
    state = { kind: 'failed' };
    draw(true);
    onAnswer(null);
  };
  const again = (): void => {
    if (live() && state.kind === 'answer') {
      ask(true);
    }
  };
  draw(false);
  const quiet = window.setTimeout(() => {
    if (live() && state.kind === 'loading') {
      draw(true);
    }
  }, QUIET_MS);
  const wait = window.setTimeout(() => {
    if (live() && state.kind === 'loading') {
      fail();
    }
  }, LIST_WAIT_MS);
  offs.push(
    store.subscribe((ch) => {
      if (ch.kind === 'changed' || ch.kind === 'play') {
        again();
      }
    }),
    store.engine.on('solve.solutionsAdded', again),
  );
  ask(false);
  return stop;
}
