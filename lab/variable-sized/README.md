# The variable sized pieces lab

Experiments for [VARIABLE-2D-PLAN.md](../../docs/PLAN_REVIEW/VARIABLE-2D-PLAN.md)
and [VARIABLE-3D-PLAN.md](../../docs/PLAN_REVIEW/VARIABLE-3D-PLAN.md):
finding every way pieces of sizes in millimeters fit a tray (rectangles
and octagons, `tray_*`) or a box (plain boxes, `box_*`), and measuring
what each search idea costs. Nothing here is part of the application or
its build. The code is meant to be changed: programs of one file each, no
dependency on `core/`.

| File | What it is |
|---|---|
| `tray_lab.cpp` | The search, its switches and its metrics. |
| `tray_brute.cpp` | The slow, sure answer for small trays, with geometry of its own (a raster of triangles). |
| `check.py` | Random small cases: every variant of `tray_lab` against `tray_brute`. |
| `bench.py` | Named cases by named variants, one run at a time, as a table. |
| `random_octagons.py` | Octagons of random sizes (the 17 mm one scaled by 1/2 to 2) added to a tray one at a time: how many fit, and every packing of those. |
| `box_lab.cpp`, `box_brute.cpp`, `check_box.py`, `box_sets.py` | The same search in three dimensions, for plain boxes in a box ("Three dimensions" below). |
| `puzzles/` | `nine.txt` (the user's nine pieces in mm, tray 82.6), `nine-units.txt` (the same in whole units, tray 65), `squares.txt` (nine squares in 33 by 32), and the octagon samples below. |

The octagon samples are made to need their bevels: octagons in a grid that
fills the tray edge to edge, with a diamond (a square on its corner: width
and height twice its bevel) in each hole where four bevels meet. As plain
rectangles the pieces have more area than the tray.

| File | Pieces | Tray | Answer |
|---|---|---|---|
| `octagons-small.txt` | 4 octagons, 1 diamond, bevel 1 | 7 by 7 | 4 packings, 1 arrangement (the brute force agrees) |
| `octagons-2x3.txt` | 6 octagons, 2 diamonds, bevel 5 mm | 120 by 80 mm | 12 packings, 3 arrangements, with `--step 5` and with the 1 mm step |
| `octagons-grid.txt` | 9 octagons, 4 diamonds, bevel 5 mm | 120 by 120 mm | not run to the end: 12 packings in 240 s with `--step 5` |
| `octagons-nested.txt` | 8 alike octagons 17 mm across, bevel 5 mm (flat sides 7 mm, diagonal sides 7.07 mm): three, two, three in rows that touch on diagonal sides only | 65 by 41 mm | 1 packing, 1 arrangement: 0.12 s on the 1 mm step (one thread), 0.7 s on 0.5 mm and 114 s on 0.2 mm (10 threads), not finished in 120 s on 0.1 mm |
| `octagons-grid-fine.txt` | the same idea in 0.1 mm sizes, bevel 3.5 mm | 82.6 by 82.6 mm | not run |

## Use

```bash
make                                              # builds tray_lab and tray_brute
./tray_lab puzzles/nine.txt --bevel 0 --tray 83.1 # one run, the metrics as a table
./tray_lab puzzles/octagons-2x3.txt --step 5 --svg results/2x3.svg   # and a drawing of the first packing
./tray_lab --help                                 # every switch
python3 check.py                                  # 200 random cases, about 4 s
python3 bench.py                                  # the short cases, about 1 minute
python3 bench.py --list                           # the cases and variants there are
python3 bench.py --cases nine-82.6-b0.5 --variants all --time-limit 600
```

A puzzle file is lines of `Name - X - Y` or `Name - X - Y - Bevel` in
millimeters; the line named `Tray` is the tray. `--bevel`, `--tray` and
`--step` change the puzzle from the command line, so one file serves many
runs.

## How positions work

Lengths are whole numbers of a step: the largest of 1, 0.5, 0.1, 0.05 mm
and so on that divides every length, or `--step`. A piece is never tried at
every step. Only *settled* packings are built (no piece can move a step
down or a step left), in order of (y, x) of the pieces' lower left corners:

- a left edge is tried only where a chain of pieces to its left can put it
  (`left edges` in the output: 28 of 827 columns for `nine.txt` with no
  bevel, 271 with a bevel of 0.5 mm);
- the height is computed from the pieces below, not searched.

## The metrics

| Line | Meaning |
|---|---|
| `packings` | Settled packings found. |
| `arrangements` | The packings grouped: by moves (every pair of pieces kept apart by a line both packings share), then by the tray's turns and mirror images. `images not found` must be 0 for a run that finished: it counts mirror images that the search should have listed and did not. |
| `wall time`, `thread time` | The search's time, and the threads' times added up. |
| `tried` | (left edge, piece, turn) combinations looked at: the unit of work. About 100 million a second on one thread. |
| `nodes`, `placed` | Partial packings reached, and placements made. |
| `cut: …` | Why a combination was dropped at once: off the tray, before the last piece in the order, above a piece it must hold, too much bare area (the bound). |
| `dead: …` | Nodes with a piece that nothing can hold any more. |
| `nodes by depth` | Nodes with 0, 1, 2 … pieces placed. |

`--json` prints the same as one line; `bench.py` keeps every run's line in
`results/bench.jsonl`.

## The variants

| Switch | Idea | Proven by |
|---|---|---|
| `--slide lattice` | The plan's search (the default). | `check.py` 1 |
| `--slide pinned` | A piece resting on a corner can slide: also refuse a piece that can move a step right and then a step down. Fewer packings for the same arrangements. | `check.py` 2 and 5 |
| `--order bottom`, `center` | The order pieces are placed in: by their lower left corners (the plan's), or by their centers' heights. Bottom is only right when every height is at least its bevel plus the largest bevel: a large octagon can rest on the corner of a much smaller one that starts above its own bottom, and then what holds a piece up is not placed before it. Center is right for any sizes, with a weaker bound. The default, auto, takes bottom where it is safe. | `check.py` 1 (and bottom, forced where it is not safe, lists too few packings in 37 of 400 cases) |
| `--fix-transpose` | A square tray mirrored across its diagonal turns every piece and keeps settled packings settled, so one piece of a size no other has is never turned. Half the packings, every arrangement or its mirror image. | `check.py` 4 |
| `--threads N` | The first `--split-depth` placements (default 2) become tasks. The list of packings is the same, in the same order, for any N. | `check.py` 3 |
| `--no-bound` | The bare-area bound off, to see what it buys. | |

## Three dimensions

`box_lab` is the search with one dimension more, for boxes without
bevels: settled is down, back and left; pieces go in order of (z, y, x);
(x, y) decide z; a left edge is a sum of widths and a back edge a sum of
depths. The file's lines are `Name - X - Y - Z`, the line named `Box` the
container.

```bash
python3 check_box.py --cases 300          # against box_brute, about 15 s
python3 box_sets.py --no-turn             # eight boxes cut from a 50 mm cube, each side up to 0.5 mm short
python3 box_sets.py --time-limit 60       # the same with the pieces turned six ways
```

Found on 2026-12-13 (one thread): 1200 random small cases agree with the
brute force. The eight-box sets with pieces not turned: 128 to 208
packings, 16 to 24 arrangements, 0.01 s each. With pieces turned six
ways none finished in 30 s, and seed 4 run to the end took 362 s (1632
packings, 32 arrangements): every node tries each left edge with each
back edge for each piece each way (about 19 000 tries, nearly all
dropped at once). `box_lab` has no threads and no fixed piece yet.

## Adding an experiment

1. Add a field to `Options` and `Problem`, its switch in `readOptions` and
   `kHelp`, and the change in `Search::step` (the whole search is that one
   function). Give it a counter in `Metrics` if it cuts something.
2. `make && python3 check.py --cases 1000`. If the variant lists another
   set of packings on purpose, teach `tray_brute.cpp` to print that set and
   `check.py` to compare with it, as was done for `pinned`.
3. Add a line to `VARIANTS` in `bench.py` and run it beside `base`.

## First measurements

2026-12-13, MacBook Air M4 (4 fast and 6 slow cores), `-O2`, one run at a
time. `all` is pinned, fix-transpose and 10 threads.

| Case | Variant | Packings | Arrangements | Wall s | Tried |
|---|---|---|---|---|---|
| nine, tray 82.6, no bevel | base | 0 | 0 | 3.6 | 385 M |
| | all | 0 | 0 | 0.4 | 236 M |
| nine, tray 83.1, no bevel | base | 3284 | 392 | 19.1 | 2.0 G |
| | pinned | 3284 | 392 | 19.7 | 2.0 G |
| | transpose | 1642 | 392 | 11.1 | 1.1 G |
| | threads | 3284 | 392 | 3.2 | 2.0 G |
| | all | 1642 | 392 | 1.9 | 1.1 G |
| nine, tray 82.6, bevel 0.1 | base | 0 | 0 | 18.0 | 2.3 G |
| | pinned | 0 | 0 | 18.2 | 2.3 G |
| | all | 0 | 0 | 2.0 | 1.4 G |
| nine, tray 82.6, bevel 0.2 | threads | 0 | 0 | 24.1 | 18.4 G |
| | all | 0 | 0 | 15.0 | 11.1 G |
| nine, tray 82.6, bevel 0.5 | all | 0 | 0 | 189.1 | 136.9 G |
| nine, tray 82.6, bevel 0.9 | all | 14 so far | 1 so far | cut at 420 | 291 G |

What they say:

- Threads: about 6 times faster on the 10 cores. Fix-transpose: about 1.7
  times. Together about 9.5 times.
- Pinned as built here buys nothing: it refuses packings at the end, but a
  sliding piece's dead branch is found no sooner.
- The work is in `tried`, not in `nodes`: 110 combinations are looked at
  for every node reached with no bevel, 1070 at 0.5 mm and 1320 at 0.9 mm,
  and over 99 % are dropped at once (about 80 % off the tray, 17 % above a
  piece they must hold). `tried` grows with the number of left edges,
  which grows with the bevel in steps. The next experiments belong there:
  try only the left edges that something placed, or something that can
  still be placed, could hold.
- The step is what costs with large bevels: `octagons-2x3.txt` (bevel
  5 mm) gives the same 12 packings in 0.15 s on a 5 mm step and in 137 s
  on a 1 mm step, 10 threads both. Many small pieces cost too: the 13
  pieces of `octagons-grid.txt` do not finish in 240 s even on the 5 mm
  step.
- Mixed sizes (`random_octagons.py`, tray 65 by 41 mm, 1 mm step, 10
  threads, 20 s a run): seeds 1, 2 and 3 kept 8, 6 and 9 octagons of
  widths 9 to 32 mm, covering 74 to 79 % of the tray. A piece that fits is
  found in under a second up to about 8 pieces. Proving that a piece does
  not fit, and listing every packing, often passes 20 s: with a quarter
  of the tray spare the bare-area bound cuts little. Seed 2 ran to the
  end: 24 packings, 2 arrangements, 8.9 s.
- The order of centers costs on tight puzzles (nine, tray 83.1, no bevel,
  10 threads: 15.0 s against 3.2 s) and was faster on `octagons-nested`
  (0.05 s against 0.15 s, one thread).
- A bevel of 0.9 mm in the 82.6 mm tray does fit (14 packings of one
  arrangement when the run was cut), as the plan worked out by hand. The
  run to the end is not done.
