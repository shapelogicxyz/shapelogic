// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page (public/challenge/play/, built by `just
// challenge-build`, docs/PLAN_FINISHED/CHALLENGE-PLAN.md) is there and is the one its
// sources give: its manifest lists what the page is built from now
// (web/tools/inputs-hash.ts's challengeInputs: the files its entry's
// imports reach, which this test imports: Node strips its types) and their
// hash matches the working tree's; and it is no --test build. A mismatch
// means the page's code changed since it was built: run `just
// challenge-build` and commit public/challenge/play/. And the built pages:
// /challenge/ (src/pages/challenge/index.astro) is the Minoru Abe Sliding
// Challenges' cards (src/challenge-sets.ts), each linking its puzzle's page,
// the last one the Minoru Abe Gallery, with how moves are counted, the
// credit and what is published (#privacy); each puzzle's page
// (/challenge/<slug>/, [set].astro) marks up its boards' leaderboards as the
// build's boards.js fills them (and as the leaderboard spec's copy,
// web/tests/challenge/leaderboard.html, does), shows each board's picture
// (its goal, or its start beside the one goal its boards share) and
// downloads its puzzle file; /challenge/leaderboard/ is a board's whole
// leaderboard. The pages with leaderboards connect to the two APIs that
// script calls (the site's, and staging's for the preview copies). Nothing
// says that no one has solved a board, and the cards and puzzle pages say
// nothing of the solver (the user's request of 2026-12-06). The guide's
// page on the challenges (src/content/docs/docs/challenge.md) links
// /challenge/ and is in the guide's sidebar. The play page's looks (their
// pictures) are served beside the puzzle files.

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
/** The cards of /challenge/, in order: the puzzle's page, its title and its boards. */
const SETS = [
  ["kuroko-dairu", "Kuroko &amp; Dairu", ["kuroko-dairu"]],
  ["heart8", "Puzzle 1 to 8 Heart", ["heart8-b1", "heart8-b2", "heart8-b3"]],
  ["runaway", "Runaway", ["runaway"]],
  ["climb-pro-12", "Climb Pro 12", ["climb12-b1", "climb12-b2", "climb12-b3", "climb12-b4"]],
  ["climb-pro-15", "Climb Pro 15", ["climb15-b1", "climb15-b2", "climb15-b3", "climb15-b4"]],
  ["climb-pro-24", "Climb Pro 24", ["climb24"]],
  ["puzzle-abc", "Puzzle-ABC", ["puzzle-abc"]],
];
const FILES = ["kuroko-dairu-v1", "heart8-v1", "climb-pro-v1", "runaway-v1", "puzzle-abc-v1"];
const GALLERY = "https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm";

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

test("the challenge puzzle files are served", () => {
  for (const f of FILES) {
    assert.ok(existsSync(resolve(SITE, `public/challenge/puzzles/${f}.xmpuzzle`)), f);
  }
});

test("/challenge/ is the puzzles' cards, each linking its page, the last the gallery", () => {
  const html = built("challenge/index.html");
  const text = html.replace(/\s+/g, " ");
  assert.ok(text.includes("<h1>Minoru Abe Sliding Challenges</h1>"));
  assert.ok(html.includes("<title>Minoru Abe Sliding Challenges | ShapeLogic</title>"));
  // the cards in order: each puzzle's page, then the gallery
  const cards = [...html.matchAll(/<a class="set-card[^"]*" href="([^"]+)"/g)].map((m) => m[1]);
  assert.deepEqual(cards, [...SETS.map(([slug]) => `/challenge/${slug}/`), GALLERY]);
  const titles = [...html.matchAll(/<h2 id="set-[^"]+">([^<]+)<\/h2>/g)].map((m) => m[1]);
  assert.deepEqual(titles, [...SETS.map(([, title]) => title), "More coming soon!"]);
  // each card's picture, a file of the site
  const pictures = [...html.matchAll(/<img class="ch-goal" src="([^"]+)"/g)].map((m) => m[1]);
  assert.equal(pictures.length, SETS.length);
  for (const src of pictures) {
    assert.ok(existsSync(resolve(SITE, "public", src.slice(1))), `${src} is missing: run just challenge-goals`);
  }
  // no leaderboards here (each puzzle's page has its own), so not their script nor the API
  assert.deepEqual(boardsOf(html), []);
  assert.ok(!scriptsOf(html).includes("/challenge/play/boards.js"));
  assert.match(html, /connect-src 'none'/);
  assert.match(html, /http-equiv="Content-Security-Policy" content="[^"]*img-src 'self' data:;/);
  // how moves are counted, the credit and what is published stay here
  assert.ok(html.includes('id="counting"'));
  assert.ok(html.includes('id="privacy"'));
  assert.ok(text.includes("kept, unpublished, for up to 30 days"));
  assert.ok(text.includes("Minoru Abe</strong> (Puzzle Designer): A Japanese sliding block puzzle designer and craftsman"));
  assert.ok(html.includes(`href="${GALLERY}"`));
  assert.ok(text.includes("each board's leaderboard is a race for the fewest"));
  assert.doesNotMatch(text, /breadth-first|solved these boards by hand/);
  assert.doesNotMatch(text, /no one|nobody|unsolved|never been solved/i);
  assert.doesNotMatch(text, /8 Heart challenge/i);
});

test("each puzzle's page shows its boards, their leaderboards and its puzzle file", () => {
  const goals = JSON.parse(readFileSync(resolve(ROOT, "web/src/challenge/goals.json"), "utf8"));
  for (const [slug, title, boards] of SETS) {
    const html = built(`challenge/${slug}/index.html`);
    const text = html.replace(/\s+/g, " ");
    assert.ok(text.includes(`<h1>${title}</h1>`), slug);
    assert.ok(html.includes('href="/challenge/">Challenge</a>'), `${slug}: the breadcrumb`);
    assert.deepEqual(
      boardsOf(html),
      boards.map((id) => [id, "10", false]),
      slug,
    );
    for (const id of boards) {
      assert.ok(html.includes(`href="/challenge/play/?c=${id}"`), `no play link for ${id}`);
    }
    assert.ok(scriptsOf(html).includes("/challenge/play/boards.js"), slug);
    // the puzzle file once, in its own section
    const file = [...html.matchAll(/href="\/challenge\/puzzles\/([^"]+)\.xmpuzzle" download/g)];
    assert.equal(file.length, 1, slug);
    assert.ok(FILES.includes(file[0][1]), slug);
    assert.ok(html.indexOf(file[0][0]) > html.indexOf('id="download-heading"'), slug);
    // its pictures: each board's goal, or its start after the goal its boards share
    const pictures = [
      ...html.matchAll(/<img class="ch-goal" src="([^"]+)" width="(\d+)" height="(\d+)" alt="([^"]+)"/g),
    ];
    const starts = slug.startsWith("climb-pro");
    const listed = starts ? goals.starts : goals.goals;
    assert.deepEqual(
      pictures.map((m) => m[1]),
      [
        ...(starts ? [goals.goals.find((g) => g.challenge === boards[0]).src] : []),
        ...boards.map((id) => listed.find((g) => g.challenge === id).src),
      ],
      slug,
    );
    for (const [, src, , , alt] of pictures) {
      assert.ok(existsSync(resolve(SITE, "public", src.slice(1))), `${src} is missing: run just challenge-goals`);
      assert.match(alt, /^The (goal|start) of .+: the tray with/);
    }
    assert.ok(html.includes('href="/challenge/#privacy"'), slug);
    assert.ok(html.includes(`href="${GALLERY}"`), slug);
    assert.doesNotMatch(text, /breadth-first|solved these boards by hand/, slug);
    assert.doesNotMatch(text, /no one|nobody|unsolved|never been solved/i, slug);
  }
  // 8 Heart's cards as they were: each board's goal; Climb Pro's boards by their starts
  const heart = built("challenge/heart8/index.html").replace(/\s+/g, " ");
  for (const n of [1, 2, 3]) {
    assert.ok(heart.includes(`>Board ${n} Goal</h3>`), `no card titled Board ${n} Goal`);
  }
  assert.ok(built("challenge/climb-pro-12/index.html").includes(">Board 1 Start</h3>"));
});

test("the play page's looks are served: every picture their manifests name (stage 11)", () => {
  for (const name of ["heart8-v1", "kuroko-dairu-v1", "runaway-v1", "climb-pro-v1", "puzzle-abc-v1"]) {
    const look = JSON.parse(readFileSync(resolve(ROOT, `web/src/challenge/looks/${name}.json`), "utf8"));
    assert.equal(look.base, `/challenge/puzzles/${name}/`);
    const files = [
      ...look.shapes.map((s) => s.picture.file),
      // the look's tray, and each tray's of a look with several (Climb Pro's three sizes)
      ...[look, ...(look.trays ?? [])].flatMap((t) => [
        ...(t.floor === null ? [] : [t.floor.file]),
        ...(t.border?.picture == null ? [] : [t.border.picture.file]),
      ]),
    ].filter((f, i, all) => all.indexOf(f) === i);
    assert.ok(files.length > 0, name);
    // 8 Heart's: every piece's shape, the floor and the border with its logo
    if (name === "heart8-v1") {
      assert.equal(files.length, 21);
    }
    let total = 0;
    for (const f of files) {
      const path = resolve(SITE, `public/challenge/puzzles/${name}`, f);
      assert.ok(existsSync(path), `${name}/${f} is missing: run just challenge-look`);
      total += readFileSync(path).length;
    }
    // the budget the look's unit test holds (web/tools/challenge-look.ts's LOOK_BUDGET)
    assert.ok(total <= 700_000, `${name}'s pictures take ${total} bytes`);
  }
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
  const pages = [...SETS.map(([slug]) => `challenge/${slug}/index.html`), "challenge/leaderboard/index.html"];
  for (const path of pages) {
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

test("the landing page links the challenges, by their new name", () => {
  const html = built("index.html");
  assert.ok(html.includes('href="/challenge/"'));
  assert.ok(html.includes("<h2>Minoru Abe Sliding Challenges</h2>"));
  assert.ok(!html.includes("The 8 Heart Challenge"));
});

test("the guide's challenge page links the challenges and says what the user's wording says of 8 Heart", () => {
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
