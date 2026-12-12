---
title: Data Storage Options
description: "Where the solver keeps its data on disk: the cache folder, an offload folder on another disk, how sliding and stacking searches keep their disk use down, the window that manages the cache and autosave files, and the backups of your puzzle files."
---

Most puzzles need no disk at all: a brick solve keeps everything in memory,
and a paused one is saved in the puzzle file. A sliding search, or a
stacking search solved by the Panex Solver, is different. It visits every
arrangement of the pieces it can reach, move by move, and a large puzzle
has billions of them, far more than fit in memory. Those searches write
to disk, and on a long search the disk is what decides how far it gets.

This page covers where that data goes (the **cache folder**, and an
**offload folder** on another disk), how the searches keep the disk they
use down, and how to see and delete what they have left behind. It ends
with the [backups of your puzzle files](#save-backups) that ShapeLogic
keeps each time it saves one. How much
memory and disk a search may take is set in **Settings ▸ Solver**: see
[Memory and disk space](/docs/solver-tab/#memory-and-disk-space).

## Using less disk

For some puzzle types the solver can cut the disk a search needs
drastically, by keeping less of it on disk without changing the answer.
Most of these work without being asked for; the largest, keeping only the
newest moves, is offered when the disk fills.

- **Only the newest moves until the two ends meet.** When a sliding
  search's disk fills, the Solver's **Cache Disk Full** offers **Free Disk
  and Continue**: from there on the search keeps only its newest few moves
  at each end on disk (it searches from the start and from the goal at
  once), not every move it has made. **Keep only the newest moves from the
  first move** (**Settings ▸ Solver**) does so from the start, for a search
  known beforehand to be very long. When the two ends meet in the middle,
  it finds the path as two much smaller searches: from the start to where
  they met, and from there to the goal. On a long search this takes about a
  sixth of the disk, so the search gets some 30 moves deeper on the same
  disk, and the solution has the same number of moves. The price: a search
  that keeps only its newest moves can't prove that a start has no
  solution. See [When the disk fills](/docs/solver-tab/#when-the-disk-fills-free-disk-and-continue)
  and [Which search to use](/docs/puzzle-types/sliding/#which-search-to-use).
- **Fewer older moves, worked out again.** A sliding search that keeps
  every move keeps them to trace the solution back at the end.
  Once those older moves take half of its disk space, or leave too little
  room for the next move, it keeps fewer of them and works out the missing
  ones again at the end, which takes longer but needs less disk.
- **Smaller arrangements.** On a board made of a grid's cells, with blocks
  that fill whole cells and small pieces that sit in one cell each, a search
  with **Allow Nested Slides** and optimized paths numbers each arrangement
  in 64 bits: half the memory and smaller files. The **Relaxed** search
  type also lets a small piece alone in a cell be anywhere in it (the
  *relaxed puzzle*), so there are fewer arrangements to keep at all; unlike
  the rest of this list it may cost a few moves.
- **Compressed files.** Every file a sliding search writes is compressed,
  about a third smaller.
- **A move in passes.** When the disk is short, a sliding search makes its
  next move in several passes instead of stopping: slower, the same moves.
- **Levels worked out again (stacking).** The Panex Solver saves the levels
  of its search within **Stacking disk space**. Less disk never stops the
  search; finding the path at the end only takes longer.
- **Another disk.** An [offload folder](#the-offload-folder) on a NAS or an
  external drive takes the older moves of a sliding search, so the cache
  folder's disk keeps its room for the moves the search is working on.

## The cache folder

**Settings ▸ General ▸ Cache folder** (`Ctrl+,`, or `⌘,` on a Mac) says
where the solver keeps its cache data, which can take a lot of disk space: what a sliding search
writes to disk once it outgrows its memory, and the saved sliding and
stacking searches that **Continue** carries on, in a `sliding` and a
`panex` folder. By default they are in ShapeLogic's folder in your system's
application data folder:

| System | Default cache folder |
|---|---|
| macOS | `~/Library/Application Support/ShapeLogic` |
| Windows | `%LOCALAPPDATA%\ShapeLogic` |
| Linux | `$XDG_DATA_HOME/shapelogic`, or `~/.local/share/shapelogic` |

- **Choose Folder…** picks another folder, on a larger disk for example.
  ShapeLogic makes a `ShapeLogic` folder inside it, with a `sliding` and a
  `panex` folder, and checks at once that it can write there. If it
  can't (you don't have permission to write in that folder), it says so and
  keeps the cache folder it was using.
- If the cache folder in use holds data, ShapeLogic says what it found (for
  example "2 saved sliding searches (1.2 GB)") and asks whether to **Move
  Data** to the new folder or **Delete and Start Clean**.
- **Use Default** goes back to the default folder, asking the same question.
- The cache folder can't be changed while a solve is running: pause or stop
  it first. **Reset section** and **Restore all defaults** leave it as it is.
- Under the folder in use it says how much the sliding searches take there,
  and how much the disk has free.

## The offload folder

**Settings ▸ General ▸ Offload folder**, under the cache folder, picks a folder on another disk (a NAS or an
external drive) for the older moves of the sliding searches, so that the
cache folder's disk keeps its room for the moves a search is working on.
A search that keeps every move moves there the moves
it keeps only to trace its solution back, once they are 4 moves old: each is
copied, checked, and then deleted from the cache folder. What the search
compares against stays in the cache folder, so a network is fast enough: a
1 Gb network carries many times what a long search writes. When the cache
folder's disk is short of room, the search waits for the moves to catch up
instead of stopping. At the end the solution is traced back through the
moves there, which takes a few minutes over a network.

A search that keeps only its newest moves (after **Free Disk and
Continue**, or with **Keep only the newest moves from the first move**)
reads them all at every move, so none goes there while the cache folder's
disk has room. When that disk has no room for the next move, the search
stops, saved, and the Solver's **Cache Disk Full** offers **Keep Going
(Slower)**: the older of those moves go there and are read there, and the
search goes on, slower (about 1.5 to 2 times over a 1 Gb network share,
little slower on a fast drive). **Use it when the cache disk is full**
(**Settings ▸ Solver**, shown once an offload folder is set) does so
without asking.

- **Choose Folder…** makes a `ShapeLogic` folder in the folder you choose
  and checks at once that it can write there. A folder inside the cache
  folder is refused.
- **Turn Off** sends no more moves there. What it holds stays: a paused
  search remembers where each of its moves is, and **Continue** reads them
  there.
- The row says how much the moved moves take and how much that disk has
  free, or that the folder is not connected. A paused search with moves
  there waits, kept, until it is connected again; **Continue** then carries
  it on.
- How much it may take is set under **Solver ▸ Disk space**. **View ▸
  Manage Cache and Autosave Files** lists what it holds with the search it
  belongs to, and deletes them together.
- If the chosen folder can't be written when ShapeLogic starts (a disk that
  is not connected), ShapeLogic goes back to the default folder and tells
  you.
- The [command line tool](/docs/command-line/) keeps its own folders, set
  by its environment variables.

## Managing the cache and autosave files

**View ▸ Manage Cache and Autosave Files…** lists what solves, pauses, the
crash recovery journal and crashes have left on the disk, by name rather
than by file name: "Paused sliding solve of Block 15.xmpuzzle, Main", say,
or "Crash recovery copy of Untitled". Each item can be several files: the
saved searches of all the starts of one sliding problem are one item.

Every item says what state it is in, in a label beside its size:
**Paused** (Continue carries it on), **Not saved** (left by a crash),
**Being switched**, **Being deleted** (a delete cut short: the next start
finishes it), **Crash recovery**, **Leftover** and so on.

Select an item to see below the list what it is, the disk space it takes,
the puzzle file and problem it belongs to, when it was made and last
written, and every file it is, by its full path. **Delete…** removes it
from the disk after asking. A paused solve whose search you delete is no
longer paused: the Solver tab says **Search aborted. Previous search
progress was deleted.**, and **Solve** searches again from the beginning.
**Refresh** lists the files again.

### A search that is running

A sliding or stacking solve's search is in the list as soon as you press
**Solve**, at the top, labeled **Solving now** in the accent color with a
turning mark, in any ShapeLogic window: "in another window" when another
window runs it. Until the search writes its first file the line says
**Starting** (or **No files yet** while a small search is held in memory).
While the window is open its size and "written now" or "written 5 s ago"
follow the search every few seconds, with "growing" while it grows; the
details say the move under way ("Move 179, 42% expanded") and the time
used. The selection and the details you are reading stay where they are.

- **Show Solve** shows that solve on the Solver tab of the window running
  it.
- **Abort and Delete…** asks first (**Cancel** is the default), then
  aborts that solve, waits for it to stop and deletes its files. Its moves
  so far are lost. Other solves, in that window or others, go on. A solve
  that doesn't stop within 10 seconds keeps its files for now: the abort
  goes on and deletes its search as it ends, and the window says so. If
  the solve has paused or been continued since the list showed it, nothing
  is aborted or deleted, and the window says that too.

A solve carried on from a saved search by a switch (**Use Less Disk**,
**Continue as Relaxed**) keeps that saved search until its new search has
made its first moves. The saved search is a line of its own right below the
solve, **Kept** or **Deleted soon**, "held by" the solve: it can't be
deleted while the solve runs. **Abort and Delete…** of the solve deletes
only the search the switch made, and the solve stays paused on the saved
search, as **Abort** on the Solver tab leaves it: **Continue** carries it on.

When a solve ends while the window is open, the line below the list says
so ("The solve of … paused: its search is kept, and Continue carries it
on"), and the item becomes the paused search, or goes. Items no running
solve uses can be deleted while solves run: before anything is deleted,
ShapeLogic asks every window which files its running solves use. While a
window that was closed is still pausing its solves, their searches are
labeled **Being paused**, and searches can't be deleted for a moment.

A window closed at once, a quit, **New** or **Open** while a sliding solve
runs pauses the solve first, and the search writes its work so far on the
move under way into its folder here. When that takes more than about 2
seconds, the window shows **Saving move 179's work to disk** until it is
done, with **Continue to Wait** and **Drop This Move and Close Now**; when
the computer shuts down or you log out, the system decides how long it may
take (see [The Saving dialog](/docs/solver-tab/#the-saving-dialog)).

For a paused sliding or stacking solve, **Open**, beside **Delete…**, opens
its puzzle file in this window (asking about unsaved changes first) and
shows its problem on the Solver tab, ready to **Continue**. The window that
names these files as the app starts opens this same list, so **Open** is
there too. If the puzzle file has been moved, renamed or deleted, ShapeLogic
says where it was and asks:

- **Update File Location…** lets you find the file where it is now and opens
  it. The search is found by the puzzle's problem, not by the file's name,
  so from then on it's listed under the file's new place.
- **Delete Search** deletes the search's files from the disk.
- **Cancel** leaves both as they are.

ShapeLogic records which puzzle a search belongs to when the search is
saved. Searches saved by an earlier version, or by a puzzle never opened
since, show "puzzle not known" until you open that puzzle again.

Some items can't be carried on: a search that never saved because the app
or the computer stopped during the solve ("Unfinished sliding search"), one
of those left by ShapeLogic 1.5 or earlier ("Unfinished sliding search from
version 1.5 or earlier"), and an import of a paused solve that stopped part
way. Anything else in the search folders is "Other files". ShapeLogic
deletes the leftovers of older versions, the cut-short imports and the
other files by itself at a start once nothing has changed them for a week.
A saved search is never deleted by its age.

On a Mac, a drive that can't keep a file's attributes (a USB drive formatted
FAT or exFAT, or a network drive) gets a small `._` file beside each file
written there. These are macOS's, not ShapeLogic's, and they come along when
a search moves back from such a drive. They are never listed here: each one
is deleted with the search it belongs to, and one whose file is gone is
deleted at the next start.

When ShapeLogic starts and finds items here (apart from a crash recovery
copy, which it offers to reopen first), it lists them with their sizes.
**Manage Files…** opens this window, **Delete All…** deletes them all after
asking, and **Ignore** leaves them as they are; they are listed again at the
next start.

### A paused search's half-built move

A sliding search paused partway through a move keeps the work it had done
on that move beside the search, so that **Continue** goes on with it
instead of making the move again. Select the search: under its size, the
details show **Half-built move**, "Move 179's work so far, kept by its
pause: 23 GB of it", which is part of that size. **Drop Half-Built Move**
asks first (**Drop the Half-Built Move?**), then deletes that work to free
its disk space: the search stays paused, and **Continue** makes that move
again from its start. Nothing is dropped while the solve runs. **Continue**
offers the same when the disk has no room to finish the move (see [When the
disk fills](/docs/solver-tab/#when-the-disk-fills-free-disk-and-continue)).

## Save backups

Each time ShapeLogic writes a puzzle file (**Save**, **Save As**, or a
file it fixed and saved as it opened), it keeps a copy of what it wrote in
its application data folder, with a note of what changed at that save.
Before it first saves over a file it has no copy of (a BurrTools file, say,
or one changed by another program), it keeps the file as it was, too.
Backups are deleted 90 days after they were made.

If a backup can't be kept (the disk is full, or the application data
folder can't be written), the status line says so after the save. The first
save over a BurrTools file or one from a newer version of ShapeLogic isn't
made without its original kept: ShapeLogic asks **Save without a backup?**
first, and says why. **Save Anyway** saves over the file with no copy of
it; **Cancel** leaves it as it is.

**View ▸ Manage Save Files…** lists them: each puzzle file, the one saved
last first, with its backups below it, the newest first. The arrow beside
a file's name folds its backups away, leaving their count and size below
the name; holding the pointer over the name shows its full path. Each backup says
when and why it was kept, the version of ShapeLogic that wrote it, its size
and the first line of what changed. The newest one ends **(Current
Version)** when it is the same as the file on the disk; it doesn't when the
file has been changed outside ShapeLogic since. The total disk space they
take is above the list.

![The Save files window: two puzzle files with their backups, the newest first, the newest of the file still there marked as its current version, one file no longer there with its name in gray and its backups folded away; below the list the selected backup's details, what changed at that save, and its buttons.](../../../assets/screens/guide/save-files-dialog.png)

Select a backup to see below the list why it was kept, the full path of its
puzzle file, and everything that changed at that save. Then:

- **Restore** opens the backup in this window as the puzzle file, with the
  unsaved mark (●) beside its name. If this window has unsaved changes,
  ShapeLogic asks about them first, as **Open** does. When they are changes
  to the same file, it offers **Save As…** instead of **Save**, so they are
  kept in a new file and the file itself is left alone. Nothing is written
  until you save: **Save** then writes the backup over the file, and keeps
  a backup of what the file was, so a restore can be undone the same way.
- **Open as Copy** opens the backup in a new window as an untitled puzzle,
  named after the file and the time of the backup. Use **Save As** to keep
  it under a name of its own.
- **Delete…** deletes the backup after asking, and **Delete All Backups of
  This File…** deletes all of the file's backups. The puzzle file itself is
  never touched.
- **Refresh** lists the backups again.

A puzzle file that has been moved, renamed or deleted keeps its backups:
its name shows in gray, and its backups can be opened as a copy but not
restored.

A backup is never saved over. Opening one from its folder (**File ▸
Open**, a double-click in the file manager, a drop on the window) opens an
untitled copy of it, as **Open as Copy** does.

