#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""How many octagons of random sizes fit a tray? A test for mixed sizes.

Draws near-regular octagons, each the base octagon (17 mm across, bevel 5 mm)
scaled by a random factor from 1/2 to 2 (as likely below 1 as above), and adds
them to the tray one at a time: a piece stays if tray_lab finds a packing with
it, and is left out if tray_lab proves there is none or runs out of time.
Then every packing of the pieces that stayed is listed.

Writes puzzles/random-octagons-SEED.txt and results/random-octagons-SEED.svg.

Usage: random_octagons.py [--seed N] [--draws N] [--tray W H] [--base MM]
                          [--time-limit S] [--threads N]
"""
import argparse
import json
import os
import random
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LAB = os.path.join(HERE, "tray_lab")


def octagon(width):
    """A near-regular octagon on the 1 mm lattice: the bevel is width / (2 + sqrt 2)."""
    return width, min(width // 2, round(width / (2 + 2 ** 0.5)))


def write(path, sizes, tray):
    with open(path, "w") as f:
        f.write("Name - X - Y - Bevel\n")
        for k, (w, b) in enumerate(sizes, start=1):
            f.write(f"O{k} - {w} - {w} - {b}\n")
        f.write(f"Tray - {tray[0]} - {tray[1]}\n")


def lab(path, *extra):
    out = subprocess.run([LAB, path, "--json", *extra], capture_output=True, text=True, check=True).stdout
    return json.loads(out.strip().splitlines()[-1])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--draws", type=int, default=12, help="sizes drawn")
    ap.add_argument("--tray", type=int, nargs=2, default=(65, 41), metavar=("W", "H"))
    ap.add_argument("--base", type=float, default=17, help="the width that is scaled, in mm")
    ap.add_argument("--time-limit", type=float, default=30, help="seconds for each run")
    ap.add_argument("--threads", type=int, default=0)
    opt = ap.parse_args()

    rng = random.Random(opt.seed)
    tray = tuple(opt.tray)
    path = os.path.join(HERE, "puzzles", f"random-octagons-{opt.seed}.txt")
    svg = os.path.join(HERE, "results", f"random-octagons-{opt.seed}.svg")
    os.makedirs(os.path.dirname(svg), exist_ok=True)
    common = ["--threads", str(opt.threads), "--time-limit", str(opt.time_limit)]

    print(f"seed {opt.seed}, tray {tray[0]} x {tray[1]} mm, base octagon {opt.base:g} mm")
    print(f"{'draw':>4} {'width':>6} {'bevel':>6} {'pieces':>7}  {'answer':<22}{'time s':>8}{'tried':>14}  order")
    kept, unknown = [], 0
    for draw in range(1, opt.draws + 1):
        w, b = octagon(max(2, round(opt.base * 2 ** rng.uniform(-1, 1))))
        trial = kept + [(w, b)]
        area = sum(v * v - 2 * c * c for v, c in trial)
        if w > min(tray) or area > tray[0] * tray[1]:
            print(f"{draw:>4} {w:>6} {b:>6} {len(trial):>7}  {'left out: no room':<22}{'-':>8}{'-':>14}")
            continue
        write(path, trial, tray)
        row = lab(path, "--limit", "1", "--no-groups", *common)
        if row["packings"]:
            answer = "fits"
            kept = trial
        elif row["status"] == "finished":
            answer = "left out: proven"
        else:
            answer = "left out: time limit"
            unknown += 1
        print(f"{draw:>4} {w:>6} {b:>6} {len(trial):>7}  {answer:<22}{row['wall_s']:>8.2f}{row['tried']:>14}  {row['order']}")

    if not kept:
        print("nothing fits")
        return 0
    write(path, kept, tray)
    row = lab(path, "--svg", svg, *common)
    used = sum(v * v - 2 * c * c for v, c in kept) / (tray[0] * tray[1])
    print(f"\n{len(kept)} pieces stay ({100 * used:.0f} % of the tray): "
          + ", ".join(f"{w}/{b}" for w, b in kept) + " (width/bevel, mm)")
    if unknown:
        print(f"{unknown} left out at the time limit: whether they fit is not known")
    grouped = f"{row['arrangements']} arrangements" if row["grouped"] else "not grouped"
    print(f"every packing: {row['status']}, {row['packings']} packings, {grouped}, {row['wall_s']:.2f} s, "
          f"{row['tried']} tried, order {row['order']}")
    print(f"puzzle {os.path.relpath(path, HERE)}, drawing {os.path.relpath(svg, HERE)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
