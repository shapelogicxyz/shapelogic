#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Times tray_lab's variants on named cases, one run at a time, as a table.

Every run's full metrics are appended as a JSON line to results/bench.jsonl
(git-ignored), with the time of the run and its case and variant names.

Usage: bench.py [--cases a,b] [--variants x,y] [--time-limit S] [--list]

Add a case or a variant by adding a line to CASES or VARIANTS below. The first
variant named is the one the others are compared with. Keep the machine quiet:
nothing else running beside a timed run.
"""
import argparse
import datetime
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LAB = os.path.join(HERE, "tray_lab")

# name: (puzzle file, the puzzle's options)
CASES = {
    "squares": ("puzzles/squares.txt", []),
    "units-b0": ("puzzles/nine-units.txt", ["--bevel", "0"]),
    "units-b1": ("puzzles/nine-units.txt", ["--bevel", "1"]),
    "nine-82.6-b0": ("puzzles/nine.txt", ["--bevel", "0"]),
    "nine-83.1-b0": ("puzzles/nine.txt", ["--bevel", "0", "--tray", "83.1"]),
    "nine-82.6-b0.1": ("puzzles/nine.txt", ["--bevel", "0.1"]),
    "nine-82.6-b0.2": ("puzzles/nine.txt", ["--bevel", "0.2"]),
    "nine-82.6-b0.5": ("puzzles/nine.txt", ["--bevel", "0.5"]),
    "nine-82.6-b0.9": ("puzzles/nine.txt", ["--bevel", "0.9"]),
    # Octagons with large bevels, and diamonds (squares on a corner) in the holes between them.
    "oct-small": ("puzzles/octagons-small.txt", []),
    "oct-2x3-step5": ("puzzles/octagons-2x3.txt", ["--step", "5"]),
    "oct-2x3-step1": ("puzzles/octagons-2x3.txt", []),  # about 140 s on 10 threads
    # Eight alike near-regular octagons that touch on their diagonal sides only.
    "oct-nested": ("puzzles/octagons-nested.txt", []),
    "oct-nested-step0.5": ("puzzles/octagons-nested.txt", ["--step", "0.5"]),
    "oct-nested-step0.2": ("puzzles/octagons-nested.txt", ["--step", "0.2"]),  # about 115 s on 10 threads
    "oct-3x3-step5": ("puzzles/octagons-grid.txt", ["--step", "5"]),  # not run to the end yet
}

# name: the search's options
VARIANTS = {
    "base": [],
    "pinned": ["--slide", "pinned"],
    "transpose": ["--fix-transpose"],
    "pinned+transpose": ["--slide", "pinned", "--fix-transpose"],
    "threads": ["--threads", "0"],
    "all": ["--slide", "pinned", "--fix-transpose", "--threads", "0"],
}

DEFAULT_CASES = "squares,units-b0,units-b1,nine-82.6-b0,nine-83.1-b0"
DEFAULT_VARIANTS = "base,pinned,transpose,threads,all"


def run(case, variant, time_limit):
    path, puzzle_options = CASES[case]
    args = [LAB, os.path.join(HERE, path), *puzzle_options, *VARIANTS[variant], "--json"]
    if time_limit:
        args += ["--time-limit", str(time_limit)]
    out = subprocess.run(args, capture_output=True, text=True, check=True).stdout
    row = json.loads(out.strip().splitlines()[-1])
    row.update(case=case, variant=variant, when=datetime.datetime.now().isoformat(timespec="seconds"))
    return row


def count(n):
    for unit, size in (("G", 1e9), ("M", 1e6), ("k", 1e3)):
        if n >= size:
            return f"{n / size:.1f}{unit}"
    return str(n)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cases", default=DEFAULT_CASES)
    ap.add_argument("--variants", default=DEFAULT_VARIANTS)
    ap.add_argument("--time-limit", type=float, default=120, help="seconds a run may take (0: no limit)")
    ap.add_argument("--list", action="store_true", help="the cases and variants there are")
    opt = ap.parse_args()
    if opt.list:
        print("cases:   ", ", ".join(CASES))
        print("variants:", ", ".join(VARIANTS))
        return 0
    cases, variants = opt.cases.split(","), opt.variants.split(",")
    for name in cases:
        if name not in CASES:
            sys.exit(f"no case {name} (see --list)")
    for name in variants:
        if name not in VARIANTS:
            sys.exit(f"no variant {name} (see --list)")

    os.makedirs(os.path.join(HERE, "results"), exist_ok=True)
    head = (f"{'case':<16}{'variant':<18}{'status':<11}{'packings':>9}{'arr.':>6}{'wall s':>9}"
            f"{'x faster':>9}{'tried':>9}{'nodes':>9}{'x nodes':>8}{'tried/s':>9}{'thr':>4}")
    print(head)
    print("-" * len(head))
    with open(os.path.join(HERE, "results", "bench.jsonl"), "a") as log:
        for case in cases:
            first = None
            for variant in variants:
                row = run(case, variant, opt.time_limit)
                log.write(json.dumps(row) + "\n")
                log.flush()
                first = first or row
                done = row["status"] == "finished" and first["status"] == "finished"
                faster = f"{first['wall_s'] / max(row['wall_s'], 1e-9):.2f}" if done else "-"
                nodes = f"{row['nodes'] / max(first['nodes'], 1):.2f}" if done else "-"
                rate = row["tried"] / max(row["thread_s"], 1e-9)
                arr = str(row["arrangements"]) if row["grouped"] else "-"
                print(f"{case:<16}{variant:<18}{row['status']:<11}{row['packings']:>9}{arr:>6}"
                      f"{row['wall_s']:>9.2f}{faster:>9}{count(row['tried']):>9}{count(row['nodes']):>9}"
                      f"{nodes:>8}{count(rate):>9}{row['threads']:>4}", flush=True)
    print("\nx faster and x nodes compare with the first variant of the case; a run cut by the time")
    print("limit has neither. tried: (left edge, piece, turn) combinations looked at, the unit of work.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
