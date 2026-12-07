---
title: Sliding Challenges
description: Sliding block puzzles by Minoru Abe to play in your browser, each board with a leaderboard of the fewest moves.
---

The [Minoru Abe Sliding Challenges](/challenge/) are sliding block puzzles
by Minoru Abe, played on the website with nothing to install. Each puzzle
has a card on the challenge page that leads to its boards, and each board
has a leaderboard of the fewest moves.

## The puzzles

- **Kuroko & Dairu**: two crocodiles of four pieces each trade places, the
  green one to the top and the orange one to the bottom, round two big
  blocks.
- **Puzzle 1 to 8 Heart**: three boards of a nested sliding puzzle (below).
- **Runaway**: the Car carries the Runner from the top of the tray to the
  bottom, and the number pieces 1 to 4 end in order along the top.
- **Climb Pro 12**, **Climb Pro 15** and **Climb Pro 24**: bring the red T
  piece up into the notch at the top of the tray. Climb Pro 12 and Climb
  Pro 15 have four boards each, which share the goal and start from
  different positions; Climb Pro 24 has one.
- **Puzzle-ABC**: twelve pieces carry the letters A to Z, mixed up; arrange
  them so the letters are in the order of the alphabet.

8 Heart is a nested sliding puzzle: nine blocks with a pocket each (1 to 8
and a Blank), a Heart block with two pockets, and ten pieces (1 to 8 and
two Holes) that sit in the pockets. A block slides with whatever it holds.
All three boards share one goal, every number piece in the block of its
own number and both Holes in the Heart, and each starts from a position of
its own, shown on its page.

People have solved these boards by hand. How few moves does each one take?

Puzzles by Minoru Abe: browse his designs in the
[Minoru Abe Gallery](https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm).

## Playing

Choose a puzzle on [the challenge page](/challenge/), then **Play** under
one of its boards. The play page has the board, the move counter and these
buttons:

| Button | What it does |
| --- | --- |
| **Undo**, **Redo** | Take a move back, or make it again (`Ctrl+Z`, `Ctrl+Y`) |
| **Restart** | Asks first, then begins a new game: the pieces back at the start, the time measured again from the first move |
| **Hide goal** | The finished tray, every piece where it must end, is shown beside the board, under the buttons, from the start; **Hide goal** takes it away and **Show goal** brings it back |

Drag a piece to slide it, as on the app's [Play tab](/docs/play-tab/), by
the rules of the puzzle's file. In 8 Heart and Runaway nested slides are on:
a piece that cannot move alone carries the pieces nested in it, or moves
with the piece it is nested in. Hold `Shift` as you drag to move a piece
together with what it carries, or with the piece it sits in, even when it
could move alone. Kuroko & Dairu and Climb Pro have no pieces that nest:
each piece moves alone. The board is solved when every piece with a goal
is on it; in 8 Heart the two Holes may take either goal, and in Climb Pro
only the T piece has one.

On a phone the board fills the screen. Held upright, the move counter,
**Undo**, **Redo** and a **Menu** button are above the board and the goal
is shown under it. Held sideways, the goal is shown beside the board (in
the menu on a small phone) with the move counter, **Menu**, **Undo** and
**Redo** under it; where the board leaves no room beside it, they sit on
the tray's top corners. The menu has Restart, the way back to all the
challenges and these notes. Your browser keeps the game in progress, so a
reload or a later visit carries on where you left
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

**Download the puzzle** on a puzzle's page gives the puzzle file its
boards come from. Open it in ShapeLogic, choose a board's problem and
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
