#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks box_lab against box_brute on random small boxes.

For each case box_lab must list exactly the brute force's settled packings,
and every turned or mirrored packing, settled again, must be in its list.

Usage: check_box.py [--seed N] [--cases N] [--keep-going]
"""
import argparse
import json
import os
import random
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def canonical(packings, pieces, turn):
    """Each group of copies of a size gets its places sorted: the programs
    tell copies apart in the same way, but a turned copy may be given turned."""
    groups = {}
    for k, p in enumerate(pieces):
        groups.setdefault(tuple(sorted(p)) if turn else p, []).append(k)
    out = []
    for p in packings:
        cells = [p[6 * k:6 * k + 6] for k in range(len(pieces))]
        for members in groups.values():
            for k, cell in zip(members, sorted(cells[k] for k in members)):
                cells[k] = cell
        out.append(tuple(v for cell in cells for v in cell))
    return sorted(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--cases", type=int, default=200)
    ap.add_argument("--keep-going", action="store_true")
    opt = ap.parse_args()
    rng = random.Random(opt.seed)
    bad = with_packings = done = 0
    with tempfile.TemporaryDirectory(prefix="sl-box-lab-") as tmp:
        path = os.path.join(tmp, "case.txt")
        while done < opt.cases:
            box = tuple(rng.randint(2, 5) for _ in range(3))
            while box[0] * box[1] * box[2] > 100:
                box = tuple(rng.randint(2, 5) for _ in range(3))
            turn = rng.random() < 0.8
            pieces = []
            for _ in range(rng.choice((2, 3, 3, 4, 4, 5))):
                if pieces and rng.random() < 0.25:
                    pieces.append(rng.choice(pieces))
                else:
                    pieces.append(tuple(rng.randint(1, 3) for _ in range(3)))
            # Keep the brute force short: the pieces fill at least half the box.
            if 2 * sum(a * b * c for a, b, c in pieces) < box[0] * box[1] * box[2]:
                continue
            done += 1
            with open(path, "w") as f:
                for k, p in enumerate(pieces):
                    f.write(f"P{k} - {p[0]} - {p[1]} - {p[2]}\n")
                f.write(f"Box - {box[0]} - {box[1]} - {box[2]}\n")
            out = subprocess.run([os.path.join(HERE, "box_brute"), *map(str, box), "1" if turn else "0",
                                  *[str(v) for p in pieces for v in p]], capture_output=True, text=True, check=True).stdout
            want = [tuple(map(int, l.split()[1:])) for l in out.splitlines() if l.startswith("S")]
            out = subprocess.run([os.path.join(HERE, "box_lab"), path, "--step", "1", "--print", "--json"] + ([] if turn else ["--no-turn"]),
                                 capture_output=True, text=True, check=True).stdout
            got = [tuple(map(int, l.split()[1:])) for l in out.splitlines() if l.startswith("packing")]
            info = json.loads(out.strip().splitlines()[-1])
            with_packings += bool(want)
            problems = []
            if canonical(got, pieces, turn) != canonical(want, pieces, turn):
                problems.append(f"{len(got)} packings, brute force {len(want)} settled")
            if len(set(got)) != len(got):
                problems.append("a packing listed twice")
            if info["images_not_found"]:
                problems.append(f"{info['images_not_found']} settled images not in the list")
            if problems:
                bad += 1
                print(f"FAIL box {box} turn {int(turn)} pieces {pieces}: " + "; ".join(problems))
                if not opt.keep_going:
                    break
    print(f"{done} cases (seed {opt.seed}): {bad} failed; {with_packings} had packings")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
