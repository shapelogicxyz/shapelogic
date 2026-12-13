#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The `shapelogic_cli` command line on the fixtures: options, refusals, the modes.

What it prints is compared with the recorded runs by the regression suite
(`just regress-text`, tests/regression); this checks the rest: burrTxt's
option rules and exit codes, sliding and stacking puzzles solved with their
options, and --save followed by -a and -x.

The test_* functions run side by side, each with search folders of its own
(cli_env), and each prints its time as it ends: a run cut short by ctest's
time limit shows which ones finished and how long they took.

    python3 tests/cli/test_cli.py --cli build/dev/cli/shapelogic_cli
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import traceback
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PUZZLES = ROOT / "tests" / "data" / "puzzles"
CUBE = PUZZLES / "CubeInCage.xmpuzzle"  # 96 assemblies, 1 solution (level 4.9.3)

CLI: Path = Path()
failures: list[str] = []
failures_lock = threading.Lock()

# search folders of this run's own, never the user's cache: the suites run
# side by side, and two solves of one problem cannot work in the same
# folders (decision 0035). The test functions run side by side too, so each
# has a folder of its own in FOLDERS (own_folder), set by run_test.
FOLDERS = tempfile.TemporaryDirectory(prefix="sl_cli_")
running = threading.local()


def own_folder() -> Path:
    """The running test function's folder: its search folders and its offload folder."""
    folder: Path = running.folder
    return folder


def cli_env() -> dict[str, str]:
    """The CLI's environment for the running test function: its own search folders."""
    return {**os.environ, "SHAPELOGIC_SLIDE_DIR": str(own_folder() / "sliding"),
            "SHAPELOGIC_PANEX_DIR": str(own_folder() / "panex")}


def slide_files() -> list[tuple[str, int, int]]:
    """The files in the running test function's sliding search folder: name, size, time."""
    slides = own_folder() / "sliding"
    return sorted((str(p.relative_to(slides)), p.stat().st_size, p.stat().st_mtime_ns)
                  for p in slides.rglob("*") if p.is_file())


def files_in(folder: Path) -> list[str]:
    """The files under a folder, by their paths in it."""
    return sorted(str(p.relative_to(folder)) for p in folder.rglob("*") if p.is_file())


def run(*args: str | Path, timeout: float = 300) -> subprocess.CompletedProcess:
    return subprocess.run([str(CLI), *map(str, args)], capture_output=True, text=True, timeout=timeout,
                          check=False, env=cli_env())


def check(name: str, cond: bool, detail: str = "") -> None:
    if not cond:
        with failures_lock:
            failures.append(f"{name}: {detail}")
            print(f"FAIL {name}  {detail}", flush=True)


def test_help_and_mistakes() -> None:
    r = run("-h")
    check("help", r.returncode == 0 and r.stdout.startswith("shapelogic_cli [options] file") and
          "--merge B.xmpuzzle [--out C.xmpuzzle]" in r.stdout and
          "--swaps 2|3 [--problem n] [--out C.xmpuzzle]" in r.stdout, r.stdout[:80])
    check("help brick", "brick puzzles:" in run("-h", "brick").stdout)
    r = run("--help", "slider")
    check("help sliding", "sliding puzzles:" in r.stdout and "--nested-slides" in r.stdout and
          "--slide-max-depth N" in r.stdout and "--slide-window N" in r.stdout and
          "--slide-meeting-only" in r.stdout and "--slide-window-from-saved" in r.stdout and
          "--slide-ranked" in r.stdout and "--slide-relaxed" in r.stdout and
          "--slide-parts N" in r.stdout and "--slide-memory-mb N" in r.stdout and
          "Sliding Puzzle Solver" in r.stdout and "Fast" not in r.stdout, r.stdout[-200:])
    r = run("-h", "stacking")
    check("help stacking", "stacking puzzles:" in r.stdout and "Panex Solver" in r.stdout and
          "--panex-dir" in r.stdout and "--restart" in r.stdout, r.stdout[-200:])
    r = run()
    check("no file", r.returncode == 1 and "shapelogic_cli [options]" in r.stdout, str(r.returncode))
    for args, text in ((["--json", "-x"], "--json cannot be combined"),
                       (["-oa"], "cannot be clustered"),
                       (["-dz"], "unknown option -z"),
                       (["--bogus"], "unknown option --bogus"),
                       (["--solver", "nope"], "unknown solver 'nope' for a brick puzzle"),
                       (["-o", "5"], "there is no problem 5"),
                       (["--restart"], "go with --save"),
                       # given, even as the default, it goes with --save
                       (["--limit", "10"], "go with --save"),
                       (["--limit", "3"], "go with --save"),
                       (["--nested-slides"], "--nested-slides is for sliding puzzles; this is a brick"),
                       (["--partial-nested"], "--partial-nested is for sliding puzzles"),
                       (["--high-memory"], "--high-memory is for sliding and stacking puzzles"),
                       (["--optimized-paths"], "--optimized-paths is for sliding puzzles"),
                       (["--slide-grid", "3"], "--slide-grid is for sliding puzzles"),
                       (["--slide-grid", "1"], "--slide-grid requires a number from 2 to 1024"),
                       # a disk budget is a number of GB from 0 to 1000000
                       (["--panex-disk", "-1"], "--panex-disk requires a number of GB from 0 to 1000000"),
                       (["--panex-disk", "inf"], "--panex-disk requires a number of GB"),
                       (["--panex-disk", "nan"], "--panex-disk requires a number of GB"),
                       (["--panex-disk", "2e7"], "--panex-disk requires a number of GB")):
        r = run(*args, CUBE)
        check(f"refused {args}", r.returncode == 2 and text in r.stderr, f"{r.returncode} {r.stderr!r}")
    # burrTxt ignored the Panex options on other puzzles
    r = run("-q", "--panex-dir", "x", "--panex-disk", "1", CUBE)
    check("--panex-dir on a brick puzzle", r.returncode == 0, f"{r.returncode} {r.stderr!r}")
    for name in ("SHAPELOGIC_SLIDE_DISK_GB", "SHAPELOGIC_PANEX_DISK_GB"):
        r = subprocess.run([str(CLI), "-q", str(CUBE)], capture_output=True, text=True, timeout=300,
                           check=False, env={**cli_env(), name: "-1"})
        check(f"{name}=-1 refused", r.returncode == 2 and f'{name} is "-1"' in r.stderr,
              f"{r.returncode} {r.stderr!r}")
    r = run("-t", "x", CUBE)
    check("-t not a number", r.returncode == 2 and r.stdout == "-t requires a non-negative number\n",
          repr(r.stdout))
    r = run(PUZZLES / "no-such-file.xmpuzzle")
    check("missing file", r.returncode == 2 and r.stdout.startswith("could not open input file"), r.stdout)
    r = run(PUZZLES)
    check("a folder", r.returncode == 2 and r.stdout.startswith("could not open input file"), r.stdout)


def test_stacking() -> None:
    f = PUZZLES / "test_stacking_hanoi.xmpuzzle"
    swap = PUZZLES / "stacking" / "stack_panex_swap_3.xmpuzzle"
    with tempfile.TemporaryDirectory() as tmp:
        # a Panex folder of the test's own, never the user's cache
        env = ["--panex-dir", str(Path(tmp) / "panex")]
        r = run("-q", *env, f)
        check("stacking without -d", r.returncode == 0 and
              r.stdout.startswith("1 assemblies and 0 solutions found in ") and
              r.stdout.endswith(" seconds (use -d to search for the moves)\n"), repr(r.stdout))
        r = run("-d", "-q", *env, f)
        check("stacking -d", r.returncode == 0 and "1 assemblies and 1 solutions" in r.stdout and
              "stack search: 7 moves deep" in r.stdout, repr(r.stdout))
        r = run("--json", *env, f)
        check("stacking --json", r.returncode == 0 and
              json.loads(r.stdout) | {"solvetime": 0} == {"assemblies": 1, "solutions": 1, "dotlevel": "7",
                                                         "level": 7, "totalmoves": 7, "solvetime": 0},
              r.stdout)
        r = run("-dp", *env, f)
        check("stacking -p", "level: 7\n" in r.stdout and "  1: S3 from rod 1 to rod 3\n" in r.stdout and
              "  7: S3 from rod 1 to rod 3\n" in r.stdout, r.stdout[-300:])
        r = run("-d", "--solver", "panex", *env, f)
        check("Panex Solver without Panex columns", r.returncode == 2 and "Panex Style Columns" in r.stderr,
              f"{r.returncode} {r.stderr!r}")
        r = run("-d", "-q", "--solver", "Panex Solver", *env, swap)
        check("Panex Solver", r.returncode == 0 and "panex search: 42 moves deep" in r.stdout, r.stdout)
        # --restart throws a saved search away: it goes without --save here
        r = run("-d", "-q", "--restart", *env, swap)
        check("--restart on a stacking puzzle", r.returncode == 0 and "stack search: 42 moves deep" in r.stdout,
              f"{r.returncode} {r.stderr!r}")
        check("no saved search left", not any((Path(tmp) / "panex").glob("*/state.bin")))
        check("stacking -a c", run("-a", "c", f).returncode == 0)
        r = run("-R", f)
        check("stacking -R", r.returncode == 2 and "-R and -C are for brick puzzles" in r.stderr, r.stderr)

        # --save: the GUI's Solve as a session runs it (burrTxt2 had no
        # stacking solver), then -a and -x on the file it wrote
        out = Path(tmp) / "hanoi.xmpuzzle"
        r = run("--save", out, "-d", *env, f)
        check("stacking --save", r.returncode == 0 and "problem 0: 1 assemblies and 1 solutions" in r.stdout,
              f"{r.returncode} {r.stdout!r} {r.stderr!r}")
        r = run("--save", out, "-d", *env, out)
        check("stacking --save again", "is already solved" in r.stdout and "use --restart" in r.stdout, r.stdout)
        r = run("--save", out, "--restart", "-d", *env, out)
        check("stacking --save --restart", "1 assemblies and 1 solutions" in r.stdout, r.stdout)
        r = run("-a", "s1", out)
        check("stacking -a s1", r.returncode == 0 and r.stdout == "problem 0\n001: S1 S2 S3 \n", repr(r.stdout))
        r = run("-x", "-p", out)
        check("stacking -x", r.stdout.startswith("level: 7\n  1: S3 from rod 1 to rod 3\n"), r.stdout[:80])
        r = run("--save", out, *env, f)
        check("stacking --save without -d", r.returncode == 1 and "Could not start Solver" in r.stdout and
              "Turn on Find Solutions" in r.stderr, f"{r.returncode} {r.stdout!r} {r.stderr!r}")


def test_sliding() -> None:
    slider = PUZZLES / "test_sliding_solver.xmpuzzle"
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    for solver in (None, "sliding", "Sliding Puzzle Solver"):
        args = [] if solver is None else ["--solver", solver]
        r = run("--json", *args, slider)
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        check(f"sliding --json {solver}", j.get("solutions") == 1 and j.get("dotlevel") == "81",
              f"{r.returncode} {r.stdout!r} {r.stderr!r}")
    for name in ("classic", "fast", "deep", "full"):
        r = run("--solver", name, slider)
        check(f"sliding solver name {name}", r.returncode == 2 and
              f"unknown solver '{name}' for a sliding puzzle" in r.stderr and
              "Sliding Puzzle Solver" in r.stderr, r.stderr)
    r = run("-R", slider)
    check("sliding -R", r.returncode == 2 and "-R and -C are for brick puzzles" in r.stderr, r.stderr)
    # the nested puzzle: no solution without nested slides, said so; 47 moves with
    r = run("-q", "-d", nested)
    check("nested without", r.returncode == 0 and "0 solutions" in r.stdout and
          "every reachable arrangement was searched: no solution (without --nested-slides)" in r.stdout,
          r.stdout)
    r = run("--json", "--nested-slides", nested)
    check("nested with", r.returncode == 0 and json.loads(r.stdout).get("dotlevel") == "47", r.stdout)
    # a depth limit stops the search there, saved; a larger one carries it
    # on to its own, and none to the path
    r = run("-q", "-d", "--nested-slides", "--slide-trace", "--slide-max-depth", "10", nested)
    check("--slide-max-depth 10", r.returncode == 0 and "0 solutions" in r.stdout and
          "1 start layout(s) not searched completely: The search reached its depth limit of 10 moves, "
          "so solutions may be missing\n" in r.stdout and
          "run the same command with a larger --slide-max-depth, or without it, to carry it on" in r.stdout and
          "INFO: The search reached its depth limit of 10 moves" in r.stderr and
          "INFO: The search stopped and is saved in " in r.stderr, f"{r.returncode} {r.stdout!r}")
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-max-depth", "20", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-max-depth 20", j.get("solutions") == 0 and j.get("cut") == 1 and j.get("saved") is True and
          j.get("reason") == "The search reached its depth limit of 20 moves." and
          "INFO: Carried on the saved search in " in r.stderr and
          "depth limit of 20 moves" in r.stderr, f"{r.returncode} {r.stdout!r}")
    r = run("--json", "--nested-slides", "--slide-trace", nested)
    check("carried on without a limit", r.returncode == 0 and json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: Carried on the saved search in " in r.stderr, r.stdout)
    for args, text in ((["--slide-max-depth", "x"], "--slide-max-depth requires a non-negative number"),
                       (["--slide-max-depth"], "--slide-max-depth requires a non-negative number")):
        r = run(*args, nested)
        check(f"refused {args}", r.returncode == 2 and text in r.stderr, f"{r.returncode} {r.stderr!r}")
    r = run("--slide-max-depth", "5", CUBE)
    check("--slide-max-depth on a brick puzzle", r.returncode == 2 and
          "--slide-max-depth is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)


def test_sliding_window() -> None:
    """A window of levels: the two ends meet, the path made of two halves; stopped, carried on; a window of 2."""
    slider = PUZZLES / "test_sliding_solver.xmpuzzle"
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    # a window of levels: the two ends meet after the path's 47 moves, and
    # the path is made of two halves, each traced as its own search
    whole = run("-d", "-p", "--nested-slides", nested)
    r = run("-d", "-p", "--nested-slides", "--slide-trace", "--slide-window", "3", nested)
    solved = "1 assemblies and 1 solutions found"
    check("--slide-window 3", r.returncode == 0 and solved in r.stdout and solved in whole.stdout and
          "level: 47" in whole.stdout and "level: 47" in r.stdout and "met: " not in r.stdout and
          "no solution" not in r.stdout and "not searched completely" not in r.stdout and
          "INFO: The search keeps a window of its newest 3 levels at each end" in r.stderr and
          ", window 3, oldest " in r.stderr and
          "INFO: The two ends of the search met" in r.stderr and
          "INFO: The path is made of two halves: " in r.stderr and
          "\nfirst half: start level 1: " in r.stderr and "\nsecond half: goal level 1: " in r.stderr and
          "INFO: The two halves of the path are joined: 47 moves" in r.stderr,
          f"{r.returncode} {r.stdout[-300:]!r}")
    # the path printed: as many pictures as the search that keeps every level
    # prints, from the same start to the same end (its last picture)
    made, kept = r.stdout.splitlines(), whole.stdout.splitlines()
    check("--slide-window 3 -p", len(made) == len(kept) and len(made) > 900 and
          made[:100] == kept[:100] and made[-25:-1] == kept[-25:-1], f"{len(made)} {len(kept)}")
    r = run("--json", "--nested-slides", "--slide-window", "3", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-window 3 --json", j.get("solutions") == 1 and j.get("dotlevel") == "47" and
          "cut" not in j and "met" not in j, f"{r.returncode} {r.stdout!r}")
    # asked for the meeting alone: no path is made; that is said, and it is
    # not "no solution"
    r = run("-d", "--nested-slides", "--slide-trace", "--slide-window", "3", "--slide-meeting-only", nested)
    check("--slide-meeting-only", r.returncode == 0 and "0 solutions" in r.stdout and
          "met: 47 moves (" in r.stdout and "level:" not in r.stdout and
          "1 start layout(s) slide to the goal, in 47 moves: the two ends of the search met. "
          "--slide-meeting-only ends the search there, so no path is made\n" in r.stdout and
          "no solution" not in r.stdout and "not searched completely" not in r.stdout and
          "INFO: The two ends of the search met" in r.stderr and "first half: " not in r.stderr,
          f"{r.returncode} {r.stdout!r}")
    r = run("--json", "--nested-slides", "--slide-window", "3", "--slide-meeting-only", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    met = j.get("met") or {}
    check("--slide-meeting-only --json", j.get("solutions") == 0 and j.get("dotlevel") is None and
          "cut" not in j and met.get("starts") == 1 and met.get("moves") == 47 and
          met.get("fromStart", 0) > 0 and met.get("fromGoal", 0) > 0 and
          met.get("fromStart", 0) + met.get("fromGoal", 0) == 47 and "relaxed" not in met,
          f"{r.returncode} {r.stdout!r}")
    # stopped at a depth it is saved as its own search: one that keeps every
    # level begins anew beside it, and the same command carries it on
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-window", "3", "--slide-max-depth", "12",
            nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-window 3, stopped", j.get("cut") == 1 and j.get("saved") is True and "met" not in j,
          f"{r.returncode} {r.stdout!r}")
    r = run("--json", "--nested-slides", "--slide-trace", nested)
    check("no window beside a saved window search", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and "Carried on the saved search" not in r.stderr,
          r.stdout)
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-window", "3", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-window 3, carried on", j.get("dotlevel") == "47" and j.get("solutions") == 1 and
          "met" not in j and "INFO: Carried on the saved search in " in r.stderr and
          "INFO: The two halves of the path are joined: 47 moves" in r.stderr,
          f"{r.returncode} {r.stdout!r}")
    # a puzzle searched from the start alone has no window: its path, as ever
    r = run("--json", "--slide-trace", "--slide-window", "3", slider)
    check("--slide-window on a search from the start alone", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "81" and
          "INFO: The window of levels asked for is not used" in r.stderr, r.stdout)
    for args in (["--slide-window", "1"], ["--slide-window", "x"], ["--slide-window", "1001"],
                 ["--slide-window"]):
        r = run(*args, nested)
        check(f"refused {args}", r.returncode == 2 and
              "--slide-window requires 0 or a number from 2 to 1000" in r.stderr,
              f"{r.returncode} {r.stderr!r}")
    # a window of 2 looks no repeat up: with nested slides only with a depth
    # limit, which ends a start that cannot reach the goal
    r = run("--nested-slides", "--slide-window", "2", nested)
    check("--slide-window 2 with nested slides refused", r.returncode == 2 and
          "--slide-window 2 with --nested-slides needs --slide-max-depth" in r.stderr,
          f"{r.returncode} {r.stderr!r}")
    r = run("--json", "--nested-slides", "--slide-window", "2", "--slide-max-depth", "60", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-window 2 with a depth limit", j.get("dotlevel") == "47" and j.get("solutions") == 1,
          f"{r.returncode} {r.stdout!r} {r.stderr[-300:]!r}")
    r = run("--slide-window", "3", CUBE)
    check("--slide-window on a brick puzzle", r.returncode == 2 and
          "--slide-window is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)


def test_sliding_window_from_saved() -> None:
    """A saved search that keeps every level carried on with a window of levels, kept or deleted."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    # a saved search that keeps every level, carried on with a window of
    # levels from where it stopped: with --slide-keep-saved it is left as it
    # is, every file of it (without, the search made from it deletes it
    # once it no longer needs it: below)
    slides = own_folder() / "sliding"

    r = run("--json", "--nested-slides", "--slide-max-depth", "20", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("saved to 20, every level kept", j.get("cut") == 1 and j.get("saved") is True,
          f"{r.returncode} {r.stdout!r}")
    kept = slide_files()
    r = run("-d", "--nested-slides", "--slide-trace", "--slide-window", "3", "--slide-window-from-saved",
            "--slide-keep-saved", nested)
    check("--slide-window-from-saved", r.returncode == 0 and "level: 47" in r.stdout and
          "carried on with a window of 3 levels from the saved search in " in r.stdout and
          ", which is left as it is\n" in r.stdout and "freed:" not in r.stdout and
          "The saved search that keeps every level is left as it was.\n" in r.stderr and
          "is carried on with a window of 3 levels in " in r.stderr and
          "the start end 10 moves deep, the goal end 10" in r.stderr and
          "INFO: Carried on the saved search in " in r.stderr and
          "INFO: The two halves of the path are joined: 47 moves" in r.stderr and slide_files() == kept,
          f"{r.returncode} {r.stdout[-300:]!r} {r.stderr[-300:]!r}")
    # stopped with the window, the same command carries the window's own on
    r = run("--json", "--nested-slides", "--slide-window", "3", "--slide-window-from-saved",
            "--slide-keep-saved", "--slide-max-depth", "30", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-window-from-saved, stopped", j.get("cut") == 1 and j.get("saved") is True and
          j.get("fromSaved") == 1 and "freed" not in j, f"{r.returncode} {r.stdout!r}")
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-window", "3", "--slide-window-from-saved",
            "--slide-keep-saved", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-window-from-saved, carried on", j.get("dotlevel") == "47" and j.get("solutions") == 1 and
          "fromSaved" not in j and "freed" not in j and
          "INFO: Carried on the saved search in " in r.stderr and
          slide_files() == kept, f"{r.returncode} {r.stdout!r}")
    # without --slide-keep-saved (stage 6b): the search made from it deletes
    # it once each of its ends has made a level, and says what that freed
    # (the levels it holds links to are its own from then on); the path is
    # the same
    full_bytes = sum(size for _, size, _ in kept)
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-window", "3", "--slide-window-from-saved",
            nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    freed = j.get("freed") or [{}]
    check("--slide-window-from-saved deletes the saved search", j.get("dotlevel") == "47" and
          j.get("fromSaved") == 1 and len(freed) == 1 and freed[0].get("deleted") is True and
          freed[0].get("folder") == str(slides / Path(kept[0][0]).parent) and
          0 < freed[0].get("bytes", 0) < full_bytes and "why" not in freed[0] and
          "deletes it once it no longer needs it" in r.stderr and
          ", which kept every level, is deleted (" in r.stderr and slide_files() == [],
          f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")
    r = run("--json", "--nested-slides", "--slide-max-depth", "20", nested)
    check("saved to 20 again", r.returncode == 0 and slide_files() != [], f"{r.returncode} {r.stdout!r}")
    # the saved search that keeps every level goes on as ever
    r = run("--json", "--nested-slides", "--slide-trace", nested)
    check("every level kept, carried on after", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and "INFO: Carried on the saved search in " in r.stderr and
          slide_files() == [], f"{r.returncode} {r.stdout!r}")
    # nothing saved to carry on: refused, nothing searched
    r = run("-d", "--nested-slides", "--slide-window", "3", "--slide-window-from-saved", nested)
    check("--slide-window-from-saved with nothing saved", r.returncode == 1 and "level:" not in r.stdout and
          "shapelogic_cli: --slide-window-from-saved: There is no saved search of this start" in r.stderr and
          slide_files() == [], f"{r.returncode} {r.stdout!r} {r.stderr!r}")
    for args, text in ((["--slide-window-from-saved"], "--slide-window-from-saved needs --slide-window N"),
                       (["--slide-window", "3", "--slide-window-from-saved", "--restart"],
                        "--slide-window-from-saved carries a saved search on, and --restart throws")):
        r = run("--nested-slides", *args, nested)
        check(f"refused {args}", r.returncode == 2 and text in r.stderr, f"{r.returncode} {r.stderr!r}")
    r = run("--slide-window-from-saved", CUBE)
    check("--slide-window-from-saved on a brick puzzle", r.returncode == 2 and
          "--slide-window-from-saved is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)


def test_sliding_ranked_and_relaxed() -> None:
    """Ranked keys and the relaxed puzzle on a board without cells: the same path, named apart."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    # ranked keys: the fixture is no board of grid cells, so its search runs
    # in its own keys, says why, and comes to the same path; its search is
    # named apart (asked for, ranked keys name it), so nothing is carried on
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-ranked", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-ranked on a board without cells", j.get("dotlevel") == "47" and
          "INFO: The keys are not ranked: the board has no grid of cells (optimized paths)." in r.stderr and
          "\nkey: 35 of 64 bits\n" in r.stderr, f"{r.returncode} {r.stdout!r} {r.stderr[-300:]!r}")
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-grid", "3", "--slide-ranked", nested)
    check("--slide-ranked on a grid its pieces lie across", r.returncode == 0 and
          "INFO: The keys are not ranked: piece 1 lies across cells of the grid." in r.stderr,
          f"{r.returncode} {r.stderr[-300:]!r}")
    r = run("--json", "--nested-slides", "--slide-ranked", "--slide-max-depth", "10", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-ranked, stopped", j.get("cut") == 1 and j.get("saved") is True, r.stdout)
    r = run("--json", "--nested-slides", "--slide-trace", nested)
    check("no ranked keys beside a saved search with them", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and "Carried on the saved search" not in r.stderr,
          r.stdout)
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-ranked", nested)
    check("--slide-ranked, carried on", r.returncode == 0 and json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: Carried on the saved search in " in r.stderr and slide_files() == [], r.stdout)
    r = run("--slide-ranked", CUBE)
    check("--slide-ranked on a brick puzzle", r.returncode == 2 and
          "--slide-ranked is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    # the relaxed puzzle: the fixture is no board of grid cells, so its search
    # runs as it is, says why, and comes to the same path with nothing said
    # of a relaxed solution; its search is named apart (asked for, it names
    # the search), so nothing is carried on by a search without it
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-relaxed", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-relaxed on a board without cells", j.get("dotlevel") == "47" and "relaxed" not in j and
          "INFO: The search is not the relaxed puzzle's: the board has no grid of cells (optimized paths)."
          in r.stderr and "\nkey: 35 of 64 bits\n" in r.stderr,
          f"{r.returncode} {r.stdout!r} {r.stderr[-300:]!r}")
    r = run("--json", "--slide-trace", "--slide-relaxed", nested)
    check("--slide-relaxed without nested slides", r.returncode == 0 and
          "INFO: The search is not the relaxed puzzle's: the search has no nested slides." in r.stderr,
          f"{r.returncode} {r.stderr[-300:]!r}")
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-one-end", "--slide-relaxed", nested)
    check("--slide-relaxed from the start alone", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: The search is not the relaxed puzzle's: the search goes from the start alone." in r.stderr,
          f"{r.returncode} {r.stderr[-300:]!r}")
    r = run("--json", "--nested-slides", "--slide-relaxed", "--slide-max-depth", "10", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-relaxed, stopped", j.get("cut") == 1 and j.get("saved") is True, r.stdout)
    r = run("--json", "--nested-slides", "--slide-trace", nested)
    check("no relaxed puzzle beside a saved search asked for it", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and "Carried on the saved search" not in r.stderr,
          r.stdout)
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-relaxed", nested)
    check("--slide-relaxed, carried on", r.returncode == 0 and json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: Carried on the saved search in " in r.stderr and slide_files() == [], r.stdout)
    r = run("--slide-relaxed", CUBE)
    check("--slide-relaxed on a brick puzzle", r.returncode == 2 and
          "--slide-relaxed is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)


def test_sliding_parts() -> None:
    """Levels made in parts and with little memory: the same levels, one saved search whatever the parts."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    # levels made in parts: the same levels, traced with their passes, and
    # the same path; with a memory of 1 MB the levels go to the disk, and the
    # log tells what the making of a level took there; one saved search
    # whatever the parts (stopped with 4, carried on with 2, and left to the
    # disk, which has room: every level at once)
    def level_lines(text: str) -> list[str]:
        return [line.split(", disk ")[0] for line in text.splitlines()
                if line.startswith(("start level", "goal level"))]
    whole = run("--json", "--nested-slides", "--slide-trace", nested)
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-parts", "4", "--slide-memory-mb", "1",
            nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    lines = [line for line in r.stderr.splitlines() if line.startswith(("start level", "goal level"))]
    check("--slide-parts 4", j.get("dotlevel") == "47" and len(lines) > 40 and
          level_lines(r.stderr) == level_lines(whole.stderr) and lines[-1].endswith(", parts 4") and
          all(", parts " in line for line in lines) and ", parts " not in whole.stderr and
          "of the disk at its most, in 4 parts; the next may take " in r.stderr and
          " in 4 parts (" in r.stderr and slide_files() == [], f"{r.returncode} {r.stdout!r} {r.stderr[-300:]!r}")
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-parts", "4", "--slide-max-depth", "20",
            nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-parts 4, stopped", j.get("cut") == 1 and j.get("saved") is True, r.stdout)
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-parts", "2", "--slide-max-depth", "30",
            nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-parts 2, carried on and stopped", j.get("cut") == 1 and j.get("saved") is True and
          "INFO: Carried on the saved search in " in r.stderr and ", parts 2" in r.stderr and
          ", parts 4" not in r.stderr, f"{r.returncode} {r.stdout!r}")
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-parts", "0", nested)
    check("--slide-parts 0, carried on", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: Carried on the saved search in " in r.stderr and ", parts " not in r.stderr and
          level_lines(r.stderr) == level_lines(whole.stderr)[30:] and slide_files() == [],
          f"{r.returncode} {r.stdout!r}")
    # left to the disk by default: with room, the same levels as made at
    # once asked for by number, and nothing said of parts
    r = run("--json", "--nested-slides", "--slide-trace", "--slide-parts", "1", nested)
    check("--slide-parts 1, as the default with room", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and ", parts " not in r.stderr and
          "parts: the disk is tight" not in r.stderr and "parts: the disk is tight" not in whole.stderr and
          level_lines(r.stderr) == level_lines(whole.stderr) and slide_files() == [],
          f"{r.returncode} {r.stdout!r}")
    r = run("--help", "sliding")
    check("help: parts left to the disk by default", "0, the\n          default, leaves it to the disk" in r.stdout,
          r.stdout[-200:])
    for args, text in ((["--slide-parts", "65"], "--slide-parts requires a number from 0 to 64"),
                       (["--slide-parts"], "--slide-parts requires a number from 0 to 64"),
                       (["--slide-memory-mb", "0"], "--slide-memory-mb requires a number of MB from 1 to 1000000")):
        r = run(*args, nested)
        check(f"refused {args}", r.returncode == 2 and text in r.stderr, f"{r.returncode} {r.stderr!r}")
    for option, value in (("--slide-parts", "4"), ("--slide-parts", "1"), ("--slide-parts", "0"),
                          ("--slide-memory-mb", "4")):
        r = run(option, value, CUBE)
        check(f"{option} on a brick puzzle", r.returncode == 2 and
              f"{option} is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)


def test_sliding_relaxed_board() -> None:
    """A board of cells whose relaxed puzzle is a move short: --slide-relaxed, --slide-efficiency, carried on."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    # a board of grid cells made by hand whose relaxed puzzle is a move short
    # of the board (a cup leaves a small piece at a stop the heart cannot
    # take): the relaxed path of 2 moves replayed as the board's 3, the move
    # added told, and with a window of levels the same; without the option
    # the 3 moves and nothing said of the relaxed puzzle
    heart = PUZZLES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    r = run("--json", "--nested-slides", "--optimized-paths", heart)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("a board of cells", j.get("dotlevel") == "3" and "relaxed" not in j and
          "relaxedMoves" not in j and "addedMoves" not in j, r.stdout)
    for extra in ([], ["--slide-window", "3"]):
        r = run("--json", "--nested-slides", "--optimized-paths", "--slide-relaxed", *extra, heart)
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        check(f"--slide-relaxed {extra} replayed", j.get("dotlevel") == "3" and j.get("relaxed") == 1 and
              j.get("relaxedMoves") == 2 and j.get("addedMoves") == 1, r.stdout)
        r = run("-d", "-p", "--nested-slides", "--optimized-paths", "--slide-relaxed", *extra, heart)
        check(f"--slide-relaxed {extra} told", r.returncode == 0 and
              "relaxed: 2 moves in the relaxed puzzle, 1 more on the board: at most 1 "
              "more than the fewest\nlevel: 3\n" in r.stdout and "1 solutions" in r.stdout,
              r.stdout[-400:])
    # --slide-efficiency: the window, ranked keys and the relaxed puzzle at
    # once (the trace says each), the same solution; without nested slides
    # it plays no part; with --slide-window-from-saved it needs no
    # --slide-window; refused on a brick puzzle; in the help
    r = run("--json", "--nested-slides", "--optimized-paths", "--slide-efficiency", heart)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-efficiency", j.get("dotlevel") == "3" and j.get("relaxed") == 1 and
          j.get("relaxedMoves") == 2 and j.get("addedMoves") == 1, r.stdout)
    r = run("-d", "--nested-slides", "--optimized-paths", "--slide-efficiency", "--slide-trace", heart)
    check("--slide-efficiency traced", r.returncode == 0 and ", relaxed" in r.stderr and
          "The path is made of two halves searched on the board itself" in r.stderr, r.stderr[-600:])
    r = run("--json", "--optimized-paths", "--slide-efficiency", heart)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    plain = run("--json", "--optimized-paths", heart)
    same = {k: v for k, v in j.items() if k != "solvetime"}
    plain_j = json.loads(plain.stdout) if plain.returncode == 0 else {}
    plain_j.pop("solvetime", None)
    check("--slide-efficiency without nested slides", r.returncode == 0 and "relaxed" not in j and
          same == plain_j, r.stdout)
    with tempfile.TemporaryDirectory() as tmp:
        env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}
        r = subprocess.run([str(CLI), "-d", "--nested-slides", "--optimized-paths",
                            "--slide-efficiency", "--slide-window-from-saved", str(heart)],
                           capture_output=True, text=True, timeout=300, env=env)
        check("--slide-efficiency --slide-window-from-saved with nothing saved", r.returncode == 1 and
              "--slide-window-from-saved: There is no saved search of this start" in r.stderr and
              "needs --slide-window" not in r.stderr, r.stderr)
        # a search saved with every level kept, carried on in the mode: on this
        # board, which has the relaxed puzzle, as the relaxed puzzle's search
        # (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md), each end's newest levels written
        # again relaxed in a folder of the mode's own; the saved search is
        # left as it is, every file of it
        def folders() -> dict[str, list[tuple[str, int, int]]]:
            return {d.name: sorted((f.name, f.stat().st_size, f.stat().st_mtime_ns) for f in d.iterdir())
                    for d in Path(tmp).iterdir() if d.is_dir()}

        def slide(*args: str) -> subprocess.CompletedProcess[str]:
            return subprocess.run([str(CLI), "--json", "--nested-slides", "--optimized-paths", *args,
                                   str(heart)], capture_output=True, text=True, timeout=300, env=env)

        # (saved in the keys of before, --slide-packed-keys: its levels are
        # sorted again as they are written relaxed; the same search saved in
        # ranked keys, the default, is switched in one pass: below)
        r = slide("--slide-max-depth", "2", "--slide-packed-keys")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        kept = folders()
        check("a board of cells saved with every level kept", j.get("cut") == 1 and
              j.get("saved") is True and len(kept) == 1, f"{r.returncode} {r.stdout!r}")

        # (stage 6) --slide-carry-check: what --slide-window-from-saved would
        # make of it, told, in text and in JSON, and nothing written: every
        # file and folder under the work folder, the folder itself too, by
        # name, size and modification time, as it was
        def tree() -> list[tuple[str, int, int]]:
            root = Path(tmp)
            return sorted([(".", 0, root.stat().st_mtime_ns)] +
                          [(str(f.relative_to(root)), f.stat().st_size if f.is_file() else 0,
                            f.stat().st_mtime_ns) for f in root.rglob("*")])

        before = tree()
        name = next(iter(kept))
        r = slide("--slide-efficiency", "--slide-carry-check")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        plan = (j.get("carryCheck") or [{}])[0]
        check("--slide-carry-check --json", plan.get("carryOn") == "relaxed" and
              plan.get("from") == str(Path(tmp) / name) and plan.get("depth") == [1, 1] and
              len(plan.get("levels", [])) == 4 and
              plan.get("bytes") == sum(level["bytes"] for level in plan["levels"]) and
              plan.get("room", 0) > plan.get("bytes", 0) and plan.get("roomWhy") is None and
              plan.get("why") is None, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        r = subprocess.run([str(CLI), "-q", "--nested-slides", "--optimized-paths", "--slide-efficiency",
                            "--slide-carry-check", str(heart)], capture_output=True, text=True,
                           timeout=300, env=env)
        check("--slide-carry-check told", r.returncode == 0 and
              f"carry check: the saved search in {Path(tmp) / name} (the start end 1 moves deep, the "
              "goal end 1) would be carried on from move 2 as the relaxed puzzle's search, its "
              "newest levels written again in the relaxed puzzle's keys, in " in r.stdout and
              "carry check: level 1 of the goal end, " in r.stdout and
              "carry check: 4 levels, " in r.stdout and
              "carry check: nothing was searched or written\n" in r.stdout and
              "solutions" not in r.stdout, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        r = slide("--slide-efficiency", "--slide-carry-check", "--slide-disk-gb", "0.0000001")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        plan = (j.get("carryCheck") or [{}])[0]
        check("--slide-carry-check, no room", plan.get("carryOn") == "relaxed" and
              "have to be written again in the relaxed puzzle's keys" in (plan.get("roomWhy") or ""),
              f"{r.returncode} {r.stdout!r}")
        check("--slide-carry-check writes nothing", tree() == before, f"{before} {tree()}")
        r = slide("--slide-efficiency", "--slide-window-from-saved", "--slide-wall-extra", "0",
                  "--slide-max-depth", "2", "--slide-trace")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        now = folders()
        made = [name for name in now if name not in kept]
        check("--slide-efficiency --slide-window-from-saved, the relaxed puzzle's search made",
              j.get("carriedFrom") == [1, 1] and "wall" not in j and
              j.get("cut") == 1 and j.get("saved") is True and j.get("fromSaved") == 1 and
              "is carried on as the relaxed puzzle's search with a window of 3 levels in " in r.stderr and
              ", from move 2: " in r.stderr and len(made) == 1 and
              all(now[name] == kept[name] for name in kept) and
              (Path(tmp) / made[0] / "state.bin").read_bytes()[:8] == b"BTSLSV08",
              f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r} {now}")
        # carried on with the mode alone, to the meeting: on this board the
        # two ends hold an arrangement in common as they are carried on, so
        # they have met at their depths (1 and 1) before any level is made;
        # asked for the meeting alone, the carried-on search goes, and the
        # saved search is still as it was
        r = slide("--slide-efficiency", "--slide-meeting-only", "--slide-trace")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        met = j.get("met") or {}
        now = folders()
        check("--slide-efficiency, the carried-on search to its meeting",
              met.get("starts") == 1 and met.get("moves") == 2 and met.get("fromStart") == 1 and
              met.get("fromGoal") == 1 and
              "The two ends of the search hold an arrangement in common as they were carried on"
              in r.stderr and "the board's goal is at least 2 moves from its start" in r.stderr and
              now == kept, f"{r.returncode} {r.stdout!r} {r.stderr[-800:]!r} {now}")
        # (stage 5) what the lines say of the moves of a search carried on so:
        # the moves at its meeting (2) are the board's least, never the
        # relaxed puzzle's fewest; its path has the board's 3, at most 1 more
        def told(*args: str) -> subprocess.CompletedProcess[str]:
            return subprocess.run([str(CLI), "-d", "-p", "--nested-slides", "--optimized-paths",
                                   "--slide-efficiency", "--slide-window-from-saved", *args,
                                   str(heart)], capture_output=True, text=True, timeout=300, env=env)

        r = told("--slide-meeting-only")
        check("the carried-on search's meeting told", r.returncode == 0 and
              "met: 2 moves (1 from the start, 1 from the goal), carried on from move 2 as the "
              "relaxed puzzle: the board's fewest moves are at least 2\n" in r.stdout and
              "1 start layout(s) slide to the goal, in 2 moves or more: the two ends of the search "
              "carried on from move 2 as the relaxed puzzle met after 2, and the board's fewest "
              "moves are at least that. --slide-meeting-only ends the search there, so no path is "
              "made\n" in r.stdout and "moves in the relaxed puzzle" not in r.stdout and
              folders() == kept, f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")
        # to its path: the ends have met before either made a level, so the
        # saved search is kept through the path's halves and deleted once the
        # path is joined (stage 6b, audit B's fix): the line "freed:" with its
        # bytes
        kept_bytes = sum(size for files in kept.values() for _, size, _ in files)
        r = told()
        check("the carried-on search's path told", r.returncode == 0 and
              "relaxed: carried on from move 2 as the relaxed puzzle; the board's fewest moves are "
              "at least 2, and this path has 3: at most 1 more than the fewest\nlevel: 3\n"
              in r.stdout and "1 solutions" in r.stdout and
              "moves in the relaxed puzzle" not in r.stdout and
              f"of the saved search in {Path(tmp) / name}, which is deleted once this search no "
              "longer needs it\n" in r.stdout and
              f"freed: {kept_bytes} bytes: the saved search in {Path(tmp) / name}, which kept every "
              "level and which the search made from it no longer needs, is deleted\n" in r.stdout and
              folders() == {},
              f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")


def test_sliding_ranked_board() -> None:
    """Stage 11: the board saved in ranked keys by default, or in the keys of before."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    heart = PUZZLES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    # (stage 11) The same board saved by default: a search with nested slides
    # on a grid, from both ends of a board of cells, is keyed by rank
    # (--slide-trace's "key:" line), under the name --slide-ranked gives it;
    # --slide-packed-keys keeps the keys and the name of before. Carried on in
    # the mode, its levels are written relaxed in one pass: the room the
    # check tells is the levels' bytes alone, each level's line says "in one
    # pass", and the path, the lines and the deletion are as above.
    with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as tmp_packed:
        env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}

        def ranked(*args: str, into: str = tmp) -> subprocess.CompletedProcess[str]:
            return subprocess.run([str(CLI), "--json", "--nested-slides", "--optimized-paths", *args,
                                   str(heart)], capture_output=True, text=True, timeout=300,
                                  env={**cli_env(), "SHAPELOGIC_SLIDE_DIR": into})

        def names(folder: str) -> list[str]:
            return sorted(d.name for d in Path(folder).iterdir() if d.is_dir())

        r = ranked("--slide-max-depth", "2", "--slide-trace")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        by_default = names(tmp)
        check("saved in ranked keys by default", j.get("cut") == 1 and j.get("saved") is True and
              len(by_default) == 1 and " of 64 bits, ranked\n" in r.stderr,
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        r = ranked("--slide-max-depth", "2", "--slide-trace", "--slide-packed-keys", into=tmp_packed)
        packed = names(tmp_packed)
        check("--slide-packed-keys keeps the keys of before", r.returncode == 0 and
              len(packed) == 1 and packed != by_default and ", ranked\n" not in r.stderr,
              f"{r.returncode} {r.stderr[-400:]!r} {packed} {by_default}")
        r = ranked("--slide-max-depth", "2", "--slide-ranked", into=tmp_packed)
        check("--slide-ranked names the same search", r.returncode == 0 and
              sorted(names(tmp_packed)) == sorted(packed + by_default),
              f"{r.returncode} {names(tmp_packed)} {by_default}")
        # carried on by default from where it stopped, and --slide-packed-keys
        # begins beside it
        r = ranked("--slide-max-depth", "2", "--slide-trace")
        check("the default carries its ranked search on", r.returncode == 0 and
              "Carried on the saved search in " in r.stderr and names(tmp) == by_default,
              f"{r.returncode} {r.stderr[-400:]!r}")
        r = ranked("--slide-efficiency", "--slide-carry-check")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        plan = (j.get("carryCheck") or [{}])[0]
        check("--slide-carry-check of a search in ranked keys", plan.get("carryOn") == "relaxed" and
              plan.get("from") == str(Path(tmp) / by_default[0]) and plan.get("depth") == [1, 1] and
              len(plan.get("levels", [])) == 4 and plan.get("bytes", 0) > 0 and
              plan.get("room") == plan.get("bytes") and plan.get("roomWhy") is None,
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        saved_bytes = sum(f.stat().st_size for f in (Path(tmp) / by_default[0]).iterdir())
        r = subprocess.run([str(CLI), "-d", "-p", "--nested-slides", "--optimized-paths",
                            "--slide-efficiency", "--slide-window-from-saved", "--slide-trace",
                            str(heart)], capture_output=True, text=True, timeout=300, env=env)
        check("a search in ranked keys carried on in one pass, to its path", r.returncode == 0 and
              r.stderr.count(" is written again in the relaxed puzzle's keys in one pass: ") == 4 and
              "relaxed: carried on from move 2 as the relaxed puzzle; the board's fewest moves are "
              "at least 2, and this path has 3: at most 1 more than the fewest\nlevel: 3\n"
              in r.stdout and
              f"freed: {saved_bytes} bytes: the saved search in {Path(tmp) / by_default[0]}, which "
              "kept every level and which the search made from it no longer needs, is deleted\n"
              in r.stdout and names(tmp) == [],
              f"{r.returncode} {r.stdout!r} {r.stderr[-800:]!r}")
    check("--slide-packed-keys in the help",
          "--slide-packed-keys  with --optimized-paths" in run("-h", "sliding").stdout)


def test_sliding_switch() -> None:
    """The switch into the relaxed puzzle's search: its lines, --slide-carry-check, --slide-keep-saved, --slide-free-disk."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    heart = PUZZLES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    # (stage 6) the switch's lines: a deeper board of cells (the unit tests'
    # deep cell board, 10 moves), saved 3 moves deep at each end, carried on
    # as the relaxed puzzle's from move 6 and a level more at each end: the
    # line that says so, and what each end's first level found again in the
    # levels taken along (the wall's counts by level), in text and in JSON
    # (stage 6b) Each end having made its first level by then, the search
    # deletes the saved search it was made from: the line "freed:" and in
    # JSON "freed", with the folder and the bytes its files took. With
    # --slide-keep-saved nothing is deleted and nothing else differs.
    # (stage 11) The saved search in ranked keys, the default (switched in
    # one pass), and with --slide-packed-keys in the keys of before: the
    # same lines either way.
    cells = PUZZLES / "sliding" / "slide_carried_cells.xmpuzzle"
    for as_json, keep, packed_keys in ((a, k, p) for a in (False, True) for k in (False, True)
                                       for p in (False, True)):
        if True:
            with tempfile.TemporaryDirectory() as tmp:
                env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}

                def deep(*args: str) -> subprocess.CompletedProcess[str]:
                    return subprocess.run([str(CLI), "--json" if as_json else "-d", "--nested-slides",
                                           "--slide-grid", "3", *args, str(cells)],
                                          capture_output=True, text=True, timeout=300, env=env)

                def saved() -> dict[str, list[tuple[str, int, int]]]:
                    return {d.name: sorted((f.name, f.stat().st_size, f.stat().st_mtime_ns)
                                           for f in d.iterdir())
                            for d in Path(tmp).iterdir() if d.is_dir()}

                r = deep("--slide-max-depth", "6", *(["--slide-packed-keys"] if packed_keys else []))
                before = saved()
                full = list(before)
                check("the deep cell board saved 6 moves deep", r.returncode == 0 and len(full) == 1,
                      f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
                full_bytes = sum(size for _, size, _ in before[full[0]])
                r = deep("--slide-efficiency", "--slide-window-from-saved", "--slide-max-depth", "8",
                         *(["--slide-keep-saved"] if keep else []))
                after = saved()
                # the saved search: as it was when kept, else gone, the search
                # made from it alone left
                left = (after.get(full[0]) == before[full[0]] and len(after) == 2 if keep
                        else full[0] not in after and len(after) == 1)
                if as_json:
                    j = json.loads(r.stdout) if r.returncode == 0 else {}
                    wall = j.get("wall") or []
                    freed = [] if keep else [{"folder": str(Path(tmp) / full[0]), "deleted": True,
                                              "bytes": full_bytes}]
                    check(f"the switch's JSON{', kept' if keep else ''}",
                          j.get("fromSaved") == 1 and j.get("carriedFrom") == [3, 3] and
                          sorted(w["end"] for w in wall) == ["goal", "start"] and
                          all(w["cut"] == 3 and [lv["level"] for lv in w["levels"]] == [1, 0] and
                              all(set(lv) == {"level", "twoWay", "oneWay", "inLevel"}
                                  for lv in w["levels"])
                              for w in wall) and j.get("freed", []) == freed and left,
                          f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r} {after}")
                else:
                    told = (", which is left as it is\n" if keep
                            else ", which is deleted once this search no longer needs it\n")
                    freed = (f"freed: {full_bytes} bytes: the saved search in {Path(tmp) / full[0]}, "
                             "which kept every level and which the search made from it no longer "
                             "needs, is deleted\n")
                    check(f"the switch's lines{', kept' if keep else ''}", r.returncode == 0 and
                          "carried on as the relaxed puzzle's search with a window of 3 levels from "
                          f"move 6 (the start end 3 moves deep, the goal end 3) of the saved search "
                          f"in {Path(tmp) / full[0]}{told}" in r.stdout and
                          "wall: the start end's first level, 4 moves deep there, found again in the "
                          "levels taken along: level 1: " in r.stdout and
                          "wall: the goal end's first level, 4 moves deep there, found again in the "
                          "levels taken along: level 1: " in r.stdout and
                          " two-way, " in r.stdout and " one-way; level 0: " in r.stdout and
                          (freed in r.stdout) == (not keep) and ("freed:" in r.stdout) == (not keep) and
                          left, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r} {after}")
                # carried on to the path, with the mode alone: the same level
                # either way, nothing more deleted or told
                r = deep("--slide-efficiency")
                done = saved()
                if as_json:
                    j = json.loads(r.stdout) if r.returncode == 0 else {}
                    check(f"carried on to the path{', kept' if keep else ''}",
                          j.get("dotlevel") == "10" and "freed" not in j and
                          (done == {full[0]: before[full[0]]} if keep else done == {}),
                          f"{r.returncode} {r.stdout!r} {done}")
                else:
                    check(f"carried on to the path{', kept' if keep else ''}", r.returncode == 0 and
                          "level: 10\n" in r.stdout and "freed:" not in r.stdout,
                          f"{r.returncode} {r.stdout[-300:]!r}")
    # what --slide-carry-check asks for, and what it refuses
    with tempfile.TemporaryDirectory() as tmp:
        env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}
        r = subprocess.run([str(CLI), "-q", "--nested-slides", "--optimized-paths", "--slide-efficiency",
                            "--slide-carry-check", str(heart)], capture_output=True, text=True,
                           timeout=300, env=env)
        check("--slide-carry-check with nothing saved", r.returncode == 0 and
              "carry check: nothing to carry on: no search of this start is saved" in r.stdout and
              not any(Path(tmp).iterdir()), f"{r.returncode} {r.stdout!r}")
    for args, text in ((["--slide-carry-check"], "--slide-carry-check needs --slide-window N or "
                                                  "--slide-efficiency"),
                       (["--slide-efficiency", "--slide-carry-check", "--restart"],
                        "--slide-carry-check writes nothing, and --restart and --save do")):
        r = run(*args, heart)
        check(f"refused: {args}", r.returncode == 2 and text in r.stderr, r.stderr)
    r = run("--slide-carry-check", CUBE)
    check("--slide-carry-check on a brick puzzle", r.returncode == 2 and
          "--slide-carry-check is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    check("--slide-carry-check in the help", "--slide-carry-check\n" in run("-h", "sliding").stdout)
    r = run("--nested-slides", "--slide-keep-saved", heart)
    check("--slide-keep-saved without a window", r.returncode == 2 and
          "--slide-keep-saved needs --slide-window N or --slide-efficiency" in r.stderr, r.stderr)
    r = run("--slide-keep-saved", CUBE)
    check("--slide-keep-saved on a brick puzzle", r.returncode == 2 and
          "--slide-keep-saved is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    check("--slide-keep-saved in the help", "--slide-keep-saved\n" in run("-h", "sliding").stdout and
          "the line \"freed:\" says" in run("-h", "sliding").stdout)
    # --slide-free-disk (Free Disk and Continue): of the switch alone, never
    # with --slide-keep-saved, of sliding puzzles; with room beside the saved
    # search nothing is cut (the unit tests cut on small disks)
    for args, text in ((["--slide-efficiency", "--slide-free-disk"],
                        "--slide-free-disk needs --slide-window-from-saved"),
                       (["--slide-efficiency", "--slide-window-from-saved", "--slide-free-disk",
                         "--slide-keep-saved"],
                        "--slide-free-disk deletes part of the saved search, and "
                        "--slide-keep-saved keeps it")):
        r = run("--nested-slides", *args, heart)
        check(f"refused: {args}", r.returncode == 2 and text in r.stderr, r.stderr)
    r = run("--slide-free-disk", CUBE)
    check("--slide-free-disk on a brick puzzle", r.returncode == 2 and
          "--slide-free-disk is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    check("--slide-free-disk in the help", "--slide-free-disk\n" in run("-h", "sliding").stdout and
          "the line \"cut:\" says so" in run("-h", "sliding").stdout)
    with tempfile.TemporaryDirectory() as tmp:
        env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}

        def roomy(*args: str) -> subprocess.CompletedProcess[str]:
            return subprocess.run([str(CLI), "-d", "--nested-slides", "--slide-grid", "3", *args,
                                   str(cells)], capture_output=True, text=True, timeout=300,
                                  env=env)

        r = roomy("--slide-max-depth", "6")
        check("the deep cell board saved for --slide-free-disk", r.returncode == 0,
              f"{r.returncode} {r.stderr[-400:]!r}")
        r = roomy("--slide-efficiency", "--slide-window-from-saved", "--slide-free-disk")
        check("--slide-free-disk with room: the switch as built", r.returncode == 0 and
              "carried on as the relaxed puzzle's search with a window of 3 levels from move 6 "
              in r.stdout and "level: 10\n" in r.stdout and "cut:" not in r.stdout and
              "freed: " in r.stdout and not any(Path(tmp).iterdir()),
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        # the disk stop of the full search (levels in files, a disk budget of a
        # thousand bytes or so) tells Free Disk and Continue and its switches:
        # the board's own window, and as the relaxed puzzle; on that budget
        # neither has room (each needs the 100 MB the search always leaves)
        own = "--slide-window 3 --slide-window-from-saved --slide-free-disk"
        relaxed = "--slide-window 3 --slide-ranked --slide-relaxed --slide-window-from-saved --slide-free-disk"
        j: dict = {}
        for budget in ("0.000001", "0.0000015", "0.0000008"):
            for f in Path(tmp).iterdir():
                shutil.rmtree(f)
            r = roomy("--json", "--slide-files", "--slide-disk-gb", budget)
            j = json.loads(r.stdout) if r.returncode == 0 else {}
            if j.get("freeDisk") and j.get("freeDiskRelaxed"):
                break
        told = [j.get("freeDisk") or {}, j.get("freeDiskRelaxed") or {}]
        check("the disk stop's --json tells Free Disk and Continue",
              j.get("cut") == 1 and j.get("saved") is True and
              [t.get("switches") for t in told] == [own, relaxed] and
              all(t.get("helps") is False and t.get("cuts") is True and
                  t.get("needBytes", 0) > 100000000 > t.get("roomBytes", 1) and
                  t.get("freesBytes", -1) >= 0 for t in told),
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        for f in Path(tmp).iterdir():
            shutil.rmtree(f)
        r = roomy("--slide-files", "--slide-disk-gb", budget)
        check("the disk stop tells Free Disk and Continue",
              r.returncode == 0 and "the search stopped there and is saved: raise the disk space it may "
              "use (SHAPELOGIC_SLIDE_DISK_GB, --slide-disk-gb or --slide-disk-percent), then run the same "
              "command again to carry it on, or add --restart to start over\n" in r.stdout and
              "going on keeping only its newest moves from here (Free Disk and Continue: the same "
              f"moves, but a start with no solution may never end) would not help either ({own}): it "
              "has no room: it needs about 100.0 MB, more than the " in r.stdout and
              "going on keeping only its newest moves from here as the relaxed puzzle (a solution "
              "may have a few more moves than the fewest: the line \"relaxed:\" says how many at "
              f"most) would not help either ({relaxed}): it has no room: " in r.stdout,
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        r = roomy("--slide-window", "3", "--slide-carry-check")
        check("--slide-carry-check tells Free Disk and Continue", r.returncode == 0 and
              "carry check: with --slide-free-disk it has room beside the saved search (it needs "
              "about 100.0 MB, of " in r.stdout,
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        # with room, the switches it names carry the search on to its path
        r = roomy(*own.split())
        check("the switches told carry it on", r.returncode == 0 and
              "carried on with a window of 3 levels from the saved search in " in r.stdout and
              "level: 10\n" in r.stdout and "cut:" not in r.stdout and not any(Path(tmp).iterdir()),
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")


def test_sliding_relaxed_from_window() -> None:
    """--slide-relaxed-from-window: a window of levels saved, switched, carried on to the path."""
    cells = PUZZLES / "sliding" / "slide_carried_cells.xmpuzzle"
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    heart = PUZZLES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    # --slide-relaxed-from-window (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md,
    # stage 5): of the switch into the relaxed puzzle's search alone, of
    # sliding puzzles; in the help. The deep cell board (one empty cell)
    # saved with a window of 3 levels, 3 moves deep at each end, in ranked
    # keys and in the keys of before (--slide-packed-keys): the carry check
    # tells the switch and what the saved search keeps, and writes nothing;
    # carried on, the window's levels are written again relaxed (in one pass
    # from ranked keys, sorted again from the others), the line says what the
    # saved search kept, the state is BTSLSV08, the JSON says "fromWindow";
    # each end having made a level, the saved search is deleted ("freed:");
    # carried on to the path, the meeting's words: the board's fewest at
    # least 10, the path's 10.
    for args, text in ((["--slide-efficiency", "--slide-relaxed-from-window"],
                        "--slide-relaxed-from-window needs --slide-window-from-saved (or "
                        "--slide-carry-check)"),
                       (["--slide-window", "3", "--slide-window-from-saved",
                         "--slide-relaxed-from-window"],
                        "--slide-relaxed-from-window needs --slide-relaxed or --slide-efficiency")):
        r = run("--nested-slides", *args, heart)
        check(f"refused: {args}", r.returncode == 2 and text in r.stderr, r.stderr)
    r = run("--slide-relaxed-from-window", CUBE)
    check("--slide-relaxed-from-window on a brick puzzle", r.returncode == 2 and
          "--slide-relaxed-from-window is for sliding puzzles; this is a brick puzzle" in r.stderr,
          r.stderr)
    check("--slide-relaxed-from-window in the help",
          "--slide-relaxed-from-window\n" in run("-h", "sliding").stdout)
    for packed_keys in (False, True):
        with tempfile.TemporaryDirectory() as tmp:
            env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}
            keys = "in the keys of before" if packed_keys else "in ranked keys"

            def windowed(*args: str) -> subprocess.CompletedProcess[str]:
                return subprocess.run([str(CLI), "-d", "--nested-slides", "--slide-grid", "3", *args,
                                       str(cells)], capture_output=True, text=True, timeout=300,
                                      env=env)

            def folders() -> list[str]:
                return sorted(d.name for d in Path(tmp).iterdir() if d.is_dir())

            r = windowed("--slide-window", "3", "--slide-max-depth", "6",
                         *(["--slide-packed-keys"] if packed_keys else []))
            saved = folders()
            check(f"the deep cell board saved with a window, {keys}", r.returncode == 0 and
                  len(saved) == 1, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
            window = Path(tmp) / saved[0]
            window_bytes = sum(f.stat().st_size for f in window.iterdir())
            r = windowed("--slide-efficiency", "--slide-carry-check", "--slide-relaxed-from-window")
            check(f"--slide-carry-check tells the later relaxed switch, {keys}", r.returncode == 0 and
                  f"carry check: the saved search in {window}, which keeps only its newest 3 levels "
                  "at each end (the start end 3 moves deep, the goal end 3) would be carried on "
                  "from move 6 as the relaxed puzzle's search" in r.stdout and
                  "carry check: nothing was searched or written\n" in r.stdout and
                  folders() == saved, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
            r = windowed("--slide-efficiency", "--slide-window-from-saved",
                         "--slide-relaxed-from-window", "--slide-max-depth", "7", "--slide-keep-saved",
                         "--slide-trace")
            made = [n for n in folders() if n not in saved]
            written = r.stderr.count(" is written again in the relaxed puzzle's keys in one pass: ")
            check(f"the later relaxed switch, {keys}", r.returncode == 0 and
                  "carried on as the relaxed puzzle's search with a window of 3 levels from move 6 "
                  f"(the start end 3 moves deep, the goal end 3) of the saved search in {window}, "
                  "which kept only its newest 3 levels at each end, which is left as it is\n"
                  in r.stdout and
                  written == (0 if packed_keys else 6) and
                  r.stderr.count(" is written again in the relaxed puzzle's keys: ") ==
                  (6 if packed_keys else 0) and
                  len(made) == 1 and (Path(tmp) / made[0] / "state.bin").read_bytes()[:8] == b"BTSLSV08",
                  f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r} {folders()}")
            shutil.rmtree(Path(tmp) / made[0])
            r = windowed("--json", "--slide-efficiency", "--slide-window-from-saved",
                         "--slide-relaxed-from-window", "--slide-max-depth", "8")
            j = json.loads(r.stdout) if r.returncode == 0 else {}
            check(f"the later relaxed switch's JSON, {keys}",
                  j.get("fromSaved") == 1 and j.get("carriedFrom") == [3, 3] and
                  j.get("fromWindow") == 3 and
                  j.get("freed") == [{"folder": str(window), "deleted": True, "bytes": window_bytes}] and
                  folders() == made, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r} {folders()}")
            r = windowed("--slide-efficiency")
            check(f"carried on to the path, {keys}", r.returncode == 0 and
                  "relaxed: carried on from move 6 as the relaxed puzzle; the board's fewest moves "
                  "are at least 10, and this path has 10: the fewest moves\nlevel: 10\n"
                  in r.stdout and "freed:" not in r.stdout and folders() == [],
                  f"{r.returncode} {r.stdout[-400:]!r} {folders()}")


def test_sliding_full_search_switch() -> None:
    """A full search's disk stop and the switches that carry it on; --slide-wall-extra."""
    heart = PUZZLES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    # A full search (no optimized paths) with nested slides from both ends
    # (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 4): its disk stop tells
    # Free Disk and Continue with a window of 4, and no relaxed switch; the
    # switches told carry it on to the full search's 47 moves, the window's
    # edge count 0 ("windowEdge"), no "edge:" line.
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    with tempfile.TemporaryDirectory() as tmp:
        env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": tmp}

        def full(*args: str) -> subprocess.CompletedProcess[str]:
            return subprocess.run([str(CLI), "-d", "--nested-slides", *args, str(nested)],
                                  capture_output=True, text=True, timeout=300, env=env)

        own = "--slide-window 4 --slide-window-from-saved --slide-free-disk"
        r = full("--json", "--slide-files", "--slide-disk-gb", "0.00003")
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        told = j.get("freeDisk") or {}
        check("a full search's disk stop tells the switch with a window of 4",
              j.get("cut") == 1 and j.get("saved") is True and told.get("window") == 4 and
              told.get("switches") == own and j.get("freeDiskRelaxed") is None and
              "windowEdge" not in j, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        for f in Path(tmp).iterdir():
            shutil.rmtree(f)
        r = full("--slide-files", "--slide-disk-gb", "0.00003")
        check("a full search's disk stop tells it in text", r.returncode == 0 and
              "going on keeping only its newest moves from here (Free Disk and Continue: the same "
              "moves, the path found once the two ends meet, but a start with no solution may never "
              "end; a line \"edge:\" says when a repeat reaches the oldest level of its window) "
              f"would not help either ({own}): it has no room: " in r.stdout and
              "as the relaxed puzzle" not in r.stdout,
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        r = full("--json", *own.split())
        j = json.loads(r.stdout) if r.returncode == 0 else {}
        check("the switch with a window of 4 carries it on, its edge 0",
              j.get("level") == 47 and j.get("fromSaved") == 1 and
              j.get("windowEdge") == {"window": 4, "repeats": 0} and not any(Path(tmp).iterdir()),
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
        r = full("--slide-window", "4")
        check("no \"edge:\" line where the edge saw no repeat", r.returncode == 0 and
              "level: 47\n" in r.stdout and "edge:" not in r.stdout,
              f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")
    check("--slide-window 4 in the help", "the line \"edge:\"\n" in run("-h", "sliding").stdout)
    for bad in ("17", "x"):
        r = run("--slide-wall-extra", bad, heart)
        check(f"--slide-wall-extra {bad}", r.returncode == 2 and
              "--slide-wall-extra requires a number from 0 to 16" in r.stderr, r.stderr)
    r = run("--slide-wall-extra", "2", CUBE)
    check("--slide-wall-extra on a brick puzzle", r.returncode == 2 and
          "--slide-wall-extra is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    check("--slide-wall-extra in the help", "--slide-wall-extra N\n" in run("-h", "sliding").stdout)
    r = run("--slide-efficiency", CUBE)
    check("--slide-efficiency on a brick puzzle", r.returncode == 2 and
          "--slide-efficiency is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    r = run("-h", "sliding")
    check("--slide-efficiency in the help", "--slide-efficiency\n          Efficiency mode" in r.stdout,
          r.stdout[:200])


def test_sliding_more() -> None:
    """The relaxed meeting, partial nesting, optimized paths, grids, keys and --save."""
    slider = PUZZLES / "test_sliding_solver.xmpuzzle"
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    heart = PUZZLES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    # asked for the meeting alone, the relaxed search tells the relaxed
    # puzzle's moves (2), which the board's (3) are no fewer than: said in
    # every line, and in the JSON's "met"
    r = run("-d", "--nested-slides", "--optimized-paths", "--slide-trace", "--slide-relaxed",
            "--slide-window", "3", "--slide-meeting-only", heart)
    check("--slide-relaxed --slide-meeting-only", r.returncode == 0 and "0 solutions" in r.stdout and
          "met: 2 moves in the relaxed puzzle (1 from the start, 1 from the goal): the board takes "
          "no fewer\n" in r.stdout and "met: 2 moves (" not in r.stdout and
          "1 start layout(s) slide to the goal, in 2 moves or more: the two ends of the relaxed "
          "puzzle's search met after 2, and the board takes no fewer. --slide-meeting-only ends "
          "the search there, so no path is made\n" in r.stdout and
          "so the relaxed puzzle's goal is 2 moves from its start, and the board's no fewer ("
          in r.stderr and "so the goal is" not in r.stderr, f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")
    r = run("--json", "--nested-slides", "--optimized-paths", "--slide-relaxed", "--slide-window", "3",
            "--slide-meeting-only", heart)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    met = j.get("met") or {}
    check("--slide-relaxed --slide-meeting-only --json", j.get("solutions") == 0 and
          met.get("starts") == 1 and met.get("moves") == 2 and met.get("relaxed") is True and
          "relaxedMoves" not in j, f"{r.returncode} {r.stdout!r}")
    # ranked keys asked for as well: the same relaxed search, saved under one
    # name (stopped with both options, carried on with the relaxed puzzle alone)
    r = run("--json", "--nested-slides", "--optimized-paths", "--slide-trace", "--slide-relaxed",
            "--slide-ranked", "--slide-max-depth", "1", heart)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-relaxed --slide-ranked, stopped", j.get("cut") == 1 and j.get("saved") is True and
          len({name.split("/")[0] for name, _, _ in slide_files()}) == 1,
          f"{r.returncode} {r.stdout!r} {slide_files()}")
    r = run("--json", "--nested-slides", "--optimized-paths", "--slide-trace", "--slide-relaxed", heart)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-relaxed carries on the search saved with --slide-ranked too",
          j.get("dotlevel") == "3" and j.get("relaxedMoves") == 2 and
          "INFO: Carried on the saved search in " in r.stderr and slide_files() == [],
          f"{r.returncode} {r.stdout!r} {slide_files()}")
    r = run("-q", "-d", "--partial-nested", nested)
    check("partially nested", "1 solutions" in r.stdout, r.stdout)
    # optimized paths: a 4x5 tray fits no grid, so every stop is searched;
    # a grid asked for is used, and its finding no path is said to prove nothing
    r = run("-d", "--optimized-paths", slider)
    check("optimized paths, no grid", r.returncode == 0 and
          "optimized paths: the board fits no grid, so every stop is searched" in r.stdout and
          "level: 81" in r.stdout, r.stdout[-300:])
    r = run("-d", "--slide-grid", "5", slider)
    check("a grid of 5", r.returncode == 0 and
          "optimized paths: the pieces stop only on a 5-cell grid" in r.stdout and
          "no solution with optimized paths (a 5-cell grid); a full search may find one" in r.stdout,
          r.stdout[-300:])
    # the stops of a grid cell told apart, every position numbered in the
    # keys, and the search from the start alone, benchmark switches: the same
    # answer (but for the count of arrangements and the time)
    answers = [[line for line in run("-d", "--nested-slides", "--slide-grid", "2", *extra,
                                     nested).stdout.splitlines() if "iterations" not in line]
               for extra in ([], ["--slide-stops-apart"], ["--slide-plain-keys"],
                             ["--slide-one-end"])]
    check("stops apart", len(answers[0]) > 3 and answers[0] == answers[1], str(answers[1][-3:]))
    check("plain keys", answers[0] == answers[2], str(answers[2][-3:]))
    check("one end", answers[0] == answers[3], str(answers[3][-3:]))
    # the copies of a piece kept as one number in the search's keys, and the
    # keys wider than 128 bits, benchmark switches: the same answer
    for extra, key in ((["--slide-packing", "always"], " of 64 bits, the copies of a piece as one number"),
                       (["--slide-packing", "never", "--slide-key-bits", "192"], " of 192 bits\n"),
                       (["--slide-key-bits", "512"], " of 512 bits, the copies of a piece as one number"),
                       ([], " of 64 bits\n")):
        r = run("-d", "--slide-trace", *extra, slider)
        check("slider " + " ".join(extra), r.returncode == 0 and "level: 81" in r.stdout and
              r.stderr.count("key: ") == 1 and key in r.stderr and "start level 1: " in r.stderr,
              r.stdout[-300:] + r.stderr[:200])
    # the search's log lines come with the trace
    r = run("-d", "--slide-trace", slider)
    check("slider trace has the log", r.returncode == 0 and "INFO: The slide search runs in " in r.stderr,
          r.stderr[:300])
    # the compression of the level files, a benchmark switch: the same answer
    for level in ("0", "19"):
        r = run("-d", "--slide-compress", level, slider)
        check("slider --slide-compress " + level, r.returncode == 0 and "level: 81" in r.stdout,
              r.stdout[-300:] + r.stderr[:200])
    r = run("-d", "--slide-compress", "20", slider)
    check("a compression of 20 is refused", r.returncode != 0 and "requires a number from 0 to 19" in r.stderr,
          r.stderr)
    r = run("-d", "--slide-key-bits", "100", slider)
    check("a key of 100 bits is refused", r.returncode != 0 and "requires 64, 128, 192, 256 or 512" in r.stderr,
          r.stderr)
    r = run("-d", "--slide-packing", "some", slider)
    check("a packing unknown is refused", r.returncode != 0 and "requires auto, always or never" in r.stderr,
          r.stderr)
    # --save solves it as the GUI did; -a and -x read the solved file
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "solved.xmpuzzle"
        r = run("--save", out, "-d", "--restart", slider)
        check("sliding --save", r.returncode == 0 and out.exists() and
              "problem 0: 1 assemblies and 1 solutions" in r.stdout, f"{r.returncode} {r.stdout!r} {r.stderr!r}")
        r = run("-a", "s0", out)
        check("sliding -a s0", r.returncode == 0 and r.stdout.startswith("problem 0\n001: S2 "), r.stdout)
        r = run("-x", out)
        check("sliding -x", r.returncode == 0 and r.stdout == "level: 81\n", r.stdout)


def test_sliding_offload() -> None:
    """The offload folder (decision 0050): the old levels moved there, the
    same levels and solution; a stopped search names them there and is
    carried on without the option; a folder on the search's own disk moves
    nothing; the switches refused where they make no sense; the help."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    slides = own_folder() / "sliding"
    off = own_folder() / "offload"
    off.mkdir(exist_ok=True)

    def level_lines(text: str) -> list[str]:
        return [line.split(", disk ")[0] for line in text.splitlines()
                if line.startswith(("start level", "goal level"))]

    disk = ("--nested-slides", "--slide-trace", "--slide-files")
    moved = ("--slide-offload-dir", off, "--slide-offload-same-disk")
    whole = run("--json", *disk, nested)
    check("on the disk, no offload folder", whole.returncode == 0 and
          json.loads(whole.stdout).get("dotlevel") == "47" and "offload" not in whole.stderr,
          whole.stderr[-300:])
    r = run("--json", *disk, *moved, nested)
    check("--slide-offload-dir", r.returncode == 0 and json.loads(r.stdout).get("dotlevel") == "47" and
          level_lines(r.stderr) == level_lines(whole.stderr) and
          "The path is traced back through " in r.stderr and "Offload folder: " in r.stderr and
          files_in(off) == [] and files_in(slides) == [], f"{r.returncode} {r.stderr[-400:]!r}")
    # stopped: its moved levels there, named by the state; carried on without the option
    r = run("--json", *disk, *moved, "--slide-max-depth", "30", nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    states = list(slides.rglob("state.bin"))
    check("--slide-offload-dir, stopped", j.get("cut") == 1 and j.get("saved") is True and
          len(files_in(off)) > 0 and all(name.endswith(".keys") for name in files_in(off)) and
          len(states) == 1 and states[0].read_bytes()[:8] == b"BTSLSV05", f"{r.stdout!r} {files_in(off)}")
    r = run("--json", *disk, nested)
    check("carried on without --slide-offload-dir", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: Carried on the saved search in " in r.stderr and
          level_lines(r.stderr) == level_lines(whole.stderr)[30:] and files_in(off) == [] and
          files_in(slides) == [], f"{r.returncode} {r.stderr[-400:]!r}")
    # on the search's own disk: nothing moved, said so, the state as ever
    r = run("--json", *disk, "--slide-offload-dir", off, "--slide-max-depth", "30", nested)
    states = list(slides.rglob("state.bin"))
    check("--slide-offload-dir on the same disk", r.returncode == 0 and
          "No levels are moved to the offload folder: " in r.stderr and
          "is on the disk of the search's folder" in r.stderr and files_in(off) == [] and
          len(states) == 1 and states[0].read_bytes()[:8] == b"BTSLSV02", r.stderr[-400:])
    r = run("--json", "--nested-slides", "--restart", "--slide-disk-gb", "50", "--slide-disk-percent", "90",
            "--slide-min-free-gb", "1", nested)
    check("--slide-disk-gb, --slide-disk-percent, --slide-min-free-gb", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47", f"{r.returncode} {r.stderr[-300:]!r}")
    for args, text in ((["--slide-offload-max-gb", "1"], "need --slide-offload-dir"),
                       (["--slide-offload-mbps", "100"], "need --slide-offload-dir"),
                       (["--slide-offload-when-full"], "need --slide-offload-dir"),
                       (["--slide-offload-read-mbps", "9"], "need --slide-offload-dir"),
                       (["--slide-offload-dir", off, "--slide-offload-latency-ms", "x"],
                        "--slide-offload-latency-ms requires a number of ms from 0 to 10000"),
                       (["--slide-disk-percent", "101"], "--slide-disk-percent requires a percent from 0 to 100"),
                       (["--slide-offload-dir", off, "--slide-offload-max-percent", "x"],
                        "--slide-offload-max-percent requires a percent from 0 to 100"),
                       (["--slide-min-free-gb", "-1"], "--slide-min-free-gb requires a number of GB"),
                       (["--slide-offload-dir", ""], "--slide-offload-dir requires a folder")):
        r = run(*args, nested)
        check(f"refused {args}", r.returncode == 2 and text in r.stderr, f"{r.returncode} {r.stderr!r}")
    for args in (["--slide-offload-dir", off], ["--slide-disk-gb", "5"]):
        r = run(*args, CUBE)
        check(f"{args[0]} on a brick puzzle", r.returncode == 2 and
              f"{args[0]} is for sliding puzzles; this is a brick puzzle" in r.stderr, r.stderr)
    r = run("-h", "sliding")
    check("help offload", all(o in r.stdout for o in (
        "--slide-offload-dir DIR", "--slide-offload-max-gb N", "--slide-offload-max-percent P",
        "--slide-offload-min-free-gb N", "--slide-disk-gb N", "--slide-disk-percent P",
        "--slide-min-free-gb N", "--slide-offload-mbps N", "--slide-offload-same-disk",
        "--slide-files", "--slide-offload-when-full", "--slide-offload-read-mbps N",
        "--slide-offload-latency-ms N")), r.stdout[-300:])
    check("cleared", files_in(slides) == [] and files_in(off) == [], str(files_in(slides)))


def test_sliding_offload_window() -> None:
    """A window of levels on a full disk (decision 0054): stopped, saved,
    without --slide-offload-when-full; carried on with it, its older
    levels moved there and read there, to the same solution."""
    nested = PUZZLES / "sliding" / "test_sliding_nested.xmpuzzle"
    slides = own_folder() / "sliding"
    off = own_folder() / "offload"
    off.mkdir(exist_ok=True)
    moved = ("--slide-offload-dir", off, "--slide-offload-same-disk")
    win = ("--json", "--nested-slides", "--slide-window", "3", "--slide-files", "--slide-trace",
           "--slide-disk-gb", "0.00002")
    r = run(*win, nested)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("a window on a full disk stops", j.get("cut") == 1 and j.get("saved") is True and
          files_in(off) == [], f"{r.stdout!r} {r.stderr[-300:]!r}")
    r = run(*win, *moved, "--slide-offload-when-full", nested)
    check("--slide-offload-when-full", r.returncode == 0 and
          json.loads(r.stdout).get("dotlevel") == "47" and
          "INFO: Carried on the saved search in " in r.stderr and
          "When the search's disk has no room for the next level, the window's older levels go to " in r.stderr and
          "Waited " in r.stderr and files_in(off) == [] and files_in(slides) == [],
          f"{r.returncode} {r.stderr[-400:]!r}")


# Ctrl-C in a sliding search: the fifteen with two tiles swapped, on two
# threads, its moves of a few seconds from move 40 on in the dev build
# (under a second in the release build), stopped at move 39 or after; a
# depth limit ends a run that missed its Ctrl-C.
FIFTEEN = PUZZLES / "sliding" / "slide_swapped_fifteen.xmpuzzle"
FIFTEEN_ARGS = ("-t", "2", "--slide-trace")
CTRL_C_AT = "goal level 19:"  # move 39 made


def sigint_run(args: tuple[str | Path, ...], presses: int, at: str = CTRL_C_AT,
               timeout: float = 300) -> subprocess.CompletedProcess:
    """Runs the CLI, pressing Ctrl-C (SIGINT) once stderr has a line that begins
    with `at`, and with `presses` 2 again once the CLI says it stops at the
    end of the move; ended after `timeout` seconds whatever it does."""
    p = subprocess.Popen([str(CLI), *map(str, args)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True, env=cli_env())
    killer = threading.Timer(timeout, p.kill)
    killer.start()
    lines: list[str] = []
    sent = 0
    try:
        assert p.stderr is not None and p.stdout is not None
        for line in p.stderr:
            lines.append(line)
            if sent == 0 and line.startswith(at):
                p.send_signal(signal.SIGINT)
                sent = 1
            elif sent == 1 and presses >= 2 and line.startswith("Stopping at the end of move "):
                p.send_signal(signal.SIGINT)
                sent = 2
        out = p.stdout.read()
        p.wait()
    finally:
        killer.cancel()
    return subprocess.CompletedProcess(p.args, p.returncode, out, "".join(lines))


def levels_made(stderr: str) -> int:
    """How many levels a run with --slide-trace made (its level lines)."""
    return len(re.findall(r"^(?:start|goal) level \d+: ", stderr, re.M))


def told_move(stderr: str) -> int:
    """The move the first Ctrl-C's line says the search stops at the end of; -1 for none."""
    m = re.search(r"^Stopping at the end of move (\d+) \((?:about [^)]+ left|less than a second left|"
                  r"how long it has left is not known yet)\)\. Press Ctrl-C again to stop now: ", stderr, re.M)
    return int(m.group(1)) if m else -1


def test_sliding_ctrl_c_once() -> None:
    """One Ctrl-C: the search goes on to the end of the move under way, and
    stops there, saved with nothing to search again; the same command carries
    it on from the next move."""
    if sys.platform == "win32":
        print("skipped test_sliding_ctrl_c_once: the test sends SIGINT, which Windows cannot send to "
              "one process", flush=True)
        return
    r = sigint_run(("--json", *FIFTEEN_ARGS, "--slide-max-depth", "46", FIFTEEN), 1)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    m = re.fullmatch(r"Ctrl-C stopped the search at the end of move (\d+)\.", j.get("reason", ""))
    told = told_move(r.stderr)
    depth = int(m.group(1)) if m else -1
    # (made: the start end 20 moves, the goal end as far as it went)
    goal = re.findall(r"^goal level (\d+): ", r.stderr, re.M)
    check("Ctrl-C once", j.get("interrupted") == "levelEnd" and j.get("saved") is True and
          j.get("cut") == 1 and j.get("solutions") == 0 and 39 <= told <= 41 and
          depth in (told, told + 1) and goal and 20 + int(goal[-1]) == depth and
          "INFO: The search stopped and is saved in " in r.stderr and "Stopping now" not in r.stderr,
          f"{r.returncode} {r.stdout!r} {told} {r.stderr[-600:]!r}")
    if depth < 0:
        return  # (no saved depth to carry on to)
    # the next move made first: nothing searched again
    r = run("--json", *FIFTEEN_ARGS, "--slide-max-depth", str(depth + 1), FIFTEEN)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("Ctrl-C once carried on", j.get("reason") == f"The search reached its depth limit of {depth + 1} moves." and
          "INFO: Carried on the saved search in " in r.stderr and levels_made(r.stderr) == 1 and
          "interrupted" not in j, f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")


def test_sliding_ctrl_c_twice() -> None:
    """Two Ctrl-Cs: the second stops the search at once, the move under way cut
    short and saved at the move before it, the last whole one, with that move's
    work so far beside it (SLIDE-PAUSE-KEEP-WORK-PLAN, D.8; made again where
    the stop came before it had expanded anything); the same command goes on
    with the cut move."""
    if sys.platform == "win32":
        print("skipped test_sliding_ctrl_c_twice: the test sends SIGINT, which Windows cannot send to "
              "one process", flush=True)
        return
    r = sigint_run(("-q", "-d", *FIFTEEN_ARGS, "--slide-max-depth", "46", FIFTEEN), 2)
    move = told_move(r.stderr)
    again = ": run the same command again to carry it on, or add --restart to start over\n"
    check("Ctrl-C twice", r.returncode == 0 and 39 <= move <= 41 and
          f"\nStopping now: move {move} is cut short, and its work so far is saved for when the search is "
          "carried on. A third Ctrl-C quits at once, leaving the search as it was last saved.\n" in r.stderr and
          "1 assemblies and 0 solutions found with " in r.stdout and
          f"\n1 start layout(s) not searched completely: Ctrl-C stopped the search in move {move}, so "
          "solutions may be missing\n" in r.stdout and
          (f"\nthe search is saved at move {move - 1}, with move {move}'s work so far, which it goes on "
           f"with{again}" in r.stdout or
           f"\nthe search is saved at move {move - 1}, its last whole move, and move {move} is searched "
           f"again{again}" in r.stdout) and "INFO: The search stopped and is saved in " in r.stderr,
          f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")
    if move < 0:
        return  # (no cut move to search again)
    r = run("--json", *FIFTEEN_ARGS, "--slide-max-depth", str(move), FIFTEEN)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("Ctrl-C twice carried on", j.get("reason") == f"The search reached its depth limit of {move} moves." and
          "INFO: Carried on the saved search in " in r.stderr and levels_made(r.stderr) == 1,
          f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")


def test_sliding_ctrl_c_twice_json() -> None:
    """Two Ctrl-Cs with --json: "interrupted" is "now", and the reason names the
    move cut short."""
    if sys.platform == "win32":
        print("skipped test_sliding_ctrl_c_twice_json: the test sends SIGINT, which Windows cannot "
              "send to one process", flush=True)
        return
    r = sigint_run(("--json", *FIFTEEN_ARGS, "--slide-max-depth", "46", FIFTEEN), 2)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    move = told_move(r.stderr)
    check("Ctrl-C twice --json", j.get("interrupted") == "now" and j.get("saved") is True and
          j.get("cut") == 1 and 39 <= move <= 41 and
          j.get("reason") == f"Ctrl-C stopped the search in move {move}.",
          f"{r.returncode} {r.stdout!r} {r.stderr[-600:]!r}")


def test_sliding_drop_half_built() -> None:
    """--slide-drop-half-built (SLIDE-PAUSE-KEEP-WORK-PLAN, Audit D): a search
    two Ctrl-Cs stopped, carried on where the disk has no room for the rest of
    the move they cut short, stops before that move goes on and says what
    helps: here the free space, and where making the move again in more
    passes fits, this option; given, the move's work is deleted first and the
    move made again. The free space is a small disk's
    (SHAPELOGIC_TEST_SLIDE_DISK_BYTES): the window where making it again fits
    is a few MB wide, and a real disk's free space moves by more."""
    r = run("--help", "slider")
    check("--slide-drop-half-built in --help", "\n  --slide-drop-half-built\n" in r.stdout, r.stdout[-200:])
    for args, text in ((["--slide-drop-half-built", CUBE], "--slide-drop-half-built is for sliding puzzles"),
                       (["--slide-drop-half-built", "--restart", FIFTEEN],
                        "--slide-drop-half-built drops the half-built move of a saved search it carries on, "
                        "and --restart throws the saved searches away: give one of them"),
                       (["--slide-drop-half-built", "--slide-carry-check", "--slide-window", "3", FIFTEEN],
                        "--slide-carry-check writes nothing, and --slide-drop-half-built deletes: give one of them")):
        r = run(*args)
        check(f"refused {args[:-1]}", r.returncode == 2 and text in r.stderr, f"{r.returncode} {r.stderr!r}")
    if sys.platform == "win32":
        print("skipped the rest of test_sliding_drop_half_built: the test sends SIGINT, which Windows "
              "cannot send to one process", flush=True)
        return
    args = ("-q", "-d", *FIFTEEN_ARGS, "--slide-max-depth", "46", FIFTEEN)
    slides = own_folder() / "sliding"
    sidecars: list[Path] = []
    move = -1
    # (a stop that came before the move had expanded anything keeps none)
    for _ in range(3):
        shutil.rmtree(slides, ignore_errors=True)
        r = sigint_run(args, 2)
        move = told_move(r.stderr)
        sidecars = list(slides.rglob("partial.bin"))
        if move > 0 and sidecars:
            break
    check("Ctrl-C twice kept the move's work", move > 0 and len(sidecars) == 1,
          f"{r.returncode} {move} {sidecars} {r.stderr[-600:]!r}")
    if move <= 0 or len(sidecars) != 1:
        return
    kept = sidecars[0].read_bytes()

    def on_disk(disk_bytes: int, *more: str | Path) -> subprocess.CompletedProcess:
        return subprocess.run([str(CLI), *map(str, more)], capture_output=True, text=True, timeout=300,
                              check=False,
                              env={**cli_env(), "SHAPELOGIC_TEST_SLIDE_DISK_BYTES": str(disk_bytes)})

    mb = r"(\d+\.\d+ [MG]B)"
    room = re.compile(rf"^DEBUG: Move {move}, which a pause cut short, keeps {mb} on the disk and may take "
                      rf"{mb} more in 1 pass \(made again, {mb} in \d+\); the search takes {mb} of the "
                      rf"{mb} it may, memory {mb}, a reserve of {mb}, free {mb}: (.*)$", re.M)

    def num(text: str) -> int:
        value, unit = text.split()
        return round(float(value) * (1e9 if unit == "GB" else 1e6))

    stopped = ("\nthe search stopped there and is saved: free some disk space, then run the same command "
               "again to carry it on, or add --restart to start over\n")
    # no room on the disk, nor made again: the free space is what helps
    r = on_disk(1, *args)
    m = room.search(r.stderr)
    check("a half-built move without room stops for the disk", r.returncode == 0 and m is not None and
          m.group(9) == "no room." and stopped in r.stdout and "--slide-drop-half-built" not in r.stdout and
          sidecars[0].read_bytes() == kept, f"{r.returncode} {r.stdout!r} {r.stderr[-800:]!r}")
    if m is None:
        return
    keeps, rest, anew, used, _, memory, reserve, _ = (num(m.group(i)) for i in range(1, 9))
    # free halfway between what making it again needs and what going on needs
    free = reserve + memory + (anew - keeps + rest) // 2
    r = on_disk(used + free, *args)
    m = room.search(r.stderr)
    check("a half-built move made again has room: the option is named", r.returncode == 0 and
          m is not None and m.group(9) == "no room, but made again in more passes it has room." and
          stopped in r.stdout and
          f"\nor make move {move} again from its start, its work so far ({m.group(1)}) dropped, which "
          "gives it the room: run the same command with --slide-drop-half-built\n" in r.stdout and
          sidecars[0].read_bytes() == kept, f"{r.returncode} {r.stdout!r} {r.stderr[-800:]!r}")
    # given: the work deleted, the move made again from its start
    r = run("--json", *FIFTEEN_ARGS, "--slide-drop-half-built", "--slide-max-depth", str(move), FIFTEEN)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("--slide-drop-half-built makes the move again",
          j.get("reason") == f"The search reached its depth limit of {move} moves." and
          re.search(rf"^INFO: The work a pause kept of move {move} \({mb}\) is dropped, as asked: that "
                    r"move is made again from its start\.$", r.stderr, re.M) is not None and
          "INFO: Carried on the saved search in " in r.stderr and levels_made(r.stderr) == 1 and
          not list(slides.rglob("partial.bin")), f"{r.returncode} {r.stdout!r} {r.stderr[-800:]!r}")


def endless_assembly() -> Path:
    """A sliding puzzle whose assembly search goes on for hours before its
    first start layout, if it ever finds one: 26 two-by-two pieces, unplaced,
    on a board of 11 by 11, where no more than 25 fit."""
    cells = 11 * 11
    goal = ",".join(["0"] * (cells - 1) + ["2"])
    path = own_folder() / "endless_assembly.xmpuzzle"
    path.write_text(f"""<?xml version="1.0"?>
<puzzle version="2">
 <gridType type="5"/>
 <colors>
  <color red="40" green="70" blue="100"/>
  <color red="70" green="100" blue="40"/>
 </colors>
 <shapes>
  <voxel x="11" y="11" z="1" name="sg:1:" goal="{goal}" type="0">#2{"#" * (cells - 1)}</voxel>
  <voxel x="1" y="1" z="1" type="0">#2</voxel>
  <voxel x="2" y="2" z="1" type="0">####</voxel>
 </shapes>
 <problems>
  <problem name="START/GOAL 1" state="0">
   <shapes>
    <shape id="1" count="1"/>
    <shape id="2" count="26"/>
   </shapes>
   <result id="0"/>
   <bitmap/>
  </problem>
 </problems>
</puzzle>
""")
    return path


def test_sliding_ctrl_c_before_a_start() -> None:
    """Ctrl-C with no start layout's search under way (here before the first,
    the assembly search still looking for it) ends the assembly search: the
    run ends at once, saying no more start layouts are searched (Audit B's
    finding 3: it went on until the next start layout was found)."""
    if sys.platform == "win32":
        print("skipped test_sliding_ctrl_c_before_a_start: the test sends SIGINT, which Windows cannot "
              "send to one process", flush=True)
        return
    puzzle = endless_assembly()
    r = sigint_run(("-d", "-t", "1", puzzle), 1, at="using assembler ", timeout=60)
    check("Ctrl-C before a start", r.returncode == 0 and
          "\nStopping: the search for start layouts ends here, and no more of them are searched; those "
          "searched so far are kept as they ended. Press Ctrl-C again to quit at once.\n" in r.stderr and
          "\n0 assemblies and 0 solutions found with " in r.stdout and
          "\nCtrl-C stopped the solve between start layouts' searches: the start layouts not yet "
          "searched, and any the assembly search had not yet found, were not searched, so solutions "
          "may be missing\n" in r.stdout, f"{r.returncode} {r.stdout[-400:]!r} {r.stderr[-400:]!r}")
    # (--json says nothing on stderr before the search: at its first line,
    # the progress line a second in)
    r = sigint_run(("-d", "--json", "--progress", "-t", "1", puzzle), 1, at="", timeout=60)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("Ctrl-C before a start --json", j.get("interrupted") == "now" and j.get("assemblies") == 0 and
          "cut" not in j, f"{r.returncode} {r.stdout!r} {r.stderr[-400:]!r}")


def test_an_empty_folder_variable_is_unset() -> None:
    # SHAPELOGIC_SLIDE_DIR set but empty counts as unset, as in the engine
    # (sl::defaultSearchFolder): the search's folder is the cache folder's,
    # here under a home of the test's own (cleanup item 11.6)
    with tempfile.TemporaryDirectory() as tmp:
        env = {**cli_env(), "SHAPELOGIC_SLIDE_DIR": "", "HOME": tmp, "XDG_CACHE_HOME": str(Path(tmp) / "xdg"),
               "LOCALAPPDATA": str(Path(tmp) / "local")}
        r = subprocess.run([str(CLI), "-q", "-d", PUZZLES / "test_sliding_solver.xmpuzzle"],
                           capture_output=True, text=True, timeout=300, check=False, env=env)
        made = [p for p in Path(tmp).rglob("sliding") if p.is_dir()]
        check("empty SHAPELOGIC_SLIDE_DIR", r.returncode == 0 and len(made) == 1,
              f"{r.returncode} {made} {r.stderr!r}")


NO_RESULT = """<?xml version="1.0"?>
<puzzle version="2">
  <gridType type="0"/>
  <colors/>
  <shapes>
    <voxel x="2" y="1" z="1" type="0">##</voxel>
  </shapes>
  <problems>
    <problem name="open">
      <shapes>
        <shape id="0" count="1"/>
      </shapes>
      <bitmap/>
    </problem>
  </problems>
  <comment/>
</puzzle>
"""


def test_no_result() -> None:
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp) / "open.xmpuzzle"
        f.write_text(NO_RESULT)
        r = run("-q", f)
        check("no result", r.returncode == 2 and "problem 0 (open) has no result shape" in r.stderr,
              f"{r.returncode} {r.stderr!r}")
        r = run("--save", Path(tmp) / "out.xmpuzzle", f)
        check("no result --save", r.returncode == 1 and "Could not start Solver" in r.stdout and
              "result shape must be defined" in r.stderr, f"{r.returncode} {r.stdout!r} {r.stderr!r}")


# A sliding puzzle the app refuses to solve: piece S1 (one cell) has starts
# on two cells. --save refuses it with the app's reason (cleanup item
# 11.5: Document::solveLaunch's checks, app::solveRefusal).
STAMP_OVERFLOW = """<?xml version="1.0"?>
<puzzle version="2" slideMarks="problem">
  <gridType type="5"/>
  <colors/>
  <shapes>
    <voxel x="2" y="2" z="1" name="sg:1:" type="0">####</voxel>
    <voxel x="1" y="1" z="1" type="0">#</voxel>
  </shapes>
  <problems>
    <problem name="two starts">
      <shapes>
        <shape id="1" count="1"/>
      </shapes>
      <result id="0"/>
      <bitmap/>
      <slideMarks start="2,2,0,0"/>
    </problem>
  </problems>
  <comment/>
</puzzle>
"""


def test_save_refuses_as_the_app() -> None:
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp) / "overflow.xmpuzzle"
        f.write_text(STAMP_OVERFLOW)
        r = run("--save", Path(tmp) / "out.xmpuzzle", "--restart", f)
        check("stamp overflow --save", r.returncode == 1 and "Could not start Solver" in r.stdout and
              "S1 has 2 starts" in r.stderr and "solutions found" not in r.stdout, f"{r.returncode} {r.stdout!r} {r.stderr!r}")


# A damaged or hostile file is refused with a line that says why and the
# exit code of a file that cannot be read (cleanup items 16.1, 16.2 and
# 16.5). Before, a gzip file cut short was read as far as it went, numbers
# past an int were undefined, and an exception that left the reader ended
# the program with an abort.
def test_damaged_files() -> None:
    import gzip
    import re
    solved = gzip.decompress((PUZZLES / "PelikanBurr.xmpuzzle").read_bytes()).decode()
    huge = "99999999999999999999"
    cases = {
        "cut short": ((PUZZLES / "PelikanBurr.xmpuzzle").read_bytes()[:-9], "the file is cut short"),
        "not gzip after its first bytes": (b"\x1f\x8b" + b"junk" * 10, "broken gzip data"),
        "a placement past an int": (re.sub(r"<assembly>-?\d+", "<assembly>" + huge, solved, count=1),
                                    "assembly placement out of range"),
        "a state's offset past an int": (re.sub(r"<dx>-?\d+", "<dx>" + huge, solved, count=1),
                                         "number out of range in disassembly"),
        "a shape of a gigabyte": (re.sub(r'<voxel x="\d+" y="\d+" z="\d+"',
                                         '<voxel x="1024" y="1024" z="1024"', solved, count=1),
                                  "not enough voxels"),
        "an element of 5000 attributes": ('<puzzle version="2" ' +
                                          " ".join(f'a{i}=""' for i in range(5000)) + "/>",
                                          "too many attributes"),
    }
    with tempfile.TemporaryDirectory() as tmp:
        for name, (content, why) in cases.items():
            f = Path(tmp) / "damaged.xmpuzzle"
            f.write_bytes(content if isinstance(content, bytes) else content.encode())
            for args in (["-q"], ["-d", "-q"], ["--save", str(Path(tmp) / "out.xmpuzzle")]):
                r = run(*args, f)
                check(f"damaged: {name} {args[0]}",
                      r.returncode == 2 and "could not read" in r.stderr and why in r.stderr and
                      not (Path(tmp) / "out.xmpuzzle").exists(),
                      f"{r.returncode} {r.stderr!r}")


def test_solving() -> None:
    r = run("--json", "-t", "1", CUBE)
    check("json", r.returncode == 0, r.stderr)
    j = json.loads(r.stdout)
    check("json values", (j["assemblies"], j["solutions"], j["dotlevel"], j["level"], j["totalmoves"])
          == (96, 1, "4.9.3", 4, 16), r.stdout)
    r = run("-dq", "-t", "1", CUBE)
    check("summary", r.stdout.startswith("96 assemblies and 1 solutions found with 483 iterations in ")
          and r.stdout.endswith(" seconds\n"), r.stdout)
    check("using assembler", r.stderr == "using assembler 1\n", r.stderr)
    check("-n", not run("-dqn", "-t", "1", CUBE).stdout.endswith("\n"))
    full = run("-dsp", "-t", "1", CUBE).stdout
    check("puzzle printed", full.startswith(" The puzzle:\n\nshape 0:\n"), full[:40])
    check("level", "level: 4.9.3\n" in full)
    check("-q turns -p off", "puzzle separates" not in run("-pq", "-d", CUBE).stdout)
    check("-p after -q", "puzzle separates" in run("-q", "-dp", CUBE).stdout)
    original = run("-dp", "-t", "1", "--original-drawings", CUBE).stdout
    check("original drawings differ below the root", original != full and
          original.count("\n") == run("-dp", "-t", "1", CUBE).stdout.count("\n"))
    r = run("-q", "-o", "all", "-d", CUBE)
    check("-o all", r.stdout.startswith("problem: ") and "level: 4.9.3" in r.stdout, r.stdout[:80])


def test_save_ask_and_retake() -> None:
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "solved.xmpuzzle"
        r = run("--save", out, "--restart", "-d", "-t", "2", CUBE)
        check("save", r.returncode == 0 and r.stdout.startswith(f"outputting into {out}\n") and
              "96 assemblies and 1 solutions" in r.stdout, f"{r.returncode} {r.stdout!r} {r.stderr!r}")
        r = run("--save", out, "-d", out)
        check("save again", r.returncode == 0 and "is already solved: 96 assemblies, 1 solutions" in r.stdout
              and "use --restart" in r.stdout, r.stdout)
        r = run("-a", "s0", out)
        check("-a s0", r.stdout == "problem 0\n001: S2 S3 S3 S4 S5 S6 \n", repr(r.stdout))
        r = run("-a", "s1", out)
        check("-a s1", r.stdout.startswith("problem 0\n001: ") and " !" in r.stdout, r.stdout[:60])
        r = run("-x", out)
        check("-x", r.stdout == "level: 4\n", repr(r.stdout))
        r = run("-xsp", out)
        check("-x -s -p", "puzzle separates" in r.stdout and "level: 4\n" in r.stdout)
        # the progress ticker ends with the solve (it once spun at its stop)
        try:
            r = run("--progress", "-dq", CUBE, timeout=60)
            check("--progress ends", r.returncode == 0 and "96 assemblies" in r.stdout, r.stderr[-200:])
            r = run("--progress", "-q", "--save", out, "--restart", "-d", CUBE, timeout=60)
            check("--progress --save ends", r.returncode == 0, r.stderr[-200:])
        except subprocess.TimeoutExpired:
            check("--progress ends", False, "still running after 60 s")
        r = run("--save", out, "--json", out)
        check("save with --json", r.returncode == 2, str(r.returncode))


def test_new_grids() -> None:
    """The hexagonal and cairo fixtures (the original has no such grids): solved
    again with take-apart, every problem finds what the file holds."""
    import gzip
    import re
    files = sorted((PUZZLES / "new-grids").glob("*.xmpuzzle"))
    check("new grids", len(files) == 2, str(files))
    for f in files:
        xml = gzip.decompress(f.read_bytes()).decode()
        saved = re.findall(r'<problem name="[^"]*" state="2" assemblies="(\d+)" solutions="(\d+)"', xml)
        check(f"{f.name} solved", len(saved) == 2, str(saved))
        for i, (assemblies, solutions) in enumerate(saved):
            r = run("--json", "-o", str(i), f)
            j = json.loads(r.stdout) if r.returncode == 0 else {}
            check(f"{f.name} problem {i}", (j.get("assemblies"), j.get("solutions")) ==
                  (int(assemblies), int(solutions)) and j.get("level", 0) >= 1, r.stdout + r.stderr)


def test_tilted() -> None:
    """The Tilted Square fixtures (decision 0045): Brick files with a tray.
    Each problem, solved as its stored setting says (the pieces turned over
    or one face up), finds the assemblies the file holds; --flip goes over
    the stored setting; --save solves as the GUI does."""
    import gzip
    import re
    files = sorted((PUZZLES / "tilted").glob("*.xmpuzzle"))
    check("tilted", len(files) == 3, str(files))

    def problems(xml: str) -> list[tuple[str, str]]:
        return re.findall(r'<problem name="[^"]*"[^>]* state="2" assemblies="(\d+)"(.*?)</problem>', xml, re.S)

    def assemblies(*args: str | Path) -> int | None:
        r = run("--json", *args)
        return json.loads(r.stdout).get("assemblies") if r.returncode == 0 else None

    for f in files:
        saved = problems(gzip.decompress(f.read_bytes()).decode())
        check(f"{f.name} solved", len(saved) >= 1, str(len(saved)))
        for i, (count, _) in enumerate(saved):
            check(f"{f.name} problem {i}", assemblies("-o", str(i), f) == int(count))

    # Triple Play: problem 1 keeps its pieces one face up (2 assemblies, no
    # symmetry breaker); turned over they go in one way. Problem 0's pieces
    # as drawn do not go one face up.
    tp = PUZZLES / "tilted" / "TriplePlay.xmpuzzle"
    check("--flip on over the stored off", assemblies("-o", "1", "--flip", "on", tp) == 1)
    check("--flip off over the stored on", assemblies("-o", "0", "--flip", "off", tp) == 0)
    r = run("--flip", "on", CUBE)
    check("--flip on a puzzle without a tray", r.returncode == 2 and "--flip is for Tilted Square" in r.stderr,
          r.stderr)
    r = run("--flip", "maybe", tp)
    check("--flip needs on or off", r.returncode == 2 and "requires on or off" in r.stderr, r.stderr)
    # --save: the GUI's solve, each problem as its setting says
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "tp.xmpuzzle"
        r = run("--save", out, "--restart", "-q", "-o", "all", tp)
        check("--save of Triple Play", r.returncode == 0, r.stdout + r.stderr)
        data = out.read_bytes()
        xml = gzip.decompress(data).decode() if data[:2] == b"\x1f\x8b" else data.decode()
        check("--save keeps each problem's setting", [c for c, _ in problems(xml)] == ["1", "2"],
              str(problems(xml)))
        # a tilted tray has no take-apart (the pieces lie flat in it; the
        # app's Solver stays on Assemble Only): -d finds the assemblies and
        # takes none apart, as on a grid without a disassembler, and --save
        # refuses -d with the reason
        r = run("--json", "-o", "1", tp)
        found = json.loads(r.stdout) if r.returncode == 0 else {}
        check("-d takes nothing apart on a tilted tray",
              found.get("assemblies") == 2 and found.get("solutions") == 0 and found.get("level") is None,
              r.stdout + r.stderr)
        r = run("--save", out, "--restart", "-d", "-q", tp)
        check("--save -d of a tilted puzzle is refused",
              r.returncode == 2 and "nothing to take apart" in r.stdout, r.stdout + r.stderr)


MERGE = ROOT / "tests" / "data" / "merge"


def puzzle_xml(path: Path) -> str:
    """A puzzle file's XML (gzip or plain)."""
    import gzip
    data = path.read_bytes()
    return gzip.decompress(data).decode() if data[:2] == b"\x1f\x8b" else data.decode()


def saved_solutions(path: Path) -> dict[str, int]:
    """Each problem's saved solutions, by name."""
    import re
    problems = re.findall(r'<problem name="([^"]*)"(.*?)</problem>', puzzle_xml(path), re.S)
    return {name: body.count("<solution") - body.count("<solutions") for name, body in problems}


def merge_api_errors(value: object, name: str) -> list[str]:
    """What in value does not fit merge.json's $defs/<name>, the engine's
    API (api/merge.json): --merge --json writes the API's JSON."""
    sys.path.insert(0, str(ROOT / "api"))
    from apischema import Api  # noqa: PLC0415
    api = Api()
    schema, file = api.resolve(f"merge.json#/$defs/{name}", "merge.json")
    return api.errors(value, schema, file)


def test_merge() -> None:
    """--merge (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md, stage 5) on the
    pairs of tests/data/merge: the dry run's report, the merge written and
    read again, --prefer, --solutions, --json, the refusals, and the merge
    made twice."""
    cube_a, cube_b = MERGE / "cube_a.xmpuzzle", MERGE / "cube_b.xmpuzzle"
    out = own_folder() / "merged.xmpuzzle"

    # the dry run: the report, and nothing written
    r = run("--merge", cube_b, cube_a)
    check("merge dry run", r.returncode == 0 and not out.exists(), r.stdout + r.stderr)
    for line in ("Merge \u201ccube_b.xmpuzzle\u201d into \u201ccube_a.xmpuzzle\u201d",
                 "  different  Shape \u201cCage\u201d: renamed: \u201cCage\u201d here, \u201cBox\u201d there "
                 "-> keepA [or takeB, keepBoth]",
                 "    onlyB      [solutions] Problem \u201cPelikan 2\u201d: here none, there 1; solved there, "
                 "not here -> add [or skip]",
                 "  onlyB      Problem \u201cPelikan grouped\u201d: 7 pieces, no solutions -> add [or skip]",
                 "Adds 1 problem, 1 solution; leaves 1 difference as it is."):
        check(f"merge report: {line}", line in r.stdout.splitlines(), r.stdout)
    r = run("--merge", MERGE / "slide_b.xmpuzzle", MERGE / "slide_a.xmpuzzle")
    check("merge report sliding",
          r.returncode == 0 and "    onlyB      [games] Problem \u201cBoard 2\u201d: there 3 moves -> add [or skip]"
          in r.stdout.splitlines() and r.stdout.endswith("\nAdds 1 solution, 1 game.\n"), r.stdout + r.stderr)
    r = run("--merge", MERGE / "stack_b.xmpuzzle", MERGE / "stack_a.xmpuzzle")
    check("merge report stacking",
          r.returncode == 0 and "  onlyB      Rod set \u201cTwo rods\u201d: 3 rods -> add [or skip]"
          in r.stdout.splitlines() and r.stdout.endswith("\nAdds 1 rod set, 1 problem.\n"), r.stdout + r.stderr)

    # the merge, written and read again; the inputs untouched
    before = (cube_a.read_bytes(), cube_b.read_bytes())
    r = run("--merge", cube_b, "--out", out, cube_a)
    check("merge written", r.returncode == 0 and r.stdout.endswith("\nWritten to merged.xmpuzzle.\n"),
          r.stdout + r.stderr)
    check("merge reads only", (cube_a.read_bytes(), cube_b.read_bytes()) == before)
    check("merged solutions", saved_solutions(out) == {"Pelikan 1": 1, "Pelikan 2": 1, "Pelikan grouped": 0},
          str(saved_solutions(out)))
    check("merged keeps this puzzle's shape", 'name="Cage"' in puzzle_xml(out) and 'name="Box"' not in
          puzzle_xml(out))
    # made again: nothing more to take, and with --out nothing changes
    r = run("--merge", cube_b, out)
    check("merge again", r.returncode == 0 and r.stdout.endswith(
        "\nChanges nothing; leaves 1 difference as it is.\n"), r.stdout + r.stderr)
    r = run("--merge", cube_b, "--json", "--out", own_folder() / "again.xmpuzzle", out)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    check("merge --json outcome is the API's", not merge_api_errors({**j.get("outcome", {}), "revision": 0},
                                                                   "MergeOutcome"), r.stdout)
    check("merge again changes nothing", j.get("outcome", {}).get("changed") is False and
          j["outcome"].get("solutions") == [] and j["outcome"].get("problems") == [], r.stdout + r.stderr)
    for k in ("slide", "stack"):
        merged = own_folder() / f"{k}.xmpuzzle"
        r = run("--merge", MERGE / f"{k}_b.xmpuzzle", "--out", merged, MERGE / f"{k}_a.xmpuzzle")
        check(f"merge {k} written", r.returncode == 0, r.stdout + r.stderr)
        r = run("--merge", MERGE / f"{k}_b.xmpuzzle", merged)
        check(f"merge {k} again", r.returncode == 0 and r.stdout.endswith(
            "\nNothing to merge: " + k + "_b.xmpuzzle holds nothing this puzzle lacks.\n"), r.stdout + r.stderr)
    xml = puzzle_xml(own_folder() / "slide.xmpuzzle")
    check("merged games", xml.count("<play ") == 2 and '<play moves="3" at="3">' in xml, xml[-400:])
    check("merged sliding solutions", saved_solutions(own_folder() / "slide.xmpuzzle") ==
          {"Board 1": 1, "Board 2": 1}, str(saved_solutions(own_folder() / "slide.xmpuzzle")))

    # --prefer b: B's version of what differs; --solutions a: none of B's
    taken = own_folder() / "taken.xmpuzzle"
    r = run("--merge", cube_b, "--prefer", "b", "--out", taken, cube_a)
    check("merge --prefer b", r.returncode == 0 and "\nAdds 1 problem, 1 solution; replaces 1 shape.\n" in r.stdout
          and 'name="Box"' in puzzle_xml(taken) and 'name="Cage"' not in puzzle_xml(taken), r.stdout + r.stderr)
    kept = own_folder() / "kept.xmpuzzle"
    r = run("--merge", cube_b, "--solutions", "a", "--out", kept, cube_a)
    check("merge --solutions a", r.returncode == 0 and saved_solutions(kept) ==
          {"Pelikan 1": 1, "Pelikan 2": 0, "Pelikan grouped": 0}, r.stdout + r.stderr + str(saved_solutions(kept)))

    # --json: the plan and the preview, in merge.h's names
    r = run("--merge", cube_b, "--json", cube_a)
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    plan, preview = j.get("plan", {}), j.get("preview", {})
    items = plan.get("items", [])
    check("merge --json", plan.get("otherName") == "cube_b.xmpuzzle" and "refusal" not in plan and
          [i.get("key") for i in items] == list(range(len(items))) and
          preview.get("summary") == "Adds 1 problem, 1 solution; leaves 1 difference as it is." and
          preview.get("added", {}).get("problems") == 1 and preview.get("differencesLeft") == 1 and
          "outcome" not in j, r.stdout + r.stderr)
    check("merge --json is the API's", not merge_api_errors(plan, "MergePlan") and
          not merge_api_errors(preview, "MergePreview"),
          str(merge_api_errors(plan, "MergePlan") + merge_api_errors(preview, "MergePreview")))
    cage = [i for i in items if i.get("subject") == "Shape \u201cCage\u201d"]
    check("merge --json item", len(cage) == 1 and cage[0].get("section") == "shapes" and
          cage[0].get("status") == "different" and cage[0].get("choices") == ["keepA", "takeB", "keepBoth"] and
          cage[0].get("choice") == "keepA" and {"a", "b", "needs", "warnings", "detail"} <= cage[0].keys() and
          cage[0]["a"] == "s2" and cage[0]["b"] == "s2", str(cage))  # ids as the engine's API writes them
    solutions = [i for i in items if i.get("section") == "solutions" and i.get("status") == "onlyB"]
    check("merge --json solutions", len(solutions) == 1 and solutions[0].get("solutions", {}).get("onlyB") == 1 and
          isinstance(solutions[0].get("parent"), int), str(solutions))

    # refusals: other grids (1), --out onto an input or bad options (2)
    r = run("--merge", MERGE / "slide_b.xmpuzzle", cube_a)
    check("merge other grids", r.returncode == 1 and "only puzzles on the same grid can be merged" in r.stderr,
          r.stdout + r.stderr)
    r = run("--merge", MERGE / "slide_b.xmpuzzle", "--json", cube_a)
    j = json.loads(r.stdout) if r.stdout else {}
    check("merge other grids --json", r.returncode == 1 and j.get("plan", {}).get("items") == [] and
          "same grid" in j.get("plan", {}).get("refusal", ""), r.stdout + r.stderr)
    for target in (cube_a, cube_b, MERGE / ".." / "merge" / "cube_a.xmpuzzle"):
        r = run("--merge", cube_b, "--out", target, cube_a)
        check(f"merge --out onto {target}", r.returncode == 2 and "only read" in r.stderr, r.stderr)
    check("merge onto an input wrote nothing", (cube_a.read_bytes(), cube_b.read_bytes()) == before)
    # an input in a folder that cannot be read: "could not read", not taken
    # for --out onto it (the paths that cannot be made canonical compare by
    # neither); skipped where permissions do not hold (Windows, root)
    locked = own_folder() / "locked"
    locked.mkdir()
    shutil.copyfile(cube_a, locked / "cube_a.xmpuzzle")
    os.chmod(locked, 0)
    try:
        if not os.access(locked, os.R_OK):
            for target in (locked / "merged.xmpuzzle", own_folder() / "merged-locked.xmpuzzle"):
                r = run("--merge", cube_b, "--out", target, locked / "cube_a.xmpuzzle")
                check(f"merge from a locked folder, --out {target.name}",
                      r.returncode == 2 and "could not read" in r.stderr and "which is merged" not in r.stderr,
                      r.stderr)
    finally:
        os.chmod(locked, 0o755)
    for args, text in ((["--out", out], "--out goes with --merge"),
                       (["--prefer", "b"], "--prefer goes with --merge"),
                       (["--merge", cube_b, "--prefer", "c"], "--prefer takes a or b"),
                       (["--merge", cube_b, "--solutions", "all"], "--solutions takes union, a or b"),
                       (["--merge", cube_b, "-d"], "--merge takes only --out, --prefer, --solutions, --keep-unrecognized, --show-unrecognized and --json"),
                       (["--merge", cube_b, "--save", out], "--merge takes only"),
                       (["--merge", own_folder() / "missing.xmpuzzle"], "could not read")):
        r = run(*args, cube_a)
        check(f"merge mistake {args[-1]}", r.returncode == 2 and text in r.stderr, r.stderr)


def test_merge_hidden_data() -> None:
    """--merge says nothing of what the user does not see (decision 0058's
    amendment of 2026-12-08): a copy without uids or with other ones is the
    same puzzle, and the file written has one uid for each part; what a
    file holds that this version does not read is told in one line a file,
    kept or left out by --keep-unrecognized, shown by --show-unrecognized."""
    import re
    cube_a = MERGE / "cube_a.xmpuzzle"
    # B: A without its uids and its lines of saved states (a version before
    # them), as plain XML
    bare = own_folder() / "bare.xmpuzzle"
    bare.write_text(re.sub(r' (uid|was)="[0-9a-f,]*"', "", puzzle_xml(cube_a)))
    r = run("--merge", bare, cube_a)
    check("merge without uids", r.returncode == 0 and r.stdout.endswith(
        "\nNothing to merge: bare.xmpuzzle holds nothing this puzzle lacks.\n"), r.stdout + r.stderr)
    check("merge says nothing of uids", "uid" not in r.stdout.lower() and " id" not in r.stdout,
          r.stdout)
    out = own_folder() / "reconciled.xmpuzzle"
    r = run("--merge", cube_a, "--out", out, bare)
    xml = puzzle_xml(out)
    uids = re.findall(r'<(?:voxel|problem) [^>]*?uid="([0-9a-f]{16})"', xml)
    check("merge --out gives every part a uid", r.returncode == 0 and
          len(uids) == xml.count("<voxel ") + xml.count("<problem ") and len(set(uids)) == len(uids) and
          set(uids) == set(re.findall(r'uid="([0-9a-f]{16})"', puzzle_xml(cube_a))), r.stdout + r.stderr + xml[:600])

    # the unrecognized data: a line a file, kept or not
    ua, ub = MERGE / "unknown_a.xmpuzzle", MERGE / "unknown_b.xmpuzzle"
    r = run("--merge", ub, ua)
    lines = r.stdout.splitlines()
    check("merge unrecognized lines", r.returncode == 0 and
          "  unknown_a.xmpuzzle holds 4 pieces of unrecognized data: kept" in lines and
          "  unknown_b.xmpuzzle holds 6 pieces of unrecognized data: left out" in lines and
          '    <printer model="Mk4"/>' not in lines, r.stdout + r.stderr)
    r = run("--merge", ub, "--keep-unrecognized", "both", "--show-unrecognized", ua)
    lines = r.stdout.splitlines()
    check("merge --show-unrecognized", r.returncode == 0 and
          "  unknown_b.xmpuzzle holds 6 pieces of unrecognized data: kept" in lines and
          '    <puzzle madeWith="Tool 3">' in lines and '      <printer model="Mk4"/>' in lines and
          lines[-1] == "Adds 1 problem, 1 solution; keeps the unrecognized data of unknown_b.xmpuzzle; "
          "leaves 1 difference as it is.", r.stdout + r.stderr)
    for keep, has, lacks in (("both", ['madeWith="Tool 3"', '<printer model="Mk4"/>'], []),
                             ("a", ['madeWith="Tool 3"'], ["<printer"]),
                             ("b", ['<printer model="Mk4"/>'], ["madeWith"]),
                             ("none", [], ["madeWith", "<printer", "<laterTool", "<hint"])):
        merged = own_folder() / f"kept-{keep}.xmpuzzle"
        r = run("--merge", ub, "--keep-unrecognized", keep, "--out", merged, ua)
        xml = puzzle_xml(merged) if merged.exists() else ""
        check(f"merge --keep-unrecognized {keep}", r.returncode == 0 and
              all(xml.count(h) == 1 for h in has) and not any(x in xml for x in lacks), r.stdout + r.stderr)
    r = run("--merge", ub, "--json", ua)
    plan = json.loads(r.stdout).get("plan", {}) if r.returncode == 0 else {}
    check("merge --json unrecognized", plan.get("unrecognized", {}).get("b", {}).get("pieces") == 6 and
          not merge_api_errors(plan, "MergePlan"), r.stdout[:400] + str(merge_api_errors(plan, "MergePlan")))
    for args, text in ((["--merge", ub, "--keep-unrecognized", "all"],
                        "--keep-unrecognized takes a, b, both or none"),
                       (["--show-unrecognized"], "--show-unrecognized goes with --merge"),
                       (["--keep-unrecognized", "a"], "--keep-unrecognized goes with --merge")):
        r = run(*args, ua)
        check(f"merge mistake {args}", r.returncode == 2 and text in r.stderr, r.stderr)


SWAPS = PUZZLES / "swaps" / "SquareDissection-bevel1.xmpuzzle"


def test_swaps() -> None:
    """--swaps (docs/PLAN_FINISHED/SWAP-DEDUPLICATION-PLAN.md, stage 3) on the
    bevel file: 43 saved solutions in 11 groups at limit 2 and 8 at limit
    3, the Details' lines, --json in the engine's SwapsFound, the file
    written with --out (the input untouched, the counts kept), the
    refusals."""
    before = SWAPS.read_bytes()
    for limit, groups in ((2, 11), (3, 8)):
        r = run(SWAPS, "--swaps", str(limit))
        lines = r.stdout.splitlines()
        swap = "2 similar pieces" if limit == 2 else "2 or 3 similar pieces"
        listed = lines[2:lines.index("Removed:")] if "Removed:" in lines else []
        check(f"swaps {limit}", r.returncode == 0 and lines[0] ==
              f"43 solutions form {groups} groups of solutions that differ only by a swap of {swap}. The first "
              f"solution of each group in the list stays; {43 - groups} solutions go." and lines[1] == "Groups:" and
              len(listed) == groups and len(lines) == 3 + groups + 43 - groups, r.stdout + r.stderr)
        check(f"swaps {limit} groups", sorted(int(n[1:]) for g in listed for n in g.split()) == list(range(1, 44)),
              str(listed))
        out = own_folder() / f"swaps{limit}.xmpuzzle"
        r = run(SWAPS, "--swaps", str(limit), "--out", out)
        xml = puzzle_xml(out) if out.exists() else ""
        kept = xml.count("<solution") - xml.count("<solutions")
        check(f"swaps {limit} --out", r.returncode == 0 and r.stdout.endswith("\nWritten to " + out.name + ".\n")
              and kept == groups, f"{r.stdout}{r.stderr} {kept} saved")
        check(f"swaps {limit} --out keeps the counts",
              re.search(r'<problem [^>]*assemblies="43"', xml) is not None, xml[:400])
        # it loads, and has nothing left to remove
        r = run(out, "--swaps", str(limit))
        check(f"swaps {limit} --out loads", r.returncode == 0 and r.stdout ==
              f"No swapped solutions: no two of the {groups} saved solutions differ only by a swap of {swap}.\n",
              r.stdout + r.stderr)
    check("swaps reads only", SWAPS.read_bytes() == before)

    # the Details' lines
    lines = run(SWAPS, "--swaps", "2").stdout.splitlines()
    for line in ("  #3: #2 with 24 x 25 and 20 x 25 swapped",
                 "  #34: #1 mirrored, with 17 x 20 and 20 x 25 swapped"):
        check(f"swaps line {line.strip()}", line in lines, "\n".join(lines))
    lines = run(SWAPS, "--swaps", "3").stdout.splitlines()
    check("swaps line #5", "  #5: #1 with 22 x 24, 24 x 25 and 22 x 25 rearranged" in lines, "\n".join(lines))

    # --json: the engine's solution.swaps found
    r = run(SWAPS, "--swaps", "2", "--json", "--problem", "0")
    j = json.loads(r.stdout) if r.returncode == 0 else {}
    sys.path.insert(0, str(ROOT / "api"))
    from apischema import Api  # noqa: PLC0415
    api = Api()
    schema, file = api.resolve("solution.json#/$defs/SwapsFound", "solution.json")
    errors = api.errors(j, schema, file)
    check("swaps --json is the API's", not errors and j.get("total") == 43 and j.get("remove") == 32 and
          len(j.get("groups", [])) == 11 and j["groups"][0] == ["sol1", "sol12", "sol34", "sol37"], str(errors) +
          r.stdout[:400] + r.stderr)
    first = j.get("removed", [{}])[0]
    check("swaps --json link", first == {"solution": "sol3", "like": "sol2", "mirrored": False, "turned": False,
                                         "pieces": [{"label": "S5", "name": "24 x 25"},
                                                    {"label": "S8", "name": "20 x 25"}]}, str(first))

    for args, text in ((["--swaps", "4"], "--swaps takes 2 or 3"),
                       (["--swaps", "2", "-d"], "--swaps takes only --problem, --out and --json, not -d"),
                       (["--swaps", "2", "--merge", SWAPS], "--swaps takes only"),
                       (["--swaps", "2", "--problem", "1"], "there is no problem 1"),
                       (["--swaps", "2", "--problem", "x"], "--problem takes a problem number"),
                       (["--problem", "0"], "--problem goes with --swaps"),
                       (["--swaps", "2", "--out", SWAPS], "only read"),
                       (["--swaps", "2", "--out", SWAPS.parent / ".." / "swaps" / SWAPS.name], "only read")):
        r = run(SWAPS, *args)
        check(f"swaps mistake {args}", r.returncode == 2 and text in r.stderr, r.stderr)
    check("swaps onto the input wrote nothing", SWAPS.read_bytes() == before)
    r = run(MERGE / "slide_a.xmpuzzle", "--swaps", "2")
    check("swaps of a sliding puzzle", r.returncode == 2 and "--swaps is for brick puzzles" in r.stderr, r.stderr)


def main() -> int:
    global CLI
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--cli", type=Path, required=True)
    CLI = p.parse_args().cli
    # every test_* function of this file, in the order they are written: a
    # new one runs without being added to a list (cleanup item 8.6)
    tests = [f for name, f in globals().items() if name.startswith("test_") and callable(f)]
    if not tests:
        print("no test_* functions found")
        return 1
    # side by side: in turn the CLI's calls, a few tenths of a second each,
    # added up to 40 s in the Debug build, over two minutes under the load
    # of the unit shards beside it
    began = time.monotonic()
    with ThreadPoolExecutor(max_workers=min(len(tests), os.cpu_count() or 4)) as pool:
        list(pool.map(run_test, tests))
    print(f"{time.monotonic() - began:.1f} s in all")
    print(f"{'all passed' if not failures else f'{len(failures)} failed'}")
    return 1 if failures else 0


def run_test(test: Callable[[], None]) -> None:
    """Runs one test function in its own folder (own_folder); an exception fails it."""
    # (a number, not the function's name, which the paths the CLI prints would carry)
    running.folder = Path(tempfile.mkdtemp(dir=FOLDERS.name))
    began = time.monotonic()
    try:
        test()
    except Exception:  # noqa: BLE001 (any exception fails the test, the others go on)
        check(f"{test.__name__} raised", False, traceback.format_exc())
    print(f"{time.monotonic() - began:.1f} s: {test.__name__}", flush=True)


if __name__ == "__main__":
    sys.exit(main())
