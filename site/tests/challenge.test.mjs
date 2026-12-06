// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page (public/challenge/play/, built by `just
// challenge-build`, docs/PLAN_FINISHED/CHALLENGE-PLAN.md) is there and is the one its
// sources give: its manifest lists what the page is built from now
// (web/tools/inputs-hash.ts's challengeInputs: the files its entry's
// imports reach, which this test imports: Node strips its types) and their
// hash matches the working tree's; and it is no --test build. A mismatch
// means the page's code changed since it was built: run `just
// challenge-build` and commit public/challenge/play/. And the built pages
// /challenge/ and /challenge/leaderboard/ (src/pages/challenge/, stage 7;
// after `npm run build`) mark up their leaderboards as the build's
// boards.js fills them (and as the leaderboard spec's copy,
// web/tests/challenge/leaderboard.html, does), connect to the two APIs that
// script calls (the site's, and staging's for the preview copies), and say what the user's wording says: people have solved
// these boards by hand, no computer has found an optimal solution with a
// breadth-first search, never that no one has solved them; with the
// puzzle's credit and what is published (#privacy). The guide's page on
// the challenge (src/content/docs/docs/challenge.md, stage 9) says the
// same, links /challenge/, and is in the guide's sidebar. Since stage 11
// the /challenge/ cards show the goal pictures web/tools/challenge-goals.ts
// made, and the play page's look (its pictures) is served beside the
// puzzle file.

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
const DIST = resolve(SITE, "dist");
const BOARDS = ["heart8-b1", "heart8-b2", "heart8-b3"];

const built = (path) => readFileSync(resolve(DIST, path), "utf8");
// the boards marked up for boards.js: [id, rows, paged]
const boardsOf = (html) =>
  [...html.matchAll(/data-ch-board="([^"]*)" data-rows="(\d+)"( data-paged)?/g)].map(
    (m) => [m[1], m[2], m[3] !== undefined],
  );
const scriptsOf = (html) =>
  [...html.matchAll(/<script type="module" src="([^"]+)"/g)].map((m) => m[1]);
const connectOf = (html) =>
  /http-equiv="Content-Security-Policy" content="[^"]*connect-src ([^;"]+)/.exec(html)?.[1];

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

test("/challenge/ shows each board's leaderboard, links its play page, and says what it is", () => {
  const html = built("challenge/index.html");
  assert.deepEqual(
    boardsOf(html),
    BOARDS.map((id) => [id, "10", false]),
  );
  for (const id of BOARDS) {
    assert.ok(html.includes(`href="/challenge/play/?c=${id}"`), `no play link for ${id}`);
  }
  assert.ok(scriptsOf(html).includes("/challenge/play/boards.js"));
  // the puzzle file once, in its own section above what is published (not on each card)
  assert.equal(html.split('href="/challenge/puzzles/heart8-v1.xmpuzzle"').length - 1, 1);
  const download = html.indexOf('href="/challenge/puzzles/heart8-v1.xmpuzzle" download');
  assert.ok(download > html.indexOf('id="download-heading"'));
  assert.ok(download < html.indexOf('id="privacy"'));
  assert.ok(html.indexOf('id="download-heading"') > html.indexOf('id="credit-heading"'));
  const text = html.replace(/\s+/g, " ");
  // the cards: each board's goal, titled so; no "The boards" heading
  for (const n of [1, 2, 3]) {
    assert.ok(text.includes(`>Board ${n} Goal</h3>`), `no card titled Board ${n} Goal`);
  }
  assert.doesNotMatch(text, /The boards<\/h2>|All three start from the same position/);
  // the research line under the cards
  assert.ok(
    text.indexOf("each board's leaderboard is a race for the fewest") > text.indexOf('class="boards"'),
  );
  assert.ok(text.includes("People have solved these boards by hand"));
  assert.ok(text.includes("no computer has found an optimal solution with a breadth-first search"));
  assert.doesNotMatch(text, /no one|nobody|unsolved|never been solved/i);
  assert.ok(text.includes("Minoru Abe</strong> (Puzzle Designer): A Japanese sliding block puzzle designer and craftsman"));
  assert.ok(html.includes('href="https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm"'));
  assert.ok(html.includes('id="privacy"'));
  // refused records are kept a while (the Checkpoint's finding 7), and said to be
  assert.ok(text.includes("kept, unpublished, for up to 30 days"));
  // the goal pictures (stage 11): the finished trays in the puzzle's pictures, files of the site
  const goals = [...html.matchAll(/<img class="ch-goal" src="([^"]+)" width="(\d+)" height="(\d+)" alt="([^"]+)"/g)];
  assert.deepEqual(
    goals.map((m) => m[1]),
    BOARDS.map((id) => `/challenge/puzzles/heart8-v1/goals/${id}.webp`),
  );
  for (const [, src, , , alt] of goals) {
    assert.ok(existsSync(resolve(SITE, "public", src.slice(1))), `${src} is missing: run just challenge-goals`);
    assert.match(alt, /^The goal of 8 Heart: Board \d: the tray with every piece where it must end$/);
  }
  assert.doesNotMatch(html, /<svg[^>]*class="ch-goal"/);
  // the CSP lets the page show them: images from the site itself
  assert.match(html, /http-equiv="Content-Security-Policy" content="[^"]*img-src 'self' data:;/);
});

test("the play page's look is served: every picture its manifest names (stage 11)", () => {
  const look = JSON.parse(readFileSync(resolve(ROOT, "web/src/challenge/looks/heart8-v1.json"), "utf8"));
  assert.equal(look.base, "/challenge/puzzles/heart8-v1/");
  const files = [
    ...look.shapes.map((s) => s.picture.file),
    look.floor.file,
    look.border.picture.file,
  ];
  assert.equal(files.length, 21);
  let total = 0;
  for (const f of files) {
    const path = resolve(SITE, "public/challenge/puzzles/heart8-v1", f);
    assert.ok(existsSync(path), `${f} is missing: run just challenge-look`);
    total += readFileSync(path).length;
  }
  // the budget the look's unit test holds (web/tools/challenge-look.ts's LOOK_BUDGET)
  assert.ok(total <= 700_000, `the look's pictures take ${total} bytes`);
  // the page may show them: its CSP takes images from the site itself, nothing else changed
  const page = readFileSync(resolve(PAGE, "index.html"), "utf8");
  assert.match(page, /img-src 'self' data:;/);
  assert.match(page, /default-src 'none';/);
});

test("/challenge/leaderboard/ is one board's leaderboard, paged, its board from the address", () => {
  const html = built("challenge/leaderboard/index.html");
  assert.deepEqual(boardsOf(html), [["", "50", true]]);
  assert.ok(html.includes("data-ch-title"));
  assert.ok(html.includes("data-ch-play"));
  assert.ok(scriptsOf(html).includes("/challenge/play/boards.js"));
});

test("the leaderboard spec's page is marked up as the site's", () => {
  const spec = readFileSync(resolve(ROOT, "web/tests/challenge/leaderboard.html"), "utf8");
  assert.deepEqual(boardsOf(spec)[0], boardsOf(built("challenge/leaderboard/index.html"))[0]);
  assert.deepEqual(boardsOf(spec)[1]?.[1], "10");
  assert.ok(scriptsOf(spec).includes("/challenge/play/boards.js"));
});

test("the challenge pages connect to the API boards.js calls, and it says what an empty one is", () => {
  // boards.js and the chunks it imports (apiOriginFor and the origins are in a shared one)
  const boards = readFileSync(resolve(PAGE, "boards.js"), "utf8");
  const chunks = [...boards.matchAll(/from"\.\/(assets\/[^"]+\.js)"/g)].map((m) => m[1]);
  assert.ok(chunks.length > 0, "boards.js imports no chunk");
  const script = [boards, ...chunks.map((c) => readFileSync(resolve(PAGE, c), "utf8"))].join("\n");
  for (const path of ["challenge/index.html", "challenge/leaderboard/index.html"]) {
    const apis = connectOf(built(path))?.trim().split(/\s+/);
    assert.ok(apis !== undefined, `${path} has no CSP`);
    // the API and the staging one the site's preview copies call (stage 10)
    assert.equal(apis.length, 2, `${path} connects to ${apis.join(" ")}`);
    for (const api of apis) {
      assert.ok(script.includes(`"${api}"`), `boards.js and its chunks do not call ${api}`);
    }
  }
  assert.ok(script.includes("No solves recorded here yet"));
  assert.ok(script.includes("Leaderboard unavailable"));
});

test("the landing page links the challenge", () => {
  assert.ok(built("index.html").includes('href="/challenge/"'));
});

test("the guide's challenge page links the challenge and says what the user's wording says", () => {
  const html = built("docs/challenge/index.html");
  assert.ok(html.includes('href="/challenge/"'));
  assert.ok(html.includes('href="/challenge/#privacy"'));
  assert.ok(html.includes('href="https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm"'));
  const text = html.replace(/<[^>]+>/g, " ").replace(/\s+/g, " ");
  assert.ok(text.includes("People have solved these boards by hand"));
  assert.ok(text.includes("no computer has found an optimal solution with a breadth-first search"));
  assert.doesNotMatch(text, /no one|nobody|unsolved|never been solved/i);
  // in the guide's sidebar
  assert.ok(built("docs/index.html").includes('href="/docs/challenge/"'));
});
