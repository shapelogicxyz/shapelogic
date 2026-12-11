# 0057: The list of what changed since the save

**Status:** accepted (2026-12-07); built by the stages of
`docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md` (1 to 9, audit A's and audit B's fixes).
Builds on decision 0039's second amendment (the Play tab's games held by
the engine) and on decisions 0011 (undo of runs), 0012 (the order of a
call's reply and its events), 0024 (the crash recovery journal), 0036
(one rescue slot a window) and 0044 (a problem's uid names its search).
`core/shapelogic/app/unsaved_changes.{h,cpp}` (`ChangeBase`,
`ProblemBase`, `ResultsBase`, `SearchBase`, `RunNow`, `SearchesMade`,
`changeStateOf`, `compareChanges`, `searchOnDisk`, `searchOnDiskNamed`,
`changeBaseText`, `changeBaseFromText`, `kChangeBaseVersion`,
`kMaxChangeLimit`), `core/shapelogic/app/document.{h,cpp}`
(`Document::unsavedChanges`, `takeBase`, `adoptChangeBase`,
`changeBaseText`, `edits_`, `searchNames_`),
`core/shapelogic/app/document_play.cpp` (`setPlayState`, `playUnsaved`),
`core/shapelogic/io/puzzle_file.h` (`problemText` by `ProblemPart`,
`shapeAttributesText`, `trayText`, `rodSetText`, `notesText`, `restText`,
`PlaceNames`), `core/shapelogic/model/problem.h`
(`setSolutionDisassembly`, which stamps the solution:
`Solution::getDisassemblyStamp`), `core/shapelogic/solve/sliding_search.h`
(`savedSummary`, `savedSummaryNamed`), `core/shapelogic/solve/
panex_search.h` (`savedFolderNamed`), `base/system.h`
(`folderFileBytes`), `api/document.json` (`document.changes`;
`document.saveRescue`'s `base`; `document.open` and `openBytes` with
`base`), `api/types.json` (`UnsavedChanges`, `ChangeEntry`,
`ChangeEntryKind`, `ChangeSeverity`, `ChangeOrigin`),
`engine/convert.{h,cpp}` (`unsavedChangesJson` and the names tables),
`engine/methods_document.cpp`, `web/src/main/rescue.ts` (the record's
`base`, `MAX_RESCUE_BASE`), `web/src/main/ipc/rescue.ts`,
`web/src/engine/app-bridge.ts` (`RescueInfo.base`),
`web/src/renderer/state/store.ts` (`openRescue` with the base,
`rescueWritten`), `web/src/renderer/play/game-sender.ts`,
`web/src/renderer/shell/changes-text.ts` (the groups, the lines,
`markTitle`), `changes-list.ts` (`showChanges`), `files.ts` (`askSave`,
`listChanges`), `topbar.ts` (the unsaved mark), `tooltip.ts`
(`setTitle`).

## Context
The "Unsaved changes" question before a close, an Open or a New said only
that the puzzle had unsaved changes, and the ● after its name said nothing
more. The user asked (2026-12-04) for the engine to keep track of what
changed since the document was last saved or opened, so that the app can
say what changed and what would be lost: solutions found, a solve that
finished or is paused (and whether its search on disk would be left with
nothing to carry it on), problems, shapes and colors edited, a game in
progress on the Play tab with its count of moves. The user's words on the
games: an in-progress game "absolutely needs to be part of the recovery
file", and should be listed with its count of moves. The list must stay
small however long the session and however many solutions a solve finds.

## Decision
**A comparison, never a log.** The document keeps a base, a small digest
of each part of the saved state, taken when it is opened, made, imported,
converted or saved (`takeBase`: a save takes it after the write succeeded;
a failed one keeps the old). `Document::unsavedChanges` compares the
document with it when asked, and nothing meanwhile. Of the designs
weighed (the plan's "The designs compared"), a log fed by every command
was left: a command added without its line would give a false "no
changes", undo past the save would need every entry's inverse, and the log
grows with the session. The comparison needs nothing of the commands, an
undo back to the saved state lists nothing, and its size is the
document's. The one thing only the steps know, how many edits a part had,
is kept beside it (`edits_`, by the ids a step's `ChangeSet` named) and
shown only when positive: "cells and name changed (3 edits)".

**The digests are the file's own text.** Each part is hashed from what
the file writer writes of it, by the writer's own code: a problem's
element in parts (`io::problemText` by `ProblemPart`: definition, layout,
Solver settings, counts, pending, solutions, the game, the other tilts),
a shape's attributes, the tray, each rod set, the notes and the rest of
the puzzle. So a field the file comes to hold is compared without a line
in the comparison, and `test_puzzle_file.cpp` checks that the parts of a
problem and of a shape are their whole elements. A problem's text names
shapes, colors and rod sets by their places in the base, so a shape moved
in its list changes no problem's digest. Cells are hashed from the
voxel's bytes (a 2^24-cell shape in milliseconds); the hotspot is left
out, since a run moves it. Solutions are told by their ids, which a
problem never gives twice: those above the base's mark
(`Problem::lastSolutionId`) are found since, those of the base gone are
removed, and a take-apart set in place stamps its solution, so it shows.
Where a problem has few solutions (64, of 4,096 moves together) their text
is hashed too, so the same answer solved again under new ids is the
file's; a shape, color or rod set removed and made again the same stands
under the base's id. The change audit's equivalence case holds over every
command, both ways: the list is empty exactly when the file would be the
same, but for a hotspot, the move a game shows, a running solve, two
equal shapes swapped, and a search left in the cache (which is listed
though the file is the same).

**The list.** Entries in order of what Don't Save costs: lost (solutions,
a solve, take-aparts, a game played by hand, a search), then removed
(what Save takes out of the file: solutions deleted, a saved game set
aside), edits, and minor (an order). Each has a subject and a line, the
engine's words, which the app shows as they are: "Problem “Board 1”: 1
solution found (212 moves)". One entry per part and kind; more than five
of a kind in a row are one ("12 shapes added"), the lost ones kept apart;
a line is at most 160 characters; `limit` (100 by default, at most 1,000)
cuts edits before anything lost, and `more` and `moreLost` count what was
cut. Nothing in it grows with the session, the solutions or a game.

**The saved searches.** A paused sliding or stacking search is in the
cache folders, not in the file, found again by a name made of the problem
(decision 0044). Its line says what the folders hold of it and whether
the saved file would carry it on, by the name the file's problem gives
its searches against the name this one is saved under (a sliding
problem's key, a stacking problem's folder), the file paused at the same
starts and settings for a sliding one. Any doubt is told as lost. The
words say which choice leaves the search with nothing to carry it on:
Don't Save ("so after Don’t Save nothing carries it on"), Save ("only the
saved file’s paused solve finds it: after Save nothing carries it on") or
either ("so Continue begins it again"). Searches can also be left behind
by a change that gives the problem another name (a shape moved in the
list, a board added, Move disc) or by an undo or an abort that takes the
solve away: the comparison also looks under the saved file's name and
the last four its own solves started under (`SearchesMade`), and tells
each search found there that nothing in the document finds, with "unless
Undo (or Redo) brings it back" where a step would. The folders are only
read. A running solve is told as running ("Save pauses it at a save point
and saves it").

**The game's line.** The live games are compared with the file's (stage
1's `playFile_`): "game played by hand, 34 moves, not saved", with "(shown
at move 20)" only when the board is not at the last move; a file's game
with no live game, "saved game of 34 moves set aside (Save removes it
from the file)". The move shown alone is never a change. The games are no
step and no revision (decision 0039's second amendment): the page sends
each whole, coalesced (`game-sender.ts`), and flushes the sends before
every reader, the list included.

**The rescue copy carries the base.** Recomputing against the file on
disk was left: no id survives a reload, the file may have changed since,
and an untitled puzzle has none. `document.saveRescue` answers the base
as text (`changeBaseText`: versioned, at most 1 MiB, each part keyed by
its place in the copy, a problem's new solutions as runs of places, the
file's games, the edit counts, the origin), the main process keeps it in
the rescue record beside the copy's sha256, and Reopen gives it to
`document.open`, which takes it on (`adoptChangeBase`): the list is what
it was before the crash. A base that does not fit the copy (another
version, cut short, another document, a count that differs) is refused
and the origin is "not known in detail", one lost entry, never a false
"no changes". The crash recovery journal writes through the same path,
so its copies carry the base too.

**The API.** `document.changes {limit?}` answers `UnsavedChanges`
(`revision`, `dirty`, `sameAsSaved`, `origin`, `entries`, `more`,
`moreLost`); allowed while solving, no event of its own. The renderer
asks it when it shows the list and asks again on `document.changed`, a
game answered and `solve.solutionsAdded` (coalesced), never drawing an
older answer over a newer one.

**The app.** The Unsaved changes question (`files.ts` `askSave`) opens at
once with its text and the list under it (`showChanges`): "Listing the
changes…", then the lines in three groups whose titles are true of every
line under them: "Lost if you don’t save", "Searches" (whose lines say
which choice loses them) and "Changes"; "The changes could not be
listed." on an error or after 2 s. The list never holds the question up
and an empty list never skips it: `store.unsaved` decides that. A
`sameAsSaved` answer says "The changes were undone: the puzzle is as it
was saved." The ● after the puzzle's name is a button ("Unsaved changes:
show the list"): on hover its tooltip names the first four changes
(`markTitle`, "… and N more (click for the list)"), told again while held
(`tooltip.ts` `setTitle`); on focus the same text is its title, which a
screen reader gives (the page draws tooltips on hover alone); a click,
Enter or Space opens the whole list in a dialog with Close and Save
(`listChanges`). The Play tab's sends are flushed first with the list's
2 s bound, so a stalled engine never holds the question or the list up:
a game not answered in time counts as unsaved.

## Consequences
- A part the file comes to hold is compared by itself, as long as the
  writer writes it inside one of the parts; the parts test fails on a
  part left over. (The other tilts of decision 0056 came with the merge of
  main: their own part, `kProblemOtherTilts`, "tried at 6 other tilts: 2
  assemblies", lost, and "results at the other tilts removed".)
- A question costs O(cells + definitions + solution ids + the live games'
  texts); the base of the largest fixture costs 9 ms in the debug build
  (1.3% of its load), the list of a 2^24-cell shape 8 ms and of 100,000
  solutions 3 ms.
- The rescue record grows by the base (at most 1 MiB). A record of v2.3
  has none and its copy reopens "not known in detail".
- Solutions a merge brought (decision 0058) are told "merged from
  Bob.xmpuzzle", not "found", under a line for the file
  (`ChangeKind::Merge`, kept per document as the edit counts are); the
  base carries them, so `kChangeBaseVersion` is 3 since, and a base of
  version 2 is read as one of version 3 with no merge.
- A game played while a solve runs reaches the rescue copy at the
  journal's next save point, and never while a stacking solve runs (the
  engine refuses the document's bytes then, decision 0010). After an
  engine death the page sends the games it held again over the reopened
  copy, matched by the last copy it wrote (`Store.rescueWritten`), so the
  moves since the journal's copy come back too.

## What was not done
- Equal shapes that change places read "reordered" though the file is
  the same (20 of the 344,543 steps of audit A's fuzz).
- After a rescue reopen, the names the document's own solves started
  under are not known (the base does not carry them): a search left
  behind under one of them is not told, and one begun here under a name
  the file never had reads "not saved on disk".
- A copy written before a reload of the page, a death between the copy's
  write and its answer, or a copy written at a revision past the page's
  snapshot: the page cannot tell the copy's problems, so the copy's games
  stand over those the page held.
- No question is skipped on an empty list (the plan's open point 2): the
  list is not yet trusted to treat a dirty document as clean.
- The mark does not change color when something would be lost (it would
  need the list at every change).

## Amendment (2026-12-10): what opening the file dropped is a change

Built by stage C of `docs/PLAN_FINISHED/FILE-REPAIRS-AND-BACKUPS-PLAN.md`
(the open report is its stage B's: `io::LoadReport`, `Document::openReport`).

A file opened with a tray a shape does not fit, with results at other
tilts and no tray, or with data this version does not keep opened clean:
dirtiness came from the undo stamps and the base was taken after the
repairs, so the next save removed that from the file with no unsaved mark
and nothing listed (the cleared other tilts were listed, behind a mark that
was off). A BurrTools file opened clean too, and a save wrote ShapeLogic's
format over it.

- **Unsaved from the open on.** `Document::dirty()` is also true while the
  document has something its opening dropped or converted that no save has
  written (`openDirty_`, `Document::openedChanges`): each loss and each
  conversion of the open report, and a BurrTools origin
  (`app/open_report.h`: `openedChanges`). Nothing of it is an undo step, so
  no undo clears it; `save` does, once the write succeeded (a save beside a
  running solve too: the run keeps the document unsaved as before, by
  `solveDirty_`). Cleanups alone leave no mark: the file is saved as it
  opens instead (`saveOnOpen`).
- **Listed, so the mark and the list agree.** Each is an entry of the list
  (`ChangeKind::Opened`, `opened` in the API; the subject "File", the
  words the open report's, `repairText`; a loss `removed`, a conversion
  and "From BurrTools (or ShapeLogic before 2.1): Save rewrites the file
  in ShapeLogic’s format" `edit`), the first of its severity, given to the
  comparison by `ChangeContext::opened`. They are the one part of the list
  that is not compared: what the reader dropped is in no document to
  compare. So `sameAsSaved` is never said of such a document.
- **The base is the file's.** The constructor makes the cleanups, takes
  the base, then makes the losses it can hold back: the tray is dropped
  after the base (`adoptTray` only answers that a shape does not fit;
  `dropTray`), as the other tilts were already, and the base of a sliding
  puzzle of more than 255 shapes is taken before its boards move and kept
  when a piece lost its marks by it. So the comparison tells those too
  ("Tray: removed", "results at the other tilts removed", "start position
  changed") beside the entry that says why. What the reader drops (a tray
  on another grid, unknown data, marks on a shape no problem uses) has the
  entry alone.
- **A rescue copy carries them.** `changeBaseText` writes the entries
  after the flag of version 4 (their severity and words, 64 at most);
  `kChangeBaseVersion` is 5, and a base of version 4 is read as one with
  none. `adoptChangeBase` takes them on, then what opening the copy itself
  dropped; `markUnsaved` keeps the copy's own.
- **A document that stands for no file is not unsaved by them**
  (`Document::openedUntitled`, which the engine calls for `document.open`
  with `as` null and `document.openBytes` without a path: an example, a
  file dropped in, a copy): its save writes over nothing, so it opens
  clean, its base the puzzle as opened, and nothing is listed. One that
  stands for another file (a backup restored over its file) is unsaved by
  them as the file's own document is.

- **What opening removed from the file is a loss** (the plan's audit,
  stage I): a picture the file holds whose attributes, type or part are
  refused (`PicturesLost`), a tilt's results dropped (`OtherTiltsDropped`),
  a game dropped (`GameDropped`), a waiting entry that held something
  (`PendingDropped`). Each marks the document and is listed, and the file
  is never saved as it opens. What the file only pointed at (a picture it
  does not have, a shape that is not there, an empty waiting entry) stays a
  cleanup. The base's text is version 6 since the audit: it carries the
  first save's question (`FirstSave`: a BurrTools or a newer file), which
  `adoptChangeBase` takes back.

Consequences: a BurrTools file opened by its path has the mark at once and
asks at close, as the user decided (2026-12-08); a rescue copy is written
for it as for any unsaved document. A base of version 5 is refused by a
build before this one, whose reopened copy then says "not known in
detail"; so is one of version 6 by a build before the audit's.
