#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes sets of 8 boxes that fit a cubic box two by two by two, not exactly,
and runs box_lab on each: how many packings and arrangements, in what time.

A set is a cut of the box: across its height, each layer across its depth at
a place of its own, each strip across its width at a place of its own. Every
piece is then made shorter by 0 to --shrink mm along each side, so the fit is
loose. Writes puzzles/box-2x2x2-SEED.txt.

Usage: box_sets.py [--seeds 1,2,3] [--box MM] [--shrink MM] [--time-limit S] [--no-turn]
"""
import argparse
import json
import os
import random
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def make(seed, box, shrink):
    rng = random.Random(seed)
    cut = lambda: rng.randint(round(0.35 * box), round(0.65 * box))
    less = lambda v: round(v - rng.randint(0, round(10 * shrink)) / 10, 1)  # in tenths of a millimeter
    pieces = []
    h = cut()
    for height in (h, box - h):
        d = cut()
        for depth in (d, box - d):
            w = cut()
            for width in (w, box - w):
                pieces.append((less(width), less(depth), less(height)))
    return pieces


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seeds", default="1,2,3,4,5,6")
    ap.add_argument("--box", type=int, default=50, help="the cubic box's side, mm")
    ap.add_argument("--shrink", type=float, default=0.5, help="the most a side is made shorter, mm")
    ap.add_argument("--time-limit", type=float, default=60)
    ap.add_argument("--no-turn", action="store_true")
    opt = ap.parse_args()
    print(f"box {opt.box} mm, sides shorter by up to {opt.shrink:g} mm, turning {'off' if opt.no_turn else 'on'}")
    print(f"{'seed':>4} {'spare %':>8} {'edges':>9} {'status':<11}{'packings':>9}{'arr.':>6}{'wall s':>9}{'tried':>15}{'nodes':>11}")
    for seed in map(int, opt.seeds.split(",")):
        path = os.path.join(HERE, "puzzles", f"box-2x2x2-{seed}.txt")
        with open(path, "w") as f:
            f.write("Name - X - Y - Z\n")
            for k, p in enumerate(make(seed, opt.box, opt.shrink), start=1):
                f.write(f"B{k} - {p[0]:g} - {p[1]:g} - {p[2]:g}\n")
            f.write(f"Box - {opt.box} - {opt.box} - {opt.box}\n")
        args = [os.path.join(HERE, "box_lab"), path, "--json", "--time-limit", str(opt.time_limit)]
        if opt.no_turn:
            args.append("--no-turn")
        r = json.loads(subprocess.run(args, capture_output=True, text=True, check=True).stdout)
        arr = r["arrangements"] if r["grouped"] else "-"
        print(f"{seed:>4} {r['spare_percent']:>8.1f} {str(r['left_edges']) + 'x' + str(r['back_edges']):>9} {r['status']:<11}"
              f"{r['packings']:>9}{arr:>6}{r['wall_s']:>9.2f}{r['tried']:>15}{r['nodes']:>11}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
