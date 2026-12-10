// SPDX-License-Identifier: GPL-3.0-or-later
//
// A choice whose buttons have a description (shell/dialog.ts,
// choiceRowsHtml): each button a row with its description beside it, More
// info… where it has details (closed, naming the details it opens), the
// words escaped, a grayed button kept grayed; and a question's Details
// fold (detailsFoldHtml), closed. (In tests/unit/dom: it
// imports renderer code that names the DOM's types, so tsconfig.e2e.json
// checks it, not tsconfig.node.json.)

import { describe, expect, it } from 'vitest';

import { choiceRowsHtml, detailsFoldHtml } from '../../../src/renderer/shell/dialog.ts';
import { switchButtons } from '../../../src/renderer/solver/switch-offer.ts';

describe('the rows of a choice', () => {
  it('puts each button beside its description, More info… opening its details', () => {
    const html = choiceRowsHtml('diskFull', [
      {
        key: 'freeDisk',
        label: 'Free Disk and Continue',
        kind: 'pri',
        default: true,
        tip: 'Go on',
        description: 'Deletes most of it & goes on.',
        details: 'First <this>.\n\nThen that.',
      },
      { key: 'stop', label: 'Pause', description: 'Keeps it paused.', disabled: true },
    ]);
    expect(html.startsWith('<div class="dlg-rows">')).toBe(true);
    // the rows in the buttons' order
    expect(html.indexOf('data-x="freeDisk"')).toBeLessThan(html.indexOf('data-x="stop"'));
    expect(html).toContain(
      '<button class="btn pri" data-x="freeDisk" title="Go on">Free Disk and Continue</button><div class="dlg-desc"><p>Deletes most of it &amp; goes on. <button type="button" class="dlg-more" data-more="diskFull-more-freeDisk" aria-expanded="false" aria-controls="diskFull-more-freeDisk">More info…</button></p><div class="dlg-details" id="diskFull-more-freeDisk" hidden><p>First &lt;this&gt;.</p><p>Then that.</p></div></div>',
    );
    // no details, no link; grayed stays grayed
    expect(html).toContain(
      '<div class="dlg-row off"><button class="btn" data-x="stop" title="" disabled>Pause</button><div class="dlg-desc"><p>Keeps it paused.</p></div></div>',
    );
    expect(html.match(/More info…/g)).toHaveLength(1);
  });

  it('lists every button of Cache Disk Full with its description', () => {
    const buttons = switchButtons({
      at: 'note',
      stop: {
        needBytes: 51e9,
        freeBytes: 12e9,
        byLimit: false,
        movableBytes: 80e9,
        offload: false,
        freeDisk: null,
        freeDiskRelaxed: null,
      },
      keep: {
        helps: true,
        cuts: false,
        freesBytes: 650e9,
        needBytes: 330e9,
        roomBytes: 391e9,
        window: 3,
      },
      relaxed: null,
      move: 140,
    });
    const html = choiceRowsHtml('diskFull', buttons);
    expect(html.match(/class="dlg-row"/g)).toHaveLength(2);
    expect(html).toContain('>Pause</button>');
    expect(html).toContain('Keeps the search paused so you can free some disk space.');
  });
});

describe('a question’s Details fold', () => {
  it('puts a closed Details link below the text, its words a paragraph each', () => {
    expect(detailsFoldHtml('resumeFound', 'It takes <2 GB>.\nIts folder:\n/c/s\n\nMore.')).toBe(
      '<p class="dlg-fold"><button type="button" class="dlg-more" data-more="resumeFound-details" data-shut="Details" data-open="Hide Details" aria-expanded="false" aria-controls="resumeFound-details">Details</button></p><div class="dlg-details" id="resumeFound-details" hidden><p>It takes &lt;2 GB&gt;.<br>Its folder:<br>/c/s</p><p>More.</p></div>',
    );
  });
});
