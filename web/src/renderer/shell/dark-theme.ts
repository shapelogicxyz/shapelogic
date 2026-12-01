// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whether the dark colors are in use, apart from theme.ts (which reads the
// settings, prefs.ts): the website's challenge page draws the Play board
// (play/board.ts) without the app's settings, following the system's
// theme, so the board asks here.

/** Whether the dark colors are in use: data-theme on the document, else the system's. */
export function isDarkTheme(): boolean {
  const t = document.documentElement.dataset.theme;
  return t === 'dark' || (t === undefined && matchMedia('(prefers-color-scheme: dark)').matches);
}
