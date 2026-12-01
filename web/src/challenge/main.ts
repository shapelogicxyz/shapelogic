// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's entry (docs/CHALLENGE-PLAN.md, stage 4; index.html,
// built by challenge.vite.config.ts): the challenge named by `?c=`, played
// on page.ts; an unknown id says so with a link to /challenge/. The test
// challenge is known only in a build with --test (__SL_CHALLENGE_TEST__).
// This file's imports reach none of the app's shell, Solver, documents or
// engine (tests/unit/challenge/imports.test.ts).

import './challenge.css';
import { challengeById, problemOf } from './challenges.ts';
import { ChallengePage } from './page.ts';

const id = new URLSearchParams(window.location.search).get('c') ?? '';
const challenge = challengeById(id, __SL_CHALLENGE_TEST__);
const problem = challenge === undefined ? undefined : problemOf(challenge);
if (challenge === undefined || problem === undefined) {
  const unknown = document.getElementById('chUnknown');
  if (unknown !== null) {
    unknown.hidden = false;
  }
} else {
  new ChallengePage(challenge, problem);
}
