---
title: 8 Heart Challenge
description: Three sliding block puzzles by Minoru Abe to play in your browser, each with a leaderboard of the fewest moves.
---

The [8 Heart challenge](/challenge/) is three sliding block puzzles by
Minoru Abe, played on the website with nothing to install. Each board has a
leaderboard of the fewest moves.

## The puzzle

8 Heart is a nested sliding puzzle: nine blocks with a pocket each (1 to 8
and a Blank), a Heart block with two pockets, and ten pieces (1 to 8 and
two Holes) that sit in the pockets. A block slides with whatever it holds.
All three boards start from the same position, and each has a goal of its
own, shown on [the challenge page](/challenge/).

People have solved these boards by hand; no computer has found an optimal
solution with a breadth-first search. How few moves does each one take?

Puzzle by Minoru Abe: browse his designs in the
[Minoru Abe Gallery](https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm).

## Playing

Choose **Play** under a board on [the challenge page](/challenge/). The play
page has the board, the move counter and these buttons:

| Button | What it does |
| --- | --- |
| **Undo**, **Redo** | Take a move back, or make it again (`Ctrl+Z`, `Ctrl+Y`) |
| **Restart** | Asks first, then begins a new game: the pieces back at the start, the time measured again from the first move |
| **Show goal** | Shows the finished tray beside the board, under the buttons, every piece where it must end; **Hide goal** takes it away |

Drag a piece to slide it, as on the app's [Play tab](/docs/play-tab/) with
nested slides on: a piece that cannot move alone carries the pieces nested
in it, or moves with the piece it is nested in. Hold `Shift` as you drag to
move a piece together with what it carries, or with the piece it sits in,
even when it could move alone. The board is solved when every piece is on
its goal; the two Holes may take either goal.

On a phone the board fills the screen. Held upright, the move counter and
a **Menu** button are above the board and the goal is shown under it; held
sideways, they sit on the tray's top corners and the goal is shown beside
the board (in the menu on a small phone). The menu has Undo, Redo, Restart,
the way back to all the challenges and these notes. Your browser keeps the
game in progress, so a reload or a later visit carries on where you left
off.

## How moves are counted

Moves are counted as the app's Solver counts them:

- One drag is one move, however far the piece goes and round however many
  corners. Dragging the same pieces again straight away goes on with that
  move.
- A block that slides with the pieces in its pockets is one move, as is a
  piece that slides alone.
- Undo is free: moves undone are not counted. **Restart** begins a new
  game: the pieces go back to the start, and the time starts again at the
  first move.
- The solve time is measured from the first move to the solve. No clock is
  shown while you play; the time is shown when the board is solved, and
  recorded with the solve.

## Leaderboards

A solve of up to 1,000 moves is sent to its board's leaderboard as soon as
you reach the goal. Then you can give it a name; skip it and the solve is
listed as Anonymous. Solves are ranked by the fewest moves; between solves
of the same length the earlier one comes first. The solve time is recorded
with the solve but ranks nothing, and the leaderboards do not show it. A solve of over 1,000 moves still counts as solved on the
page, but it is not recorded.

Each row of a leaderboard has a **Replay** link that plays that solve move
by move on the board, with play, pause, step and a speed control. The
moves can be saved as a `.slmoves` file: **Download my moves** when you
solve a board, **Download moves (.slmoves)** on a replay.

## In the desktop app

**Download the puzzle** on the challenge page gives the puzzle file all
three boards come from. Open it in ShapeLogic, choose a board's problem and
play it on the [Play tab](/docs/play-tab/), or use **Import moves…** there
to watch a `.slmoves` file downloaded from the challenge. Solves made in
the app are not sent to the leaderboards.

## What is published

A recorded solve is public: every move and undo with its timing,
the date, the version of the page, and the name you give. The move lists
and times are released under
[CC0](https://creativecommons.org/publicdomain/zero/1.0/) for research;
names are shown on the leaderboards but are not part of that release. The
challenge sets no cookies and collects nothing else. The challenge page's
[privacy section](/challenge/#privacy) says it in full, and how to have a
name taken off a solve.
