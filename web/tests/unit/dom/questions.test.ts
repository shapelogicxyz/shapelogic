// SPDX-License-Identifier: GPL-3.0-or-later
//
// A dialog of several questions (shell/questions.ts): the count beside the
// title, a numbered tab for each question from the start (the first
// selected, the others out of the Tab order), each question's words and
// its own row of buttons, the keys made unique by the question's place,
// only the first shown, the words escaped. What a click or a key does is
// the e2e test's (dropped.e2e.ts). (In tests/unit/dom: it imports renderer
// code that names the DOM's types.)

import { describe, expect, it } from 'vitest';

import { questionsHtml, stepCount } from '../../../src/renderer/shell/questions.ts';
import type { Question } from '../../../src/renderer/shell/questions.ts';

const QUESTIONS: Question[] = [
  {
    tab: 'Solutions removed',
    body: '<p>Gone.</p>',
    buttons: [
      { key: 'undo', label: 'Undo' },
      { key: 'continue', label: 'Continue', kind: 'pri', default: true },
    ],
  },
  {
    tab: 'Starts & goals',
    body: '<p>Moved.</p>',
    buttons: [{ key: 'ok', label: 'OK', kind: 'pri', default: true }],
  },
];

describe('a dialog of several questions', () => {
  it('counts the question shown', () => {
    expect(stepCount(0, 2)).toBe('1 of 2');
    expect(stepCount(1, 3)).toBe('2 of 3');
  });

  it('names every question in a tab, the first one selected', () => {
    const html = questionsHtml('q', 'Two things', QUESTIONS);
    expect(html.startsWith('<div class="qs-tabs" role="tablist" aria-label="Two things">')).toBe(
      true,
    );
    expect(html).toContain(
      '<button type="button" class="qs-tab on" role="tab" id="q-tab-0" data-step="0" aria-selected="true" aria-controls="q-step-0" tabindex="0"><span class="qs-n">1</span>Solutions removed</button>',
    );
    expect(html).toContain(
      '<button type="button" class="qs-tab" role="tab" id="q-tab-1" data-step="1" aria-selected="false" aria-controls="q-step-1" tabindex="-1"><span class="qs-n">2</span>Starts &amp; goals</button>',
    );
  });

  it('shows the first question, each with its own buttons, keys by place', () => {
    const html = questionsHtml('q', 'Two things', QUESTIONS);
    expect(html).toContain(
      '<div class="qs-step" role="tabpanel" id="q-step-0" aria-labelledby="q-tab-0" data-step="0"><p>Gone.</p><div class="bt"><button class="btn" data-x="0:undo" title="">Undo</button><button class="btn pri" data-x="0:continue" title="">Continue</button></div></div>',
    );
    expect(html).toContain(
      '<div class="qs-step" role="tabpanel" id="q-step-1" aria-labelledby="q-tab-1" data-step="1" hidden><p>Moved.</p><div class="bt"><button class="btn pri" data-x="1:ok" title="Accept and close this dialog">OK</button></div></div>',
    );
  });
});
