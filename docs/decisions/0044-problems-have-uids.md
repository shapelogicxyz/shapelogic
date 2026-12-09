# 0044: Every problem has a uid, and its saved searches are named by it

**Status:** accepted; `core/shapelogic/model/problem.h` (`Problem::getUid`,
`renewUid`, `newProblemUid`, `copyDefinition`), `core/shapelogic/model/puzzle.cpp`
(`Puzzle::addProblem`), `core/shapelogic/io/puzzle_file.cpp` (`readProblem`,
`giveUids`, `writeProblem`), `core/shapelogic/solve/sliding_search.cpp`
(`problemKeyOf`), `core/shapelogic/solve/panex_search.cpp` (`fingerprintOf`);
amended 2026-12-08 (below): shapes have uids too, and shapes and problems
keep the digests of their last saved states (`Voxel::getUid`, `getHistory`,
`io/puzzle_file_voxel.cpp` `giveShapeUids`, `Document::save`,
`app::historyDigest`), for the merge of two files (decision 0058)

## Context
The user's "1 to 8 Heart" puzzle has three problems; the first two, "Board 1
- Start / Goal" and "Board 2 - Start / Goal", are alike in every cell: the
same board, start and goal marks, pieces and counts. Board 1 was paused
after a sliding search of 187 moves; Board 2 was never solved. At the next
start the app said the cache folder held a "Paused sliding solve of Abe.1 to
8 Heart.xmpuzzle, Board 2 - Start / Goal".

A sliding search's folder (`slide-<key>`) and a stacking search's were named
by the problem's contents alone (`problemKeyOf`, `fingerprintOf`), so two
problems alike in every cell had one folder. When a sliding or stacking
puzzle opens, the window asks the engine for each problem's folders
(`solve.searchFolders`) and tells the main process whose they are
(`renderer/solver/cache-links.ts`); the main process keeps one link a folder
(`main/cache-files.ts`), so the last problem asked, Board 2, named the
folder. The same sharing let the copy carry the first one's paused search
on as its own, and a solve of either throw the other's away (decision 0035
refused the second solve while the first ran, but a pause gave the folder
to whichever came next).

## Decision
**A problem has a uid**: 64 bits, saved as the `uid` attribute of its
`<problem>` element (16 hex digits), kept through renames, moves, undo and
saves. A new problem (`Puzzle::addProblem`) and a copy of one
(`copyDefinition`: Duplicate, a grid conversion, an assembly's new problem)
get a random one. The original reads the file as before: it knows no such
attribute and drops it.

**The uid names the problem's saved searches**: it is mixed into
`problemKeyOf` (which names the sliding folders, the state's problem key and
the solve's lock file) and into the stacking search's `fingerprintOf`. Two
problems alike in every cell have folders of their own, and a folder is
only ever found by the problem that made it; the cache manager can no longer
name another problem for it.

**A problem read without a uid gets one made from its place in the file and
its definition** (`giveUids`, FNV-1a over the index and the problem's
definition as it is written), not a random one: the same file opened again,
or in a second window, names its problems' searches as before, though it
was never saved with uids; two problems alike in every cell are still told
apart by their places. A uid an earlier problem of the file already has (a
problem copied by hand in the XML) is replaced the same way.

**A problem paused by a version before uids keeps none** (uid 0), and a
search without a uid is named as those versions named it, so the solves
paused before this change carry on. It is a problem read without a uid
whose state is Solving; of two such problems alike in every cell only the
first keeps none (they shared one folder, and the file cannot say whose it
was). It is saved without a uid and read again the same way, and it keeps
none until a load finds it no longer paused. The test is
`sliding session: a copy of a problem paused before uids does not take its
search`, on the v1.8.1 fixture with an unsolved copy of its problem.

**A copy of the file keeps the uids** (Save As, or a copy made outside the
app): a paused solve carries on in the file under its new name, which is
the usual reason for Save As. Such copies share their saved searches as
before; decision 0035's lock keeps two solves out of one folder.

## Consequences
- The searches saved before this change are found by the problems they
  belong to. A copy of a problem that was paused before uids (Board 2 above)
  no longer finds the first one's search, and the cache manager names the
  first one again once the file is opened.
- Tests that compare a save with the original's, or with a fixture written
  before uids, leave the uid attributes out (`test::withoutUids`, and the
  same in the contract and Python tests, the oracle and the e2e tests).
- `stacking document: identical problems share their saved search` became
  `identical problems have their own saved searches`; the contract case
  `one_solve_of_a_problem_at_a_time` and the session's lock case now say a
  copy of a problem has its own lock.

## What was not done
- **The engine's API does not show the uid.** Nothing in the window needs
  it: the folders `solve.searchFolders` gives are already the problem's
  own, and the window tells their link when a document opens or a run
  ends, with the problem's name of the moment.
- **Save As does not give new uids**: a paused solve in the new file would
  lose its saved search unless its folders, often many GB, were copied.

## Amendment: shape uids and saved states (decided 2026-12-08)

docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md (stage L, open point 5): two
people solve problems of copies of one file, which are later merged. With
the problem uid the only identity a file carried, a merge had to match
shapes by content, role, place and name, and could tell only that a part
differs, never which copy changed it. Every file saved before the files
record more can never tell, so they record it from now on.

**A shape has a uid** as a problem has: 64 bits, the `uid` attribute of its
`<voxel>` (16 hex digits), kept through edits, moves, undo and saves and by a
copy of the file. `Puzzle::addShape` gives a shape without one a random one
(a new shape, a grid conversion's, an import's, a board the sliding grid
makes); Duplicate gives the copy a new one (`Document::duplicateShape`). A
shape read without one gets one made from its place and its element without
uid and history (`giveShapeUids`, FNV-1a, after the sliding grid's
conversions on load, which may add boards): the same file opened again
names its shapes the same. So does a shape whose uid an earlier shape of the
file has: a version before this one keeps `uid` as an attribute it does not
know and copies it with Duplicate; that copy's history, the other shape's,
is dropped. The uid is not in what the list of unsaved changes hashes
(`io::shapeAttributesText`): a shape removed and made again the same is
still no change (decision 0057), whatever its new uid.

**A shape and a problem keep the digests of their last saved states**:
`was="<hex> <hex> …"`, newest first, at most eight (`io::kMaxHistory`; a
reader takes the first eight and passes over a word that is no digest).
`Document::save` takes the base of what it writes (decision 0057's
`ChangeBase`, by places, as every process takes it); each shape and problem
the base taken at the last save or at open has, whose digest
(`app::historyDigest`) differs now, gets that earlier digest put first
(once only: an older equal entry goes). A shape's digest is its attributes
and cells (neither hotspot nor uid), a problem's its definition, layout and
stored Solver settings (not its results or game: a solve is no change of
what the problem is). The histories as last saved are kept by id
(`Document::savedHistory_`), so an undo or a redo that puts back a part from
before a save gives it the history the save wrote; a save that fails puts
the histories back as they were. A later merge reads them (decision 0058
reads the shape uids today; the histories wait for a three-way merge): B's current
digest in A's history means only A changed the part since, and the other
way round; in neither, both did.

**The digests are saved, so they must not change**: the `Hasher` of
`app/unsaved_changes.cpp` and the texts it hashes are fixed from now on. A
digest made another way (a new attribute the writer writes of every shape,
say) is no earlier state of any part, which a merge reads as a change made
on both sides: the merge then asks, nothing is lost.

Consequences: the original passes over both attributes. Saves compare with
fixtures `withoutUids`, which strips the shapes' uids as the problems'.
Neither history is in a digest the document compares, and the change audit
(`tests/unit/app/test_change_audit.cpp`, `sameSaved`) leaves `was` aside as
it leaves the hotspot: only a save writes it. A problem's definition names
its shapes by their places, so a shape moved in its list changes the digest
of each problem that uses a shape after it; a shape's names its pictures by
their ids in the file. The command line's saves (`--save`) write what the puzzle holds
and add no history (as do the Python module's): only the document records it.
