// SPDX-License-Identifier: GPL-3.0-or-later
//
// The word that files of the cache folder were deleted in this window
// (View ▸ Manage Cache and Autosave Files…, cache-files.ts, and the notice
// at the start, cache-notice.ts): the Solver reads its problem's solve
// state again, since a paused sliding solve whose saved search went is
// solved again from the beginning (solve.status's continueStartsOver). And
// the main process's word that the runs the windows told changed (a solve
// began or ended, its search named its folders): an open cache window
// lists again at once, not at its next update.

/** The window event fired after a deletion. */
export const CACHE_DELETED = 'sl:cache-deleted';

/** Tells the window that cache files were deleted. */
export function cacheDeleted(): void {
  window.dispatchEvent(new Event(CACHE_DELETED));
}

/** The window event fired when the runs the windows told changed. */
export const CACHE_RUNS_CHANGED = 'sl:cache-runs-changed';

/** Tells the window that the runs the windows told changed. */
export function cacheRunsChanged(): void {
  window.dispatchEvent(new Event(CACHE_RUNS_CHANGED));
}
