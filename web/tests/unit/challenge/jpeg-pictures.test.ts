// SPDX-License-Identifier: GPL-3.0-or-later
//
// challenge-puzzle.ts's --jpeg (jpegPictures): every PNG picture of a
// puzzle's XML written again as a JPEG of quality 90, its type
// image/jpeg, its width and height kept, a transparent pixel flattened
// onto the picture's own background (an opaque corner's color, not
// white); a JPEG picture and the rest of the XML left as they were.

import { createRequire } from 'node:module';
import { resolve } from 'node:path';

import { describe, expect, it } from 'vitest';

import { jpegPictures, loadSharp } from '../../../tools/challenge-puzzle.ts';

const ROOT = resolve(import.meta.dirname, '../../../..');

/** What the test uses of sharp to make and read pictures. */
interface Img {
  png(): Img;
  jpeg(o: { quality: number }): Img;
  raw(): Img;
  toBuffer(): Promise<Buffer>;
  metadata(): Promise<{ format?: string; width?: number; height?: number }>;
}
type MakeSharp = (
  input:
    | Buffer
    | { raw: { width: number; height: number; channels: 3 | 4 } }
    | { create: { width: number; height: number; channels: 3; background: string } },
  o?: { raw: { width: number; height: number; channels: 3 | 4 } },
) => Img;
const sharp = createRequire(resolve(ROOT, 'site/package.json'))('sharp') as MakeSharp;

/** A picture's RGBA pixels as a PNG: `pixel(x, y)` gives each. */
async function png(
  w: number,
  h: number,
  pixel: (x: number, y: number) => [number, number, number, number],
): Promise<Buffer> {
  const data = Buffer.alloc(w * h * 4);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      data.set(pixel(x, y), 4 * (y * w + x));
    }
  }
  return sharp(data, { raw: { width: w, height: h, channels: 4 } })
    .png()
    .toBuffer();
}

const image = (id: number, type: string, w: number, h: number, bytes: Buffer): string =>
  `<image id="${String(id)}" type="${type}" width="${String(w)}" height="${String(h)}">${bytes.toString('base64')}</image>`;

describe('jpegPictures', () => {
  it('writes every PNG as a JPEG, a transparent corner flattened onto the background', async () => {
    const TAN: [number, number, number] = [222, 190, 140];
    // an opaque picture with an alpha channel, and an L piece's: its top-left quarter transparent
    const opaque = await png(40, 30, (x, y) => [(x * 6) % 256, (y * 8) % 256, 90, 255]);
    const l = await png(40, 40, (x, y) => (x < 20 && y < 20 ? [0, 0, 0, 0] : [...TAN, 255]));
    const jpeg = await sharp({
      create: { width: 8, height: 8, channels: 3, background: '#336699' },
    })
      .jpeg({ quality: 90 })
      .toBuffer();
    const xml = `<puzzle><images>\n${image(0, 'image/png', 40, 30, opaque)}\n${image(1, 'image/png', 40, 40, l)}\n${image(2, 'image/jpeg', 8, 8, jpeg)}\n</images><shapes/></puzzle>`;

    const { xml: out, recoded } = await jpegPictures(xml, loadSharp());

    expect(recoded.map((r) => [r.id, r.transparent])).toEqual([
      ['0', false],
      ['1', true],
    ]);
    const images = [...out.matchAll(/<image id="(\d)" type="([^"]*)"[^>]*>([^<]*)<\/image>/g)];
    expect(images.map((m) => [m[1], m[2]])).toEqual([
      ['0', 'image/jpeg'],
      ['1', 'image/jpeg'],
      ['2', 'image/jpeg'],
    ]);
    // the JPEG picture untouched, the rest of the XML too
    expect(images[2]?.[3]).toBe(jpeg.toString('base64'));
    expect(
      out.startsWith('<puzzle><images>\n<image id="0" type="image/jpeg" width="40" height="30">'),
    ).toBe(true);
    expect(out.endsWith('</images><shapes/></puzzle>')).toBe(true);
    // the pixels kept, and the transparent corner the tiles' tan, not white or black
    const bytes = (k: number): Buffer => Buffer.from(images[k]?.[3] ?? '', 'base64');
    expect(await sharp(bytes(0)).metadata()).toMatchObject({
      format: 'jpeg',
      width: 40,
      height: 30,
    });
    expect(await sharp(bytes(1)).metadata()).toMatchObject({
      format: 'jpeg',
      width: 40,
      height: 40,
    });
    const raw = await sharp(bytes(1)).raw().toBuffer();
    const corner = [...raw.subarray(3 * (5 * 40 + 5), 3 * (5 * 40 + 5) + 3)];
    corner.forEach((c, k) => {
      expect(Math.abs(c - (TAN[k] ?? 0))).toBeLessThan(8);
    });
  });

  it('leaves XML without PNG pictures as it was', async () => {
    const xml = '<puzzle><images/><shapes/></puzzle>';
    expect(await jpegPictures(xml, loadSharp())).toEqual({ xml, recoded: [] });
  });
});
