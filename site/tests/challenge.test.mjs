// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page (public/challenge/play/, built by `just
// challenge-build`, docs/CHALLENGE-PLAN.md) is there and is the one its
// sources give: its manifest lists what the page is built from now
// (web/tools/inputs-hash.ts's challengeInputs: the files its entry's
// imports reach, which this test imports: Node strips its types) and their
// hash matches the working tree's; and it is no --test build. A mismatch
// means the page's code changed since it was built: run `just
// challenge-build` and commit public/challenge/play/.

import { existsSync, readFileSync } from "node:fs";
import { resolve } from "node:path";
import { test } from "node:test";
import assert from "node:assert/strict";

import {
  challengeInputs,
  inputsHash,
} from "../../web/tools/inputs-hash.ts";

const SITE = resolve(import.meta.dirname, "..");
const ROOT = resolve(SITE, "..");
const PAGE = resolve(SITE, "public/challenge/play");

test("the challenge page is built", () => {
  for (const f of ["index.html", "manifest.json"]) {
    assert.ok(
      existsSync(resolve(PAGE, f)),
      `public/challenge/play/${f} is missing: run just challenge-build`,
    );
  }
});

test("the challenge page is the current one", () => {
  const manifest = JSON.parse(
    readFileSync(resolve(PAGE, "manifest.json"), "utf8"),
  );
  assert.match(manifest.version, /^\d+\.\d+\.\d+$/, "the page has no version");
  assert.equal(manifest.test, false, "a --test build: run just challenge-build");
  assert.deepEqual(
    manifest.inputs,
    challengeInputs(ROOT),
    "the page's imports changed since it was built: run just challenge-build and commit site/public/challenge/play/",
  );
  assert.equal(
    inputsHash(ROOT, manifest.inputs),
    manifest.hash,
    "the page's code changed since it was built: run just challenge-build and commit site/public/challenge/play/",
  );
});

test("the challenge puzzle file is served", () => {
  assert.ok(
    existsSync(resolve(SITE, "public/challenge/puzzles/heart8-v1.xmpuzzle")),
  );
});
