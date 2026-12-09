---
title: Merging Puzzle Files
description: "File ▸ Merge 2 Puzzle Files…: two copies of one puzzle, solved apart, merged into one file with all their solutions, shapes, problems and games."
---

Two people can work on copies of the same puzzle file, each solving other
problems, and later put everything into one file. **File ▸ Merge 2 Puzzle
Files…** takes the other file, lists what differs between it and the
puzzle open in the window, and lets you choose what to bring over: shapes,
problems, solutions, colors, notes and the games played on the
[Play tab](/docs/play-tab/).

The merge goes into the puzzle that is open. The other file is only read,
never changed.

## Two people, one puzzle

1. **Copy the file.** Abe has `Heart.xmpuzzle` with three problems. He
   gives Bob a copy, which Bob keeps as `Bob.xmpuzzle` (any copy will do:
   Save As, a copy in the file manager, an email attachment).
2. **Solve apart.** Abe solves "Board 1", Bob solves "Board 2" and adds a
   shape and a problem of his own. Each saves his own file.
3. **Merge.** Abe opens his `Heart.xmpuzzle`, chooses **File ▸ Merge 2
   Puzzle Files…** and picks `Bob.xmpuzzle`. The list shows Bob's
   new shape and problem, his solutions of "Board 2", and anything they
   both changed. Abe clicks **Merge**.
4. **Check, then save.** The window now holds both: "Board 1" and "Board
   2" solved, Bob's shape and problem added. The status bar says what was
   merged. **Edit ▸ Undo** takes the whole merge back in one step. When
   it looks right, **File ▸ Save As** writes the combined file under a
   new name (or **Save** writes it over Abe's file).

The merge is one step of the puzzle's undo, like any edit, and nothing is
written to disk until you save. Until then the
[unsaved changes](/docs/getting-started/#unsaved-changes) list says
"Merged from “Bob.xmpuzzle”" and counts the solutions it brought as
"merged from", not "found".

**Pause first.** The menu item is grayed out while a solve runs. Two
puzzles on different grids cannot be merged, and neither can two Tilted
Square puzzles with different trays: ShapeLogic says so and nothing
changes.

## How the two puzzles are matched

ShapeLogic works out which part of one file is which part of the other,
even when the copies have been edited, and it compares only what you can
see: cells, names, colors, pictures, rules, solutions, games and the Solver
settings the dialog shows.

- **Shapes** are matched by their cells, by the part they play in a
  problem both files have (an edited result, say), and by their place and
  name.
- **Problems** are matched with their copies even when they were renamed
  or moved in the list; two problems alike in every cell that the two
  people each made stay two problems.
- **Colors** by their RGB values. A color changed in one copy is matched
  when a shape painted with it shows that it is the same color.
- **Pictures** by their contents, **rod sets** (stacking puzzles) by their
  rules.

What a file keeps out of sight to tell its parts apart is sorted out
without asking, so the merged puzzle is saved just as this version of
ShapeLogic writes it, whichever versions saved the two files.

## The list of differences

![The merge dialog: the filters, the list of what differs with a checkbox and a choice for each item, the detail of the shape chosen with a picture from each file, and the summary line above the Merge button.](../../../assets/screens/guide/merge-dialog.png)

The dialog, **Merge “Bob.xmpuzzle” into “Heart.xmpuzzle”**, lists every part of
both puzzles by section: **Shapes**, **Problems**, **Rod sets**,
**Colors**, **Pictures** and **Notes**. Under each problem both
files have are its **Solutions**, its **Game**, its **Solver settings** and
its **Paused solve**. Each row says whether the part is only in the other
file, only here, the same, or different, and how ("renamed: “Cage” here,
“Box” there", "3 cells differ", "here 3, there 5; 2 in common"). What is
the same in both is folded into one row.

- **Show:** keeps the rows that are **Different**, **Only in** the other
  file, **Only here** or the **Same**; **All** shows every row.
- A row's **checkbox** is on when the merge takes something from the other
  file. A section's checkbox turns on or off every item it shows.
- A row with more than one way to take it has a menu: **Keep this
  puzzle’s**, **Take Bob.xmpuzzle’s**, **Keep both** (the other file's
  shape or problem added beside this one), **Unite** (solutions) or **Join
  both** (the notes).
- **Select all** takes every item shown from the other file. Under
  **All** it replaces nothing of this puzzle: it adds what only the other
  file has, unites the solutions and joins the notes, and a shape, a game
  or Solver settings that differ keep this puzzle's. To take the other
  file's versions of those, pick **Take Bob.xmpuzzle’s** in a row's menu,
  or use Select all under **Different**. A section's checkbox works the
  same way. **Select none** keeps this puzzle's part of every item shown
  and leaves out what only the other file has.
- Below the list, the **detail** of the row you chose: for a shape, a
  picture of it from each file; for solutions, how many are only here,
  only there and in both.
- The **summary** above the buttons says what the merge will do ("Adds 1
  problem, 1 solution; leaves 1 difference as it is."), what it would
  replace, and the names it gives. It changes as you change the choices.

Some items come with others. A problem brought from the other file needs
its shapes, colors and pictures, so they come with it ("needed: taken with
what needs it"). A part whose name this puzzle already uses for another
is added with the other file's name after it: "Board 1 (Bob)".

## Data ShapeLogic can't read

A file can hold data that this version of ShapeLogic can't read or use:
written by another program that uses the .xmpuzzle format, such as
BurrTools, or by a newer version of ShapeLogic. ShapeLogic keeps it and
saves it back unchanged, so that program can still use it, but it is no
part of the list.

When either file holds some, a checkbox for that file is below the list:
**Keep unrecognized data from Heart.xmpuzzle** (on by default) and **Keep
unrecognized data from Bob.xmpuzzle** (off by default). Kept, the data is
in the merged puzzle where it stood; left out, it is not. **More info…**
beside a checkbox shows the file's unrecognized data as XML, with the tags
it sits in; `Esc` or **Close** goes back to the merge. The summary says
when the merge keeps the other file's data or leaves out this puzzle's.

**Keys**, with the list focused: `↑` and `↓` move between rows, `→` opens
a row and `←` closes it, `Space` turns the row's checkbox on or off,
`Enter` merges and `Esc` cancels. See
[Keyboard Shortcuts](/docs/keyboard-shortcuts/).

## What the merge does by default

Without any change of the choices, **Merge** never removes or replaces
anything of the open puzzle:

- What only the other file has is **added**: shapes, problems, colors,
  pictures, rod sets, and the solutions and games of problems only it has
  solved or played.
- The solutions of a problem both files have are **united**: those of
  both, each solution once. Two solutions count as the same when the
  solver would count them as one: a rotation, or a mirror image where the
  solver leaves mirror images out. Of a solution both have, the copy that
  holds more of the take-apart is kept.
- Where both files have a part, but not alike, **this puzzle's version is
  kept**. Choose **Take Bob.xmpuzzle’s** or **Keep both** to change that;
  the summary then says what is replaced.

The **results** of a problem (solved or paused, the counts, the time) come
from one file, the one further on: a finished solve before a paused one,
a paused one before a problem edited since it was solved. The counts are
never lower than the solutions the merged problem holds.

Solutions stay with the problem they were found for. If you keep this
puzzle's version of a problem that differs, the other file's solutions of
it are not put into yours; choose **Keep both** to add its problem beside
yours with its solutions.

A **game** on the Play tab: one problem keeps one game, so it is this
puzzle's or the other file's. The game merged is on the Play tab straight
away, and **Save** keeps it.

## Paused solves

- **Brick puzzles** (and every grid that is assembled): a paused solve is
  in the file. When the merged problem takes the other file's results, its
  paused solve comes too, and **Continue** carries it on.
- **Sliding and stacking puzzles**: the search is in the cache folder of
  the computer that ran it, not in the file (see
  [Data Storage Options](/docs/data-storage/)). The merge brings the
  counts and the solutions, but no search. **Continue** carries the search
  on only when this computer holds it under the same name (for example
  both copies were solved on this computer); otherwise it starts over, and
  says so first. The **Paused solve** row tells you which before you
  merge.

To carry on a search paused on another computer, have it exported there
with **File ▸ Export ▸ Paused Solver State…** (see
[Exports](/docs/exports/#paused-solver-state)) and import it here with
**File ▸ Import ▸ Paused Solver State…** (see
[Imports](/docs/imports/#paused-solver-state)).

Two paused solves of the same problem cannot be merged: the merge keeps
one (this puzzle's, unless you choose the other), and leaves the other
search where it is. A merge never moves or deletes a saved search.

On a sliding puzzle, a board only the other file has is **left out unless
you choose it** when a problem here is paused: a new board goes above the
pieces in the list and moves every piece one place down, and the paused
search, named by the pieces' places, would no longer be found.

## On the command line

`shapelogic_cli --merge` does the same merge without the app and writes
the result to a new file: see
[Command Line Tool](/docs/command-line/#--merge-merge-two-puzzle-files).
