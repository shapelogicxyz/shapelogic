// SPDX-License-Identifier: GPL-3.0-or-later
//
// PATCH /v1/solves/:id (src/solves.ts): a solve's name set by who holds
// its edit token, for a day; a refused name says why; a hidden solve
// takes no name.

import { env } from 'cloudflare:workers';
import { describe, expect, it } from 'vitest';

import { editToken } from '../src/tokens.ts';

import { accept, call, fields, limiter, newClient, SECRET } from './call.ts';
import { recordOf, SOLVE3, SOLVE3B } from './records.ts';

const nameOf = async (id: string): Promise<unknown> =>
  env.DB.prepare('SELECT name FROM solves WHERE id = ?1').bind(id).first('name');

describe('PATCH /v1/solves/:id', () => {
  it('sets the name, cleaned, and again while the token lasts', async () => {
    const solved = await accept(recordOf(SOLVE3));
    const reply = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: '  Ｇｒａｃｅ   Hopper ',
      editToken: solved.editToken,
    });
    expect([reply.status, await fields(reply)]).toEqual([
      200,
      { id: solved.id, name: 'Grace Hopper' },
    ]);
    expect(await nameOf(solved.id)).toBe('Grace Hopper');
    const again = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: 'G. Hopper',
      editToken: solved.editToken,
    });
    expect(again.status).toBe(200);
    expect(await nameOf(solved.id)).toBe('G. Hopper');
  });

  it('takes five names for a solve, and then no more', async () => {
    const solved = await accept(recordOf(SOLVE3));
    const set = (name: string): Promise<Response> =>
      call(
        'PATCH',
        `/v1/solves/${solved.id}`,
        { name, editToken: solved.editToken },
        { env: { SUBMIT_LIMIT: limiter(true) } },
      );
    // the same name again counts too
    for (const name of ['Name 1', 'Name 2', 'Name 2', 'Name 3', 'Name 3']) {
      expect((await set(name)).status, name).toBe(200);
    }
    const more = await set('One more');
    expect([more.status, await fields(more)]).toEqual([403, { reason: 'name_changes' }]);
    expect(await nameOf(solved.id)).toBe('Name 3');
    // each new name (three of the five) was a new version of its leaderboard, a name set again none
    const board = await env.DB.prepare('SELECT total, version FROM boards').first();
    expect(board).toEqual({ total: 1, version: 1 + 3 });
    // another solve has its own five
    const other = await accept(recordOf(SOLVE3B));
    const named = await call('PATCH', `/v1/solves/${other.id}`, {
      name: 'Other',
      editToken: other.editToken,
    });
    expect(named.status).toBe(200);
  });

  it('refuses a name with why, and leaves the name as it was', async () => {
    const solved = await accept(recordOf(SOLVE3));
    const cases: [string, string, string][] = [
      ['', 'empty', 'Type a name, or skip.'],
      ['x'.repeat(25), 'long', 'A name is at most 24 characters.'],
      ['<b>me</b>', 'characters', "Use letters, digits, spaces and . _ - ' only."],
      ["Robert'); DROP TABLE solves;--", 'long', 'A name is at most 24 characters.'],
      ["x'; DROP TABLE--", 'characters', "Use letters, digits, spaces and . _ - ' only."],
      ['me@example.com', 'other', 'Choose another name.'],
      ['www.example.com', 'other', 'Choose another name.'],
      ['sh1t', 'other', 'Choose another name.'],
      ['ShapeLogic', 'other', 'Choose another name.'],
      // the Checkpoint's finding 4: look-alikes and letters drawn blank
      ['\u0430dmin', 'mixed', 'Use Latin, Cyrillic or Greek letters, not a mix of them.'],
      ['\u1D00\u1D05\u1D0D\u026A\u0274', 'other', 'Choose another name.'],
      ['admin\u3164', 'characters', "Use letters, digits, spaces and . _ - ' only."],
      ['\uFFA0', 'characters', "Use letters, digits, spaces and . _ - ' only."],
    ];
    for (const [name, refused, message] of cases) {
      const reply = await call('PATCH', `/v1/solves/${solved.id}`, {
        name,
        editToken: solved.editToken,
      });
      expect([reply.status, await fields(reply)], name).toEqual([
        422,
        { reason: 'name', refused, message },
      ]);
      newClient();
    }
    expect(await nameOf(solved.id)).toBe('');
    // a name is a value, never SQL: one with a quote is stored as it is
    const quoted = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: "O'Brien",
      editToken: solved.editToken,
    });
    expect(quoted.status).toBe(200);
    expect(await nameOf(solved.id)).toBe("O'Brien");
  });

  it("refuses an edit token that is not this solve's, changed, or expired", async () => {
    const solved = await accept(recordOf(SOLVE3));
    const other = await accept(recordOf(SOLVE3B));
    const expired = await editToken(SECRET, solved.id, Date.now() - 1);
    const forged = await editToken('another secret entirely', solved.id, Date.now() + 60_000);
    const cases: [string, string][] = [
      [other.editToken, 'bad_edit_token'],
      [`${solved.editToken}x`, 'bad_edit_token'],
      [solved.editToken.replace(/^e1\.[0-9]+/, `e1.${String(Date.now() + 9e9)}`), 'bad_edit_token'],
      [forged, 'bad_edit_token'],
      ['', 'bad_edit_token'],
      [expired, 'edit_token_expired'],
    ];
    for (const [token, reason] of cases) {
      const reply = await call('PATCH', `/v1/solves/${solved.id}`, {
        name: 'Mallory',
        editToken: token,
      });
      expect([reply.status, await fields(reply)], token).toEqual([403, { reason }]);
    }
    expect(await nameOf(solved.id)).toBe('');
    expect(await nameOf(other.id)).toBe('');
    // the token an accepted solve was given lasts a day from the solve
    const expires = Number(solved.editToken.split('.')[1]);
    const created = await env.DB.prepare('SELECT created FROM solves WHERE id = ?1')
      .bind(solved.id)
      .first<number>('created');
    expect(expires - (created ?? 0)).toBe(24 * 60 * 60 * 1000);
  });

  it('gives a hidden solve no name, and says so', async () => {
    const solved = await accept(recordOf(SOLVE3));
    await env.DB.prepare("UPDATE solves SET hidden = 1, name = 'Was' WHERE id = ?1")
      .bind(solved.id)
      .run();
    const reply = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: 'Again',
      editToken: solved.editToken,
    });
    expect([reply.status, await fields(reply)]).toEqual([403, { reason: 'hidden' }]);
    expect(await nameOf(solved.id)).toBe('Was');
  });

  it('refuses a body that is not the two fields, an id that is none, and a solve that is gone', async () => {
    const solved = await accept(recordOf(SOLVE3));
    const bodies: [unknown, number, string][] = [
      [{ name: 'A' }, 422, 'bad_request'],
      [{ name: 'A', editToken: solved.editToken, hidden: '0' }, 422, 'bad_request'],
      [{ name: 1, editToken: solved.editToken }, 422, 'bad_request'],
      ['null', 422, 'bad_request'],
      [`{"name":"${'x'.repeat(3000)}","editToken":""}`, 413, 'too_large'],
    ];
    for (const [body, status, reason] of bodies) {
      const reply = await call('PATCH', `/v1/solves/${solved.id}`, body);
      expect([reply.status, await fields(reply)], JSON.stringify(body).slice(0, 60)).toEqual([
        status,
        { reason },
      ]);
    }
    const none = await call('PATCH', '/v1/solves/x', { name: 'A', editToken: solved.editToken });
    expect([none.status, await fields(none)]).toEqual([404, { reason: 'not_found' }]);
    await env.DB.prepare('DELETE FROM solves').run();
    const gone = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: 'A',
      editToken: solved.editToken,
    });
    expect([gone.status, await fields(gone)]).toEqual([404, { reason: 'not_found' }]);
    const limited = await call(
      'PATCH',
      `/v1/solves/${solved.id}`,
      {},
      {
        env: { SUBMIT_LIMIT: limiter(false) },
      },
    );
    expect(limited.status).toBe(429);
  });
});
