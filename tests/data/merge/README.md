# Merge fixtures

Pairs of copies of one puzzle, each solved and edited apart, as two people
would before merging their files (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md).
`shapelogic_cli --merge` (`tests/cli/test_cli.py`, `test_merge`) and the
app's merge spec read them. In each pair, `_a` is the puzzle a merge goes
into and `_b` the other file.

| Files | Made from | `_a` | `_b` |
|---|---|---|---|
| `cube_a`, `cube_b` | `puzzles/PelikanBurr.xmpuzzle`, its problem as two copies without results, "Pelikan 1" and "Pelikan 2" | "Pelikan 1" solved | "Pelikan 2" solved; the shape "Cage" renamed "Box"; a problem added, "Pelikan grouped" (a copy of "Pelikan 1" with its first piece in group 1) |
| `slide_a`, `slide_b` | a sliding puzzle of two boards (3 by 2 and 2 by 2), a unit piece and a domino, a problem on each board | "Board 1" solved, a game of 2 moves played on it | "Board 2" solved, a game of 3 moves played on it |
| `stack_a`, `stack_b` | `puzzles/stacking/stack_two_boards.xmpuzzle` (a tower of three, a Panex swap of six) | "Hanoi" solved | a rod set "Two rods" added, and a problem on it, "One disc" |
| `unknown_a`, `unknown_b` | `cube_a` and `cube_b` as plain XML, with data this version does not read put in, as another program or a newer version writes it (the app keeps it and writes it back: decision 0008) | an attribute on the puzzle (`madeWith`), on the first shape (`shine`) and on "Pelikan 1" (`rating="4"`); an element at the end (`<laterTool>`) | an attribute on the shape "Box" (`finish`) and on "Pelikan 1" (`rating="5"`, the name A has); an element in "Pelikan 1" and in "Pelikan grouped" (`<hint>`); the same `<laterTool>` as A, and `<printer>` |

Each pair shares the uids of its parts, as two copies of one file do. The
games are moves files as the Play tab writes them, checked by the engine's
replay.

They are made by the engine, not by hand: the hidden case
`[.merge-fixtures]` in `tests/unit/app/test_merge_fixtures.cpp` writes them
again (new uids, so new files), from the repository's root:

```bash
SHAPELOGIC_SLIDE_DIR=$(mktemp -d) SHAPELOGIC_PANEX_DIR=$(mktemp -d) \
  build/dev/tests/sl_tests "[.merge-fixtures]"
```

No suite runs it. Made again, the files change, and so may the words of
the tests that read them. The unknown pair is made from the cube pair as
it is by the second case of that file, which runs alone by its name
(`sl_tests "merge fixtures: the pair with unrecognized data made from the
cube pair"`): the same cube pair, the same files.
