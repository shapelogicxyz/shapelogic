# 0058: Two puzzle files merged into one

**Status:** accepted (2026-12-07), amended 2026-12-08 (below: only what
the user sees is compared; uids and the rest of what is hidden reconciled
silently; the unrecognized data kept or left out by file); built by the stages of
`docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md` (L, 1 to 8, the fixes of
audits A and B). Builds on decision 0044 (a problem's uid, and since its
amendment of 2026-12-08, stage L, a shape's uid and the `was` histories),
0039 (the games, amended here: a merge's games are in its step), 0057 (the
list of changes since the save, which names a merge), 0011 ("pause
first"), 0012 (the order of a call's reply and its events), 0027 (the
slide marks), 0036 (several windows) and 0045 (the tray).
`core/shapelogic/app/merge.{h,cpp}` (`mergePlan`, `mergePreview`,
`MergePlan`, `MergeItem`, `MergeChoices`, `MergePreview`, `MergeOutcome`,
`MergeSolutionCounts`, `resultsRank`, `takeApartRank`, `searchNameOf`,
`slidingRoom`), `core/shapelogic/app/merge_keys.{h,cpp}` (`MergeKey`,
`MergeMaps`, `shapeContentKey`, `problemDefinitionText`,
`SolutionKeyer`, `solutionSymmetry`, `savedSolutionKeys`,
`commonSymmetry`, `SolutionRebaser`),
`core/shapelogic/app/merge_apply.cpp` (`Document::applyMerge`, `verify`,
`bringRules`, `slidingOrder`, `slidingPlaces`),
`core/shapelogic/app/list_words.h`, `core/shapelogic/app/document.h`
(`applyMerge`, `merged_`), `core/shapelogic/app/document_internal.h`
(`SnapshotKind::Game`, `Step::merge`),
`core/shapelogic/app/unsaved_changes.{h,cpp}` (`ChangeKind::Merge`,
`kChangeBaseVersion` 3), `core/shapelogic/model/problem.{h,cpp}`
(`remapShapes`, `remapColors`, `remapRodSet`, `adoptSolution`,
`takeResultsFrom`, `sameResultsAs`, `raiseCounts`, `definitionChanged`),
`core/shapelogic/model/slide_marks.h` (`SlideMarks::remap`),
`core/shapelogic/grid/voxel.{h,cpp}` (`Voxel::getUid`, `getHistory`,
`remapColors`), `core/shapelogic/io/puzzle_file.h`
(`problemDefinitionText`, `placeMadeShapeUid`, `problemUidIsPlaceMade`),
`core/shapelogic/io/puzzle_file_voxel.cpp` (`giveShapeUids`),
`api/merge.json` (`merge.open`, `merge.plan`, `merge.preview`,
`merge.apply`, `merge.close`, `merge.shapeMesh`),
`engine/methods_merge.cpp`, `engine/engine.h` (`State::merge`),
`engine/convert.{h,cpp}` (the names of `MergeSection`, `MergeStatus`,
`MergeChoice`), `cli/options.{h,cpp}` (`--merge`, `--out`, `--prefer`,
`--solutions`), `cli/main.cpp` (`mergeMode`),
`cli/merge_report.{h,cpp}`, `tests/data/merge/`,
`web/src/main/menu.ts`, `web/src/main/path-grants.ts`,
`web/src/engine/app-bridge.ts` (`mergePuzzle`),
`web/src/renderer/shell/merge.{ts,css}` (`Merger`),
`web/src/renderer/shell/merge-tree.ts` (`MergeTree`),
`web/src/renderer/shell/keys.ts` (the "Merge 2 Puzzle Files" rows),
`web/src/renderer/state/store.ts` (`isMergeStep`, `Store.undoRedo`),
`web/src/renderer/play/workspace.ts` (`reload`),
`web/src/renderer/play/game-sender.ts` (`reread`),
`web/src/renderer/shell/changes-text.ts`.

## Context
The user asked (2026-12-05): two people solve different problems of the
same file; later the two files are merged, so that all the solutions are
together in one safe file. A merge takes two puzzle files and lets the
user make one combined file, from a detailed list of what differs: shapes,
problems, solutions and the games played on the Play tab.

A file named little that survives a copy. Shapes, colors and rod sets are
named by their places, which a deletion or a move in either copy changes;
pictures by an id of the file alone; solutions by ids given at open. The
one identity the file carried across copies was the problem's uid
(decision 0044). And no file says which copy changed a part, so a two-way
merge can only say that a part differs.

Names below: **A** is the puzzle open in the window, which the merge goes
into; **B** is the other file, only read.

## Decision
**Into the open document, one undo step.** `Document::applyMerge` merges
B into A as one step, "Merge “Bob.xmpuzzle”". The user sees the result
before any file is written, Undo takes all of it back, and File ▸ Save As
writes the combined file (A's file is untouched until a save). Writing a
new file from the two was the other design; the command line does that,
on the same core call, and the dialog can offer it later.

**Identity recorded from now on (stage L, decision 0044 amended).** Every
shape has a uid as every problem has, and both keep the digests of their
last eight saved states (`was`). A file without shape uids gives each
shape one made from its place and its element (`giveShapeUids`), so the
same file opened twice agrees with itself. The histories are written for
a later three-way merge (below); this merge reads only the uids.

**Matching, A's parts with B's**, in this order, each step needing the
one before it (the amendment of 2026-12-08 puts a part equal in all the
user sees before a pair the uids made, and shows no uid anywhere):

- **Pictures** by their bytes, whatever their ids.
- **Colors** by RGB (the first unmatched of A for each of B, in order).
  Two colors left at the same place are one color recolored only where a
  shape bears it out (a shape matched by uid, or two shapes of the same
  cells painted alike with the two colors): then `different`, A's kept by
  default and B's shapes arriving in A's color. Otherwise they are two
  colors, each copy's own, and B's is added. A merge past 63 colors is not
  offered for what does not fit.
- **Shapes**: the same uid, unless both uids are only the hash of place
  and element (`placeMadeShapeUid`, what a file without uids is given);
  then equal content (size and cells, colors through the color map);
  then by role in two problems matched by uid (result, goal, a part at
  the same place in the list); then the same place and the same name.
  The role and place steps never pair two shapes that each carry a uid of
  their own and not the same one: what each copy added at the end of its
  list is two shapes, both kept. A hotspot that differs alone is no
  difference (a solve moves it); the solutions are rebased.
- **Rod sets** have no uid and are never matched by place: by their text,
  by role (the rod sets of two problems matched by uid), then by their
  rules under another name. **The tray** must be equal, or nothing can be
  merged (a Tilted Square puzzle has one board, which its tray makes).
  Two puzzles on different grids cannot be merged either.
- **Problems**: the same uid, guarded as the shapes' are: a uid that is
  in both puzzles only the hash of place and build
  (`problemUidIsPlaceMade`) counts only with the same definition, and any
  other unless the two problems have no shape in common in any role; then
  an equal definition (what `writeProblem` writes without name, uid,
  results, settings and game, B's numbers mapped into A's); then the same
  name and place, again never across two uids of their own.
- **The game**, the notes, the Solver settings and the paused solve of
  each matched problem, item by item.

So by default a merge never loses anything either file has and never
changes how a part of either looks. A part with at most one uid of its
own (a file from before uids against one saved since) is still paired by
role or by name and place, as one part that differs, A's kept by default.

**The solution key** says when two solutions are the same: the solver's
own equivalence, never looser. For an assembly, the **cell form**: each
piece's cells in the result and its look (the smallest transformation
that looks the same), the pieces of one part sorted, then the smallest of
that form under the result's own symmetries, and under its mirrors only
where the solver drops mirror images for that problem (`mirrorPairs`, as
the assemblers ask it, and only where the result mirrors onto itself);
none with `keepRotations` stored, none on a Tilted Square problem with
`flipPieces` off. `deepSymmetry` is not followed (it drops more, so the
key never joins what such a solve kept apart). A sliding or stacking
solution's key is its start and its path, each state by the cells of the
pieces there: no symmetry. Cells, not placements, because a placement
depends on the hotspot, which a solve moves. Keys are 128-bit hashes.

**What the saved lists bear out** decides the symmetry the two lists are
compared under, not only the stored settings (`savedSolutionKeys`,
`commonSymmetry`): a list holding a solution and its mirror image was
made with mirror images kept, whatever a file of the original or of the
command line stores. The two lists are read **together** (audit B): what
both problems' settings say, less every symmetry under which any two
solutions of the two lists would become one, both in one list or one in
each. So a merge never thins a list, and a solution in one file whose
mirror image or rotated copy is in the other stays a solution of its own
(each list read alone, as first built, such a pair was "the same 1
solution" and a default merge kept one of the two). **A default merge
never loses a solution**; merged again it finds nothing to do, since the
merged list and B's bear out what A's and B's did.

The price accepted is a solution kept twice where two solves that both
drop such copies kept another copy each. Solves of this program do not,
whatever their settings: the copy kept is the smallest by an order the
problem alone gives (`Assembly::compare` under the matrix's pivot, the
hotspots where every solve puts them), so with copies dropped a solve
keeps the very copy a solve that keeps them holds, and the complete check
a copy the usual solve holds (`checkAgainstSolver` and the complete
check's case in `tests/unit/app/test_merge_keys.cpp`; `just regress-text`
pins the copy by the assemblies it prints). The files of the original among the
fixtures hold the copies a solve here keeps. A file of a program that
keeps another copy would bring each such solution a second time, never
lose one.

**The list and its defaults.** One item per pair matched and per part of
one file, with a status (`onlyA`, `onlyB`, `equal`, `different`), its
choices, a default and what it needs; the engine words every subject and
detail, and the app works nothing out. Defaults: what only B has is
**added**, the solutions of a problem both have are **united**, and A's
version is **kept** of every part both have but differently (`takeB` and
`keepBoth` on request, listed under "Replaces" when chosen). A's parts are
never removed. A name of B that A uses for another part gets " (Bob)". A
problem taken from B needs its shapes, colors, pictures and rod set;
`mergePreview` pulls them in and says so, and `applyMerge` refuses a
choice the needs overrule.

**A solutions item is `equal` only when a merge would change nothing**
(audit A): the same keys, no copy of B's with more of its take-apart (the
merge keeps the fuller copy, `takeApartRank`), and results that rank the
same (`resultsRank`: Solved over paused over edited since over never
solved). The results (state, counts, time, the paused position) come
whole from one side, the better ranked, A's when alike; only the saved
solutions are united, and the counts are raised to the list kept. A
solution follows the definition it was found for: B's enter only a
problem whose merged definition is B's. B's solutions are moved to A's
hotspots (`SolutionRebaser`); one that no longer fits its pieces in B is
counted, never repaired.

**Verified before it is kept.** Before the step commits, every part taken
from B is keyed again in A and compared with B (shape cells and colors by
RGB, problem definitions over the parts the list paired, each solution's
key, each united list holding every key of both). A mismatch puts
everything back. A list made at another revision of either document is
refused ("make it again"; the app's dialog then makes it again and shows
it, saying so), and so is a merge while a solve runs.

**The games are in the merge's step** (`SnapshotKind::Game`): an
exception to decision 0039, whose games are in no step (amended there).
Undo of the merge takes back the games it set, and its problems are told
as changed; the page reads the engine's games again after the merge, its
undo and its redo (`PlaySource.reload`, `GameSender.reread`: those
problems take the engine's game, the others keep what the page played),
and the games merged join the Play tab's Restore question while it is
unanswered.

**Paused searches.** An assembly puzzle's paused position is in the file
and comes with the results. A sliding or stacking search is in the cache
folder of the computer that ran it, under a name made of the problem's
uid and definition (`searchNameOf`); the merge moves no folder and
deletes none. B's paused results are carried on where this computer
holds that search under the name the problem has here; otherwise Continue
starts over and says so first. The Paused solve items say which case it
is before the merge, and the way to move a search: File ▸ Export ▸ Paused
Solver State there, Import here. Two paused positions of one problem
cannot be merged: one is kept (A's by default). On the sliding grid a
board only B has, which would move every piece one place down the list
and so rename every paused search of A, is **left out unless chosen**;
the notes say when a paused problem no longer goes by its search's name.
A problem added beside A's (`keepBoth`) gets a new uid and, on those
grids, is added as not solved. The hole limit a sliding solve sets is no
part of the definition compared there (a solved copy and a never solved
one are the same problem).

**The sliding grid** adds boards above the pieces and ends as every
sliding edit does (`syncSliding`), with each problem checked to be what it
was; what would put a start or a goal past the 255th place in the list is
not offered. A piece or a board of other cells taken in place drops the
starts and goals that no longer fit, as an edit would, and the list names
the problems first.

**The engine and the API** (`api/merge.json`). `merge.open` reads B into
a side document (`State::merge`) no window shows and nothing saves;
`replaceDocument` drops it. `merge.plan` makes the list; `merge.preview`
is the dry run; `merge.apply` takes the choices `merge.preview` takes and
resolves them itself, then gives `applyMerge` every item's choice, so a
page cannot send one the needs overrule; `merge.close` drops the side
document; `merge.shapeMesh` draws a shape of B. The plan's `play` param
was dropped: the engine holds the Play tab's games (decision 0057), so the
page flushes them before `merge.plan` and `merge.apply`. Items name parts
by the API's ids (`a` A's, `b` the side document's). The main process
lets a page name for `merge.open` only a path its dialog gave.

**The command line**: `shapelogic_cli --merge B [--out C] [--prefer a|b]
[--solutions union|a|b] [--json] A`. Without `--out` it is the dry run;
`--out` never names A or B. `--prefer b` takes B's version of what
differs but leaves the solutions to `--solutions`, so no option drops a
solution unasked. `--json` writes the API's fields. Exit 1 when the two
cannot be merged.

**The app**: File ▸ Merge 2 Puzzle Files… (after Save As; off while
solving). The dialog, "Merge “Bob.xmpuzzle” into “<this puzzle>”" (its
tip: the other file as last saved on its disk), shows the list as a tree
by section, a problem's solutions, game, settings and paused solve under
it, what is the same folded; a checkbox per item and section (on: the
item takes something of the other file), a menu of choices where there
is more than one way to take it (Keep this puzzle’s, Take Bob.xmpuzzle’s,
Keep both, Unite, Join both), the filters (All, Different, Only in Bob.xmpuzzle,
Only here, Same), Select all and Select none over the items shown, a
detail pane (a shape's two pictures), the summary line of `merge.preview`
asked again after each change, and Merge, which sends the choices the
preview resolved. Its keys are a group of the one table.

**The list of unsaved changes** words solutions a merge brought "merged
from Bob.xmpuzzle", not "found", under one line per file ("Merged from
“Bob.xmpuzzle”: 41 solutions in 2 problems", `ChangeKind::Merge`), from
the ids the merges still done brought (`Document::merged_`, kept per
document as the edit counts are: a merge's step adds them, its undo takes
them off, its redo adds them again, a save clears them; so a merge's step
dropped past the undo depth leaves them "merged from"). A rescue copy's
base carries them by place, so `kChangeBaseVersion` went from 2 to 3; a
base of version 2 (a rescue copy written before merges) is read as one of
version 3 with no merge.

## Consequences
- Matching is by content as well as by identity, so two copies of a file
  saved before this version merge; but where neither copy carries a uid
  of its own, a part edited in one and a part added in the other at the
  same place and name read as one part that differs (A's kept, nothing
  lost).
- The key of 10,000 solutions of the six-piece burrs takes 53 ms, the
  list of two such copies 110 ms (release); the plan is made on the
  engine's main thread, which is acceptable only because a merge is
  refused while solving.
- A shape replaced under A's problems leaves their solutions and takes
  their counts, as the preview says (an edit by hand removes them).
- A merge that changes nothing makes no step and keeps the revision, so
  merging B again after a merge of B does nothing (a property test).
- `was` and the shape uid are file format additions the original passes
  over (decision 0044's amendment).

## What was not done
- **Three-way merge.** Every difference is `different`, never "changed
  here" or "changed there". The `was` histories are written for it: B's
  digest in A's history means only A changed the part since, and the
  other way round. Files saved before stage L carry no history and will
  never tell.
- **Picking single solutions.** Solutions are merged per problem
  (`union`, `keepA`, `takeB`); one by one is no list with 10,000.
- **A new file from the dialog** ("Merge into a New File…"): the command
  line writes one; the app merges into the open document.
- A solution deleted on purpose in one copy comes back with the union.
- The list is not made while a solve runs, though only reading B would
  not need it stopped.

## Amendment of 2026-12-08: what the user does not see

**The user is shown only what they can see.** Two files written by
different versions, one without uids, one with other uids, or one with
data a newer version wrote, are the same puzzle where everything the user
sees is the same. So:

- **No uid shows anywhere**: not in an item, a detail ("matched by
  content (the uids differ)" is gone), a warning, the summary, a Paused
  solves item's words ("under a name made from the problem and its
  definition"), the list of changes since the save, or the command line's
  report.
- **Content first.** A shape or a problem the same in all the user sees
  (its cells, attributes and name; its definition, name and shown Solver
  settings) is paired with its equal, even where the uids paired it with
  another part (`preferEqualShapes`, `preferEqualProblems`).
- **Hidden values are no difference**: a shape's unknown attributes, a
  problem's kept XML (out of `io::problemDefinitionText`), the `was`
  histories, and the Solver settings the dialog does not show or that
  equal their default (`shownSettings`: the Solver settings boxes of
  `web/src/renderer/solver/boxes.ts` by puzzle kind, with their defaults,
  the old `efficiency` read as `relaxed`). The **Other** item is gone: the
  section stays in the API's enum and is never given; what B holds that
  this version does not read is `MergePlan::unrecognized` (below).
- **The identity is reconciled in the merge's step, never listed.** Each
  part both have ends with one uid: A's, unless A's is missing or only the
  hash of its place and content and B's is its own, then B's (unless B's
  names another part here); a paused sliding or stacking problem keeps
  the uid its saved search goes by (B's where B's position came). Every
  part then has a nonzero uid none other has (a part without one, or with
  a second's, gets a new one and no history). The histories: A's line,
  then those of B's digests it lacks, at most eight, so the same B merged
  again changes nothing. A problem's uid is in none of the unsaved-changes
  digests (`io::kProblemUid`; a rescue copy's base is version 4, whose
  definitions are hashed without it; versions 2 and 3 hashed it and are
  read so), so a uid taken from B lists no problem as changed. The app
  makes no step for the identity alone (an edit the user did not make);
  the command line's `--out` does (`MergeChoices::reconcileAlone`), since
  its file is new.
- **Saved as this version writes.** The merged document is written by
  `writePuzzle` like any other: uids on every shape and problem, the
  current element order and defaults; read and saved again, the same
  bytes.

**The unrecognized data**, what a file holds that this version does not
read and keeps to write back (decision 0008: the puzzle's, a shape's, a
problem's or a solution's unknown attributes and elements), is the user's
to keep or leave out, by file: `MergeChoices::keepUnrecognizedA` (default
on: off removes all of A's in the step) and `keepUnrecognizedB` (default
off: on brings B's in where it stood: into the puzzle, the shapes and the
problems both have, and with every part and solution of B that is added;
an attribute A has keeps A's value, an element A has the same of is not
doubled). A solution both have keeps the copy kept's own; a problem taken
in place keeps A's problem-level data beside B's, its solutions being
B's. The plan carries each file's pieces and their text
(`io::unrecognizedData`: the unknown pieces in the elements they stand
in, those shown only by their tags, with a shape's or a problem's name
and its label as a comment), and for B the pieces A lacks with the item
whose choice brings each, so the summary says "keeps the unrecognized
data of Bob.xmpuzzle" or "leaves out the unrecognized data of this
puzzle" only when the merge does it. The puzzle's own kept XML is in the
notes' snapshot (`touchNotes`), so undo gives it back. The dialog shows a
checkbox for each file that holds some ("Keep unrecognized data from
<file>") with **More info…** (`#mergeUnrecognized`, the text shown as
text); the command line has `--keep-unrecognized a|b|both|none` (default
a), a line a file in its report, and `--show-unrecognized`. Files:
`core/shapelogic/app/merge_unrecognized.{h,cpp}`,
`core/shapelogic/io/puzzle_file.{h,cpp}` (`unrecognizedData`),
`api/merge.json` (`MergeUnrecognized`, `MergeKeepUnrecognized`),
`tests/data/merge/unknown_{a,b}.xmpuzzle`.

