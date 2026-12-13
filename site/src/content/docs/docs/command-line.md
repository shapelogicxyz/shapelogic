---
title: Command line tool
description: "shapelogic_cli: solve puzzle files from a terminal or a script, every option explained with examples."
---

`shapelogic_cli` solves ShapeLogic and BurrTools puzzle files without the
app's window. It runs the same solvers as the app, so it gives the same
answers. Use it to:

- solve puzzles in scripts and batch jobs, or on a server with no display;
- get a machine-readable result (`--json`) for your own tools;
- solve a file and save the solutions back into it (`--save`), as the app's
  **Solve** does;
- run long sliding and Panex searches that can be stopped and carried on;
- print text drawings of assemblies and disassembly steps.

It is the successor of BurrTools' `burrTxt` and `burrTxt2`. The options and
the printed text follow `burrTxt`, and `burrTxt2`'s options are available
under [`--save`](#--save-solve-and-write-the-solved-file).

**Contents**

- [Getting the tool](#getting-the-tool)
- [Quick start](#quick-start)
- [Usage](#usage)
- [Options at a glance](#options-at-a-glance)
- [Solving](#solving)
  - [What a solve does](#what-a-solve-does) · [Output](#output) · [The level text](#the-level-text)
  - [`-d`](#-d-solve-completely) · [`-q`](#-q-quiet) · [`-s`](#-s-print-the-assemblies) · [`-p`](#-p-print-the-moves) · [`-n`](#-n-no-newline) · [`-o`](#-o-choose-the-problem) · [`-r`](#-r-reduce-the-placements) · [`-t`](#-t-threads) · [`--progress`](#--progress)
- [Brick puzzles](#brick-puzzles-1): [`--solver`](#--solver-complete-or-fast) · [`-R`](#-r-rotations) · [`-C`](#-c-strict-colors) · [`--flip`](#--flip-tilted-square-pieces-turned-over-or-not)
- [Sliding puzzles](#sliding-puzzles-1): [`--solver`](#--solver-one-solver) · [`--nested-slides`, `--partial-nested`](#--nested-slides-and---partial-nested) · [`--vertical-moves`](#--vertical-moves) · [`--optimized-paths`](#--optimized-paths) · [`--any-orientation`, `--mirrored-orientations`](#--any-orientation-and---mirrored-orientations) · [`--high-memory`](#--high-memory)
- [Stacking puzzles](#stacking-puzzles-1): [`--solver`](#--solver-stacking-or-panex) · [Long Panex searches](#long-panex-searches-stop-and-carry-on)
- [`--json`: machine-readable output](#--json-machine-readable-output)
- [`--save`: solve and write the solved file](#--save-solve-and-write-the-solved-file)
- [`-x`: take the saved solutions apart again](#-x-take-the-saved-solutions-apart-again)
- [`-a`: read information from the file](#-a-read-information-from-the-file)
- [Reading the drawings](#reading-the-drawings)
- [Exit codes](#exit-codes)
- [Environment variables](#environment-variables)
- [Benchmark and comparison switches](#benchmark-and-comparison-switches)
- [Recipes](#recipes)
- [Coming from BurrTools](#coming-from-burrtools)

## Getting the tool

`shapelogic_cli` ships inside the app, next to the solver engine. You don't
download it separately.

**macOS.** Choose **ShapeLogic ▸ Install Command Line Tool…**, then
**Install**. This makes `/usr/local/bin/shapelogic_cli` a link to the copy
inside the app. macOS asks for your password because that folder belongs to
the system. Open a new terminal window and run:

```sh
shapelogic_cli --version
```

The link follows the app when it is updated in place. The same dialog has a
**Remove** button to delete the link again. Without installing, you can run it
by its full path:

```sh
/Applications/ShapeLogic.app/Contents/Resources/shapelogic_cli --version
```

**Windows and Linux.** Choose **Help ▸ Command Line Tool…**. The dialog
shows the full path of the tool on your computer. Installing it into the
command path from the app is not available on these systems yet, so run it by
that path, or add its folder to your `PATH` yourself. On Windows the file is
`shapelogic_cli.exe`.

## Quick start

```sh
# Find the assemblies and check which ones can be taken apart
shapelogic_cli -d CubeInCage.xmpuzzle

# The same, printing only the summary line
shapelogic_cli -dq CubeInCage.xmpuzzle

# One line of JSON for scripts
shapelogic_cli --json CubeInCage.xmpuzzle

# Solve and write the solutions into a new file, as the app's Solve does
shapelogic_cli -d --save CubeInCage-solved.xmpuzzle CubeInCage.xmpuzzle
```

With the example puzzle from [Getting started](/docs/getting-started/), the
second command prints:

```text
using assembler 1
96 assemblies and 1 solutions found with 2475 iterations in 0.005 seconds
```

## Usage

```text
shapelogic_cli [options] file [options]
```

- **One file per run.** Options may come before or after it. Giving two file
  names is an error.
- **Short options combine.** `-dq` is the same as `-d -q`, and `-dRq` the same
  as `-d -R -q`. The two short options that take a value, `-o` and `-a`, must
  be given on their own: `-o 2`, not `-do 2`.
- **Option values** are the next argument: `-t 4`, `--solver panex`,
  `--save out.xmpuzzle`.
- **The puzzle type comes from the file.** A file is a brick, sliding or
  stacking puzzle (see [Puzzle types](/docs/puzzle-types/)). It decides which
  solvers and options apply. *Brick* here covers every grid that is assembled
  and taken apart: cubes, triangular prisms, spheres, rhombic,
  tetrahedra-octahedra, hexagonal prisms and cairo prisms. Options that don't apply to the file's type are refused
  with a message, not ignored.

The tool has six modes. Which one runs depends on the options:

| Mode | Chosen by | What it does |
|---|---|---|
| [Solve](#solving) | the default | Assembles the puzzle, optionally takes each assembly apart (`-d`), and prints the results. The file is not changed. |
| [Solve and save](#--save-solve-and-write-the-solved-file) | `--save FILE` | Solves as the app does, keeps the best solutions, and writes the solved puzzle to `FILE`. |
| [Retake](#-x-take-the-saved-solutions-apart-again) | `-x` | Takes apart again the solutions already saved in the file. |
| [Ask](#-a-read-information-from-the-file) | `-a s0`, `-a s1`, `-a c` | Prints the saved solutions or the comment, without solving. |
| [Merge](#--merge-merge-two-puzzle-files) | `--merge B` | Lists what differs between the file and `B`, and with `--out` writes the two merged into a new file. Nothing is solved. |
| [Swaps](#--swaps-remove-swaps-of-similar-pieces) | `--swaps 2` or `--swaps 3` | Lists the saved solutions that are another one with one piece moved or 2 similar pieces swapped (with 3, or 3 rearranged), and with `--out` writes the file without them. Nothing is solved. |

## Options at a glance

### For every puzzle type

| Option | Meaning |
|---|---|
| `-d` | Solve completely: take apart (brick), find the slide path (sliding) or the rod transfers (stacking). Only what solves is printed. |
| `-q` | Quiet: print only the statistics. |
| `-p` | Print the moves of each solution as drawings (brick, sliding) or a list of transfers (stacking). |
| `-s` | Print each assembly as a drawing. |
| `-n` | No newline after the summary line. |
| `-o n` | Solve problem `n` of the file, counting from 0. The default is 0. |
| `-o all` | Solve every problem in the file. |
| `-x` | Take the file's saved solutions apart again, instead of solving. |
| `-a s0` | Print the saved solutions: the pieces each one uses. |
| `-a s1` | Print the saved solutions with a drawing of each assembly. |
| `-a c` | Print the file's comment. |
| `--solver TYPE` | Choose the solver. The choices depend on the puzzle type. |
| `-t n` | Use `n` worker threads. `0`, the default, uses every core. |
| `--json` | Print one JSON object with the result. Implies `-d -q -r`. |
| `--progress` | Print a progress line to stderr once a second. |
| `--save FILE` | Solve as the app does and write the solved puzzle to `FILE`. |
| `--merge B` | Merge the puzzle file `B` into the file: the list of differences, and with `--out C` the merged puzzle written to `C`. |
| `--swaps 2\|3` | A brick puzzle's saved solutions that are swaps of 2 (or 2 or 3) similar pieces: the groups and why each one goes, and with `--out C` the file written to `C` without them. |
| `--problem n` | With `--swaps`: the problem whose solutions are compared, counting from 0. The default is 0. |
| `-h`, `--help [TYPE]` | Show the help; with `brick`, `sliding` or `stacking`, also that type's options. |
| `--version` | Print the version. |

### Brick puzzles

| Option | Meaning |
|---|---|
| `-r` | Reduce the placements before solving. |
| `-R` | Also try 90° piece rotations when taking apart. Implies `-d`. |
| `-C` | Strict color rules: a colored cell fits only a result cell of the same color. |
| `--solver` | `"Complete (ShapeLogic)"` (default, also `classic`) or `"Fast (Crowell)"` (also `crowell`). |
| `--flip on\|off` | A Tilted Square puzzle: whether the pieces may be turned over. Without it, each problem's own setting. |

### Sliding puzzles

| Option | Meaning |
|---|---|
| `-r` | Reduce the placements before finding the start layouts. |
| `--nested-slides` | A piece carries the pieces nested inside its outline. |
| `--partial-nested` | Also carry pieces only partly inside. Implies `--nested-slides`. |
| `--vertical-moves` | On a tray more than one layer deep, pieces may also move up and down. |
| `--optimized-paths` | On a board of blocks that fits a grid, pieces stop only on that grid: a much smaller search that may miss the fewest moves. |
| `--any-orientation` | A piece with no start and no goal may be placed in any quarter turn. |
| `--mirrored-orientations` | Those pieces may also be placed mirrored. Implies `--any-orientation`. |
| `--high-memory` | Keep up to half the computer's memory of arrangements in memory instead of about 2 GB. |
| `--solver` | `"Sliding Puzzle Solver"` (`sliding`), the only one, so it never needs to be given. |
| `--restart` | Throw away the saved searches of this problem's starts and start over. |
| `--slide-efficiency` | The earlier Efficiency mode, kept for scripts: the search type Relaxed keeping only its newest moves from the first move (the app's **Relaxed puzzle** with **Keep only the newest moves from the first move**). With `--nested-slides` and `--optimized-paths`, the same as `--slide-window 3 --slide-ranked --slide-relaxed`, its levels made in as many parts as the disk needs as every search's are (a `--slide-window` or `--slide-parts` given as well is kept). Without nested slides or a grid it changes nothing. With `--slide-window-from-saved`, a search saved without it is carried on in the mode, as the relaxed puzzle's search where the board has one. See [A window of levels](#a-window-of-levels) and [A full search carried on as the relaxed puzzle's](#a-full-search-carried-on-as-the-relaxed-puzzles). |
| `--slide-drop-half-built` | Carrying a saved search on: delete the work a second Ctrl-C kept of the move it cut short (its half-built move) first, and make that move again from its start. Made again, it may be made in more passes and fit where going on from that work does not; a search that stops for the disk before such a move says when this makes the room. Not with `--restart` or `--slide-carry-check`. |
| `--slide-max-depth N` | Stop the search before it goes past `N` moves (both ends together), saved, so that test runs end at the same depth. A larger `N`, or none, carries it on. |
| `--slide-window N` | A search from both ends keeps only its newest `N` levels at each end (2 or more, and 3 or more with `--nested-slides` unless `--slide-max-depth` is given; 0, the default, keeps every level): far less disk. The path is made of two halves that join where the ends meet. See [A window of levels](#a-window-of-levels). |
| `--slide-window-from-saved` | With `--slide-window N` or `--slide-efficiency`: carry on a search saved without the window (from both ends, with `--nested-slides`) with the window, from the depth it reached. The saved search is left as it is through the switch, and the search made from it deletes it once it no longer needs it (`--slide-keep-saved` keeps it). With `--slide-relaxed` or `--slide-efficiency`, on a board that has the relaxed puzzle, it is carried on as the relaxed puzzle's search. See [A window of levels](#a-window-of-levels). |
| `--slide-carry-check` | With `--slide-window N` or `--slide-efficiency`, in place of `--slide-window-from-saved`: say what that would make of each start's saved search, and search and write nothing. Implies `-d`. See [A full search carried on as the relaxed puzzle's](#a-full-search-carried-on-as-the-relaxed-puzzles). |
| `--slide-wall-extra N` | With `--slide-window-from-saved`, where a saved search is carried on as the relaxed puzzle's: take `N` more levels below the window than the first level made after can come back to (0 to 16; 1, the default: a guard level that must hold nothing). |
| `--slide-keep-saved` | With `--slide-window N` or `--slide-efficiency`: keep the saved search a search with the window is made from (`--slide-window-from-saved`), in this run and after it, for comparisons. |
| `--slide-free-disk` | With `--slide-window-from-saved` (Free Disk and Continue): where the disk has no room for the switch beside the saved search, but has once what the switch never reads is gone, its state is written again naming only the levels the switch takes, the rest of its files (its visited sets, its older levels) are deleted, then the switch is made; the line `cut:` says so. There is no way back to the saved search as it was, and only the switch carries a cut one on. With room beside it nothing is deleted; with too little room even so, nothing is deleted and the tool says why. Not with `--slide-keep-saved`. A search that keeps every level and stops for the disk says what this would do, with the switches to give (a window of 3 with `--optimized-paths`; of 4 for a full search, whose oldest level is watched: the line `edge:`; with `--json`, `freeDisk`, and `freeDiskRelaxed` as the relaxed puzzle); so does `--slide-carry-check`. |
| `--slide-relaxed-from-window` | With `--slide-window-from-saved` (or `--slide-carry-check`) and `--slide-relaxed` or `--slide-efficiency`, on a board that has the relaxed puzzle and 1 or 2 cells with no block: carry on a search saved with the window and without `--slide-relaxed` as the relaxed puzzle's search, in place of carrying it on as it is. Refused, with why, on a board of 3 or more such cells. See [A search with the window carried on as the relaxed puzzle's](#a-search-with-the-window-carried-on-as-the-relaxed-puzzles). |
| `--slide-ranked` | With `--optimized-paths`, on a board made of the grid's cells (blocks that fill whole cells, small pieces that sit inside one cell each, as in "1 to 8 Heart"): keep each arrangement as its number among all the arrangements the cells can hold, in 64 bits, instead of a number for each piece's place (63 bits against 100 for "1 to 8 Heart"). The same search, level for level, in about half the memory and with smaller files. Any other board, and a search from the start alone with the stops of a grid cell searched as one, runs as without the option, and `--slide-trace` says why. With `--nested-slides`, a search from the start and the goal on such a board is kept so without the option: it is the default there, under the same name, so either carries on the other's saved search (`--slide-packed-keys` keeps the keys of before). A search saved in the keys of before is carried on in them. What the option still changes: on any other board, or from the start alone, a search with it is saved under a name of its own. |
| `--slide-relaxed` | With `--optimized-paths` and `--nested-slides`, on such a board whose every piece has a goal: search the relaxed puzzle. A small piece that is alone in a cell of the grid, with no block there, counts as anywhere in that cell, whichever of its stops it reached or was left at; so an arrangement is where the blocks are and which cell each small piece is in. That is about a third fewer arrangements at each level on "1 to 8 Heart", kept in ranked keys (61 bits). The number of moves the search finds is the relaxed puzzle's: never more than the board needs, and fewer where a path has to move a small piece from one stop to another inside an empty cell. Its path is then replayed on the board, each small piece kept at the stop it is really at, and a move added wherever the next move needs it at another stop: the solution printed is the board's, every step a move you can make. The line `relaxed:` before it says how many moves the relaxed puzzle took and how many more the solution has: none means it has the fewest moves; otherwise the fewest are at most that many fewer (`relaxedMoves` and `addedMoves` in the JSON). Any other board or search runs as without the option, and `--slide-trace` says why: a board that is not made of cells, small pieces whose stops in a cell are not one move apart, a block that goes round a cell it does not fill (a U or a ring) where a small piece fits, a goal that is more than one arrangement, a search from the start alone. A search with the option is saved under its own name. It goes with `--slide-window`: the two halves of the path are then searched on the board itself (not relaxed, and without ranked keys), through the arrangement where the relaxed puzzle's two ends met. That path is the shortest through that arrangement, which need not lie on a shortest path of the board: where it has more moves than the relaxed puzzle's, the relaxed puzzle's own halves are searched too, their path replayed on the board, and the shorter of the two is the solution. |
| `--slide-parts N` | Make each level of the search in `N` passes (1 to 64; 1 makes it at once), so that making a level takes less disk and more time; `0`, the default, lets the free disk space decide. The same levels and the same solution. See [Levels made in parts](#levels-made-in-parts). |
| `--slide-disk-gb N` | The disk the search may take in its folder, in GB, in place of `SHAPELOGIC_SLIDE_DISK_GB` (`0`: half the free space, at most 200 GB). |
| `--slide-disk-percent P` | At most `P` percent of the size of that disk; with `--slide-disk-gb` as well, the smaller counts. |
| `--slide-min-free-gb N` | Stop, saved, before the free space on that disk falls below `N` GB. |
| `--slide-offload-dir DIR` | A folder on another disk (a NAS, an external drive) that a search keeping every level moves its older levels to, so that its own disk keeps room. See [An offload folder](#an-offload-folder). |
| `--slide-offload-when-full` | With `--slide-offload-dir`, a window of levels (`--slide-window N`, `--slide-free-disk` or `--slide-efficiency`) whose own disk has no room for its next level moves the window's older levels there instead of stopping, and reads them there (slower). See [An offload folder](#an-offload-folder). |
| `--slide-offload-max-gb N`, `--slide-offload-max-percent P`, `--slide-offload-min-free-gb N` | The most the moved levels may take in the offload folder, in GB or in percent of that disk, and the space they leave free there (by default all but 2 GB or a twentieth of its free space). Once full, the rest stay in the search's own folder. |

### Stacking puzzles

| Option | Meaning |
|---|---|
| `--high-memory` | Allow up to half the computer's memory instead of about 2 GB. |
| `--solver` | `"Stacking Solver"` (`stacking`, the default) or `"Panex Solver"` (`panex`). |
| `--restart` | Throw away a saved Panex search and start over. |
| `--panex-dir DIR` | Keep saved Panex searches in `DIR`. |
| `--panex-disk GB` | The disk space saved Panex levels may take. |

### With `--save`

| Option | Meaning |
|---|---|
| `--restart` | Drop what the file found before and start over. |
| `--limit n` | Keep the `n` best solutions. The default is 10; `0` keeps all. |
| `--count-only` | Count the solutions but keep none. |
| `--keep-mirrors` | Keep solutions that are mirror images of others. |
| `--keep-rotations` | Keep solutions that are rotations of others. |
| `--drop-disassemblies` | Keep only each solution's level, not its moves. |

The [benchmark switches](#benchmark-and-comparison-switches) at the end of
this page change how the search runs, never its answers.

## Solving

Without `-x`, `-a` or `--save`, the tool solves the puzzle and prints what it
found. Nothing is written to disk.

### What a solve does

1. **Assemble.** The assembler finds every way the pieces fill the result
   shape. Each way is an *assembly*.
2. **Solve each assembly**, only with `-d`:
   - **Brick:** the disassembler checks whether the assembly can be taken
     apart, and finds the moves. An assembly that comes apart is a
     *solution*.
   - **Sliding:** the assemblies are the *start layouts*, the ways the
     pieces fit their marked starts. Each one is searched to the goal. A start
     that reaches the goal is a solution, counted only if it reaches a goal
     picture not already reached in as few moves.
   - **Stacking:** there is no assembler. The file's start stacks are the
     one "assembly", searched to the goal stacks.

Without `-d` only the first step runs, and the solution count is 0. A stacking
puzzle without `-d` says so: `(use -d to search for the moves)`.

### Output

A solve without `-q` first prints ` The puzzle:` and a drawing of every shape
and problem (see [reading the drawings](#reading-the-drawings)). Then, for
each solution, `-s` draws the assembly, a `level:` line gives its moves, and
`-p` draws every step. At the end comes the summary line:

```text
96 assemblies and 1 solutions found with 2475 iterations in 0.005 seconds
```

- **assemblies:** how many ways the pieces fill the result.
- **solutions:** how many of them could be taken apart (or reached the
  goal). Without `-d` this is 0.
- **iterations:** how many steps the assembler's search took. It depends on
  the solver and the options, so use it to compare runs of the same puzzle, not
  as a property of the puzzle.
- **seconds:** the time from the start of the assembly to the end.

Stacking puzzles print `1 assemblies and 1 solutions found in 0.001 seconds`,
with no iterations, then a line about the search (see
[Stacking puzzles](#stacking-puzzles-1)).

Some lines go to **stderr**, not stdout, so that stdout stays clean:
`using assembler 0` or `using assembler 1` (which assembler the solver chose
for the problem), `removed … rows and … columns` from `-r`, and the
`--progress` lines.

### The level text

Each solution's `level:` line describes its disassembly as numbers separated
by dots, one per separation:

```text
level: 4.9.3
```

The first number is the number of moves needed before the first piece or
group of pieces comes free. This is the puzzle's **level**: a *level 4*
puzzle needs 4 moves to remove the first part. Each later number is the moves
for the next separation. Here 4, then 9, then 3: 16 moves in all.

With `-R`, a number may be followed by `R` and the number of 90° turns in that
separation: `4R0.9R0.6R1` is 4 slides, then 9, then 6 slides and 1 turn.

For sliding and stacking puzzles the level text is a single number, the total
number of moves: `level: 81`.

With `-q` the `level:` lines are left out, unless `-o all` is given.

### `-d`: solve completely

```sh
shapelogic_cli -d PelikanBurr.xmpuzzle
```

For brick, Triangular Prism, Rhombic, Tetrahedra-Octahedra, Hexagonal Prism
and Cairo Prism puzzles, `-d` turns on the disassembler, so the tool reports
which assemblies come apart and how. Only the assemblies that solve are
printed. (`burrTxt` takes only cubes and triangular prisms apart.)

Spheres puzzles have no disassembler. With `-d` they still assemble, and
report 0 solutions. To list their assemblies, leave out `-d` and use `-s`.

### `-q`: quiet

```sh
shapelogic_cli -dq SolidSixPieceBurrs.xmpuzzle
```

Leaves out the puzzle drawing and the `level:` lines, and prints only the
summary. `-q` also turns off `-p` and `-s` given *before* it. A `-p` or `-s`
given after `-q` is kept: `-qp` prints the move drawings but no level lines.

### `-s`: print the assemblies

```sh
shapelogic_cli -dqs CubeInCage.xmpuzzle
```

Draws each solution's assembly inside the result shape, one letter per piece.
Without `-d`, it draws every assembly found.

### `-p`: print the moves

```sh
shapelogic_cli -dp CubeInCage.xmpuzzle
```

For brick and sliding puzzles, `-p` draws every state of each solution's
disassembly, inside a box larger than the result so the pieces have room to
move out. The output is wide and long: send it to a file and view it with line
wrapping off.

```sh
shapelogic_cli -dp CubeInCage.xmpuzzle > cubeincage-moves.txt
```

For stacking puzzles `-p` lists the transfers instead:

```text
level: 7
  1: S3 from rod 1 to rod 3
  2: S2 from rod 1 to rod 2
  3: S3 from rod 3 to rod 2
  4: S1 from rod 1 to rod 3
  5: S3 from rod 2 to rod 1
  6: S2 from rod 2 to rod 3
  7: S3 from rod 1 to rod 3
```

A piece used more than once is named with its copy, as in `S2 copy 1`. A
Panex pocket column is called `pocket`.

### `-n`: no newline

Leaves out the newline at the end of the summary line, so a script can add
its own text to the same line.

```sh
for f in *.xmpuzzle; do
  shapelogic_cli -dqn "$f" 2>/dev/null; echo "  $f"
done
```

### `-o`: choose the problem

A file can hold several problems. They are numbered from 0, in the order the
app's **Puzzle** workspace lists them.

```sh
shapelogic_cli -d -o 2 MyPuzzles.xmpuzzle   # the third problem
shapelogic_cli -dq -o all MyPuzzles.xmpuzzle
```

With `-o all`, each problem's results start with a `problem: <name>` line,
and its `level:` lines are printed even with `-q`. A number past the last
problem is an error that says how many the file has.

### `-r`: reduce the placements

```sh
shapelogic_cli -dqr PelikanBurr.xmpuzzle
```

Before searching, removes placements that can never be part of a solution.
This takes a little time up front and usually makes the search itself much
faster. On stderr it reports what it removed:

```text
removed 3011 rows and 291 columns
```

The answers are the same with or without `-r`. Only the iterations and the
time change. `--json` and `--save` always reduce.

### `-t`: threads

```sh
shapelogic_cli -dq -t 4 SolidSixPieceBurrs.xmpuzzle
```

Sets how many worker threads the assembler and, for sliding and Panex
searches, the search may use. `0` (the default) uses every core. Use a
lower number to leave room for other work, or `-t 1` to compare against a
single-threaded run. The answers do not depend on the number of threads.

With `-d` on a brick puzzle, the assemblies are taken apart on several
threads while the search goes on, and the results are printed in the order
the assemblies were found. The search and the take-apart share the `-t`
threads: a quarter of them take apart while the search is running, and all
of them when the search has to wait for the take-apart or is finished.

### `--progress`

```sh
shapelogic_cli -d --progress SolidSixPieceBurrs.xmpuzzle
```

Prints a line to stderr once a second while a solve runs: the time so far,
how much of the assembly is done, how many assemblies were found, and, while
an assembly is being taken apart, how far that has got. For example:

```text
   12.0 s  assembly  41.3%, 18342 found  disassemble 18342: level 3: 120/544, 90211 positions
```

Short solves end before the first line. With `--save`, the line shows the same
progress the app's **Solver** workspace shows, with an estimate of the time
left once it has one.

## Brick puzzles

These options apply to brick puzzles: cubes, triangular prisms and the other
assembly grids. Run `shapelogic_cli -h brick` to list them.

### `--solver`: Complete or Fast

| Solver | Names accepted | What it does |
|---|---|---|
| **Complete (ShapeLogic)** | `"Complete (ShapeLogic)"`, `complete`, `classic`, `"BurrTools Classic"` | The default. A complete take-apart: if an assembly can be taken apart by moving pieces along the grid's axes, it finds how. |
| **Fast (Crowell)** | `"Fast (Crowell)"`, `fast`, `crowell`, `"Andrew Crowell"` | Andrew Crowell's take-apart, with heuristics for 90° moves. Often faster on large puzzles. |

Names ignore case, spaces, hyphens, underscores and brackets, so
`--solver crowell` and `--solver "Fast (Crowell)"` are the same. Quote a name
that has spaces.

```sh
shapelogic_cli --json --solver crowell PelikanBurr.xmpuzzle
```

### `-R`: rotations

```sh
shapelogic_cli -dR CubeInCage.xmpuzzle
```

Lets the disassembler also turn pieces by 90° on their way out, as well as
slide them. Some assemblies that cannot be taken apart by sliding alone come
apart this way, so `-R` can find more solutions, at the cost of time. The
example puzzle has 1 solution without `-R` and 2 with it. `-R` implies `-d`.
The level text then shows the turns (see [the level text](#the-level-text)).

### `-C`: strict colors

```sh
shapelogic_cli -dC puzzle.xmpuzzle
```

Color rules in a puzzle limit which piece cells may sit on which result
cells. By default a colored piece cell also fits a neutral (uncolored)
result cell, and a neutral piece cell fits any result cell. With `-C`, a cell
fits only a result cell of exactly the same color: colored on the same
color, neutral on neutral.

### `--flip`: Tilted Square pieces turned over or not

```sh
shapelogic_cli -o 1 --flip on TriplePlay.xmpuzzle
```

A [Tilted Square](/docs/puzzle-types/tilted-square/) puzzle is a Brick
puzzle with a tray. Each of its problems keeps the Solver's **Pieces may be
turned over** setting, and the command line follows it, with or without
`--save`. `--flip on` lets the pieces be turned over whatever the problem
says; `--flip off` keeps each piece one face up, turning only in the tray.
On a puzzle without a tray `--flip` is refused.

A Tilted Square puzzle has nothing to take apart: its pieces lie flat in
the tray and lift straight out. So `-d` finds its assemblies and reports
no solutions, as on a grid without a disassembler, and `--save` refuses
`-d`.

## Sliding puzzles

A sliding puzzle's solve has two parts. The assembler finds the *start
layouts*, every way the pieces fit their marked starts on the tray. With `-d`,
each layout is then searched move by move, breadth first, until the goal is
reached. So the first solution found is the one with the fewest moves. Run
`shapelogic_cli -h sliding` to list the options.

```sh
shapelogic_cli -dq slide_klotski.xmpuzzle
shapelogic_cli --json slide_klotski.xmpuzzle
```

```text
{"assemblies":1,"solutions":1,"dotlevel":"81","level":81,"totalmoves":81,"solvetime":0.010}
```

### `--solver`: one solver

Sliding puzzles have one solver, the **Sliding Puzzle Solver** (`--solver
sliding` or `--solver "Sliding Puzzle Solver"`, which is also what runs
without `--solver`). It has no limit on the arrangements it looks at: it
finds the fewest moves, or proves there is no solution. It uses every core
(`-t n` to limit it). Its memory use stays level: once the arrangements
outgrow the search memory (see [`--high-memory`](#--high-memory)), they go to
disk, so free disk space is what limits it:

- It writes to the folder in `SHAPELOGIC_SLIDE_DIR`, or else to `sliding` in
  the user's cache folder (see [environment variables](#environment-variables)).
  A small search never touches the disk. The files go when the search ends.
- One solve of a problem at a time uses that folder. While the app or
  another `shapelogic_cli` is solving the same problem with the same folder,
  a second solve ends at once with *another solve of this problem is under
  way* (exit code 1): the two would overwrite each other's files. Pause the
  other solve or let it finish, or give this one a folder of its own with
  `SHAPELOGIC_SLIDE_DIR`. Saved Panex searches are held the same way.
- `SHAPELOGIC_SLIDE_DISK_GB` (or `--slide-disk-gb`, and `--slide-disk-percent`
  or `--slide-min-free-gb`) limits the disk it may take. By default it may
  use half the free space, at most 200 GB. A larger value is held to the free
  space, less 2 GB or a twentieth of it, so the disk never fills up. On a Mac
  the free space includes what macOS frees when it is needed, as Finder
  counts it.
- The files are compressed, which makes them about a third smaller. A
  search saved by version 1.9 or earlier, whose files were not compressed,
  is carried on too: its files are written again compressed first, once.
- A saved search that cannot be read back (a file missing or damaged, a
  drive that is not there) is kept. Nothing is searched, the output says
  which file and why, and the same command tries again; `--restart` throws
  the saved search away and starts over.
- It keeps fewer of the older moves (without nested slides) once they take
  half its disk space, or leave too little room for the next move, and
  works out the missing ones again when it traces the path back.
- When the goal is a single arrangement (every piece has a goal position),
  it also searches back from the goal until the two ends meet: with
  `--nested-slides` from the first move, otherwise once the search grows
  wide. With nested slides this needs whole nesting (not `--partial-nested`)
  and no piece that could hold more than six others; otherwise the search
  goes from the start alone.

However much disk it may take, it stops while the disk still has room to
save the search and to work out the next move. Working out a move takes
several times the disk the move itself ends up taking; the search measures
how much as it runs.

If a start's search fills its disk space, the search is saved and the run
stops there. The tool says so after the summary:

```text
1 start layout(s) not searched completely: The search filled the disk space it may use (40.0 GB in /Users/me/Library/Caches/ShapeLogic/sliding), so solutions may be missing
the search stopped there and is saved: raise the disk space it may use (SHAPELOGIC_SLIDE_DISK_GB, --slide-disk-gb or --slide-disk-percent), then run the same command again to carry it on, or add --restart to start over
```

Where the free space on the disk stopped it, the second line says to free some disk space
instead. When the search stopped for the disk before going on with a move
a second Ctrl-C cut short, a third line says when making that move again
from its start would fit ("or make move 40 again from its start, its work
so far (1.2 GB) dropped, which gives it the room: run the same command
with --slide-drop-half-built").

Where the search keeps every level and goes from both ends with
`--nested-slides`, the tool also says what Free Disk and Continue would do
(the app's **Cache Disk Full**), and the switches to give for it: see
`--slide-free-disk`. The app's search types and its ways of keeping a
search are these options:

| In the app | On the command line |
|---|---|
| **Full Search** | `--nested-slides` |
| **Optimized Paths** | `--nested-slides --optimized-paths` |
| **Relaxed** | `--nested-slides --optimized-paths --slide-relaxed` |
| every level kept (the default) | no `--slide-window` |
| a level made in parts when the disk is tight | the default (`--slide-parts 0`) |
| the offload folder | `--slide-offload-dir DIR` |
| **Free Disk and Continue** at the disk stop | the same command with `--slide-window 3 --slide-window-from-saved --slide-free-disk` (`--slide-window 4` for a full search) |
| **Free Disk and Continue as Relaxed** | the same with `--slide-ranked --slide-relaxed` added |
| **Continue as Relaxed** of a search keeping its newest moves | `--slide-efficiency --slide-window-from-saved --slide-relaxed-from-window` |
| **Keep only the newest moves from the first move** | `--slide-window 3` (4 for a full search) from the first run |

Running the same command again carries the saved search on; `--restart`
throws it away. A saved search is never deleted by its age: it stays
until it is carried on to the end, thrown away with `--restart`, or
deleted by hand.

`--slide-max-depth N` stops a search the same way at a depth: it finishes
the move it is on, is saved, and stops before a move that would take it
past `N` moves (from both ends together). The same command with a larger
`N`, or without it, carries it on:

```text
1 start layout(s) not searched completely: The search reached its depth limit of 60 moves, so solutions may be missing
the search stopped there and is saved: run the same command with a larger --slide-max-depth, or without it, to carry it on, or add --restart to start over
```

### A window of levels

A search from both ends normally keeps every level it has made, at both
ends: to look up the moves that cannot be made backwards (a piece that
carries others can close round one more), and to trace the path back once
the two ends meet. On a long search those levels are what fills the disk.

`--slide-window N` keeps only the newest `N` levels at each end and deletes
a level as it leaves that window. On the boards measured so far every
repeat was found two levels before the level being expanded, which a
window of 3 holds. `--slide-trace` prints, after each level, how many
repeats it found in the window's oldest level (`window 4, oldest 0`). With
a window of 3 that level is the only one looked in, so the number is every
repeat found and says nothing about the window. To check that 3 is enough
for a board, run it with a window of 4: the number should stay 0 (no
repeat reaches as far back as the window's edge, so a window one level
smaller misses none of those the window of 4 finds; a sign, not a proof),
and a number above 0 means repeats reach the edge and older ones may be
missed. With a window of 4 or more, a repeat found at the edge is also told
at the end, in a line of its own (`edge: 1 one-way repeat found in the
oldest level of the window of 4 levels: …`; with `--json`, `windowEdge`
has the count, 0 or more). A window that misses a repeat searches those
arrangements again: more work, the same number of moves. (On a board with
no solution it may then go round them without end; a window of 3 has not.
For that reason `--slide-window 2` with `--nested-slides`, which looks no
repeat up at all, is refused unless `--slide-max-depth` ends the search.)

Without the older levels there is no path to trace back. Where the two
ends meet, the search knows the arrangement they met at and how many moves
it is from the start and from the goal. The path is then made of two
halves, each a search of its own: from the start to that arrangement, and
from that arrangement to the goal. A half is about half as deep as the
whole search, so it is far smaller: it keeps every level, as a search
without `--slide-ranked` and `--slide-relaxed` does; if even that outgrows
the disk, the half is searched with a window too (and with ranked keys
where they were asked for), and split again. The solution has the same
number of moves as a search without the option finds (with
`--slide-relaxed`, see that option), and `--slide-trace` shows the halves'
levels after the whole search's (`first half: start level 1: …`,
`second half: goal level 1: …`; the relaxed puzzle's own halves, where
they are searched, `first half in the relaxed puzzle: …`).

A search that goes from the start alone (a goal that is more than one
arrangement, `--slide-one-end`) has no window and runs as it does without
the option. A search with a window is saved under its own name: the same
command carries it on, and a search without the option neither finds it
nor disturbs it. Once the two ends have met, what is saved is the
arrangement they met at, not the levels; a search stopped in one of the
halves is carried on in that half.

A search saved without the option is not lost when you want the window
after all. `--slide-window N --slide-window-from-saved` carries it on with
the window from the depth it reached: the newest `N` levels it made at each
end become the window's, in a folder of the window's own. Where the disk can
(one volume that has links to files, as macOS, Linux and Windows disks do)
they are links to the saved search's files, which take no more disk and no
time; otherwise they are copied. The tool says so:

```text
carried on with a window of 3 levels from the saved search in …/slide-7dba74cb5b63261e, which is deleted once this search no longer needs it
```

The saved search without the window is left exactly as it was through the
switch, so a switch that is refused or stopped leaves it to carry on without
the option. The search made from it then deletes it by itself, with its
levels in an offload folder, once it no longer needs it: at its first save
after each end has made a level since the switch, or, where the two ends
meet before that, once the path through their meeting is joined. Only a
folder that still holds that saved search as it was is deleted; anything
else is kept, and the tool says why. The line `freed:` says so:

```text
freed: 13096794747 bytes: the saved search in …/slide-a331fd2424d070ab, which kept every level and which the search made from it no longer needs, is deleted
```

`--slide-keep-saved` keeps it (for comparisons; the app has no such
choice). From then on the window's own saved search is the one the same
command carries on. A search that was saved from the start alone, or without
`--nested-slides`, cannot be carried on so, and neither can a start with no
saved search: nothing is searched, and the tool says why and exits with
status 1. `--restart` would throw the saved search away, so the two cannot
be given together.

With `--slide-ranked` as well, a search saved without that option is taken
too: its newest `N` levels at each end are written again in ranked keys,
files of the window's own (no links), which takes the disk they come to and
some time for each level. The saved search is again left as it was
through the switch, and deleted later as above. If the
disk the search may use has no room for the levels written again, nothing
is written and the tool says how much they need.

Without `--slide-ranked`, a window on a board of the grid's cells is in
ranked keys where the saved search is (the default with `--nested-slides`),
and in the keys of before where that search was saved in them: linked
either way, nothing written again.

With `--slide-relaxed` (or `--slide-efficiency`), on a board that has the
relaxed puzzle, a search saved without `--slide-relaxed` is carried on as
the relaxed puzzle's search: see the next section.

### A full search carried on as the relaxed puzzle's

A search that keeps every level tells every stop of a small piece apart;
the relaxed puzzle does not (see `--slide-relaxed`). Its levels, told
relaxed, are not the relaxed puzzle's levels, but the relaxed puzzle can be
searched on outward from them all the same, so a long search need not be
started again to get the relaxed puzzle's fewer arrangements:

```sh
shapelogic_cli -d --nested-slides --optimized-paths --slide-efficiency \
  --slide-window-from-saved -o 0 "1 to 8 Heart.xmpuzzle"
```

Each end's newest levels are written again in the relaxed puzzle's keys,
into a folder of the relaxed search's own (the one a search begun with
`--slide-efficiency` has): the window's three and, below them, the levels
the first level made after the switch can come back to (as many more as
the board has cells with no block) and one more, the guard. The first
level made at each end is looked up, every arrangement of it, in all of
them; after it they are deleted, and the search goes on as any search with
a window. Writing the levels again needs room for them as they are and
twice the largest; without it nothing is written and the tool says how
much is lacking. The moves count on from where the saved search stood:

```text
carried on as the relaxed puzzle's search with a window of 3 levels from move 140 (the start end 70 moves deep, the goal end 70) of the saved search in …/slide-a331fd2424d070ab, which is deleted once this search no longer needs it
wall: the start end's first level, 71 moves deep there, found again in the levels taken along: level 68: 9418147 two-way, 2071593 one-way; level 67: 0 two-way, 0 one-way; level 66: 0 two-way, 0 one-way (the guard)
```

The `wall:` lines say, for each end's first level, how many of its
arrangements were found again in each level below the newest two, by the
newest level that holds each. An arrangement found in the guard and in no
newer level would mean the levels taken are too few: the search then ends
before that level is kept, the search carried on is deleted, the saved
search is left as it is, and the tool says to run again with
`--slide-wall-extra N` one higher (`N` levels past those the argument asks
for; 0 takes no guard). The guard has held nothing on every board tried.

Where the two ends meet, their moves are no more than the board's fewest
and no fewer than the relaxed puzzle's, nearer the board's the deeper the
saved search was. The `met:` and `relaxed:` lines say the board's fewest
are at least that many, and how many more the solution has (none: it has
the fewest). The JSON has `carriedFrom` (the two ends' depths), `wall` and
`freed`.

`--slide-carry-check`, given in place of `--slide-window-from-saved`, says
what the switch would do and does nothing: the folder found, how deep each
end is, what it would be carried on as (the relaxed puzzle's search, ranked
keys, or links to its files), each level it would take with its bytes, and
the room needed against the disk the search may use (`--slide-disk-gb`,
`--slide-disk-percent` and `--slide-min-free-gb` count, as for the search
itself). It writes nothing, not even the lock of the problem's searches;
with `--json`, one object `{"carryCheck": [...]}`.

```text
carry check: the saved search in …/slide-a331fd2424d070ab (the start end 70 moves deep, the goal end 70) would be carried on from move 140 as the relaxed puzzle's search, its newest levels written again in the relaxed puzzle's keys, in …/slide-41a0908a6b7b1e3d
carry check: level 66 of the start end, 346.5 MB, for the wall
…
carry check: 10 levels, 4.50 GB as they are, written again: up to 5.64 GB on the disk, of the 200.00 GB the search may use
carry check: nothing was searched or written
```

A search saved in ranked keys (the default with `--nested-slides` on such a
board, or `--slide-ranked`) is carried on so in one pass: a rank without
its last digits, the stops of the small pieces in cells with no block, is
the relaxed puzzle's rank, and dropping them keeps the order. Each level is
read once in order and written, with no sorting, and the room asked is the
levels' bytes as they are ("1 to 8 Heart" at 140 moves: 38 seconds on one
thread, where sorting the same levels again takes a minute on ten). The
lines are the same but for "in one pass" in `--slide-trace`'s line for
each level, and the check's room:

```text
carry check: 10 levels, 2.54 GB as they are, written again: up to 2.54 GB on the disk, of the 200.00 GB the search may use
```

A search saved in the keys of before (by an earlier version, or with
`--slide-packed-keys`) has its levels sorted again as above.

### A search with the window carried on as the relaxed puzzle's

A search saved with the window and without `--slide-relaxed` (with
`--slide-window 3`, or as the app's newest moves only saves it) has kept
only its newest three levels at each end. On a board with 1 or 2 cells no
block fills, `--slide-relaxed-from-window` carries it on as the relaxed
puzzle's search all the same:

```sh
shapelogic_cli -d --nested-slides --optimized-paths --slide-efficiency \
  --slide-window-from-saved --slide-relaxed-from-window -o 0 "puzzle.xmpuzzle"
```

The window's three levels at each end are written again in the relaxed
puzzle's keys (in one pass from ranked keys, sorted again from the keys of
before), and the first level made at each end is looked up in them alone:
there is nothing older to look in, and no guard. On boards of 1 or 2 such
cells no first level has been found to come back below the window's; on a
board of 3 or more it can, so the switch is refused there, nothing is
written, and the tool says why. A search whose two ends have met is
refused too: its path is all that is left. Without the option, the same
command carries the search with the window on as it is. The lines are
those above, with what the saved search kept:

```text
carried on as the relaxed puzzle's search with a window of 3 levels from move 6 (the start end 3 moves deep, the goal end 3) of the saved search in …/slide-53683fafed617268, which kept only its newest 3 levels at each end, which is deleted once this search no longer needs it
freed: 899 bytes: the saved search in …/slide-53683fafed617268, which kept only its newest 3 levels at each end and which the search made from it no longer needs, is deleted
```

`--slide-carry-check` with the option tells the same (`which keeps only
its newest 3 levels at each end`; with `--json`, `window`), and the JSON
of the run has `fromWindow`, the window the saved search kept.

Ctrl-C in a `-d` sliding run stops the search at the end of the move under
way, saved with nothing to search again, and says about how long that is
and what stopping now would do:

```text
Stopping at the end of move 39 (about 24 min left). Press Ctrl-C again to stop now: its work so far would be kept for when the search is carried on.
```

A second Ctrl-C stops at once: the move under way is cut short, the search
is saved at its last whole move, and the work so far on that move is saved
beside it (*Stopping now: move 39 is cut short, and its work so far is
saved for when the search is carried on.*), which takes a few seconds. The
next run goes on with that move from where it stopped; with
`--slide-drop-half-built` it deletes that work and makes the move again
from its start. Where the work can't be kept (a move of a kind whose work
a stop can't keep, or a disk too full to save it), the move is searched
again the next time, and the first Ctrl-C's line says how much work that
is. A third Ctrl-C quits at once, leaving the search as it was last saved. A
search that can't wait for the end of a move (before its first move, or
with no folder to save in) stops at the first Ctrl-C, and the second quits.
Pressed while no start layout's search is running (before the first, or
while the tool looks for the next start layout), Ctrl-C ends the search
for start layouts there: no more are searched, those already searched are
kept as they ended, and a second Ctrl-C quits. The end says how the search stopped and where it is saved ("the search is
saved at move 39, with nothing to search again", "…, with move 40's work
so far, which it goes on with", or "…, its last whole move, and move 40 is
searched again"); with `--json` the output has
`"interrupted": "levelEnd"` or `"now"`. Run the same command again to carry
the search on. (With `--save`, Ctrl-C in a sliding solve works as
before.)

`--slide-meeting-only` ends the search where the two ends meet: the tool
says how many moves the goal is from the start, and prints no solution.

```text
met: 47 moves (24 from the start, 23 from the goal)
1 assemblies and 0 solutions found with 4 iterations in 0.034 seconds
1 start layout(s) slide to the goal, in 47 moves: the two ends of the search met. --slide-meeting-only ends the search there, so no path is made
```

With `--slide-relaxed` as well, the number is the relaxed puzzle's: the
board needs at least that many moves and may need more (only the path,
which this option leaves out, tells how many). The lines say so, and the
JSON's `met` has `"relaxed": true`.

```text
met: 55 moves in the relaxed puzzle (27 from the start, 28 from the goal): the board takes no fewer
```

If a file can't be written all the same (another program filled the disk,
or the drive went away), the search is not lost. It is saved as it stood
after the last complete move, or failing that as it was last saved while it
ran, and the tool says *Could not write the search's files in …. The disk
may be full*. Free some disk space and run the same command again.

When every reachable arrangement was searched and none reaches the goal, the
tool says so:

```text
every reachable arrangement was searched: no solution (without --nested-slides)
```

The hint in brackets means that turning on nested slides might still find one.

### An offload folder

A search that keeps every level (without `--slide-window` or
`--slide-efficiency`) keeps two things on its disk: what it compares new
arrangements against (its newest levels and, with nested slides, everything
it has visited merged into a few sets) and, besides, every level it has
made, only to trace the path back once the goal is found. Those levels are
about half of what a long search keeps.

`--slide-offload-dir DIR` moves them to a folder on another disk once they
are 4 levels old: a NAS or an external drive, with room where the search's
own disk has none. Each level is copied there while the search goes on,
synced, its size and its end checked, and only then deleted from the
search's folder (or, when the last save names it, after the next save, so
that a saved search is whole at every moment). What the search compares
against never moves, so the search reads nothing over the network while it
runs: a 1 Gb network (about 110 MB/s) carries many times the 6 MB/s or so a
long search writes into the levels it keeps.

- When the search's own disk is short of room for its next level and moves
  are under way, the search waits between two levels for them to catch up
  (`--slide-trace` says how long) instead of stopping.
- At the end the path is traced back through the levels there: each one's
  index and a few of its blocks are read, so that takes a few minutes over
  a network for a deep search.
- A paused search's state names each level where it is. The same command
  carries it on, with or without the option. If the offload folder is not
  there (a share not connected), the saved search is kept, nothing is
  searched, and the output says which level it could not find: connect it
  and run the command again.
- The search makes a folder of its own name in `DIR` (as in its own
  folder), never `DIR` itself: a folder that is not there, or one on the
  search's own disk (as a network share's mount point is once the share is
  gone), moves nothing, and `--slide-trace` says why.
- With `--slide-offload-max-gb`, `--slide-offload-max-percent` or
  `--slide-offload-min-free-gb` the moved levels stop at that much; the
  rest then stay in the search's folder.
- The saved search and its folder there go together: at the end of the
  search, with `--restart`, and in the app's Cache Manager.

With a window of levels (`--slide-window N`, after `--slide-free-disk`, or
`--slide-efficiency`) the search keeps only its newest levels and reads them all at every level, so nothing moves while its
disk has room, and without more it stops, saved, before a level that would
not fit: the output says how much the next move needs and how much is free,
and, when moving levels would let it go on, the switches to run the same
command with (`--json` adds them as `"offload"`). With
`--slide-offload-dir DIR --slide-offload-when-full`:

- Between two levels, when its disk (its `--slide-disk-gb`,
  `--slide-disk-percent`, `--slide-min-free-gb`, or the disk itself) has no
  room for the next level made at once, the window's older levels are
  copied there, as many as the room lacks, and the search waits for them;
  those the level after will lack are copied while the next level is made.
  Each end's newest level never moves. Only then is a level made in parts.
- A moved level is read there, in key order and in 4 MB pieces, once or
  twice more before it leaves the window, when it is deleted there. Each
  level then takes longer by what that reading takes: about 1.5 to 2 times
  over a 1 Gb network share.
- A paused search names each level where it is (its state is new, so an
  earlier version cannot carry it on) and is carried on with or without the
  options; with the folder not connected it is kept and nothing is searched.

For benchmarks, `--slide-offload-mbps N` holds the moves to `N` MB/s (a
slow network on a fast disk), `--slide-offload-read-mbps N` and
`--slide-offload-latency-ms N` hold the reads there to `N` MB/s in all and
make each wait that long more, `--slide-offload-same-disk` uses a folder on
the search's own disk, and `--slide-files` puts every level in a file from
the first, as a long search's are.

### Levels made in parts

While the search makes a level it needs far more disk than the level takes
afterwards: everything the moves reach is written first, many arrangements
several times over, and only then merged into the level. Measured on long
searches, that is about four times the level.

`--slide-parts N` makes each level in `N` passes instead. Every pass works
out the moves of the whole level before, and keeps only the arrangements in
its share of the keys; the shares follow one another, so their files join
into the level. A pass then writes about an `N`th of what one pass over
everything writes, and making a level takes the level itself plus about an
`N`th of the rest. The price is time: the moves are worked out `N` times, so
a level takes about `N` times as long to expand.

By default (`--slide-parts 0`) the choice is left to the disk. A level is made at once
while the disk has room for that; when it has not, the search takes the
fewest passes that fit, up to 8, and it stops for the disk (saved, as
always) only when 8 passes do not fit either. So a search runs at full
speed for as long as it can, and slows down instead of stopping near the
end of the disk. With `--progress` the status line names such a level
("start level 212 in 3 parts: the disk is tight"), and `--slide-trace` says
why the disk asked for the parts.

The levels, the number of moves and the solution are the same however many
passes make them, and a saved search is carried on with any `N`. With
`--slide-trace`, a level made in parts ends its line with `parts N`, and the
log says what making it took of the disk at its most.

### `--nested-slides` and `--partial-nested`

```sh
shapelogic_cli -d --nested-slides pocket.xmpuzzle
shapelogic_cli -d --partial-nested pocket.xmpuzzle
```

By default every piece slides on its own. With `--nested-slides`, a piece
also carries the pieces nested inside its outline, such as a piece sitting in
another piece's pocket. Pieces that only touch never move together.

`--partial-nested` goes further: a piece also carries pieces that are only
partly inside its outline, some of their cells inside it and the rest
sticking out. It implies `--nested-slides`.

These change which moves are allowed, so they can change the answer. Use the
same setting as the puzzle's design.

### `--vertical-moves`

```sh
shapelogic_cli -d --vertical-moves two-layer-tray.xmpuzzle
```

On a tray more than one layer deep, a piece may also move up and down, lifted
over the other pieces and put down somewhere else. Without it every piece
slides only in its own layer. One layer deep, it changes nothing.

### `--optimized-paths`

```sh
shapelogic_cli -d --nested-slides --optimized-paths board-of-blocks.xmpuzzle
```

For a board that divides into a grid of cells that its blocks fill, such as
an 18 by 18 board of 6 by 6 blocks. Every piece then stops only on that grid:
blocks on its lines, smaller pieces where they fit in a block's hole or where
they start or end. They still pass through the cells in between. The search
is much smaller, so a board that takes hours can take seconds. But it limits
the search space: the path it finds may have more moves than the fewest, and
when it finds none, a full search may still find one. Before solving it prints
the grid (`optimized paths: the pieces stop only on a 6-cell grid`), or that
the board fits none, in which case every stop is searched. The Solver tab's
**Automatically use optimized paths** is the same option.

### `--any-orientation` and `--mirrored-orientations`

```sh
shapelogic_cli -d --any-orientation spare-pieces.xmpuzzle
```

A piece keeps the orientation it is drawn in: it is placed on the board that
way and never turns as it slides. With `--any-orientation`, a piece that has
neither a start nor a goal on the board may be placed in any of its quarter
turns in its layers, each one a different start. `--mirrored-orientations`
also lets those pieces be placed mirrored, and implies `--any-orientation`. A
piece with a start or a goal is always placed as drawn.

### `--high-memory`

```sh
shapelogic_cli -d --high-memory big-slider.xmpuzzle
```

The search normally keeps about 2 GB of arrangements in memory and writes the
rest to disk. `--high-memory` lets it keep up to half of the computer's
memory, which is faster. If it has nowhere to write (no cache folder and no
`SHAPELOGIC_SLIDE_DIR`), memory is its limit, and when it runs out the
message ends with `(try --high-memory)`.

## Stacking puzzles

Stacking puzzles have no assembler: the start and goal stacks come from the
file. A move is one disc going from the top of one rod to the top of another.
With Panex columns, a disc of size *n* sits at most *n* places below the top of
its rod. `-d` searches for the fewest moves. Run
`shapelogic_cli -h stacking` to list the options.

```sh
shapelogic_cli -dp stack_hanoi_3.xmpuzzle
```

```text
level: 7
  1: S3 from rod 1 to rod 3
  …
1 assemblies and 1 solutions found in 0.001 seconds
stack search: 7 moves deep, 8 stackings, peak 0 MB in memory
```

The last line reports the search: how many moves deep it went, how many
stackings it found, the most memory it held and, for a Panex search, the disk
it used. It starts with `stack search:`, or `panex search:` when the Panex
Solver was asked for. When no path exists the tool says
`every reachable stacking was searched: no solution`. A problem whose stacks
break the rod set's rules prints the reason, for example
`The start and goal use different discs: the goal is missing S2.`

### `--solver`: Stacking or Panex

| Solver | Names accepted | What it does |
|---|---|---|
| **Stacking Solver** | `stacking`, `"Stacking Solver"` | The default. Fewest rod transfers, for any rod set. |
| **Panex Solver** | `panex`, `"Panex Solver"` | Fewest rod transfers for Panex columns, built for large towers. |

The **Panex Solver** searches from both ends at once, holds only the newest
levels in memory, and uses every core (`-t n` to limit it). It refuses puzzles
it can't handle, with the reason.

When the default Stacking Solver is chosen and the puzzle fits the Panex
search, the tool uses the Panex search for it anyway, as the app does. So
saved searches and Ctrl-C (below) work for those puzzles too.

### Long Panex searches: stop and carry on

A large Panex puzzle can take hours. The search **saves itself**:

- when you press **Ctrl-C** (press it a second time to quit at once, without
  saving);
- when it runs out of memory;
- as it runs: about a minute in, and after that as often as saving costs no
  more than about 2% of the search's time (never less than a minute apart).

To carry on, run **the same command** again. The tool prints
`continuing <the saved search>` and picks up where it stopped. When a search
stops before the end, the tool says:

```text
stopped; it is saved: run the same command again to carry on, or add --restart to start over
```

A saved search that cannot be read back (its files damaged, or written by a
later version) is kept. Nothing is searched, the tool says why, and the same
command tries again; `--restart` throws the saved search away.

Each saved search has its own folder, named from a fingerprint of the puzzle
and problem, so several can be saved at once.

| Option | Meaning |
|---|---|
| `--restart` | Throw away the saved search for this problem and start over. Does not need `--save`. |
| `--panex-dir DIR` | Keep saved searches in `DIR`. The default is `SHAPELOGIC_PANEX_DIR`, or `panex` in the user's cache folder. |
| `--panex-disk GB` | The disk space saved levels may take, in GB. The default is `SHAPELOGIC_PANEX_DISK_GB`, or half the free space, at most 200 GB. Less disk makes tracing the path back at the end slower. |
| `--high-memory` | Hold up to half the computer's memory in stackings, instead of stopping at about 2 GB. |

```sh
# Start, or carry on, a big Panex search on a fast disk
shapelogic_cli -d --solver panex --panex-dir /Volumes/Fast/panex --panex-disk 100 panex8.xmpuzzle

# Forget the saved search and start again
shapelogic_cli -d --solver panex --restart panex8.xmpuzzle
```

## `--json`: machine-readable output

```sh
shapelogic_cli --json PelikanBurr.xmpuzzle
```

```json
{"assemblies":12,"solutions":1,"dotlevel":"99.3.4.2","level":99,"totalmoves":108,"solvetime":0.050}
```

`--json` solves completely and prints exactly one line of JSON on stdout,
with nothing else there. It implies `-d`, `-q` and `-r`. It reports one
problem: the one `-o n` names, 0 by default.

| Field | Type | Meaning |
|---|---|---|
| `assemblies` | number | Assemblies found (for stacking puzzles, 1: the start). |
| `solutions` | number | Solutions found. |
| `dotlevel` | string or `null` | The [level text](#the-level-text) of the best solution. |
| `level` | number or `null` | The best solution's level: the moves before the first part comes free. |
| `totalmoves` | number or `null` | All the moves of the best solution, slides and turns. |
| `moves` | number or `null` | Only with `-R`: the best solution's slides. |
| `rotations` | number or `null` | Only with `-R`: the best solution's turns. |
| `solvetime` | number | Seconds the solve took. |
| `cut` | number | Only when a sliding search stopped before its end: how many start layouts were not searched completely. Then `"solutions": 0` proves nothing. |
| `reason` | string | Only with `cut`: why the search stopped (its disk space filled, a file that could not be written, its memory limit). |
| `saved` | boolean | Only with `cut`: the search was saved, and the same command carries it on. |
| `met` | object | Only when a search with `--slide-window` and `--slide-meeting-only` ended where its two ends met: `starts` (how many start layouts did), and of the one with the fewest moves `moves`, `fromStart` and `fromGoal`. With `--slide-relaxed` it also has `relaxed`: `true`, and the moves are the relaxed puzzle's: the board needs at least as many. No path is made, so `"solutions": 0` is no proof here either. |
| `fromSaved` | number | Only with `--slide-window-from-saved`: how many start layouts were carried on with the window from a search saved without it in this run. |
| `carriedFrom` | array | Only for a search carried on as the relaxed puzzle's from a saved search: the depths of its start end and goal end there. See [A full search carried on as the relaxed puzzle's](#a-full-search-carried-on-as-the-relaxed-puzzles). |
| `wall` | array | With `carriedFrom`, for each end's first level made after the switch: `end` (`"start"` or `"goal"`), `cut`, `guard` (whether a guard level was looked in), and `levels`, each with its `level` and `twoWay`, `oneWay` (the arrangements found there and in no newer level, by the kind of move) and `inLevel` (all found there). |
| `freed` | array | Only when a search with the window deleted the saved search it was made from, or kept it: `folder`, `deleted`, `bytes`, and `why` when it was kept (and `left`: `true` while files that could not be deleted remain). |
| `relaxed` | number | Only with `--slide-relaxed`, when a solution counted was found through the relaxed puzzle: how many were. |
| `relaxedMoves` | number | Only with `relaxed`, of the best solution when it is one of those: the relaxed puzzle's fewest moves. |
| `addedMoves` | number | With `relaxedMoves`: how many more moves the solution has, so it has `relaxedMoves` + `addedMoves`. With 0 it has the fewest moves; otherwise the fewest are between `relaxedMoves` and that. |

- **The best solution** is the one with the highest level, then the most total
  moves. Among equals, the first found is kept. For sliding and stacking
  puzzles it is the solution with the fewest moves, and all three numbers are
  that count.
- When there is no solution, `dotlevel`, `level` and `totalmoves` (and `moves`
  and `rotations` with `-R`) are `null`.
- When the puzzle cannot be set up at all, for example the pieces have too
  many cells for the result, the reason goes to stderr, nothing goes to stdout,
  and the exit code is 1.

You can add brick options such as `-R`, `-C`, `-t` and `--solver`, and the
sliding and stacking search options. `--json` cannot be combined with `-a`,
`-x`, `-o all`, `-p` or `-s`.

```sh
# The levels of every puzzle in a folder, as CSV
echo "file,assemblies,solutions,level,totalmoves"
for f in puzzles/*.xmpuzzle; do
  shapelogic_cli --json "$f" |
    jq -r --arg f "$f" '[$f, .assemblies, .solutions, .level, .totalmoves] | @csv'
done
```

## `--save`: solve and write the solved file

```sh
shapelogic_cli -d --save CubeInCage-solved.xmpuzzle CubeInCage.xmpuzzle
```

`--save FILE` solves the way the app's **Solve** button does, then writes the
whole puzzle, with its solutions, to `FILE`. Open that file in the app to
browse the solutions and play the disassemblies. This is BurrTools'
`burrTxt2`.

How it differs from a plain solve:

- **The placements are always reduced** (as `-r`).
- **Solutions are sorted by moves** and only the best are kept: 10 by
  default (see `--limit`).
- **It carries on a paused solve.** If the file holds a solve that the app
  paused, `--save` continues it instead of starting over.
- **A solved problem is skipped**, with a message, unless `--restart` is
  given:

  ```text
  problem 0 (g) is already solved: 96 assemblies, 1 solutions
  use --restart to solve it again
  ```

- **It prints little.** `outputting into FILE` at the start, and for each
  problem a line such as
  `problem 0: 96 assemblies and 1 solutions found in 0.002 seconds`. `-q`
  leaves both out.

`FILE` may be the input file itself, to solve it in place. Write to a new
file if you want to keep the original.

`--save` works with `-d`, `-R`, `-C`, `-t`, `-o` (including `-o all`),
`--solver`, `--progress`, `-q` and the sliding and stacking search options,
plus these:

| Option | Meaning |
|---|---|
| `--restart` | Drop what the file found before (solutions and any paused state) and start over. |
| `--limit n` | Keep the `n` best solutions, by moves. The default is 10. `--limit 0` keeps them all. |
| `--count-only` | Count the assemblies and solutions, but keep none in the file. |
| `--keep-mirrors` | Keep solutions that are mirror images of solutions already found. By default they are dropped as duplicates. |
| `--keep-rotations` | Keep solutions that are rotations of solutions already found. By default they are dropped. |
| `--drop-disassemblies` | Keep only each solution's level, not its moves, so the file stays smaller. |

`--save` cannot be combined with `--json`, `-a`, `-x`, `-p` or `-s`. The
options in the table above are only accepted with `--save`, except
`--restart` on stacking puzzles.

```sh
# Solve every problem and keep all the solutions
shapelogic_cli -d -o all --restart --limit 0 --save all-solutions.xmpuzzle puzzle.xmpuzzle

# Count only, on 8 threads, showing progress
shapelogic_cli -d --count-only -t 8 --progress --save counted.xmpuzzle puzzle.xmpuzzle
```

On the Spheres grid, which has no disassembler, `--save` with `-d` is refused:

```text
Sorry, this space grid doesn't have a disassembler (yet)
drop -d to just assemble the puzzle
```

Leave out `-d` to save just the assemblies.

For stacking puzzles, `--save` with `-d` searches the transfers as the app's
Solve does. A saved Panex search carries on unless you give `--restart`, and
Ctrl-C pauses it and saves the file.

## `-x`: take the saved solutions apart again

```sh
shapelogic_cli -x CubeInCage-solved.xmpuzzle
```

Instead of solving, `-x` takes each solution already saved in the file and
solves it again: brick assemblies are taken apart, sliding starts are searched
to the goal, and a stacking problem with a saved solution is searched again.
For each one that solves it prints a `level:` line with its number of moves.

It's useful for checking a file's saved solutions against the current solver,
or for drawing their moves with `-p` or `-s`:

```sh
shapelogic_cli -x -p CubeInCage-solved.xmpuzzle > moves.txt
```

`-x` takes `-o`, `-p`, `-s`, `-q`, `-t`, `-R` and `--solver`. On grids without
a disassembler it prints nothing.

## `-a`: read information from the file

`-a` prints information already in the file, without solving.

```sh
shapelogic_cli -a c CubeInCage.xmpuzzle
```

| Option | Prints |
|---|---|
| `-a c` | The puzzle's comment. |
| `-a s0` | Every problem's saved solutions: for each, the shapes it uses. |
| `-a s1` | The same, with a drawing of each assembly in the result shape. |

`-a s0` lists every problem in the file, not only the one `-o` names:

```text
problem 0
001: S2 S3 S3 S4 S5 S6
```

A shape that appears twice was used twice. Stacking problems have no result
shape, so `-a s1` draws nothing for them.

## `--merge`: merge two puzzle files

```sh
# What differs, and what a merge would do (the dry run: nothing is written)
shapelogic_cli --merge Bob.xmpuzzle Heart.xmpuzzle

# Merge Bob.xmpuzzle into Heart.xmpuzzle and write the result to a new file
shapelogic_cli --merge Bob.xmpuzzle --out Combined.xmpuzzle Heart.xmpuzzle
```

`--merge B` does what the app's **File ▸ Merge 2 Puzzle Files…** does (see
[Merging Puzzle Files](/docs/merging-files/)): it matches the parts of the
file (A) with those of `B`, lists what differs, and merges `B` into A
with the same defaults. Both files are only read.

- **Without `--out`** it is a dry run: the list and the summary line, and
  nothing is written.
- **`--out C`** merges and writes the result to `C`. `C` may not be A or
  `B`: the inputs are never overwritten.

By default the parts only `B` has are added, the solutions of a problem
both have are united, and A's version is kept of every part both have but
differently. Two options change that:

| Option | Meaning |
|---|---|
| `--prefer a` | Keep A's version of each part both have but differently. The default. |
| `--prefer b` | Take `B`'s version of those instead. The solutions are left to `--solutions`, so `--prefer b` drops none. |
| `--solutions union` | The solutions of a problem both have: those of both, each once. The default. |
| `--solutions a` | Only A's: `B`'s solutions of a problem both have are not added, even where only `B` solved it. A problem only `B` has still comes with its solutions. |
| `--solutions b` | `B`'s solutions of a problem both have, in place of A's where `B` has some. Where `B` has none for a problem, A's stay. |
| `--keep-unrecognized a` | Keep the unrecognized data of the file and leave out `B`'s: what a file holds that this version of ShapeLogic can't read or use (written by BurrTools, say, or by a newer ShapeLogic), which it saves back unchanged. The default. |
| `--keep-unrecognized b`, `both`, `none` | Keep `B`'s instead, both files', or neither's. Kept, `B`'s data goes where it stood: into the puzzle, the shapes and problems both have, and the parts of `B` that are added. |
| `--show-unrecognized` | Show each file's unrecognized data in the report, as XML with the tags it sits in. |
| `--json` | The list, the dry run and (with `--out`) what the merge did, as one JSON object in the fields of the app's engine. |

The report, for two copies of a puzzle where `B` renamed a shape, solved
the second problem and added a third:

```text
Merge “Bob.xmpuzzle” into “Heart.xmpuzzle”

Shapes
  equal      Shape “Result”
  different  Shape “Cage”: renamed: “Cage” here, “Box” there -> keepA [or takeB, keepBoth]
  equal      Shape S3
  …

Problems
  equal      Problem “Pelikan 1”
    onlyA      [solutions] Problem “Pelikan 1”: here 1, there none; solved here, not there
  equal      Problem “Pelikan 2”
    onlyB      [solutions] Problem “Pelikan 2”: here none, there 1; solved there, not here -> add [or skip]
  onlyB      Problem “Pelikan grouped”: 7 pieces, no solutions -> add [or skip]

Notes
  equal      Notes: the same

Adds 1 problem, 1 solution; leaves 1 difference as it is.
```

Each line is a part: `equal` (the same in both), `different`, `onlyA` (only
in the file) or `onlyB` (only in `B`), the words of the difference, and
after `->` what the merge does with it and the other choices. A file that
holds unrecognized data has a line of its own under **Unrecognized data**
("Heart.xmpuzzle holds 4 pieces of unrecognized data: kept"). With `--out`
the report ends with `Written to Combined.xmpuzzle.`, after any notes of
the merge (a paused search that Continue will start over, say).

Two puzzles on different grids, or Tilted Square puzzles with different
trays, cannot be merged: the reason goes to stderr and the exit code is
`1`.

## `--swaps`: remove swaps of similar pieces

```sh
# Which saved solutions are another one with 2 similar pieces swapped
shapelogic_cli --swaps 2 SquareDissection-bevel1.xmpuzzle

# The same counting 3 pieces rearranged, on the second problem, written without them
shapelogic_cli --swaps 3 --problem 1 --out Unique.xmpuzzle SquareDissection-bevel1.xmpuzzle
```

`--swaps 2` does what the app's **Manage solutions ▸ Remove swaps of 2
similar pieces** does, and `--swaps 3` **Remove swaps of 2 or 3 similar
pieces** (see [Removing swaps of similar
pieces](/docs/solver-tab/#removing-swaps-of-similar-pieces)): two saved
solutions are the same when every piece but at most 2 (or 3) lies on
exactly the same cells in both, as they are or turned as the solve drops
copies. Similar solutions form groups; the first of each, in the saved
order, stays. The file is only read.

| Option | Meaning |
|---|---|
| `--problem n` | The problem whose saved solutions are compared, counting from 0 as `-o` does. The default is 0. |
| `--out C` | Write the puzzle to `C` with every solution but the first of each group removed. `C` may not be the file itself. The problem's counts of assemblies and solutions stay as the solve found them. |
| `--json` | Print the groups as one JSON object in the fields of the app's engine (`solution.swaps`' `found`). |

No other option goes with `--swaps`, and it is refused for sliding and
stacking puzzles, whose solutions are moves rather than layouts. The
report on the 43 solutions of a square dissection:

```text
43 solutions form 11 groups of solutions that differ only by a swap of 2 similar pieces. The first solution of each group in the list stays; 32 solutions go.
Groups:
  #1 #12 #34 #37
  #2 #3 #13 #14
  …
Removed:
  #3: #2 with 24 x 25 and 20 x 25 swapped
  …
  #34: #1 mirrored, with 17 x 20 and 20 x 25 swapped
  …
```

Each group lists the solution that stays first, then each removed solution
says which solution it is like and how (the app's Details lines): pieces by
their shape names, or labels where unnamed; solutions numbered from 1 in
the saved order. With nothing to remove the first line starts `No swapped
solutions:`. With `--out` the report ends with `Written to Unique.xmpuzzle.`

## Reading the drawings

The drawings (from a solve without `-q`, and from `-s`, `-p` and `-a s1`) are
text pictures of 3D shapes.

```text
shape 3:
 +---+ +---+ bx 0-2 by 0-2 bz 0-1 h: 0 0 0
 ! aa! !   !
 !  a! !   !
 !aaa! !  a!
 +---+ +---+
```

- Each framed box is one **layer**, in Z order from left to right. Inside a
  box, X runs to the right and Y runs down.
- **In shape drawings** a letter is the cell's value: `a` is a fixed cell, `b` a
  variable cell, and later letters are cells with a color. A space is empty.
- **In assembly and move drawings** each letter is one piece, `a` for the first
  piece placed, `b` for the second, and so on.
- `bx`, `by` and `bz` are the shape's bounds: the first and last filled cell
  along each axis. `h:` is its hotspot, the reference point of its placements.

After the shapes, each problem is listed with its result shape and its piece
shapes, by the numbers in the `shape n:` headings (counted from 0, so
`shape 0` is S1 in the app).

The move drawings from `-p` show every state of the disassembly, one row of
layers per state. The box is larger than the result, so the pieces have room
to move out.

## Exit codes

| Code | Meaning |
|---|---|
| `0` | Success. This includes a solve with 0 solutions, and, outside `--json`, a puzzle that cannot be set up (the reason is printed on stdout). |
| `1` | No file was given. With `--json`, the puzzle cannot be set up or solved. A search stopped before its end, or the solver failed with `--save`. With `--merge`, the two puzzles cannot be merged (other grids or trays), or the merged file could not be written. With `--swaps`, the solutions could not be compared or the file could not be written. |
| `2` | A usage error: an unknown or misplaced option, a missing value, options that don't go together or don't apply to the file's puzzle type, a problem number that doesn't exist, a file that can't be read or written, or `--out` naming one of the files merged or the file `--swaps` reads. |
| `130` | A second Ctrl-C during a Panex search quit at once. |

Messages about usage errors go to stderr and start with `shapelogic_cli:`.

A script should check the exit code and, in text mode, the solution count:
`0 solutions` is a successful answer, not an error.

## Environment variables

| Variable | Used for | Default |
|---|---|---|
| `SHAPELOGIC_SLIDE_DIR` | Where the Sliding Puzzle Solver writes what outgrows its memory, and its saved searches. | `sliding` in the cache folder |
| `SHAPELOGIC_SLIDE_DISK_GB` | The disk the Sliding Puzzle Solver may take, in GB. | Half the free space, at most 200 GB |
| `SHAPELOGIC_PANEX_DIR` | Where Panex searches are saved. `--panex-dir` overrides it. | `panex` in the cache folder |
| `SHAPELOGIC_PANEX_DISK_GB` | The disk saved Panex levels may take, in GB. `--panex-disk` overrides it. | Half the free space, at most 200 GB |

The **cache folder** is:

| System | Folder |
|---|---|
| macOS | `~/Library/Caches/ShapeLogic` |
| Windows | `%LOCALAPPDATA%\ShapeLogic` |
| Linux | `$XDG_CACHE_HOME/shapelogic`, or `~/.cache/shapelogic` |

Saved Panex searches can be large. Delete the `panex` folder to remove them
all, or use `--restart` for one problem. Saved sliding searches go after 30
days unused; delete the `sliding` folder to remove them sooner, or use
`--restart` for one problem.

## Benchmark and comparison switches

These switches change how a search runs, for measuring speed and for
comparing against the original BurrTools. **The answers stay the same.** You
don't need them to solve puzzles.

**Brick puzzles:**

| Switch | Effect |
|---|---|
| `--no-simd` | Use only the plain search and scalar loops, not the vector (SIMD) code, in the assembly search and in the take-apart. |
| `--no-row-check` | Check each assembly found against its rotations as a built assembly, not on the rows of the placement matrix. |
| `--hole-columns` | When a shape has several pieces: keep the result's variable cells as cells that may stay empty even when the pieces leave no hole, as the versions up to 2.0 did. Preparing a large result of variable cells then takes far longer. |
| `--split-tasks N` | Split a search on several threads into at least `N` tasks before it starts. `0`, the default, lets the assembler choose (the tasks split further while they are searched). |
| `--split-depth N` | Let that split go at most `N` pieces deep. `0`, the default, lets the assembler choose. |
| `--no-level-threads` | Take each assembly apart on one thread, instead of spreading its levels over several. |
| `--no-take-apart-pool` | Take the assemblies apart one after another on the thread that found them, instead of several at once on threads of their own. |
| `--no-fast-analysis` | Use the take-apart's slower reference path for analysing moves. |
| `--no-fast-rotations` | Use the slower reference path for rotations (with `-R`). |
| `--no-rotation-anchor` | Use the slower reference path for anchoring rotations (with `-R`). |
| `--derived-checks` | On cubes and triangular prisms, take apart with the movement checks worked out from the cells' shapes, as the rhombic, tetra-octa, hexagonal and Cairo grids do, instead of the original's tables. |
| `--vector-memory MB` | The most memory the vector search of assembler 1 may take. Default 256; `0` turns that search off. |
| `--original-drawings` | Draw `-p`'s parts as `burrTxt` did, with the wrong shapes below the first separation. Only for comparing output with `burrTxt`. |

**Sliding puzzles:**

| Switch | Effect |
|---|---|
| `--slide-legacy` | The original search over text keys: one thread, in memory only. Without this switch only a board too big for a 512-bit key goes to it. |
| `--slide-apart` | Treat identical pieces as different, instead of searching them as one. |
| `--slide-stops-apart` | With `--optimized-paths` and `--nested-slides`: search each place a small piece can stop inside a grid cell on its own, instead of all of them as one. |
| `--slide-plain-keys` | With `--optimized-paths`: number every position of a piece in the search's keys, as a full search does, instead of only the places it can stop. The same search in more memory; a large board may then need a wider key. |
| `--slide-packed-keys` | With `--optimized-paths` and `--nested-slides`: a new search keeps a number for each piece's place in its keys, as every such search did before ranked keys became the default from both ends on a board of the grid's cells (`--slide-ranked`). The same search, level for level, in larger keys and files; it does not carry on a search saved in ranked keys, and `--slide-trace` says so where the start has one. No effect with `--slide-efficiency`. |
| `--slide-packing auto\|always\|never` | How the search's keys hold identical pieces. A key has a number for each piece's place, in 64 or 128 bits. `auto` (the default): a board that needs more keeps the identical pieces together as one number, which takes fewer bits, and then goes to wider keys. `always`: keep them together whenever a board has identical pieces. `never`: a number for each piece, in as wide a key as that takes. The same search each way. |
| `--slide-key-bits N` | The narrowest key the search tries: `64`, `128`, `192`, `256` or `512` bits. A wider key costs more memory for each arrangement. |
| `--slide-one-end` | Search from the start only, instead of from the start and the goal until they meet. The same number of moves, usually after far more arrangements. A saved search that already runs from both ends is carried on as it is. |
| `--slide-memory-mb N` | The memory the search's arrangements may fill before its levels go to the disk, in MB. The default is about 2 GB, or half the computer's memory with `--high-memory`. A small value sends a short search to the disk, to measure what it takes there. |
| `--slide-meeting-only` | With `--slide-window`: end the search where its two ends meet and say how many moves the goal is from the start, without searching the two halves the path is made of. No solution is printed. |
| `--slide-compress N` | The zstd level the search's files are compressed with, `1` to `19`; `0` writes them uncompressed. The default is `9`. The same search at every level; a saved search is carried on whatever it was written with. |
| `--slide-trace` | Print to stderr the search's key (how many bits its arrangements take, of how wide a key, and whether it is ranked or the relaxed puzzle's), each of its levels, and its log lines: a saved search carried on, each save, the disk it has room for, and why it stopped early. |
| `--slide-grid N` | `--optimized-paths` on a grid of `N` cells, whether or not the board fits it. Its answers are a restricted search's. |

**Stacking puzzles:**

| Switch | Effect |
|---|---|
| `--no-tower-rule` | Search the classic tower too, instead of using its known recursion. |
| `--panex-log` | Print each level of a Panex search to stderr. |

## Recipes

**Solve everything in a folder and report the level of each:**

```sh
for f in ~/Puzzles/*.xmpuzzle; do
  printf '%s: ' "$(basename "$f")"
  shapelogic_cli --json "$f" 2>/dev/null || echo "(could not solve)"
done
```

**Compare the two brick solvers on one puzzle:**

```sh
shapelogic_cli --json --solver classic puzzle.xmpuzzle
shapelogic_cli --json --solver crowell puzzle.xmpuzzle
```

**Check whether rotations open more assemblies:**

```sh
shapelogic_cli --json    puzzle.xmpuzzle | jq .solutions
shapelogic_cli --json -R puzzle.xmpuzzle | jq .solutions
```

**Solve a long job in the background and open the result in the app later:**

```sh
nohup shapelogic_cli -d --limit 0 --save solved.xmpuzzle puzzle.xmpuzzle > solve.log 2>&1 &
```

**Draw the first solution of problem 1 to a text file:**

```sh
shapelogic_cli -d -o 1 -s -p puzzle.xmpuzzle > problem1.txt
```

**Print a file's comment and list its saved solutions:**

```sh
shapelogic_cli -a c  puzzle.xmpuzzle
shapelogic_cli -a s0 puzzle.xmpuzzle
```

## Coming from BurrTools

`shapelogic_cli` reads the same `.xmpuzzle` files, and gives the same answers.

- **`burrTxt`'s options** are the same, and so is the text it prints. Scripts
  that read `burrTxt` output keep working with the program name changed.
- **`burrTxt2`** is `shapelogic_cli --save FILE`. Its single-letter options are
  long options here:

  | `burrTxt2` | `shapelogic_cli --save` |
  |---|---|
  | `-R` (restart) | `--restart` |
  | `-c` (count only) | `--count-only` |
  | `-m` (keep mirrors) | `--keep-mirrors` |
  | `-r` (keep rotations) | `--keep-rotations` |
  | `-p` (drop disassemblies) | `--drop-disassemblies` |

- **The solver names** of BurrTools, `"BurrTools Classic"` and
  `"Andrew Crowell"`, are still accepted by `--solver`. The BurrTools 2 solver
  is gone.
- **The Panex search's settings** have command line options as well as
  environment variables: `--panex-dir`, `--panex-disk`, `--panex-log` and
  `--no-tower-rule`.
- **Fixed:** `-p` draws the right pieces below the first separation (BurrTools
  drew the wrong shapes there; `--original-drawings` brings that back for
  comparisons). `-a s1` on a stacking puzzle, and `-d` on grids without a
  disassembler, now work instead of crashing.
