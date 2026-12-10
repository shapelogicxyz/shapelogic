---
title: Getting started
description: A tour of ShapeLogic's three workspaces, ending with solving a puzzle.
---

This tour opens an existing puzzle, looks at each of the three workspaces and
solves it. It takes about five minutes.

## Open a puzzle

Download [CubeInCage.xmpuzzle](/examples/CubeInCage.xmpuzzle), then choose
**File ▸ Open** and pick it. The file name appears at the top right of the
window.

The tabs in the middle of the top bar switch between **Shapes**, **Puzzle**
and **Solver** (`Ctrl+1`, `Ctrl+2`, `Ctrl+3`; `⌘` on a Mac). A puzzle moves through
them in that order: you draw the pieces, say which pieces make up the puzzle,
then solve it. A sliding or a stacking puzzle has a fourth tab, **Play**
(`Ctrl+4`), where you move the pieces yourself: see
[Play Tab](/docs/play-tab/).

## Shapes: draw the pieces

![The Shapes workspace: the list of shapes on the left, a shape in the 3D view, and the voxel editor on the right.](../../../assets/screens/entities.png)

A puzzle is built from **shapes**. Each is a block of voxels (cells), and a
shape can be a piece of the puzzle or the result the pieces must fill.

- The **Shapes** list on the left holds every shape (S1, S2, …). Select one to
  see it in the 3D view.
- The **Edit shape** panel below it flips, rotates and nudges the whole shape,
  scales it, and repairs it.
- The **voxel editor** on the right is where you draw. Pick a tool (Fixed,
  Variable, Erase or Paint), then click or drag cells in the layer grid.
  Change layers with the **Z layer** strip or `PgUp` / `PgDn`.
- In the 3D view, drag to orbit, hold `Shift` and drag to pan, and scroll to
  zoom. The cube in the corner turns the view to any face when you click it.

A **fixed** cell must be filled by a piece, and a **variable** cell may or may
not be.

## Puzzle: choose what to solve

![The Puzzle workspace: the pieces in the puzzle, the result shape, and the groups.](../../../assets/screens/puzzle.png)

A **problem** says which shape is the **Result** and how many copies of each
piece the puzzle uses.

- **All pieces** lists every shape you can use. Drag one in, double-click it, or
  press **+**.
- **In this puzzle** shows each piece with its count. Use **−** and **+** to
  change it, or give a range such as 0–6 and let the solver try every count.
- **Result** names the shape the pieces must fill. **Change…** picks another.
- The check at the bottom tells you whether the pieces can fill the result at
  all.

## Solver: find the assemblies

Switch to the **Solver**.

![The Solver workspace after a run: the options and progress on the left, a solution in the 3D view, and the list of solutions on the right.](../../../assets/screens/solver-done.png)

1. Under **What to check**, leave **Assemble Only** selected to find every way
   the pieces fit the result. Choose **Assemble and Disassemble** to also check
   that each assembly can be taken apart.
2. Press **Solve**. The progress bar and the **Assemblies** count update while
   it runs, and **Pause**, **Continue** and **Clear** stop and resume the search.
3. When it says **Finished**, the **Solutions** list on the right shows what
   it found. CubeInCage has 96 assemblies. Click a row to see it in the 3D view,
   or use `↑` and `↓` to step through them.
4. The **Piece display** chips at the bottom right show or hide individual
   pieces, so you can look inside an assembly.

With **Assemble and Disassemble**, each solution gets a level and a number of
moves, and the **Disassembly player** replays how the pieces come apart.
**Export to STL** writes the pieces out for 3D printing.

## Make it yours

**Settings ▸ General** (`Ctrl+,`, or `⌘,` on a Mac) sets how the window
looks. Changes apply at once.

- **Interface density**: **Standard** (the default); **Compact**, Standard
  with shorter rows in the shapes, problems and solutions lists, so about
  twice as many fit, and on the Shapes tab each control on one line, its
  icon beside its caption, with the action buttons' descriptions in their
  tooltips; or **Minimal**, icons without captions, helper text in
  tooltips, and the 3D view's toolbar hidden until you point at the bottom
  of the view. Every function is there in all three.
- **Font size**: **Small**, **Medium** (the default) or **Large**, each about
  2 points larger than the one before. The text keeps its size in every
  density.
- **Sidebar width**: **Variable** (the default) widens the left and right
  cards as the window grows past 1600 pixels, the right card always 10%
  wider than the left; **Static** keeps them at the widths you set (200 to
  600 pixels each).
- **Main tab bar location**: **Top** puts the Shapes, Puzzle and Solver tabs
  in the middle of the top bar (the default); **Left** puts them in a rail
  down the left side of the window.
- **Theme**: **Light**, **Dark**, or **System** (the default), which follows
  your computer's setting. **View ▸ Color Theme** switches it too.
- **Top bar theme**: **Colorful** (the default) puts the red, green and blue
  of the X, Y and Z axes behind the ShapeLogic name and colors the tabs:
  Shapes green, Puzzle blue, Solver red. **Boring** keeps the bar plain, with
  a small colored square beside the name.

At the bottom of the page, **Cache folder** and **Offload folder** say where
the solver keeps the data of sliding and stacking searches, which can take a
lot of disk space. See [Data Storage Options](/docs/data-storage/), which
also covers **View ▸ Manage Cache and Autosave Files**.

### The log file

ShapeLogic keeps a log of what it did and what went wrong: the files it
opened and saved (or could not, and why), each solve started (with its
options and the solver settings), paused, continued and aborted, how each
run ended, a sliding search running out of disk space, a saved search
carried on (and how far it had got) or one that could not be and was
started again, and every error. It helps to understand a problem
afterwards, and to report one.

**View ▸ Log File Manager…** shows it, the newest line on top, 100 lines at
a time: **Load more messages…** shows the next 100. **Pretty**, at the top
right, shows the log as a table: the date, the time to the minute (point at
it for the seconds), the level (INFO in green, WARN in orange, ERROR in
red), where the line came from (the app or a window), the event (*File
Opened*, *Solve Paused*) and the rest of the message. **Raw** shows the
lines as they are in the file. **Errors and warnings** hides everything but
the errors and warnings (a full disk, say), and the search box keeps only
the lines with what you type in them, as you type, with each match
highlighted.
**Export…** offers the last 100 lines or all of the log, each with its
size, and saves the one you pick as a plain text file; **Clear All Log
Data…** deletes it. To report a problem, copy or export the lines that
matter and open an issue in
[GitHub Issues](https://github.com/shapelogicxyz/shapelogic/issues), or send
them by email to shapelogic.xyz@gmail.com.

The messages about a problem (the engine stopping, ShapeLogic not closing
properly, a search running out of disk space or memory, a cache folder that
can't be written) have a **View Logs** button, which opens the Log File
Manager over the message.

The log is `shapelogic.log` in a `logs` folder in ShapeLogic's data folder.
When it reaches 20 MB it is compressed to `shapelogic.log.1.gz` and a new
log is started; the compressed log before it is deleted, so there is only
ever one. **Export…** of all of the log includes the compressed log.

**Settings ▸ General ▸ Debug logging** adds detailed lines, marked DEBUG,
for finding the cause of a problem. For a sliding solve they cover:

- each level the search finishes: how deep both ends are, the arrangements
  visited, and the disk used against its allowance and the space free;
- each time the search saves itself, and the files it names;
- what a saved search holds when it is carried on.

When you turn it on, the log also records this computer's system, cores,
memory and free disk space. While it is on, the log may grow to 100 MB
before it is compressed. Turning it off keeps the newest 100 lines in the
log and the 20 MB before them, compressed, and deletes the rest.

## Unsaved changes

A **●** after the puzzle's name at the top right means the puzzle has
changes you haven't saved. Hover over the ● to see the first few of them.
Click it, or press `Tab` until it is selected and press `Enter`, for the
whole list, with **Save** beside **Close**.

If a solve is running when you close the window, quit, open another
puzzle or start a new one, ShapeLogic first says so and asks whether to go
on (see [Closing with a solve
running](/docs/solver-tab/#closing-with-a-solve-running)).

Before you close the window, open another puzzle, or start a new one,
ShapeLogic asks whether to save (**Save**, **Don't Save** or **Cancel**)
and lists what changed since the last save, in three groups:

- **Lost if you don't save**: what took computing or playing, such as
  "Problem “Board 1”: 1 solution found (212 moves)", a finished solve,
  solutions taken apart, or a game played by hand on the Play tab with its
  count of moves.
- **Searches**: a solve that is running, or a sliding or stacking search
  paused in the cache folder. Each line says whether the saved file carries
  the search on, and which choice leaves it with nothing to carry it on
  (see [Run](/docs/solver-tab/#run)). Saving never pauses a solve, so a
  running solve's line says what the saved file holds of it, such as
  "Saved as of move 179; what it finds after that is not in the file." or
  "Not saved: the file holds it as before Solve." (see [Saving during a
  solve](/docs/solver-tab/#saving-during-a-solve)).
- **Changes**: shapes, problems, colors and notes you edited, and what
  **Save** takes out of the file, such as solutions you deleted.

Changes you undo are not listed. If you undo everything back to the saved
puzzle after a solve, the question says "The changes were undone: the
puzzle is as it was saved."

If ShapeLogic stops unexpectedly, the rescue copy it reopens keeps this
list too, so it still tells what the saved file lacks.

## Two copies of one puzzle

If two people solve different problems of copies of one file, **File ▸
Merge 2 Puzzle Files…** puts their shapes, problems, solutions and games
back into one puzzle, one undo step that you check before you save: see
[Merging Puzzle Files](/docs/merging-files/).

## Several windows

**File ▸ New Window** (`Shift+Ctrl+N`, `Shift+⌘N` on a Mac) opens another
window with an empty puzzle. Each window has its own puzzle, its own solver
and its own undo, so you can edit one puzzle while another solves. **New**
and **Open** still replace the puzzle in the window you are in. On Windows,
Shift-clicking ShapeLogic on the taskbar also opens a new window, and so
does starting ShapeLogic again. The **Window** menu lists the open windows.

**The same file in two windows.** The first window that opens a puzzle file
owns it. If you open that file in a second window, the second shows
**(read-only)** after the file name. You can still edit and solve in that
window, but **Save** there works as **Save As** and suggests a new name, so
the two windows never overwrite each other's work. If you close the first
window, the second stays read-only, because its copy may be older than the
file on disk. Open the file again in that window to make it the owner.

**Settings** apply to every window. Each window's solves use the whole
**Threads** and **Search memory** settings, so two large solves running at
once share the computer's cores and memory.

When you quit with unsaved changes or solves running in several windows,
ShapeLogic asks about each window in turn. A window you tell to quit at the
end of the move waits on its own while the quit goes on to the next; the
app quits when the last window has closed. **Cancel** in any of them stops
the quit there: the windows already closed stay closed, and those waiting
still close when their moves end.

## Next

You have seen the whole loop: shapes, a problem, a solve. A guide to building a
puzzle from scratch is coming next.
