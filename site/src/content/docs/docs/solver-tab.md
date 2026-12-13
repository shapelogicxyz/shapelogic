---
title: Solver Tab
description: "Every option of the Solver tab: Assemble Only, Assemble and Disassemble, Check Rotations, and the search options Just Count, Just Levels, Keep Mirror Solutions, Keep Rotated Solutions, Deep Symmetry Check, Strict Color Restrictions, Solver type, Keep every n-th, Limit, Autosave, Allow any orientation for unplaced pieces, Include mirrored orientations, Allow Nested Slides, Allow Partially Nested, Allow Vertical Moves, Automatically use optimized paths and Relaxed puzzle; when the disk fills (Free Disk and Continue) and when a search takes a long time; the memory and disk space a sliding or stacking search may take; Sort by, the step-by-step explorer and the solutions list."
---

The **Solver** tab (`Ctrl+3`, `⌘3` on a Mac) searches for the ways the pieces
fit the result, and plays the solutions back. The options are on the left,
the solution being shown is in the [3D view](/docs/viewer/), and the list of
solutions is on the right.

![The Solver tab after a solve: the options on the left, a solution in the 3D view, and the solutions list and player on the right.](../../../assets/screens/guide/solver-tab.png)

The options are saved with each problem in the puzzle file. A puzzle opened
later is solved the same way.

## Problem

The list at the top shows the puzzle's problems, as on the Puzzle tab. Click
one to solve it; below the list are its result and how many piece shapes it
uses. Several problems can solve at the same time; the list marks the ones
that are **solving**, **pausing** (Pause pressed, the search not yet
stopped) or **paused**; a sliding search that will pause at the end of its
move is **solving, pausing at move end** (see [Pause](#pause)).

## What to check

![What to check: Assemble Only, Assemble and Disassemble, and Check Rotations.](../../../assets/screens/guide/solver-mode.png)

**Assemble Only**
: Finds every way the pieces fit the result (every **assembly**). It doesn't
  check whether the pieces could be put together or taken apart.

**Assemble and Disassemble**
: Also checks that each assembly can be taken apart by sliding pieces along
  the voxel axes. Only assemblies that come apart are kept, as
  **solutions**. Use this for interlocking puzzles such as burrs.

**Check Rotations**
: With **Assemble and Disassemble** only. Also tries turning pieces by 90°
  while taking an assembly apart, for puzzles where a piece must twist to come
  free. It is slower. See [Piece Rotations (TIC)](/docs/piece-rotations/).

[Solve Notation](/docs/solve-notation/) explains assemblies, solutions and
levels.

## Search options

Click **Search options** to open or close the list. When it is closed, the
header says how many options differ from the defaults (for example
**2 changed**) and lists them by name.

![The search options for a brick puzzle, with their descriptions.](../../../assets/screens/guide/solver-options.png)

### Live preview

The first switch in the list, **Live preview** (on by default), shows what
the search is doing in the 3D view, a few times a second, while no solution
is chosen. A sliding or stacking puzzle shows the arrangements the search
is looking at. With the disassembly check, the view shows the take-apart
under way: the pieces of the part it is working on, in a position it has
reached. The search for assemblies itself has nothing to show, so an
Assemble Only run still says *Searching…*. Choosing a solution shows that
solution; clearing the choice brings the preview back. The preview costs
the search next to nothing.

Unlike the other search options, it is one setting for every problem and
is not saved with the puzzle, and it can be switched while a solve runs
(open the list to reach it). **Settings ▸ Search Options** has the same
switch. Sphere puzzles, which have no take-apart, do not show it. It is not
in the browser demo, which does not run searches.

### Just Count

Only counts the solutions. Each one is dropped as soon as it is found, so
nothing appears in the list. Use it to learn how many solutions a puzzle has
without storing them all, which can take a lot of memory. It turns off the
disassembly check and **Just Levels**.

### Just Levels

Checks each assembly's disassembly but keeps only its **level** (such as
`5.2.1`), not the moves. Files stay much smaller. You can work out the moves
of any solution later with **Manage solutions ▸ Analyse this assembly's
disassembly**. Turning it on turns on the disassembly check and turns off
**Check Rotations**.

### Keep Mirror Solutions

Keeps solutions that are mirror images of other solutions. Normally they are
removed as duplicates. Useful with piece ranges, where a mirrored solution
may use different pieces.

### Keep Rotated Solutions

Keeps solutions that are only a rotation of another solution. Normally they
are removed as duplicates. When it is on, **Deep Symmetry Check** and **Keep
Mirror Solutions** don't apply and are grayed out.

### Deep Symmetry Check

A more thorough, slower check for duplicate solutions. It also removes
solutions that differ only by a translation or rotation that is not in the
symmetry of the result shape. Turn it on when the normal check leaves
duplicates. It can't be combined with **Keep Rotated Solutions**.

### Strict Color Restrictions

On by default. A voxel with a color fits only a result voxel of exactly that
color, not a neutral one, and a voxel with no color fits only a result voxel
that also has no color. The color rules of the Puzzle tab are not used. Off,
neutral voxels fit anywhere and the color rules decide the rest. Sliding
puzzles don't have this switch: their colors always match as with it off.
See [Color Restrictions](/docs/color-restrictions/).

### Solver type

Which take-apart search the solve uses:

- **Complete (ShapeLogic)**: a complete search. It finds every disassembly
  there is, including all rotation moves when **Check Rotations** is on.
- **Fast (Crowell)**: Andrew Crowell's take-apart, which uses shortcuts to
  try fewer rotation moves. Much faster on large puzzles with **Check
  Rotations**, but it can miss some disassemblies.

Both find the same assemblies; only the take-apart differs. See
[Piece Rotations (TIC)](/docs/piece-rotations/#the-two-solver-types).

A problem that has no solver type saved starts with the **Default solver
type** setting (**Settings ▸ Solver**, `Ctrl+,` or `⌘,` on a Mac), Complete
unless you change it. The type you choose here is saved with the problem.

### Keep every n-th

Keeps a sample of a large number of solutions. **1** keeps every solution;
**2** keeps every second one, **10** every tenth, and so on. It applies when
**Sort by** is **Unsorted**. Not saved with the problem.

### Limit

Keeps at most this many solutions. **0** keeps them all. The default is
**100**. The solver goes on counting after the limit, so the **Solutions**
count is still right. Not saved with the problem.

### Crash recovery

There is no option for this: it is always on. While a solve runs,
ShapeLogic keeps a **rescue copy** of the puzzle with the solve's results
and its place in the search. If ShapeLogic or the computer crashes, the next
start offers to reopen that copy, and **Continue** carries the solve on from
where the copy was written.

The copy is kept in ShapeLogic's own data folder, one for each window. After
a crash with several windows open, the next start offers one copy, and each
**File ▸ New Window** offers the next one. Your puzzle's file is
never written unless you save it: a solve does not change the file on disk,
whatever you edited before starting it. **File ▸ Save** during a solve
saves the puzzle and the solve goes on (see [Saving during a
solve](#saving-during-a-solve)).

The first copy is written about a minute into the solve. After that the
copies are spaced by what they cost: writing them takes no more than about
2% of the solve's time, and two are never less than a minute apart. A solve
with slow take-aparts or a very long list of solutions is copied less often,
and nothing is written while the solve has not moved on. Pausing for a copy
loses none of the search's work, on one thread or on many. After a crash you
usually lose a minute or two.

A sliding puzzle's search is copied without stopping it: the copy holds
the solve as of the last move the search finished, and the search saves
itself into its cache folder after each move, so a crash loses at most the
move under way.

A stacking puzzle's search saves itself by the same rule, in its own files,
and **Continue** carries it on. (The original's **Autosave every 20 min**
box is gone; a puzzle that stored it keeps what it stored, and it is not
looked at.)

#### Saving during a solve

**File ▸ Save** and **Save As** never pause a solve. The file is written at
once and the solve goes on; a flash, and the status bar's tooltip until the
next save, say what the file holds of it:

- a **sliding** search, as of its last finished move ("the file holds it as
  of move 179, its last finished move"). Opening the file later carries the
  saved search on from wherever it has got to in the cache folder;
- an **assembly** solve, as it stands: if the solver can stop at a save
  point within about 3 minutes (the take-aparts it has begun finishing), Save
  stops it there, writes the file and carries it on at once, losing
  nothing. Meanwhile the Activity line says *Saving: stopping the solve at
  a save point*. Otherwise the file holds the solve as it stood at its last
  save point, a minute or a few minutes ago, and the flash says why ("how
  long a save point would take is not known yet", say); just after
  **Solve**, before there is one, the file holds the problem as it was
  before Solve, and the flash says to save again in a minute or so;
- a **stacking** search: it is kept in the cache folder, and the file
  carries it on from there.

The puzzle stays marked unsaved while the solve runs, since what it finds
after the save is not in the file yet.

### Setting the defaults

What the search options start at, for a problem that has saved none of its
own, is set in **Settings ▸ Search Options** (`Ctrl+,` or `⌘,` on a Mac):
every option of this section is listed there, with the puzzle types that
have it under its name. Changing an option here on the Solver tab changes it
for that problem only (it is saved with the puzzle) and leaves the default
as it is. **Keep every n-th** and **Limit**, which no problem saves, start
at their defaults each time ShapeLogic starts.

### Options for sliding puzzles

**About the search types**, under **Search Options**, opens a short
explanation in plain words of the choices a sliding search asks you to
make: which search type to pick first, what **Full Search**, **Optimized
Paths** and **Relaxed** each give up, the ways on when the disk fills or a
search takes a long time, and the settings for them. It only explains:
nothing in it changes a setting. **Choose Search Type** and the long search
notice have the same link at their foot.

A [sliding puzzle](/docs/puzzle-types/sliding/) shows **Find Solutions** in
place of Assemble and Disassemble, and these options in place of the
symmetry and color ones:

- **Allow any orientation for unplaced pieces**: a piece keeps the
  orientation it is drawn in, on the board and through every move, so its
  "up" stays up. With this on, a piece that has neither a start nor a goal
  on the board may be placed in any of its quarter turns. A piece with a
  start or a goal is always placed as drawn. Off by default.
- **Include mirrored orientations**: with **Allow any orientation for
  unplaced pieces** on, those pieces may also be placed mirrored, as if
  turned over. Off by default.
- **Allow Nested Slides**: a piece may slide together with the pieces nested
  inside its outline, such as a piece in another piece's pocket. Pieces that
  only touch never slide together.
- **Allow Partially Nested**: with **Allow Nested Slides** on, a piece may
  also slide together with a piece that sits partly in its outline and sticks
  out of it.
- **Allow Vertical Moves**: on a tray with more than one layer, a piece may
  also move up and down, lifted over the other pieces and put down somewhere
  else. Off (the default), every piece slides only in its own layer.
- **Automatically use optimized paths**: for a board that divides into a
  grid of cells that its blocks fill, such as an 18 by 18 board of 6 by 6
  blocks. Every piece then stops only on that grid: blocks on its lines,
  smaller pieces where they fit in a block's hole or where they start or
  end. Pieces still pass through the cells in between. This limits the
  search space, so the search is much smaller: a board of blocks that takes
  hours can take seconds. The cost is that a solution it finds may have more
  moves than the fewest. And when it finds none, a full search may still
  find one, since some puzzles need a block parked part of the way. Off (the
  default), **Solve** first asks whenever the board fits such a grid, in
  **Choose Search Type**. It names the grid and how many places the pieces
  can stop in with it and without it, and explains each type, for that
  solve only: **Full Search** searches every stop, **Optimized Paths** uses
  the grid, and, with **Allow Nested Slides** where the board has the
  relaxed puzzle, **Relaxed** uses the grid as the relaxed puzzle (below);
  **Cancel** solves nothing. Where the board has no relaxed puzzle the
  question says why. The button picked first is Relaxed when the **Relaxed
  puzzle** box is on, else Optimized Paths. A result found this way is marked
  *(optimized)* in the problems list, and is saved that way. When optimized
  paths find no solution, the message offers **Full Search**. A board that
  fits no grid is always searched in full.
- **Relaxed puzzle**: the search type **Relaxed**, with **Allow Nested
  Slides** and optimized paths, on a board made of the grid's cells whose
  every piece has a goal. A small piece that is alone in a cell, with no
  block there, may be anywhere in that cell: about a third fewer
  arrangements, so the search goes deeper on the same disk. The path is
  still made of real moves: where the two ends of the search meet, the path
  through that point is searched on the board itself, and where it has more
  moves than the relaxed puzzle needs, the relaxed puzzle's own path is
  played on the board as well, adding a move wherever a small piece has to
  go to another place in its cell first, and the shorter of the two is the
  solution. What it gives up: a solution may have a few more moves than the
  fewest. When it has more moves than the relaxed puzzle needs, the message
  at the end of the solve says how many: the solution is at most that many
  moves longer than the shortest. When it has no more, nothing is said, and
  the solution has the fewest moves (on the grid's stops, as with optimized
  paths). Grayed without **Allow Nested Slides** and where the board has no
  relaxed puzzle; off for every other puzzle. A search begun without it can
  be carried on as the relaxed puzzle later, from where it is (below): see
  [Which search to use](/docs/puzzle-types/sliding/#which-search-to-use).
  A problem saved with the earlier **Efficiency mode** box on is read as
  **Relaxed puzzle** on and, with optimized paths, as keeping only the
  newest moves from the first move, so its saved search is found and
  carried on as it was.
- **Solver type**: the **Sliding Puzzle Solver**, the only one. Each start
  is searched for the fewest moves to the goal with no limit on the
  arrangements it looks at: it either finds the fewest moves or proves there
  is no solution, on every core, writing what outgrows its memory to disk.
  When every piece has a goal position, it also searches back from the goal
  until the two ends meet (from the first move with **Allow Nested Slides**,
  otherwise once the search grows wide), which takes far fewer arrangements.
  A puzzle with a piece that may end anywhere, or solved with **Allow
  Partially Nested**, is searched from the start alone. It stops early only
  when it fills the disk space it may use (see below), and where the disk
  is short it first makes each move in several passes, slower but the same
  moves (the status line says *Level 212 in 3 parts: the disk is tight*).
  **Pause** saves the search of the start under way, and **Continue**
  carries it on. A search that fills its disk space is saved the same way,
  and the solve pauses and asks how to go on (**Cache Disk Full**, below).
  A search that can't write a file (the disk
  filled up, or the drive went away) is saved too, as it stood after its
  last complete move, and the solve pauses: free some disk space, then
  press **Continue**. If it could not be saved at all, **Continue**
  searches that start again from the beginning.
  **Abort** throws saved searches away (for a search carried on by a
  switch, see below).
  A search with **Allow Nested Slides** and optimized paths that was paused
  in version 1.8.1 or earlier was saved from the start alone, and can only
  be carried on that way. **Continue** then asks first: **Continue**
  carries the saved search on to its end, which is only reasonable when it
  has already run for a long time and is likely very close to its end;
  **Cancel** (or closing the question) leaves the solve paused. To search
  from both ends instead, which is far faster (a solve of hours can take
  seconds), press **Abort**, then **Solve**. A search paused in this version is
  saved with both ends and carried on at full speed, with no question.

While a sliding solve runs, or is paused, and no solution has been found
yet, a **Performance Analysis** box sits under the empty solutions list. It
times each move deep the search goes and shows how much longer each move
takes than the one before, worked out from the last few moves. Its table
starts with the move last searched (how long it took, and **Complete**) and
the move being searched now: its **Time** counts up, and its **Remaining**
counts down to when the move should end. A move that takes longer than
estimated counts on below zero, in red. Below those it
estimates every fifth move ahead, from the next multiple of
five (58 moves deep shows 60 to 110): how long that move will take, and how
long until the search gets there. The estimates are
worked out again each time a move ends, so they settle as the search goes
on. The first few are rough. A paused solve keeps the times, also in the
puzzle file and its crash recovery copy, so the box comes back when the
puzzle is opened again. Its times count from when you press **Continue**.
A solve paused by an older version, which kept no times, shows its moves
without times. Its estimates start once two more moves have been timed
after **Continue**. The box goes once the solve is through.

After **Continue**, the search first reads back the moves it saved. That
takes only a few seconds: the box, the empty list and the view say
**Picking up the saved search…** with a timer that counts the seconds, and
no move is timed. (Merging the last move into the arrangements already
seen, which once made this take minutes, now happens while the next move
is searched.) A search paused partway through a move then goes on with
that move from where the pause left it.

A paused search is carried on as the search it is. If you change **Allow
Nested Slides**, **Allow Partially Nested**, **Allow Vertical Moves**, the
orientation options, optimized paths or **Relaxed puzzle** while it is
paused, **Continue** asks **Saved Search Found**: it names the search found
(its type and how many moves deep) and the options that differ, with how
it is kept, its disk and its folders under **Details**.

- **Continue as Full Search** (or **Optimized Paths**, or **Relaxed**),
  the default, sets the options back to match the search and carries it on
  from where it is.
- **Start Over** throws the saved search away and solves again from the
  first move with the options as they are now. This can't be undone.
- **Cancel** leaves the solve paused.

This works the same for a paused solve opened from a file. Where the
options already match, Continue carries the search on without asking.

**Solve** on a sliding problem that is not paused, while the cache folder
still holds a saved search of it (say, in a copy of the puzzle saved before
the solve was paused, or after an undo), warns first with the same title:
Solve would throw that search away, and the copy saved with the solve
paused (or its rescue copy) can carry it on. **Cancel** (the default) keeps
it; **Start Over** solves and deletes it. After you **Abort** a solve, Solve
does not ask: Abort leaves the search for Solve to replace.

#### When the disk fills: Free Disk and Continue

A search keeps every move it makes while there is room, so that it can
prove a start has no solution and give the path at once. When the disk
space it may use has no room for its next move, even made in passes, it
stops, saved, and asks **Cache Disk Full**. The question says how much disk
its next move needs and how much there is, then lists each way on that
applies, one button a row with a short description beside it; **More
info…** at the end of a description opens the longer explanation below it:

- **Keep Going (Slower)**: with an offload folder set (or **Choose Offload
  Folder…**), where moving the older moves there makes the room. The search
  runs a little slower; the answer doesn't change.
- **Free Disk and Continue**: goes on from move N keeping only the newest
  moves, 3 at each end with optimized paths (4 for a full search), in far
  less disk. The solution has as many moves as the search would have found,
  but a start with no solution may never end, and the path is found in two
  more small searches once the two ends meet. For a full search a repeat
  that reaches the oldest of the 4 moves kept is told as the search goes
  and in the message at its end: the moves found are still right.
- **Free Disk and Continue as Relaxed**, where the board has the relaxed
  puzzle: the same, as the relaxed puzzle (the **Relaxed puzzle** box is
  ticked for the problem from then on). Each end's newest moves, and a few
  below them that the next move is checked against, are first written
  again in the relaxed puzzle's numbering, which can take hours on a big
  search (the status line and the **Performance Analysis** say **Writing
  level 3 of 10 again…**). The moves where the two ends meet are then no
  more than the board's fewest and no fewer than the relaxed puzzle's: the
  message says the board's fewest are at least that many, and how many more
  the solution has at most.
- **Drop the Half-Built Move (23 GB) and Continue**, at **Continue** of a
  solve whose pause kept the work on a move that now has no room to be
  finished beside that work: deletes the work and carries the search on,
  making that move again from its start, in as many parts as the disk
  needs. It is the default where that makes the room.
- **Pause** leaves the solve paused: free some disk space, then **Continue**.

When the pause kept work on a move, the question says so ("The pause kept
move 179's work so far (1 h 10 min, 23 GB)"): a plain **Continue** goes on
with it, while every switch drops it and makes that move again; so do the
switches **Continue** offers when you change the search type.

The default is **Free Disk and Continue** where it has the room, else the
offload folder. A switch without the room, even with the older moves
deleted, is grayed, and its description says how much more disk it needs.
**Continue** of a solve paused at its disk stop asks the same question, with
**Continue** (as it is, once some disk is free) and **Cancel** in place of
Pause. It looks at the disk again first, so a switch that had no room at
the stop has it once you have freed disk or raised the disk space, and
where the disk has freed up enough for the next move (and no switch is
grayed), **Continue** is the default. Continue
asks one question at most: after this one, a plain **Continue** carries the
search on as it was saved, with nothing more asked.
**Settings ▸ Solver ▸ When the disk fills** set to **Switch by itself**
makes the default switch without asking, where it has the room, with a
flash that says so; the offload folder is always asked.

Where the disk has room for the switch beside the saved search, the saved
search is kept until the new search has made its first move at each end
(or found its path, where its ends meet first), and is then deleted by
itself, freeing its disk: a flash says how much. Until then **Abort**
throws away only the new search, the saved search kept as it was and the
solve paused. Where the disk has not, the switch first deletes what it
never reads, the older moves and the arrangements the search has seen
(the question says how much): from then on there is no way back to keeping
every move, **View ▸ Manage Cache and Autosave Files** lists the search as
*being switched*, and **Continue** (after a stop or a crash) finishes the
switch. **Abort** then throws the whole solve away.

The Details line, the status line and the **Performance Analysis** call a
switched search *N moves deep, newest moves only (from move M)*, and add
*as the relaxed puzzle* where it is one.

#### When a search takes a long time

When a sliding search's **Time used** passes 5 hours while it runs, and
again at 25 hours, a notice says the search is taking a long time and lists
the other ways of searching that suit it, each with a short description
beside it (and **More info…**):

- **Continue as Relaxed**, for optimized paths that keep every move on a
  board that has the relaxed puzzle: the switch **Free Disk and Continue as
  Relaxed** makes, done now. Fewer arrangements each move and far less
  disk; the solution may be a few moves longer.
- **Use Less Disk**, for a search that keeps every move from both ends (not
  one with a piece that may end anywhere, or with **Allow Partially
  Nested**, which is searched from the start alone): the
  switch **Free Disk and Continue** makes, done now, so the search can go
  on much longer.
- **Start Over with Optimized Paths**, for a full search on a board that
  fits a grid: throws the search away and solves again with optimized
  paths, which often turns hours into minutes but may cost moves.
- **Skip for Now** closes the notice; the search keeps running.

A switch waits for the end of the move under way, as **Pause at End of
Move** does, then carries the search on in the new way, with nothing
searched again and no further question. A flash says which move and about
how long it has left, and while it waits the problems list, Activity and
the Performance Analysis say the search switches at the end of the move.
Pressing **Pause** meanwhile offers **Pause Now**, which pauses at once and
drops the switch, or **Keep Waiting**.

While the switch waits, a **Switch** row below **Activity** names it and the
move it waits for, with a **Change Choice** button. It opens the notice's
choices again, the one under way marked *(chosen)*:

- the other switch (**Continue as Relaxed** or **Use Less Disk**, where the
  notice offered both) changes the switch; it still happens at the end of
  the same move, and the search is not paused;
- **Start Over with Optimized Paths** drops the switch and starts over, as
  from the notice;
- **Keep Searching as Before** takes the switch back: the search runs on
  past the end of the move as it was, with nothing paused;
- the chosen switch again, or **Esc**, changes nothing.

If the move ends while the box is open, it closes by itself and the switch
happens as chosen.

Where the search can't wait for the
end of a move, the switch pauses it at once and says that the move under way
is searched again. If you close the window while a switch waits, the switch
waits with the close (see [Closing with a solve
running](#closing-with-a-solve-running)). The notice waits for any other
dialog to close, is not shown while the solve pauses or a pause waits, and
comes only for a search started or continued in this window. Where nothing
applies (a search that already keeps only its newest moves, say), no notice
is shown.

#### Carrying a paused search on as the relaxed puzzle

A paused search goes on as it was saved, kept every move or only its newest
moves, whatever **Settings ▸ Solver ▸ Keep only the newest moves from the
first move** now says. One exception: a search of the board's own puzzle
(optimized paths), paused with **Relaxed puzzle** off and continued with
it ticked, makes **Continue** ask **Continue as the Relaxed Puzzle?** (unless
it is paused at its disk stop: **Cache Disk Full** then offers the same
switch, and its plain **Continue** unticks the box)

- From a search that keeps every move, **Free Disk and Continue as
  Relaxed** is the disk stop's switch above, without the disk lines.
- From a search that keeps only its newest moves, **Continue as Relaxed**
  writes its newest three moves at each end again in the relaxed puzzle's
  numbering and goes on from there. It is offered on boards with one or two
  cells that no block fills (such as "1 to 8 Heart" and "1 to 6 Heart");
  on others it is grayed with why, and **Abort**, then **Solve** as
  **Relaxed**, is the way.

**Continue as It Was** carries the search on as it was saved, as Optimized
Paths, and **Cancel** leaves the solve paused.

If the saved search cannot be switched (no room, a move missing, or the
rare check of the first move after the switch finding what it should not),
nothing of the new search is kept and the message says why: carry it on
without the switch, or **Abort**, then **Solve**, with another search type.
A search an earlier version saved from the start alone cannot be switched;
it goes on as it was.

A search that keeps only its newest moves stops going deeper where its two
ends meet. The **Performance Analysis** then shows, in place of the move
under way, which half of the path is being made, how many moves it has
(with the relaxed puzzle, not until it is found), how deep its search has
gone and for how long it has run, and it estimates no moves to come. The
Details line says the same.

### Options for stacking puzzles

A [stacking puzzle](/docs/puzzle-types/stacking/) shows **Find Solutions**
(the fewest rod transfers from the start stacking to the goal) and:

- **Just Count** and **Just Levels**, as above.
- **Solver type**: the **Stacking Solver**, or the **Panex Solver** for rod
  sets with Panex style columns. The board decides which; it can't be
  changed. The Panex Solver searches from both ends on every core, and
  **Pause** saves its search so **Continue** can carry it on, even after
  quitting.

### Memory and disk space

A sliding problem, or a stacking problem solved by the Panex search, can
be solved in one place at a time: its search keeps its files in the cache
folder under the problem's name. If the same problem is being solved in
another ShapeLogic window or by `shapelogic_cli`, **Solve** and **Continue**
do nothing and the status bar says *another solve of this problem is under
way*. Pause that solve or let it finish, then try again. Nothing of
either solve is lost.

How much memory and disk a sliding or stacking search may take is not a
search option of the problem but a setting of the app, in **Settings ▸
Solver** (`Ctrl+,` or `⌘,` on a Mac):

- **Search memory**: the memory sliding and stacking searches may fill.
  Searches running at the same time (several problems solved at once)
  share it equally: each gets a smaller part when another starts, and a
  larger one again when one ends. A stacking search stops at its part (a
  Panex search is saved, and **Continue** carries it on once the others
  have finished); the **Sliding Puzzle Solver** writes the rest to disk,
  so a smaller part only slows it down. **Automatic** is half of the
  computer's memory (the bold tick under the slider); the slider goes up
  in steps of 2 GB to 4 GB less than the computer's memory. Above three
  quarters of it a warning shows under the slider: so much memory can
  make other applications and the operating system slow or unstable, and
  in the worst case make ShapeLogic crash. This replaces the earlier
  **Enable High Memory** option.
- **Sliding disk space**: the disk the **Sliding Puzzle Solver** may fill
  while it runs, and keep for a paused search. **Automatic** is half the
  free space, at most 200 GB. Its files are compressed, which makes them
  about a third smaller. Once the older moves take half of the space, or
  leave too little room for the next move, the solver keeps fewer of them
  and works out the missing ones again at the end. However much you
  allow, it stops while the disk still has room to save the search and to
  work out the next move, which takes several times the disk that move
  ends up taking.
- **Sliding disk limit**: how that disk is held: **Size** (the **Sliding
  disk space** above, in GB), **Share** (**Sliding disk share**: a
  percentage of the disk's size) or **Free space** (**Sliding free space to
  leave**: the search may fill the disk as long as it leaves that much
  free). Either way it stops, saved, before the disk is full.
- **Offload disk limit**, with an offload folder (**Settings ▸ General ▸
  Offload folder**): the same three ways for the disk of the offload
  folder, **Offload disk space**, **Offload disk share** and **Offload free
  space to leave**. **Automatic** lets the older moves fill that disk but
  2 GB or a twentieth of what it had free. Once it is full, the older moves
  stay in the cache folder.
- **Use it when the cache disk is full**, with an offload folder: a
  search keeping only its newest moves whose cache folder's disk has no
  room for its next move moves its older moves to the offload folder
  instead of stopping (only as many as the room lacks, never its newest
  move), and reads them there from then on, so each move takes longer:
  about 1.5 to 2 times over a 1 Gb network share, little more on a fast
  drive. Off, the search stops, saved, and asks **Cache Disk Full** (see
  [When the disk fills](#when-the-disk-fills-free-disk-and-continue)):
  **Keep Going (Slower)** (or **Choose Offload Folder…** when none is set)
  turns this on and continues; **Continue** asks the same.
- **Stacking disk space**: the disk the **Panex Solver** may take for the
  levels it saves. **Automatic** is half the free space, at most 200 GB.
  Less disk never stops the search, but finding the path at the end takes
  longer.

A paused search that cannot be read back is never deleted for it, whichever
solver it is. If a file of a sliding or stacking search is missing or
damaged, or the drive it is on is not there, the solve stays paused and its
message says which file and why. **Continue** tries again (reconnect the
drive first, for example); **Solve** throws the saved search away and
searches from the beginning. A sliding search whose older moves are in the
offload folder (whether it keeps every move or only its newest) waits the
same way while that folder is not connected. A
paused brick solve is kept in the puzzle
file: if its position cannot be restored (it was paused by another version,
say), **Continue** reports that and the solutions found so far stay, and
**Solve** starts the search again.

A sliding search paused in version 1.9 or earlier can be carried on in this
version. Those versions did not compress their files, so the first
**Continue** writes them again compressed before the search goes on. That
is done once; for a search of hundreds of GB it takes a while, and the
[log file](/docs/getting-started/#the-log-file) says how far it is. After that
the search can no longer be carried on in the earlier version.

A disk space larger than the disk has free is held to the free space, less a
little room for everything else, so a search never fills the disk. On a Mac,
the free space includes the space macOS frees when it is needed, as Finder
counts it. When a search stops at one of these limits, its message names the
setting to raise.

Before a sliding search (with **Find Solutions**) or a Panex search begins,
ShapeLogic checks that it can write to its folder in the
[cache folder](/docs/data-storage/#the-cache-folder). If it can't (the cache folder is on
a disk that isn't connected, or you don't have permission to write there),
the solve is paused before it begins and ShapeLogic asks what to do:

- **Choose Folder…** picks another cache folder, as in Settings, then
  carries the solve on there.
- **Try Again** carries the solve on with the cache folder as it is, once
  you have connected the disk, for example.
- **Abort Solve** throws the solve away.

Closing the question leaves the solve paused; **Continue** tries again.

## Run

![The Run section: Solve, Pause, Continue and Abort or Reset, the progress bar, and the counters.](../../../assets/screens/guide/solver-run.png)

| Button | What it does |
|---|---|
| **Solve** | Runs the search from the start. Old results of this problem are removed. |
| **Continue** | Shown in place of Solve while the solve runs or is paused, a paused solve opened from a file and a saved search included. Carries on the paused search. To start over instead, press **Abort**, then **Solve**. |
| **Pause** | Stops the search where it can be carried on. A sliding search keeps the work on its move under way too; in the rare case that more than a minute of it would be lost, Pause first asks whether to pause now or at the end of the move (see [Pause](#pause)). Save the puzzle to keep the paused search in the file. |
| **Abort** | Shown while the solve runs or is paused, a paused solve opened from a file included. Stops at once and throws away everything kept of this problem's solve: its results, the paused state and any saved search. This can't be undone. One exception: during a sliding search carried on by a switch from a paused search that is still kept, it throws away only the new search and leaves the solve paused (see [Options for sliding puzzles](#options-for-sliding-puzzles)). |
| **Reset** | Shown in place of Abort once the solve is over. Throws away this problem's results, so it is unsolved again; **Undo** brings them back. |

### Pause

**Pause** keeps everything a solve has found. An assembly solve stops where
it stands and loses no work; a stacking search saves itself first. A
sliding search keeps every move it has finished in the cache folder, and
beside them the work it has done so far on the move under way: **Continue**
goes on with that move from where the pause left it. Deep in a big search
one move can take an hour or more, and almost none of it is lost. While it
pauses, Activity says "Pausing: saving move 179's work so far, 23.0 GB, for
Continue." Writing that work takes a few seconds (up to about 20 with a
large **Search memory**). Once paused, the Details line says "Move 179's
work so far is kept: 23.0 GB." That work takes disk space in the cache
folder until the move is finished; **View ▸ Manage Cache and Autosave
Files** shows it and can drop it (see [Data Storage
Options](/docs/data-storage/#a-paused-searchs-half-built-move)). If the disk
has no room left for it as the search pauses, the search is saved without
it and the move is searched again at **Continue**.

So Pause pauses at once without asking. It asks first, **Pause Now or at
the End of the Move?**, only in the rare case that pausing now would still
lose more than a minute of work: in a move whose work a pause can't keep,
or while the move's new arrangements are being merged into those already
seen after its expansion (Pause Now then keeps the expansion and does that
merge again at **Continue**). The question says which move the search is
on, how long it has run, what pausing now keeps and loses, and about how
long the move has left (from how far it has got through the move, or
judged from how the moves' times grow; at first that may not be known yet).

- **Pause at End of Move** (the usual default) lets the search go on until
  the move is done, then pauses and saves it: **Continue** goes on from the
  next move, with nothing searched again.
- **Pause Now** pauses at once, keeping what it can; the work it can't keep
  is searched again at **Continue**, and the moves before it are kept. It
  is the default when waiting would take far longer than the work it saves
  (four times as long or more, eight when the time left is only judged from
  the moves' growth).
- **Cancel** (or `Esc`) keeps searching.

While a pause waits, the problems list says **solving, pausing at move
end**, and Activity says "Pausing at the end of move 179: about 24 min left
(1 h 34 min into the move)", counted on each second. Press **Pause** again
to choose: **Pause Now**, **Keep Searching** (the search goes on past the
move's end) or **Keep Waiting**. When the move ends, the solve pauses and a
flash says "Paused at the end of move 179: nothing will be searched again".
If the solve finishes, or its disk fills, first, it ends as it would have.
**File ▸ Save** while a pause waits saves without touching it.

With a minute or less at stake, in the move's last merge, or before the
search has begun its first move, Pause pauses at once without asking.

### Closing with a solve running

Closing the window, quitting, opening another puzzle or starting a new one
while a solve runs always asks first, however little would be lost, before
the question about unsaved changes.

- In the rare case that a sliding search would lose more than a minute of
  work on its move (as for Pause, above), the question is Pause's twin,
  **Close Now or at the End of the Move?** (**Quit …** when quitting), with
  the same numbers and the same default. **Close at End of Move** lets the
  search finish the move, then pauses the solve, saves the search and
  closes the window by itself. **Close Now** pauses at once, as **Pause
  Now** does, and closes. **Cancel** keeps the window open and the solve
  running.
- Otherwise a short question, **A Solve Is Running**, says what closing
  does to each solve: an assembly solve is paused where it stands, and only
  saving the puzzle keeps it; a stacking search is kept in the cache
  folder; a sliding search keeps its finished moves there, and its work so
  far on the move under way ("Closing pauses it on move 179, keeping that
  move's work so far, 23.0 GB, for Continue; the 178 moves before it are
  kept in the cache folder."). **Close** goes on; **Cancel** (the default)
  keeps the window open.

If you then choose **Save** in the unsaved-changes question, the solves are
paused first and the file holds each one where it stopped, so **Continue**
carries it on when you open the file again. After **Close at End of Move**
the search is told at once to pause when its move ends, so the move cannot
end while you answer; **Cancel** there takes that back and the search goes
on.

While a close waits for the end of a move, a banner over the window says
"Closing when move 179 ends: about 24 min left", counted on each second,
with **Close Now** and **Don't Close**. Everything else in the window still
works. Closing the window again asks whether to keep waiting, close now or
not close. **Don't Close** takes the close back and the solves go on; so
does **Keep Searching** after pressing **Pause**. When the move ends, the
answer you gave about saving is carried out and the window closes. If the
save fails, the window stays open, says why, and the solves go on (a move
that was cut short goes on from the work its pause kept).

#### The Saving dialog

Closing or quitting at once (**Close Now**, **Quit Now**, or **Close** in
the short question), and **New**, **Open**, **Open Recent**, **Import** or
dropping a file on the window while a solve runs, first pause the window's
solves, and each sliding search writes its work on the move under way to
disk and saves itself. When that takes more than about 2 seconds, the
window shows **Saving move 179's work to disk** (**Saving the search to
disk** when no move's work is kept, with **Close Now** in place of the
drop), with the time left counted down ("About 0:25
left.", or "Taking longer than estimated."), and goes on by itself once the
work is saved:

- **Continue to Wait** (the default) keeps waiting.
- **Drop This Move and Close Now** (**Quit Now** when quitting) keeps
  nothing of the move under way: the search is saved at its last whole
  move, which **Continue** makes again, and the window goes at once. If you
  chose **Save** in the unsaved-changes question, the button is **Drop
  This Move**, and the window still waits for the save.

If the solves report no progress for 15 seconds, ShapeLogic stops waiting
and closes all the same; the move under way may then be searched again at
**Continue**.

When the computer shuts down or restarts, or you log out, ShapeLogic asks
nothing: each window pauses its solves, shows the Saving dialog while their
work is written, and closes once it is saved. The system decides how long
it waits:

- **macOS** waits for ShapeLogic, but if that takes too long it cancels the
  restart or logout and says ShapeLogic stopped it. The work is then saved
  and ShapeLogic quits; restart again.
- **Windows** shows its own screen saying ShapeLogic is keeping it from
  shutting down, with **Shut Down Anyway**. Wait for ShapeLogic's windows
  to close to keep the move's work.
- **Linux** waits only a few seconds (5 by default), then shuts down.

If the system ends ShapeLogic before the work is saved, the search is
still kept at its last whole move, and **Continue** makes the move under
way again.

A solve is a step of its own in **Edit ▸ Undo** (**Undo Solve P1**), and so
is an **Analyse** of saved solutions (**Undo Take apart P1**). Once the
solve is over or paused, Undo takes out what it found, before the edits you
made before it, and **Redo** brings it back. A solve you pause and carry on
is one step, unless you changed something else in between.

A paused sliding or stacking search is kept in the cache folder, not in
the puzzle file: the file only says where to find it. So when you close
the puzzle with unsaved changes, the question lists the search under
**Searches** and its line says what becomes of it: "the saved file carries
it on from here", or which choice leaves it with nothing to carry it on
("so after Don’t Save nothing carries it on", "after Save nothing carries
it on", or "so Continue begins it again" when either does). A change after
the pause can do that too (a shape moved in the list, a board added, a disc
moved): the line then says whether **Undo** brings the search back. A
search left so stays in the cache folder until you delete it in **View ▸
Manage Cache and Autosave Files** (see [Data Storage
Options](/docs/data-storage/)); the line's tooltip names its folders. A
solve that is still running is listed as running, with what the saved file
holds of it ("Saved as of move 179; what it finds after that is not in the
file."): **Save** writes it again, and the solve goes on (see [Saving during
a solve](#saving-during-a-solve)).

Below the buttons:

- the **progress bar** and its percentage;
- **Activity**: the solver's state: Ready to Solve, Search active
  (with the name of the solver), Pausing the search, Search paused,
  Search finished;
- **Moves** (sliding and stacking puzzles): the moves of the problem's
  solution, the fewest there are. These puzzles have one solution at
  most;
- **Assemblies**: how many assemblies have been found;
- **Solutions**: how many of them could be taken apart (with the
  disassembly check);
- **Details**: how much the search has gone through. While it runs:
  what it is working on and the search steps scanned. Before the search
  begins the solver prepares it, and on a large board this can take
  minutes per piece: *Prepare piece N of M* counts the placements found
  so far, and *Optimize* (which removes placements that can't be part of
  any assembly) first sweeps the cells, then goes over the placements in
  passes. Each shows how much it has checked of how much, the placements
  removed and left, and, once it can tell, about how long is left in
  that sweep or pass. Optimize goes round again as long as its last pass
  removed something, so the time left is for the pass under way, not the
  whole step. For a sliding
  puzzle how many moves deep it is (from the start and from the goal
  together, when it searches from both) and how many arrangements it has
  scanned. For a stacking puzzle, the states (stackings) scanned and the
  search depth: how many moves deep it searched from each end, about
  half the solution's moves. While a sliding or stacking search pauses,
  the line stays and says what keeps it from stopping at once: a sliding
  search saves its work so far on the move under way (*Pausing: saving
  move 179's work so far, 23.0 GB, for Continue.*), or cuts the move short
  where that work can't be kept (*searched again at Continue*), or, in its
  last merge, finishes it; then it writes its levels to disk so that
  Continue can carry it on (how much of how much is written); this can
  take minutes once the search is large. Afterwards, the totals
  of every run of the solve. These are saved with the problem in the
  puzzle file, as are the counts and the time used, so they show again
  when the file is opened and the problem chosen;
- **Time used** and an estimate of the **Time left** ("unknown" until the
  solver can tell). Time used counts every run of the solve: Continue
  carries on from the time already used, also after quitting or loading
  a paused solver state.

If a solve fails, the reason appears under the counters.

## Sort by

![Sort by: the order the solver keeps the solutions in.](../../../assets/screens/guide/solver-sort.png)

The order the solver keeps the solutions in, as it finds them:

- **Unsorted**: the order they are found.
- **Moves for complete disassembly**: the most moves to take the whole
  puzzle apart first. This is the default.
- **Level**: by [level](/docs/solve-notation/#levels), the highest first.
- **Rotations**: by the number of rotation moves, the most first.

The last three need the disassembly check, and say **(needs disassembly)**
without it. With a **Limit** set, the sort decides which solutions are kept:
the limit keeps the hardest ones found, the ones at the top of the order. You can also sort the list
afterwards by clicking its column headers.

## Step-by-step explorer

![The step-by-step explorer: Prepare, Placements, Movements and Step.](../../../assets/screens/guide/solver-explorer.png)

These advanced tools let you look inside a search. They open a drawer below
the 3D view; `Esc` closes it.

- **Placements** browses every position each piece can take in the result.
  Pick a piece, then step or drag through its placements.
- **Movements** browses the disassembly search of the solution shown:
  position by position, which moves are possible. You can analyse a node,
  try your own move, go back to the parent, and prune the tree.
- **Step** advances the assembler by 1, 10, 100 or 1000 steps, or takes it
  back to its start.
- **Debug statistics…** shows the solve's statistics as it runs: how much
  time went into assembling, sliding moves and rotation moves, and where the
  time is going.

## Solutions

![The Solutions card: the List view, the disassembly player, Manage solutions and Export to STL, and the piece display.](../../../assets/screens/guide/solutions-card.png)

### List and Slider

**List** shows every solution in a table:

| Column | Meaning |
|---|---|
| **#** | The assembly number: the order the search found it. |
| **Level** | The disassembly level, such as `4.9.3`. See [Solve Notation](/docs/solve-notation/). |
| **Moves** | The total moves to take the puzzle apart, with a bar. With rotations, `9+3R` means 9 slides and 3 rotations. |
| **Pcs** | The number of pieces the assembly uses. |
| **DA** | The disassembly status: ✓ stored, ◐ level only (moves not stored), × can't be taken apart, · not checked. |

Click a column header to sort by it, click again to reverse, and a third time
to go back to the saved order. `↑` and `↓` move between solutions.

**Slider** shows one solution at a time, with its numbers in boxes. Drag the
slider or use the arrows to move between solutions.

![The Slider view: one solution with its assembly number, level, moves, pieces, disassembly status and position.](../../../assets/screens/guide/solutions-slider.png)

### Disassembly player

![The disassembly player: to the start, one move back, play, one move forward, to the end, the speed and the seek bar.](../../../assets/screens/guide/solutions-player.png)

The player animates the selected solution coming apart. The buttons go to
the assembled position, one move back, play or pause, one move forward, and
to fully apart. The menu on the right sets the speed, and the bar below
jumps to any point. Keys: `Space` plays or pauses, `←` and `→` step one move,
`Shift+←` and `Shift+→` jump to assembled or fully apart.

A solution without stored moves shows **Analyse disassembly** instead, to
work its moves out.

The player is shown only after a solve with **Assemble and Disassemble**
selected. After an **Assemble Only** solve it is hidden, until **Manage
solutions** works out a solution's disassembly.

### Manage solutions

![The Manage solutions menu.](../../../assets/screens/guide/solutions-manage.png)

**Remove assemblies**

- **This solution only**: removes the selected solution.
- **All before this one** / **All after this one**: removes every solution
  listed before or after the selected one.
- **All without a disassembly**: removes every solution that has no stored
  disassembly.
- **Remove swaps of 2 similar pieces**: removes every solution that is
  another solution with one piece moved or two similar pieces swapped,
  keeping the first of each such group.
- **Remove swaps of 2 or 3 similar pieces**: the same, also counting three
  similar pieces rearranged.
- **All solutions**: removes all the solutions of this problem.

**Disassemblies**

- **Delete the disassembly of this solution**: throws away its moves, keeping
  the solution and its level.
- **Delete all disassemblies**: the same for every solution.
- **Analyse this assembly's disassembly**: works out how the selected
  assembly comes apart, and keeps the moves.
- **Analyse the disassembly of every assembly**: works them all out again.
- **Analyse only the missing disassemblies**: only for solutions that have
  none stored.

An analysis shows its progress above the menu, with a **Stop** button. The
analysis uses **Check Rotations** and the **Solver type** as they are set.

**Export to STL** writes each piece the selected solution uses as its own STL
file, for 3D printing. See [Exports](/docs/exports/#export-solution-pieces-to-stl).

#### Removing swaps of similar pieces

A solve keeps two solutions as different when two pieces of the same size
trade places, though the layout looks the same to you. Take a square
dissection with 43 solutions where, in solutions 2 and 3, two pieces of
width 25 stacked in a column have swapped places, and everything else lies
where it was. **Remove swaps of 2 similar pieces** finds every such
solution and keeps one of each group.

Two solutions are counted as the same when every piece but at most two (or
three, with the second item) lies on exactly the same cells in both. The
pieces that differ can have notches that move or shift a cell sideways: what
counts is that all the other pieces are where they were. Solutions are also
compared turned or mirrored, as far as the solve drops turned and mirrored
copies (see [Keep Mirror Solutions](#keep-mirror-solutions) and
[Keep Rotated Solutions](#keep-rotated-solutions)). Similar solutions join
up through each other, so a group can hold two solutions that differ in
more pieces. A solution that leaves a piece out is never the same as one
that places it, and a solution that no longer fits its pieces (they were
edited after the solve) always stays.

Choosing either item marks the rows that would go in the list and asks
first. For the square dissection with the first item:

> **Remove 32 solutions?** 43 solutions form 11 groups of solutions that
> differ only by a swap of 2 similar pieces. The first solution of each
> group in the list stays. Undo (Ctrl+Z) brings them back.

Open **Details** to see why each one goes, by the numbers the list shows:

- `#3: #2 with 24 x 25 and 20 x 25 swapped`: solution 3 is solution 2 with
  those two pieces (by shape name, or label) traded.
- `#34: #1 mirrored, with 17 x 20 and 20 x 25 swapped`: solution 1 seen in
  a mirror, then two pieces swapped.
- `#5: #1 with 22 x 24, 24 x 25 and 22 x 25 rearranged`: three pieces
  shuffled, with **Remove swaps of 2 or 3 similar pieces** only (it leaves 8
  of the 43).

A solution that is another one turned, with no piece changed, reads
`#k: #j turned`. A long list shows the first 500 lines and counts the rest.

**Remove** deletes them as one undo step; **Cancel** clears the marks. When
there is nothing to remove, "No swapped solutions" flashes. The first
solution of each group **in the list's current order** stays, so sort the
list first (by level or moves, say) to keep the hardest or easiest of each
group. Only the saved list changes: the problem's counts of assemblies and
solutions stay as the solve found them, as with the other Remove items. A
very long list is compared in the background, its progress and **Cancel**
shown above the menu. You can go on working meanwhile: the question comes
when the comparison has ended, once any other open question is answered
and the Solver tab shows the list again. If you changed the puzzle or
sorted the list while it was compared, nothing is removed and a message
says so; choose the item again.

Both items are shown for brick puzzles only (Tilted Square trays
included), not for sliding and stacking puzzles, whose solutions are
moves, not layouts. The [command line](/docs/command-line/#--swaps-remove-swaps-of-similar-pieces)
does the same for a saved file with `--swaps`.

### Piece display

![The piece chips of the Piece display section.](../../../assets/screens/guide/solutions-pieces.png)

One chip per piece of the solution, showing its label and, if the shape has
a name, the name after it (`S2 - my_label`). Click a chip (or press `Space`
or `Enter` on it) to cycle the piece through **solid**, **wireframe** and
**hidden**, so you can see the pieces inside. **Show all** puts every piece
back to solid. **Compact** shows the labels alone (`S2`); the button then
reads **Full**, which brings the names back. ShapeLogic remembers the
choice.
