// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offer to keep a sliding search going with the offload folder
// (src/renderer/solver/offload-offer.ts, decision 0054): the sizes in
// words, the stop by the free space and by the limit, a folder set or not.

import { describe, expect, it } from 'vitest';

import { bytesText, offloadOfferText } from '../../src/renderer/solver/offload-offer.ts';

describe('the offload offer', () => {
  it('tells sizes in words', () => {
    expect(bytesText(5_123_000_000)).toBe('5.1 GB');
    expect(bytesText(320_400_000)).toBe('320 MB');
    expect(bytesText(1000)).toBe('1 MB');
    expect(bytesText(2_500_000_000_000)).toBe('2.50 TB');
  });

  it('says what the next move needs, what keeping going costs, and where', () => {
    const stop = {
      needBytes: 51e9,
      freeBytes: 12e9,
      byLimit: false,
      movableBytes: 80e9,
      offload: true,
      freeDisk: null,
      freeDiskRelaxed: null,
    };
    const set = offloadOfferText(stop, { folder: '/Volumes/NAS/ShapeLogic', free: 5.1e12 });
    expect(set).toContain('needs about 51.0 GB on the cache folder’s disk, which has 12.0 GB free');
    expect(set).toContain('up to 80.0 GB of its older moves');
    expect(set).toContain('slower: about 1.5 to 2 times over a 1 Gb network share');
    expect(set).toContain('Offload folder: /Volumes/NAS/ShapeLogic, 5.10 TB free.');
    const none = offloadOfferText({ ...stop, byLimit: true }, null);
    expect(none).toContain('more than the disk space the search may use in the cache folder');
    expect(none).toContain('No offload folder is set: choose a folder on another disk');
    expect(offloadOfferText(stop, { folder: '/nas', free: null })).toContain('(not connected now)');
  });
});
