// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's build-time constants (challenge.vite.config.ts's
// `define`).

declare global {
  /** The test challenge is in the registry (a build with --test, or the dev server). */
  const __SL_CHALLENGE_TEST__: boolean;
  /** The challenge API's origin (stage 5's Worker): the page's CSP lets it connect there and to the staging API only. */
  const __SL_CHALLENGE_API__: string;
  /** The staging API's origin (stage 10), called from the site's preview copies; empty in a test build. */
  const __SL_CHALLENGE_API_STAGING__: string;
  /** The page's version for the solve record's `app`: the project's version and its inputs hash. */
  const __SL_CHALLENGE_APP__: string;
}

export {};
