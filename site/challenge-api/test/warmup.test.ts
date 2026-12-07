// SPDX-License-Identifier: GPL-3.0-or-later
//
// The warm-up (src/warmup.ts): the record it verifies when an isolate
// starts is a legal game of each board, so the verification it warms goes
// all the way to the goal's check, and it has run by the first request.

import { describe, expect, it } from 'vitest';

import { CHALLENGES } from '../../../web/src/challenge/challenges.ts';
import {
  isRefusal,
  MAX_BODY_BYTES,
  MAX_LOG,
  parseRecord,
  pathOf,
  verify,
} from '../../../web/src/challenge/solve-format.ts';

import { WARM_MOVES, WARM_ROUNDS, WARMED, warmUp, warmUpRecord } from '../src/warmup.ts';

const BOARDS = CHALLENGES.filter((c) => c.test !== true);

describe('the warm-up', () => {
  it('ran on every board when the isolate started', () => {
    expect(BOARDS.map((c) => c.id)).toEqual([
      'heart8-b1',
      'heart8-b2',
      'heart8-b3',
      'kuroko-dairu',
      'climb12-b1',
      'climb12-b2',
      'climb12-b3',
      'climb12-b4',
      'climb15-b1',
      'climb15-b2',
      'climb15-b3',
      'climb15-b4',
      'climb24',
      'runaway',
      'puzzle-abc',
    ]);
    expect(WARMED).toBe(BOARDS.length * WARM_ROUNDS);
    expect(warmUp()).toBe(WARMED);
  });

  it('verifies a record a page could send: every move legal, the game off the goal', async () => {
    for (const challenge of BOARDS) {
      const job = warmUpRecord(challenge);
      if (job === undefined) {
        throw new Error(`no warm-up for ${challenge.id}`);
      }
      expect(job.text.length).toBeLessThan(MAX_BODY_BYTES);
      const record = parseRecord(job.text);
      if (isRefusal(record)) {
        throw new Error(record.detail);
      }
      expect(record.log.length).toBe(5 * WARM_MOVES);
      expect(record.log.length).toBeLessThanOrEqual(MAX_LOG);
      // the walk's moves, less those the same pieces made twice in a row (often on Climb
      // Pro's small trays, where few pieces can move: about 180 of the 400 are left there)
      const path = pathOf(job.problem, record.log);
      expect(path.length, challenge.id).toBeGreaterThan(WARM_MOVES / 3);
      expect(path.length).toBeLessThanOrEqual(WARM_MOVES);
      expect(await verify(record, job.challenge, job.problem), challenge.id).toEqual({
        reason: 'not_solved',
      });
      // under the challenge's own limit it is the same game
      expect(job.problem.uid).toBe(challenge.problemUid);
      expect(job.challenge.recordLimit).toBeGreaterThanOrEqual(path.length);
    }
  });
});
