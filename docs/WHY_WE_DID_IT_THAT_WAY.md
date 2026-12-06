# Why we did it that way

Things in this code base that look unoptimized or odd, and that were left
that way on purpose. Read an entry before "fixing" what it describes. Add a
new entry when a review or a plan decides against a change that someone is
likely to propose again. Each entry says what it looks like, why it stays,
and what would reopen it.

## 1. Every engine start launches the engine twice

**What it looks like.** `NodeTransport.start()`
(`web/src/engine/node-transport.ts`) first runs `shapelogic_engine --version`
as a separate process (`engineVersion()`), compares the version with
`__SL_VERSION__`, and only then starts the engine for the session. The
session's `engine.hello` returns the same version again
(`engine/methods_engine.cpp`). It looks like a wasted process launch.

**Why it stays.** The first launch could go, with the version checked against
hello's after the start. Cleanup item 10.10 proposed that and was decided
against on 2026-12-05 (`docs/PLAN_FINISHED/CLEANUP-PLAN.md`).

- *The gain is small.* One process launch per engine start. It was not
  measured: tens of milliseconds on macOS, perhaps several hundred on Windows
  where a scanner looks at each new process. Nothing else is saved.
- *The check does not move for free.*
  - A stale engine (the wrong version) would be started and greeted before it
    is refused. Today it is refused without being run.
  - A stale engine that speaks another protocol would fail hello with
    "unsupported protocol" (`web/src/engine/client.ts`), not with the clear
    "engine is version X; this front end needs Y".
- *The diagnosis gets worse.* The start failures are recorded with `which:
  'version'` or `which: 'session'` (`spawn-failure.ts`), and the Windows start
  diagnostics are built on telling "the program will not run at all" from "it
  runs but the session fails". With one launch the two blur together. That is
  what points at a scanner or a signature problem.
- *Nothing is unchecked today.* Hello already checks the name and the
  protocol; only the version comparison would move.

**What would reopen it.** Startup time becoming a real complaint (read the
startup line in the log: "engine spawned … engine hello …" gives the numbers),
or reports from users showing that the `--version` launch is the one that
fails. If it is done, keep the clear version message for the stale-engine
case, and keep `engineVersion()` for `web/tools/dist.ts` and the tests.

## 2. Some undo steps copy the whole puzzle

**What it looks like.** Moving a problem, adding a color, the rod set
commands and the sliding stamps save the whole puzzle for their undo step,
where most commands save a small part.

**Why it stays.** `DocumentSettings::undoBytes` bounds what the history holds
(512 MiB), so the cost is capped. Making them cheap needs a new kind of part
for a problem order (with `covered()` stopping at it), one for every problem's
color rules and one for a rod set, each with its own byte-for-byte undo tests.
That is a lot of code for commands that are used rarely.

**What would reopen it.** A report of the undo history filling up or a slow
command on a big document.

## 3. No unity builds or precompiled headers

**What it looks like.** The C++ build compiles every file on its own, and
there is no unity build or precompiled header setup.

**Why it stays.** After `sliding_search.cpp` was split, the slowest of our
files takes about 11 s in the dev build. Unity builds and precompiled headers
would not save much, and they make a build harder to read and to debug.

**What would reopen it.** A file or a group of files becoming slow to compile
again.

## 4. No formatter is enforced

**What it looks like.** Formatting differs a little between files, and there
is no `just format`.

**Why it stays.** `just format` was removed on purpose on 2026-11-15, and
formatting and naming are not enforced. `just check` (clang-tidy and the other
checks) is what must pass.
