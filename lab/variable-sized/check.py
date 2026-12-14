#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks tray_lab's searches against tray_brute on random small cases.

Run it after every change to the search: a variant that is fast and wrong is
worth nothing. For each case:

  1. --slide lattice lists exactly the brute force's settled packings, in the
     order the lab picks and with --order center forced.
  2. --slide pinned lists exactly its pinned packings.
  3. With threads the list is the same, in the same order.
  4. --fix-transpose lists exactly the packings with its piece unturned.
  5. Every group of lattice packings joined by one-step moves holds a settled
     packing and a pinned one (so neither rule loses an arrangement).
  6. Every turned or mirrored packing, settled again, is in the list.

It also counts, without failing, the cases where grouping by moves (the plan's
same-lines rule) gives more or fewer groups than the brute force's one-step
moves. Neither is an error: the rule can leave apart what a longer move joins,
and it can join what only a diagonal slide joins, which the brute force's
moves (one step up, down, left or right) cannot make.

Usage: check.py [--seed N] [--cases N] [--keep-going]
"""
import argparse
import json
import os
import random
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
LAB = os.path.join(HERE, "tray_lab")
BRUTE = os.path.join(HERE, "tray_brute")


def brute(W, H, turn, pieces):
    args = [BRUTE, str(W), str(H), "1" if turn else "0"] + [str(v) for p in pieces for v in p]
    out = subprocess.run(args, capture_output=True, text=True, check=True).stdout
    info, settled, pinned = {}, [], []
    for line in out.splitlines():
        head, *rest = line.split()
        if head == "S":
            settled.append(tuple(map(int, rest)))
        elif head == "P":
            pinned.append(tuple(map(int, rest)))
        else:
            info[head] = int(rest[0])
    return info, settled, pinned


def lab(path, turn, *extra):
    args = [LAB, path, "--step", "1", "--print", "--json", *extra]
    if not turn:
        args.append("--no-turn")
    out = subprocess.run(args, capture_output=True, text=True, check=True).stdout
    packings, info = [], None
    for line in out.splitlines():
        if line.startswith("packing"):
            packings.append(tuple(map(int, line.split()[1:])))
        elif line.startswith("{"):
            info = json.loads(line)
    return info, packings


def canonical(packings, pieces, turn):
    """Copies of a size are told apart by an order that differs between the
    programs: give each group of copies its places sorted."""
    groups = {}
    for k, (w, h, b) in enumerate(pieces):
        groups.setdefault((min(w, h), max(w, h), b) if turn else (w, h, b), []).append(k)
    out = []
    for p in packings:
        cells = [p[4 * k:4 * k + 4] for k in range(len(pieces))]
        for members in groups.values():
            for k, cell in zip(members, sorted(cells[k] for k in members)):
                cells[k] = cell
        out.append(tuple(v for cell in cells for v in cell))
    return out


def random_case(rng):
    mixed = rng.random() < 0.4
    top = rng.choice((0, 1, 1, 2, 2, 3))
    n = rng.choice((2, 3, 3, 3, 4))
    # Half the cases have sides down to twice a piece's own bevel, so a small
    # piece meets a larger bevel: the lab must then place in order of centers.
    small = rng.random() < 0.5
    pieces = []
    for _ in range(n):
        if pieces and rng.random() < 0.2:
            pieces.append(rng.choice(pieces))  # a copy of a size
            continue
        bevel = rng.randint(0, top + 1) if small else rng.randint(0, top) if mixed else top
        lo = max(2, 2 * (bevel if small else top))
        spread = 2 if small else 4
        pieces.append((rng.randint(lo, lo + spread), rng.randint(lo, lo + spread), bevel))
    area = sum(w * h for w, h, _ in pieces)
    side = max(int(area ** 0.5) + rng.randint(0, 2), max(max(w, h) for w, h, _ in pieces))
    W, H = min(side, 15), side + rng.randint(-1, 1)
    turn = rng.random() < 0.8
    if W * H > 256 or any(w > W or h > H for w, h, _ in pieces):
        return None
    return W, H, turn, pieces


def check(case, tmp):
    W, H, turn, pieces = case
    path = os.path.join(tmp, "case.txt")
    with open(path, "w") as f:
        for k, (w, h, b) in enumerate(pieces):
            f.write(f"P{k} - {w} - {h} - {b}\n")
        f.write(f"Tray - {W} - {H}\n")
    info, settled, pinned = brute(W, H, turn, pieces)
    settled, pinned = sorted(canonical(settled, pieces, turn)), sorted(canonical(pinned, pieces, turn))
    problems = []

    base_info, base = lab(path, turn)
    if sorted(canonical(base, pieces, turn)) != settled:
        problems.append(f"lattice: {len(base)} packings, brute force {len(settled)} settled")
    pin_info, pin = lab(path, turn, "--slide", "pinned")
    if sorted(canonical(pin, pieces, turn)) != pinned:
        problems.append(f"pinned: {len(pin)} packings, brute force {len(pinned)} pinned")
    for name, want, extra in (("lattice", settled, []), ("pinned", pinned, ["--slide", "pinned"])):
        got = lab(path, turn, "--order", "center", *extra)[1]
        if sorted(canonical(got, pieces, turn)) != want:
            problems.append(f"{name}, order center: {len(got)} packings, brute force {len(want)}")
    if lab(path, turn, "--threads", "4", "--split-depth", "2")[1] != base:
        problems.append("lattice: 4 threads give another list")
    if lab(path, turn, "--slide", "pinned", "--threads", "3", "--split-depth", "1")[1] != pin:
        problems.append("pinned: 3 threads give another list")

    for name, full, extra in (("lattice", base, []), ("pinned", pin, ["--slide", "pinned"])):
        fix_info, fixed = lab(path, turn, "--fix-transpose", *extra)
        k = fix_info["fixed_piece"]
        want = full if k < 0 else [p for p in full if p[4 * k + 2] == pieces[k][0]]
        if sorted(fixed) != sorted(want):
            problems.append(f"{name}: fix-transpose lists {len(fixed)}, expected {len(want)}")

    if info["components_without_settled"] > 0:
        problems.append("a group of lattice packings holds no settled packing")
    if info["components_without_pinned"] > 0:
        problems.append("a group of lattice packings holds no pinned packing")
    for name, got in (("lattice", base_info), ("pinned", pin_info)):
        if got["images_not_found"]:
            problems.append(f"{name}: {got['images_not_found']} settled images not in the list")
    known = info["components"] >= 0
    more = known and base_info["by_moves"] > info["components"]
    fewer = known and base_info["by_moves"] < info["components"]
    info["center"] = base_info["order"] == "center"
    return problems, info, more, fewer


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--cases", type=int, default=200)
    ap.add_argument("--keep-going", action="store_true", help="do not stop at the first failing case")
    opt = ap.parse_args()
    rng = random.Random(opt.seed)
    done = bad = with_packings = fewer_pinned = more = fewer = centered = 0
    with tempfile.TemporaryDirectory(prefix="sl-tray-lab-") as tmp:
        while done < opt.cases:
            case = random_case(rng)
            if case is None:
                continue
            done += 1
            problems, info, was_more, was_fewer = check(case, tmp)
            with_packings += info["settled"] > 0
            fewer_pinned += info["pinned"] < info["settled"]
            centered += info["center"]
            more += was_more
            fewer += was_fewer
            if problems:
                bad += 1
                W, H, turn, pieces = case
                print(f"FAIL tray {W}x{H} turn {int(turn)} pieces (w, h, bevel) {pieces}")
                for p in problems:
                    print(f"     {p}")
                if not opt.keep_going:
                    break
    print(f"{done} cases (seed {opt.seed}): {bad} failed; {centered} needed the order of centers; "
          f"{with_packings} had packings, "
          f"{fewer_pinned} had fewer pinned than settled; grouping by moves gave more groups than "
          f"one-step moves in {more} and fewer in {fewer}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
