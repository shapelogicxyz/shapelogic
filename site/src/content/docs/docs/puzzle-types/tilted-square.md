---
title: Tilted Square puzzles
description: Flat pieces of squares in a tray whose grid is turned, 1 down and 2 over, 1 down and 3 over.
---

A tray packing puzzle with a twist: the tray is square (or a rectangle), but
the grid of squares inside it is turned. At a slope of **1 down, 3 over** the
grid's rows climb one cell for every three across, about 18.43°. The cells the
tray's edge cuts can hold no piece; the whole cells make the **board**, and the
pieces must fit on it. This kind of puzzle is new in ShapeLogic; BurrTools has
no tray of this kind.

![Triple Play's tray: a 6 by 6 tray with two corner walls, its grid turned 1 down 3 over.](../../../../assets/screens/tilted-entities.png)

*Triple Play (IPP34) by Goh Pit Khiam and Jerry Loo: three pieces of seven
squares in a 6 by 6 tray with two corners filled. They go in only on a grid
turned 1 down 3 over.*

You can try it now: download [TriplePlay.xmpuzzle](/examples/TriplePlay.xmpuzzle).

## How a tilted puzzle is made

**File ▸ New ▸ Tilted Square** makes a new puzzle with an 8 by 8 tray at 1
down 2 over, strict: 45 whole cells. Change any of it afterwards in **Tilt &
tolerance**.

A tilted puzzle has two kinds of shape:

- **The board** is made for you from the tray. It is always the first shape,
  labeled `B`, in its own **Board** section above the pieces. It cannot be
  copied, deleted or moved, and its cells are never painted by hand: they
  follow from the tray. Every problem's result is the board.
- **Pieces** are drawn on the board's own grid, one layer deep. **+ New
  Piece** makes one; every piece has the board's size.

The pieces must **fit** the board, not fill it: a tray puzzle often leaves
cells empty. Triple Play puts 21 squares of pieces on a board of 24, so three
cells stay empty in its solution.

## Tilt & tolerance

Select the board and the **Tilt & tolerance** section shows the tray's
settings. Each change is one step that **Undo** takes back.

- **Width** and **Height**: the tray's sides, in cells. With **Keep square**
  on, they change together; turn it off for a rectangular tray.
- **Down** and **Over**: the slope. 1 down 2 over turns the grid by 26.57°,
  1 down 3 over by 18.43°. **Down** 0 is a straight tray.
- **Allowance**: a real tray has a little slack, so a cell may reach a
  little past the edge or into a wall. Off, every cell must lie wholly
  inside the tray; on, **Amount** says how far a cell may reach, in cell
  widths (0.05 at first, at most 0.25). A small allowance can add whole rows
  of cells: an 8 by 8 tray at 1 down 2 over holds 45 cells strictly and 52
  with an allowance of 0.05.
- **Placement**: where the turned grid sits in the tray. **Most whole
  cells** puts it where the most cells are whole. **Custom** lets you give
  the shift yourself: where the grid's point (0, 0) lies in the tray, in
  cells.
- **Every placement**: **Placements…** lists every board the grid can give
  in the tray, wherever it lies. See [Every placement](#every-placement)
  below.

When the tray changes, the board is made again and each piece moves by whole
cells to the nearest place where all its cells are whole. A piece that fits
nowhere stays where it was: the status bar names it, and its row in the
shapes list says **Doesn't fit** until it fits again (redraw it on the whole
cells, or change the tray back). The solutions of every problem are dropped,
since they were found on the old board.

The research page [Tilted Square Geometry](/research/tilted-square-geometry.html)
explains how the whole cells are counted and why the placement matters. The
**Tilted Square Tutorial** header below the section opens it too.

## The board's views and walls

With the board selected, the editor on the right shows the tray, its straight
squares over the turned cells. Two buttons set what stands out:

- **Focus Tray** brings out the tray's straight squares.
- **Focus Cells** brings out the turned cells: whole cells in color, cells the
  edge or a wall cuts in gray.

Above the picture, the tray's size, its count of whole cells, its angle and
its walls are listed.

**Walls** belong to the tray, not to the grid. In either view, click or drag
over the tray's squares to make them walls; a drag that starts on a wall opens
squares instead. A drag is one undo step. A wall stays where it is at every
tilt; a cell that overlaps a wall is cut, as one that crosses the edge is (the
allowance counts for walls too). Walls on the rim make trays that are not
plain squares: notched corners, L shapes, crosses.

## Drawing the pieces

![A piece of Triple Play on the turned grid, the tray standing straight.](../../../../assets/screens/tilted-piece.png)

A piece's editor shows the tray standing straight with the grid turned inside
it, as the pieces lie in the real tray. Only whole cells take the tools: the
cells the tray cuts are gray and cannot be drawn on. The tray's walls are drawn
dark. The tools are the usual ones (see the
[Shapes tab](/docs/shapes-tab/)), without the size steppers or layers: every
piece has the board's size and one layer. **Transform** turns, flips and
nudges a piece; a change that would leave a cell off the whole cells is
refused.

The 3D view lies as the tray does: the grid turned, the tray's outline and its
walls as dark blocks around the pieces, seen straight down at first.

## Solving

![The Solver showing Triple Play's one assembly.](../../../../assets/screens/tilted-solver.png)

On the **Puzzle** workspace each problem chooses its pieces as usual; the
result is always the board. The **Solver** finds every way the pieces fit:
**Assemble Only**. The pieces lie flat and lift straight out, so there is
nothing to take apart, and the Solutions card shows no disassembly player.

**Pieces may be turned over**, in the Solver's **Search Options**, is on at
first: a piece may be flipped face down, as on the Brick grid. Turn it off for
pieces printed on one side: each piece then keeps its face up and only turns
in the tray's plane. Off, the search has no symmetry filter of its own, so
two assemblies that are the same turned half round may both be listed. The
setting is kept with each problem: Triple Play's second problem, **One face
up**, has it off and uses the mirror images of two of the pieces.

## Every placement

In a real tray the pieces may sit anywhere, so the grid may lie anywhere too.
The placement with the most whole cells is not always one the pieces fit: put
Triple Play's two corner walls on the other diagonal, and its pieces no longer
go where the most cells are whole, yet they do go on another board with as
many cells.

![The Placements dialog: six boards, and the one that takes the pieces.](../../../../assets/screens/tilted-placements.png)

**Placements…** in **Tilt & tolerance** lists every board worth trying, the
most whole cells first, each with its picture and its count of whole cells.
Each board is listed once: boards that are the same moved by whole cells or
turned a quarter are one, and a board that is part of another is left out,
since the pieces need only fit and it holds nothing the larger one cannot.

- **Count assemblies** solves a problem on each board in turn and writes
  the number of assemblies in its row. **Pieces of** chooses the problem
  when the puzzle has several. Nothing in the puzzle is changed, and
  **Stop** ends the count early, keeping what was counted.
- **Use** on a row puts the grid at that placement: one step that **Undo**
  takes back. The first board is the **Most whole cells** placement; any
  other becomes a **Custom** one.

When a solve of a tilted problem ends with no assembly, the Solver offers
**Try every placement**: it opens the same list and counts at once, with the
Solver's options.

A very large tray at a steep slope with many walls can give more boards than
can be looked at; the dialog then says its list is not complete.

:::tip
If no placement takes the pieces, try an allowance: a small one can add whole
rows of cells.
:::

## The other tilts

A tilted tray is made for one tilt, and an assembly at another tilt is a
second solution nobody meant. So when a solve of a tilted problem finishes,
the Solver also tries the pieces at the tray's other tilts: straight, and
1 down 1 over to 1 down 6 over, on every placement of the grid at each, the
tray's width, height, walls and allowance as they are.

![The Solutions card's tabs: no assembly at the tray's own 1 down 2 over, one at 1 down 3 over, drawn at that tilt.](../../../../assets/screens/tilted-other-tilts.png)

The **Solutions** card then shows a row of tabs over its list: the tray's own
tilt first (**1:3 · 2**: the solve's own assemblies), then each other tilt
with its count (**Straight · 0**, **1:2 · 0**; hover a tab for its angle). A
**0** at every other tilt is the good news: the pieces fit only the tray's
own tilt. A tilt that takes the pieces stands out. A tilt not tried yet shows
a dash, the one under way how far it is, and one whose try was stopped
**≥** the assemblies found so far.

The two counts are not quite the same measure. The own tab counts what the
solve found on the tray's placement; another tilt's tab counts arrangements
over every placement of the grid at that tilt, each once: an arrangement
that fits on several boards, or is another turned or moved by whole cells
(mirrored too, when **Pieces may be turned over** is on), is one.

- Another tilt's tab lists its assemblies (**#** and **Pcs**), and the foot
  says how many and how many boards were tried. Choose one and the view
  draws it at its own tilt, on the board it was found on.
- **Use this tilt** sets the tray to that tilt, the grid where the chosen
  assembly lies: one step that **Undo** takes back. A solve then lists it
  among the problem's solutions.
- While the other tilts are tried, the **Run** section says which tilt and
  board are under way and has a **Stop**: the puzzle can't be edited until
  the try ends or is stopped. The tilts tried to the end are kept.
- **Also try other tilts**, in the **Search Options** under **Pieces may be
  turned over**, is on at first; turn it off and a solve tries nothing more.
  **Try other tilts** in the Run section tries them by hand: for a problem
  solved with the switch off, a try that was stopped, or a file saved before
  the other tilts were tried.

What was found at the other tilts is saved with the problem, as its
solutions are, and goes with them: a new solve, **Reset**, or any change to
the pieces or the tray drops it.

## The file

A tilted puzzle is saved as a Brick puzzle file with the tray's settings and
walls added. BurrTools does not know trays. The
[command line](/docs/command-line/) solves each problem as its **Pieces may
be turned over** setting says; [`--flip on` or `off`](/docs/command-line/#--flip-tilted-square-pieces-turned-over-or-not)
goes over it.
