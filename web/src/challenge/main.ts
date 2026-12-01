// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's entry (docs/CHALLENGE-PLAN.md, stage 4; index.html,
// built by challenge.vite.config.ts): the challenge named by `?c=`, played
// on page.ts, or with `&replay=<solve id>` a recorded solve of it played
// back (replay.ts, stage 7); an unknown id says so with a link to
// /challenge/. The test
// challenge is known only in a build with --test (__SL_CHALLENGE_TEST__).
// This file's imports reach none of the app's shell, Solver, documents or
// engine (tests/unit/challenge/imports.test.ts).

import './challenge.css';
import { challengeById, problemOf } from './challenges.ts';
import { ChallengePage } from './page.ts';
import { ReplayPage } from './replay.ts';

const query = new URLSearchParams(window.location.search);
const id = query.get('c') ?? '';
const replay = query.get('replay');
const challenge = challengeById(id, __SL_CHALLENGE_TEST__);
const problem = challenge === undefined ? undefined : problemOf(challenge);
if (challenge === undefined || problem === undefined) {
  const unknown = document.getElementById('chUnknown');
  if (unknown !== null) {
    unknown.hidden = false;
  }
} else if (replay !== null) {
  new ReplayPage(challenge, replay);
} else {
  new ChallengePage(challenge, problem);
}
