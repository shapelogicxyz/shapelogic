#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The contract tests of shapelogic_engine (decision 0012): start the engine as a
subprocess, drive it through scripted sessions, and check every reply and
event against the schema in api/. Run by ctest:

    python3 tests/contract/test_engine.py --engine build/dev/engine/shapelogic_engine [names...]
"""

import argparse
import base64
import concurrent.futures
import gzip
import json
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import traceback

from engine_client import ROOT, Api, ContractError, Engine, RpcFailure

FIXTURES = ROOT / "tests" / "data" / "puzzles"


def read_puzzle_bytes(path):
    """A puzzle file's XML (gzip or plain)."""
    data = pathlib.Path(path).read_bytes()
    return gzip.decompress(data) if data[:2] == b"\x1f\x8b" else data


def without_uids(xml):
    """A saved file without its problems' uids (decision 0044): the
    original's files, and the fixtures, have none."""
    return re.sub(rb' uid="[0-9a-f]{16}"', b"", xml)


def as_engine_writes(e, xml):
    """A fixture's XML with the version the engine writes (decision 0062):
    its release, or "2" for a build without one (0.0.0), where the fixture
    has the format's mark "2"."""
    release = e.call("engine.hello", {"protocol": 1})["version"]
    version = b"2" if release == "0.0.0" else release.encode()
    return xml.replace(b'<puzzle version="2"', b'<puzzle version="' + version + b'"', 1)
TESTS = []


def test(f):
    TESTS.append(f)
    return f


def check(cond, what):
    if not cond:
        raise ContractError(what)


def changed_event(e, revision):
    """The document.changed event of a revision (it follows the reply)."""
    return e.wait_event("document.changed", lambda p: p["revision"] == revision, timeout=10)


# ---- shape pictures (decision 0038) ----------------------------------------------------------

def png_header(w, h):
    """The start of a PNG file of w by h pixels: as much as the engine reads."""
    return b"\x89PNG\r\n\x1a\n" + struct.pack(">I", 13) + b"IHDR" + struct.pack(">II", w, h) + b"\x08\x02\0\0\0"


def bottom(x):
    """The bottom picture of a shape's or a border's stack, or None."""
    return x["images"][0] if x["images"] else None


@test
def shape_images(e):
    e.call("document.new", {"grid": "sliding"})
    s = e.call("shape.create", {"size": [3, 2, 1]})["shape"]
    e.call("shape.setCells", {"shape": s, "tool": "fixed",
                              "cells": [[0, 0, 0], [1, 0, 0], [2, 0, 0], [0, 1, 0]]})
    png = png_header(60, 40)
    r = e.call("shape.setImage", {"shape": s, "data": base64.b64encode(png).decode(),
                                  "fit": "crop", "src": [0, 0, 60, 40]})
    changed_event(e, r["revision"])
    snap = e.call("document.get")
    im = bottom(snap["shapes"][0])
    check(im is not None and im["box"] == [0, 0, 3, 2] and im["turn"] == 0, f"the picture {im}")
    check(im["width"] == 60 and im["height"] == 40 and im["fit"] == "crop", f"its size {im}")
    data = e.call("shape.imageData", {"image": im["image"]})
    check(base64.b64decode(data["data"]) == png and data["hash"] == im["hash"], "the bytes back")
    check(data["type"] == "image/png", f"the type {data['type']}")

    # it turns with the shape
    e.call("shape.task", {"shape": s, "task": "rotate10"})
    turned = bottom(e.call("document.get")["shapes"][0])
    check(turned["box"] == [0, 0, 2, 3] and turned["turn"] != 0, f"turned {turned}")

    # another shape shows the same picture by its number
    t = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": t, "tool": "fixed", "cells": [[0, 0, 0]]})
    e.call("shape.setImage", {"shape": t, "image": im["image"], "fit": "stretch", "src": [10, 0, 40, 40]})
    check(bottom(e.call("document.get")["shapes"][1])["image"] == im["image"], "shared")

    # the file keeps it
    saved = e.call("document.saveBytes")["data"]
    again = e.call("document.openBytes", {"data": saved})
    check(bottom(again["shapes"][0]) == turned, f"after a save {bottom(again['shapes'][0])}")

    e.call("shape.clearImage", {"shape": t})
    check(bottom(e.call("document.get")["shapes"][1]) is None, "cleared")
    r = e.call("edit.undo")
    check(bottom(e.call("document.get")["shapes"][1]) is not None, "undone")

    e.fails("shape.setImage", {"shape": s, "data": base64.b64encode(b"not a picture").decode(),
                               "fit": "crop", "src": [0, 0, 1, 1]}, "invalid_argument")
    e.fails("shape.setImage", {"shape": s, "data": "@@@", "fit": "crop", "src": [0, 0, 1, 1]},
            "invalid_params")
    e.fails("shape.setImage", {"shape": s, "image": 9, "fit": "crop", "src": [0, 0, 1, 1]},
            "not_found")
    e.fails("shape.setImage", {"shape": s, "image": im["image"], "fit": "crop", "src": [60, 0, 10, 40]},
            "invalid_argument")
    e.fails("shape.imageData", {"image": 9}, "not_found")

    # a stack (decision 0047): the second picture on top of the first, one of
    # them smaller than the box (its part shown reaches past its edges)
    small = png_header(20, 20)
    r = e.call("shape.setImages", {"shape": t, "layers": [
        {"image": im["image"], "fit": "manual", "src": [0, 0, 60, 40]},
        {"data": base64.b64encode(small).decode(), "fit": "manual", "src": [-20, -20, 60, 60]}]})
    changed_event(e, r["revision"])
    stack = e.call("document.get")["shapes"][1]["images"]
    check(len(stack) == 2 and stack[0]["image"] == im["image"]
          and stack[1]["src"] == [-20, -20, 60, 60] and stack[0]["box"] == stack[1]["box"],
          f"the stack {stack}")
    saved = e.call("document.saveBytes")["data"]
    check(e.call("document.openBytes", {"data": saved})["shapes"][1]["images"] == stack,
          "the file keeps the stack")
    e.fails("shape.setImages", {"shape": t, "layers": [{"fit": "manual", "src": [0, 0, 1, 1]}]},
            "invalid_argument")
    e.fails("shape.setImages", {"shape": t, "layers": [
        {"image": im["image"], "fit": "manual", "src": [0, 0, 0, 40]}]}, "invalid_params")

    # a board takes one too, over its floor
    tray = e.call("sliding.addStartGoal", {"size": [4, 3]})["shape"]
    e.call("shape.setImage", {"shape": tray, "image": im["image"], "fit": "stretch",
                              "src": [0, 0, 60, 40]})
    board = next(x for x in e.call("document.get")["shapes"] if x["id"] == tray)
    check(board["startGoal"] is not None and bottom(board)["box"] == [0, 0, 4, 3],
          f"the board's picture {board['images']}")

    # the board's tray has a border (decision 0046): off at first, its look kept
    check(board["border"] == {"enabled": False, "corners": "round", "material": "smooth",
                              "color": None, "thickness": 0, "titlePlace": "none", "title": "",
                              "images": []}, f"the border {board['border']}")
    check(next(x for x in e.call("document.get")["shapes"] if x["id"] == s)["border"] is None,
          "a piece has no border")
    r = e.call("shape.setBorder", {"shape": tray, "enabled": True, "corners": "sharp",
                                   "material": "wood", "color": "#336699", "thickness": 2})
    changed_event(e, r["revision"])
    e.call("shape.setImage", {"shape": tray, "image": im["image"], "fit": "crop",
                              "src": [0, 0, 60, 40], "border": True})
    board = next(x for x in e.call("document.get")["shapes"] if x["id"] == tray)
    b = board["border"]
    check(b["enabled"] and b["corners"] == "sharp" and b["material"] == "wood"
          and b["color"] == "#336699" and b["thickness"] == 2, f"the border set {b}")
    check(bottom(b)["image"] == im["image"] and bottom(b)["box"] == [0, 0, 4, 3],
          f"the border's picture {b['images']}")
    check(bottom(board)["fit"] == "stretch", "the floor's picture is its own")
    e.call("shape.setBorder", {"shape": tray, "color": None})
    e.call("shape.clearImage", {"shape": tray, "border": True})
    b = next(x for x in e.call("document.get")["shapes"] if x["id"] == tray)["border"]
    check(b["color"] is None and bottom(b) is None and b["material"] == "wood",
          f"the border's color and picture off {b}")
    e.fails("shape.setBorder", {"shape": s, "enabled": True}, "invalid_argument")
    e.fails("shape.setBorder", {"shape": tray, "corners": "wavy"}, "invalid_params")
    e.fails("shape.setBorder", {"shape": tray, "thickness": 11}, "invalid_params")
    e.call("shape.setBorder", {"shape": tray, "titlePlace": "bottom", "title": "Red Donkey"})
    b = next(x for x in e.call("document.get")["shapes"] if x["id"] == tray)["border"]
    check(b["titlePlace"] == "bottom" and b["title"] == "Red Donkey", f"the border's title {b}")
    e.fails("shape.setBorder", {"shape": tray, "titlePlace": "left"}, "invalid_params")
    e.fails("shape.setBorder", {"shape": tray, "title": "x" * 201}, "invalid_argument")
    e.fails("shape.setImage", {"shape": s, "image": im["image"], "fit": "crop",
                               "src": [0, 0, 60, 40], "border": True}, "invalid_argument")

    e.call("document.new", {"grid": "bricks"})
    c = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": c, "tool": "fixed", "cells": [[0, 0, 0]]})
    e.fails("shape.setImage", {"shape": c, "data": base64.b64encode(png).decode(),
                               "fit": "crop", "src": [0, 0, 60, 40]}, "invalid_argument")
    check(bottom(e.call("document.get")["shapes"][0]) is None, "none on cubes")


# ---- engine and settings -------------------------------------------------------------------

@test
def engine_info_and_settings(e):
    hello = e.call("engine.hello", {"protocol": 1})
    check(hello["protocol"] == 1 and hello["name"] == "shapelogic_engine", f"hello {hello}")
    e.fails("engine.hello", {"protocol": 2}, "unsupported")
    e.fails("engine.hello", {"protocol": 0}, "invalid_params")
    info = e.call("engine.info")
    check(info["protocol"] == hello["protocol"], "engine.info names the same protocol")
    methods = set(info["methods"])
    unknown = methods - set(e.api.methods)
    check(not unknown, f"methods the schema does not have: {sorted(unknown)}")
    missing = set(e.api.methods) - methods
    check(not missing, f"methods of the schema the engine does not have: {sorted(missing)}")
    check({g["grid"] for g in info["grids"]} == {"bricks", "prisms", "spheres", "rhombic",
                                                  "tetraOcta", "sliding", "stacking", "hexagonal",
                                                  "cairo"}, "the grids")
    check(info["hardwareThreads"] >= 1, "hardware threads")
    supported = {g["grid"]: g["supported"] for g in info["grids"]}
    check(all(supported.values()), f"what is solved {supported}")
    cube = {g["grid"] for g in info["grids"] if g["cubeLike"]}
    check(cube == {"bricks", "sliding", "stacking"}, f"the cube-like grids {cube}")
    by = {g["grid"]: g for g in info["grids"]}
    identity = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
    check(by["bricks"]["cellToMesh"] == identity
          and by["bricks"]["extent"] == {"unit": 1, "matrix": identity, "offset": [0, 0, 0]},
          f"the cube grid's space {by['bricks']}")
    check(by["rhombic"]["extent"]["unit"] == 5 and by["tetraOcta"]["extent"]["unit"] == 3,
          "the cut grids' blocks")
    check(info["slidingSolvers"] == [{"solver": "sliding", "label": "Sliding Puzzle Solver"}],
          f"the sliding solver {info['slidingSolvers']}")
    check(info["stackingSolvers"] == [{"solver": "stacking", "label": "Stacking Solver"},
                                      {"solver": "panex", "label": "Panex Solver"}],
          f"the stacking solvers {info['stackingSolvers']}")

    s = e.call("settings.get")
    folder = s.pop("slideFolder")
    check(folder == "" or folder.endswith("sliding"), f"the slide folder {folder!r}")
    panex = s.pop("panexFolder")
    check(panex == "" or panex.endswith("panex"), f"the Panex folder {panex!r}")
    check(s == {"undoDepth": 25, "threads": 0, "solver": "classic", "slideDiskGB": 0,
                "slideDiskPercent": 0, "slideMinFreeGB": 0, "slideOffloadFolder": "",
                "slideOffloadDiskGB": 0, "slideOffloadDiskPercent": 0, "slideOffloadMinFreeGB": 0,
                "slideOffloadWhenFull": False, "panexDiskGB": 0, "searchMemoryGB": 0, "log": "off"},
          f"default settings {s}")
    check(info["memoryBytes"] >= 0, f"the machine's memory {info['memoryBytes']}")
    s = e.call("settings.set", {"undoDepth": 2, "solver": "crowell", "slideFolder": "", "slideDiskGB": 1.5,
                                "panexFolder": "", "panexDiskGB": 2, "searchMemoryGB": 3, "log": "info"})
    check(s == {"undoDepth": 2, "threads": 0, "solver": "crowell", "slideFolder": "", "slideDiskGB": 1.5,
                "slideDiskPercent": 0, "slideMinFreeGB": 0, "slideOffloadFolder": "",
                "slideOffloadDiskGB": 0, "slideOffloadDiskPercent": 0, "slideOffloadMinFreeGB": 0,
                "slideOffloadWhenFull": False, "panexFolder": "", "panexDiskGB": 2, "searchMemoryGB": 3,
                "log": "info"},
          f"settings after set {s}")
    # where a sliding search may write, and its offload folder (decision 0050): each set alone
    s = e.call("settings.set", {"slideDiskPercent": 40.5, "slideMinFreeGB": 20,
                                "slideOffloadFolder": "/Volumes/NAS/ShapeLogic/sliding",
                                "slideOffloadDiskGB": 1000, "slideOffloadDiskPercent": 90,
                                "slideOffloadMinFreeGB": 50, "slideOffloadWhenFull": True})
    check(s["slideDiskPercent"] == 40.5 and s["slideMinFreeGB"] == 20 and
          s["slideOffloadFolder"] == "/Volumes/NAS/ShapeLogic/sliding" and s["slideOffloadDiskGB"] == 1000 and
          s["slideOffloadDiskPercent"] == 90 and s["slideOffloadMinFreeGB"] == 50 and s["slideDiskGB"] == 1.5 and
          s["slideOffloadWhenFull"] is True, f"the storage settings {s}")
    s = e.call("settings.set", {"slideDiskPercent": 0, "slideMinFreeGB": 0, "slideOffloadFolder": "",
                                "slideOffloadDiskGB": 0, "slideOffloadDiskPercent": 0, "slideOffloadMinFreeGB": 0,
                                "slideOffloadWhenFull": False})
    check(s["slideOffloadFolder"] == "" and s["slideDiskPercent"] == 0 and s["slideOffloadWhenFull"] is False,
          f"the storage settings off {s}")
    # with the log on, a file that cannot be opened is told on stderr, one line
    e.fails("document.open", {"path": "/no/such/puzzle.xmpuzzle"}, "io_error")
    e.call("settings.get")
    # stderr is read on a thread of its own: the line may come a little later
    for _ in range(200):
        told = [line for line in e.stderr if line.startswith("shapelogic_engine: ERROR: File Open Failed: ")]
        if told:
            break
        time.sleep(0.01)
    check(len(told) == 1 and "/no/such/puzzle.xmpuzzle" in told[0], f"the log's line {e.stderr}")
    check(any(line.startswith("shapelogic_engine: INFO: Settings Changed: ") for line in e.stderr),
          f"the settings are logged {e.stderr}")
    # the first line says which engine runs, whatever the log setting
    # (cleanup item 2.6): the app's log parses it as an info line
    first = re.match(r"shapelogic_engine: INFO: Engine Started: version (\S+), (release|debug) build, "
                     r"vectors (AVX-512|AVX2|scalar \(no AVX2\)|NEON|scalar), open files (\d+|unlimited|unknown)$",
                     e.stderr[0].rstrip("\n") if e.stderr else "")
    check(first is not None and first.group(1) == hello["version"], f"the engine's first line {e.stderr[:1]}")
    check(any(line.rstrip("\n") == "shapelogic_engine: INFO: Engine Folders: sliding none, Panex none"
              for line in e.stderr), f"the folders are logged {e.stderr}")
    # a folder that is there, and one not made yet
    with tempfile.TemporaryDirectory() as there:
        missing = os.path.join(there, "not-yet")
        e.call("settings.set", {"slideFolder": there, "panexFolder": missing})
        e.call("settings.get")
        want = (f'shapelogic_engine: INFO: Engine Folders: sliding "{there}" (exists, writable), '
                f'Panex "{missing}" (not made yet)')
        for _ in range(200):
            if any(line.rstrip("\n") == want for line in e.stderr):
                break
            time.sleep(0.01)
        check(any(line.rstrip("\n") == want for line in e.stderr), f"the folders' line {e.stderr[-3:]}")
        check(os.listdir(there) == [], "the write probe is removed")
        e.call("settings.set", {"slideFolder": "", "panexFolder": ""})
    # a solve started: the problem by its label, the solver, and the threads
    # automatic stands for
    p, _, _ = domino_box(e, 2, 2, 1)
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "the small box solved")
    e.drain()
    told = [line for line in e.stderr if line.startswith("shapelogic_engine: INFO: Solve Started: P1 of ")]
    check(len(told) == 1 and told[0].rstrip().endswith(
        f"; solver: Fast (Crowell); threads {info['hardwareThreads']} (automatic: every hardware thread)"),
        f"the solve's line {told}")
    e.fails("settings.set", {"threads": 1000}, "invalid_params")
    e.fails("settings.set", {"solver": "fortran"}, "invalid_params")
    e.fails("settings.set", {"slideDiskGB": -1}, "invalid_params")
    e.fails("settings.set", {"panexDiskGB": -1}, "invalid_params")
    # a budget is at most a million GB (base/system.h's gbToBytes)
    e.fails("settings.set", {"slideDiskGB": 2e6}, "invalid_params")
    e.fails("settings.set", {"panexDiskGB": 2e6}, "invalid_params")
    e.fails("settings.set", {"searchMemoryGB": -1}, "invalid_params")
    for key, bad in (("slideDiskPercent", 101), ("slideDiskPercent", -1), ("slideMinFreeGB", -1),
                     ("slideOffloadDiskGB", 2e6), ("slideOffloadDiskPercent", 100.5),
                     ("slideOffloadMinFreeGB", -0.5), ("slideOffloadFolder", 3),
                     ("slideOffloadWhenFull", 1)):
        e.fails("settings.set", {key: bad}, "invalid_params")
    e.fails("settings.set", {"log": 1}, "invalid_params")
    e.fails("settings.set", {"log": True}, "invalid_params")
    e.fails("settings.set", {"log": "verbose"}, "invalid_params")
    check(e.call("settings.set", {"log": "debug"})["log"] == "debug", "the debug log")
    e.call("settings.set", {"slideFolder": folder, "slideDiskGB": 0, "panexFolder": panex,
                            "panexDiskGB": 0, "searchMemoryGB": 0, "log": "off"})

    # the undo depth reaches the document: three steps, two kept
    e.call("document.new", {"grid": "bricks"})
    for name in ("a", "b", "c"):
        e.call("document.setNotes", {"text": name})
    check(len(e.call("edit.history")["undo"]) == 2, "the undo depth")
    e.call("settings.set", {"undoDepth": 25, "solver": "classic"})


# ---- the protocol --------------------------------------------------------------------------

@test
def protocol_errors(e):
    def raw(line, errc, rid=None):
        e.send_raw(line + "\n")
        m = e._next(10)
        check("error" in m and m["error"]["data"]["errc"] == errc, f"{line!r}: {m}")
        check(m["id"] == rid, f"{line!r}: id {m['id']}")

    raw("this is not json", "parse_error")
    raw('[{"jsonrpc":"2.0","id":1,"method":"engine.info"}]', "invalid_request")
    raw('{"id":7,"method":"engine.info"}', "invalid_request", 7)
    raw('{"jsonrpc":"2.0","id":8,"method":"engine.info","extra":1}', "invalid_request", 8)
    raw('{"jsonrpc":"2.0","id":9,"method":"engine.info","params":[1]}', "invalid_params", 9)
    e.fails("no.such.method", {}, "method_not_found")
    e.fails("shape.get", {"shape": "c1"}, "invalid_params")
    e.fails("shape.get", {"shape": "s1", "color": 3}, "invalid_params")
    e.fails("shape.get", {}, "invalid_params")
    e.fails("shape.rename", {"shape": "s1", "name": 5}, "invalid_params")
    e.fails("shape.get", {"shape": "s999"}, "not_found")
    # a notification gets no reply, but does its work
    e.request("document.setNotes", {"text": "by notification"}, notification=True)
    snap = e.call("document.get")
    check(snap["notes"] == "by notification", "the notification ran")
    # string ids are answered with the same id
    e.send_raw('{"jsonrpc":"2.0","id":"abc","method":"settings.get"}\n')
    m = e._next(10)
    check(m["id"] == "abc" and "result" in m, f"a string id: {m}")
    # blank lines are ignored
    e.send_raw("\n   \n")
    e.call("engine.info")
    # params nested 50,000 deep are refused, with the engine alive (finding 2 of the audit)
    raw('{"jsonrpc":"2.0","id":1,"method":"settings.get","params":{"x":' + "[" * 50000 + "]" * 50000 + "}}",
        "invalid_request")
    e.call("engine.info")
    # a line over the limit (64 MiB) is refused once its newline arrives, and the engine goes on
    e.send_raw(b"x" * (64 * 1024 * 1024 + 1) + b"\n")
    m = e._next(120)
    check("error" in m and m["error"]["code"] == -32600 and m["id"] is None, f"a long line: {m}")
    e.call("engine.info")
    # a notification that would produce a frame gets none (nothing would refer to it)
    s1 = e.call("shape.create")["shape"]
    frames = len(e.frames)
    e.request("shape.mesh", {"shape": s1}, notification=True)
    e.call("settings.get")
    check(len(e.frames) == frames, "no frame for a notification")
    for _ in range(50):
        if any("notification" in line for line in e.stderr):
            break
        time.sleep(0.05)
    check(any("shape.mesh" in line and "notification" in line for line in e.stderr),
          f"the refusal is logged: {e.stderr}")


# ---- the document ------------------------------------------------------------------------------

@test
def document_files(e):
    with tempfile.TemporaryDirectory() as tmp:
        # a copy of the fixture: the document remembers the path it was
        # opened from, and a later save without a path goes there
        fixture = pathlib.Path(tmp) / "Bermuda.xmpuzzle"
        shutil.copy(FIXTURES / "Bermuda.xmpuzzle", fixture)
        snap = e.call("document.open", {"path": str(fixture)})
        check(snap["grid"] == "prisms" and len(snap["shapes"]) > 0, "opened")
        # (a BurrTools file: unsaved until a save rewrites it, document_open_report)
        check(snap["origin"] == "burrTools" and snap["dirty"] and not snap["canUndo"],
              "a BurrTools file opens unsaved")
        check(snap["path"] == str(fixture), "its path")
        rev0 = snap["revision"]

        r = e.call("document.setNotes", {"text": "changed notes"})
        check(r["revision"] > rev0, "the revision went up")
        ev = changed_event(e, r["revision"])
        check(ev["what"] == ["notes"], f"the event {ev}")
        check(e.call("document.get")["dirty"], "dirty after an edit")

        path = pathlib.Path(tmp) / "saved.xmpuzzle"
        r = e.call("document.save", {"path": str(path)})
        check(path.exists() and r["path"] == str(path), "saved")
        check(not e.call("document.get")["dirty"], "clean after saving")
        e.call("document.save")  # to the same path again
        # the bytes open as the same puzzle
        data = e.call("document.saveBytes")["data"]
        again = e.call("document.openBytes", {"data": data})
        check(again["path"] is None and again["notes"] == "changed notes", "openBytes")
        check([s["name"] for s in again["shapes"]] == [s["name"] for s in snap["shapes"]], "shapes")
        check(again["revision"] > r["revision"], "revisions go on across documents")
        # plain XML; openBytes takes gzip bytes too, opened as they are
        check(base64.b64decode(data)[:1] == b"<", "plain XML")
        zipped = base64.b64encode(gzip.compress(base64.b64decode(data))).decode()
        unzipped = e.call("document.openBytes", {"data": zipped})
        check(unzipped["notes"] == "changed notes"
              and [s["name"] for s in unzipped["shapes"]] == [s["name"] for s in snap["shapes"]],
              "openBytes of the gzip bytes")
        # (saveBytes's gzip, which the rescue copy took before the engine
        # wrote it, is gone: cleanup item 14.1)
        e.fails("document.saveBytes", {"gzip": True}, "invalid_params")
        # a rescue copy: the bytes standing for a file, with unsaved changes
        rescued = e.call(
            "document.openBytes", {"data": data, "path": str(path), "dirty": True}
        )
        check(rescued["path"] == str(path) and rescued["dirty"], "openBytes with a path, dirty")
        e.call("document.setNotes", {"text": "rescued notes"})
        check(e.call("document.save")["path"] == str(path), "saved to the path given")
        check(not e.call("document.get")["dirty"], "clean after saving the rescue copy")
        e.call("document.setNotes", {"text": "changed notes"})
        e.call("document.save")
        e.fails("document.openBytes", {"data": data, "path": ""}, "invalid_argument")
        reopened = e.call("document.open", {"path": str(path)})
        check(reopened["notes"] == "changed notes", "the saved file")
        # the rescue copy written by the engine (cleanup item 10.11), and
        # reopened as the file it stands for, with unsaved changes
        e.call("document.setNotes", {"text": "copied notes"})
        rev = e.call("document.get")["revision"]
        copy = pathlib.Path(tmp) / "__rescue.xmpuzzle"
        check(e.call("document.saveRescue", {"path": str(copy), "revision": rev})["revision"] == rev,
              "saveRescue: the revision it holds")
        check(copy.read_bytes()[:2] == b"\x1f\x8b", "the copy is gzip")
        check(gzip.decompress(copy.read_bytes()) == base64.b64decode(e.call("document.saveBytes")["data"]),
              "the copy: the file's bytes, compressed")
        check(e.call("document.get")["dirty"], "still dirty after the copy")
        check(not any(n.name.endswith(".tmp") for n in pathlib.Path(tmp).iterdir()),
              "no temporary file left")
        back = e.call("document.open", {"path": str(copy), "as": str(path), "dirty": True})
        check(back["path"] == str(path) and back["dirty"] and back["notes"] == "copied notes",
              "open as the file it stands for, dirty")
        # a revision of the document before: refused, nothing written
        copy.unlink()
        e.fails("document.saveRescue", {"path": str(copy), "revision": rev}, "invalid_state")
        e.fails("document.saveRescue", {"path": str(copy), "revision": back["revision"] + 1},
                "invalid_state")
        check(not copy.exists(), "a refused copy is not written")
        e.fails("document.saveRescue",
                {"path": str(pathlib.Path(tmp) / "no" / "such.xmpuzzle"),
                 "revision": back["revision"]}, "io_error")
        e.call("document.saveRescue", {"path": str(copy), "revision": back["revision"]})
        untitled = e.call("document.open", {"path": str(copy), "as": None})
        check(untitled["path"] is None and not untitled["dirty"], "open as an untitled puzzle")
        check(e.call("document.open", {"path": str(copy)})["path"] == str(copy), "no as: the file")
        e.fails("document.open", {"path": str(copy), "as": ""}, "invalid_params")
        e.fails("document.open", {"path": str(copy), "as": 3}, "invalid_params")

        # a save names the revision of the document it means: one opened
        # since (an open sent while the caller made ready) is not written,
        # over its own file or any (not_found), and nothing is written
        one = e.call("document.open", {"path": str(path)})
        check(e.call("document.save", {"revision": one["revision"]})["path"] == str(path),
              "a save of the document of that revision")
        saved_bytes, fixture_bytes = path.read_bytes(), fixture.read_bytes()
        two = e.call("document.open", {"path": str(fixture)})
        e.fails("document.save", {"revision": one["revision"]}, "not_found")
        e.fails("document.save", {"revision": one["revision"], "path": str(path)}, "not_found")
        e.fails("document.save", {"revision": two["revision"] + 1}, "not_found")
        check(path.read_bytes() == saved_bytes and fixture.read_bytes() == fixture_bytes,
              "a refused save writes nothing")
        check(e.call("document.get")["dirty"], "and the document stays unsaved")
        check(e.call("document.save", {"revision": two["revision"]})["path"] == str(fixture),
              "its own revision saves it")

    e.fails("document.open", {"path": str(FIXTURES / "no such file.xmpuzzle")}, "io_error")
    e.fails("document.open", {"path": str(ROOT / "api" / "types.json")}, "parse_error")


@test
def document_open_report(e):
    # what opening a file found (decision 0062, the FILE-REPAIRS plan's stage
    # B): who wrote it, what opening it repaired, and whether the front end
    # saves it at once; a call for each origin
    release = e.call("engine.hello", {"protocol": 1})["version"]
    fresh = e.call("document.new", {"grid": "bricks"})
    check(fresh["origin"] == "current" and fresh["fileVersion"] is None and fresh["repairs"] == []
          and fresh["saveOnOpen"] is False, f"a new puzzle has no open report: {fresh}")
    e.call("shape.create", {"size": [2, 2, 2]})
    e.call("problem.create")
    saved = base64.b64decode(e.call("document.saveBytes")["data"])

    def versioned(xml, version):
        return re.sub(rb'<puzzle version="[^"]*"', b'<puzzle version="' + version.encode() + b'"', xml, count=1)

    def b64(xml):
        return base64.b64encode(xml).decode()

    def kinds(snap):
        return {r["kind"]: (r["cls"], r["count"]) for r in snap["repairs"]}

    uids = {"problemUids": ("cleanup", 1), "shapeUids": ("cleanup", 1)}
    with tempfile.TemporaryDirectory() as tmp:
        clean = pathlib.Path(tmp) / "clean.xmpuzzle"
        clean.write_bytes(versioned(saved, "1.0.0"))
        bare = pathlib.Path(tmp) / "bare.xmpuzzle"
        bare.write_bytes(without_uids(versioned(saved, "1.0.0")))

        # current: a release no newer than the engine's; nothing to repair
        snap = e.call("document.open", {"path": str(clean)})
        check(snap["origin"] == "current" and snap["fileVersion"] == "1.0.0" and snap["repairs"] == []
              and not snap["saveOnOpen"], f"a clean file: {snap}")
        # without its uids: cleanups only, so saved at once
        snap = e.call("document.open", {"path": str(bare)})
        check(kinds(snap) == uids, f"the uids given: {snap['repairs']}")
        check([r["text"] for r in snap["repairs"]] == ["1 problem given a uid", "1 shape given a uid"],
              f"the words: {snap['repairs']}")
        check(snap["saveOnOpen"] and not snap["dirty"], f"saved on open, not dirty: {snap}")
        got = e.call("document.get")
        check(got["saveOnOpen"] and got["repairs"] == snap["repairs"], "the snapshot says the same")
        e.call("document.save")
        got = e.call("document.get")
        check(not got["saveOnOpen"] and got["repairs"] == snap["repairs"],
              "after a save: nothing to save, the report kept")
        check(e.call("document.open", {"path": str(bare)})["repairs"] == [], "the saved file needs nothing")

        # a document that is not the file's own is never saved on open
        bare.write_bytes(without_uids(versioned(saved, "1.0.0")))
        for params in ({"as": str(clean)}, {"as": None}, {"dirty": True}):
            snap = e.call("document.open", {"path": str(bare), **params})
            check(kinds(snap) == uids and not snap["saveOnOpen"], f"not the file's own {params}: {snap}")
        check(e.call("document.open", {"path": str(bare), "as": str(bare)})["saveOnOpen"], "as itself")
        data = b64(bare.read_bytes())
        check(not e.call("document.openBytes", {"data": data})["saveOnOpen"], "bytes without a path")
        check(e.call("document.openBytes", {"data": data, "path": str(bare)})["saveOnOpen"], "bytes with a path")

        # olderShapeLogic: the format's mark alone, with what only ShapeLogic
        # writes (the problem's uid); without the shape's uid (v2.3 wrote
        # none), a cleanup saved at once
        older = versioned(saved, "2")
        snap = e.call("document.openBytes", {"data": b64(older), "path": str(clean)})
        check(snap["origin"] == "olderShapeLogic" and snap["fileVersion"] == "2" and snap["repairs"] == []
              and not snap["saveOnOpen"], f"an older ShapeLogic's file: {snap}")
        older = re.sub(rb'(<voxel [^>]*?) uid="[0-9a-f]{16}"', rb"\1", older)
        snap = e.call("document.openBytes", {"data": b64(older), "path": str(clean)})
        check(snap["origin"] == "olderShapeLogic" and kinds(snap) == {"shapeUids": ("cleanup", 1)}
              and snap["saveOnOpen"], f"an older ShapeLogic's file without its shape's uid: {snap}")

        # newer: a later release (none is later for a build without one),
        # never saved on open
        snap = e.call("document.openBytes", {"data": b64(without_uids(versioned(saved, "9.0.0"))),
                                             "path": str(clean)})
        newer = release != "0.0.0"
        check(snap["origin"] == ("newer" if newer else "current") and snap["fileVersion"] == "9.0.0"
              and kinds(snap) == uids and snap["saveOnOpen"] is not newer, f"a newer file: {snap}")

        # a loss: data this version does not know, not saved on open
        unknown = versioned(saved, "1.0.0").replace(b"<colors/>", b"<colors><tint/></colors>", 1)
        snap = e.call("document.openBytes", {"data": b64(unknown), "path": str(clean)})
        check(kinds(snap) == {"unknownDropped": ("loss", 1)} and not snap["saveOnOpen"], f"a loss: {snap}")
        check(snap["repairs"][0]["text"].endswith("(Save removes it from the file)"), f"its words: {snap}")

        # The unsaved mark (stage C): a loss leaves the document dirty from
        # the open on, and document.changes lists it (kind opened, by the
        # repair's words) until a save; no undo clears it.
        def opened_entries():
            return [(c["severity"], c["subject"], c["text"])
                    for c in e.call("document.changes")["entries"] if c["kind"] == "opened"]

        lossy = pathlib.Path(tmp) / "lossy.xmpuzzle"
        lossy.write_bytes(unknown)
        snap = e.call("document.open", {"path": str(lossy)})
        told = [("removed", "File", snap["repairs"][0]["text"])]
        check(snap["dirty"] and not snap["canUndo"], f"a loss: dirty at once: {snap}")
        changes = e.call("document.changes")
        check(changes["dirty"] and not changes["sameAsSaved"] and changes["origin"] == "opened"
              and opened_entries() == told and len(changes["entries"]) == 1, f"and listed: {changes}")
        e.call("document.setNotes", {"text": "edited"})
        e.call("edit.undo")
        check(e.call("document.get")["dirty"] and opened_entries() == told, "an undo does not clear it")
        # a rescue copy carries it in its base; without the base the copy is
        # unsaved all the same
        rev = e.call("document.get")["revision"]
        copy = pathlib.Path(tmp) / "__rescue.xmpuzzle"
        base = e.call("document.saveRescue", {"path": str(copy), "revision": rev})["base"]
        back = e.call("document.open", {"path": str(copy), "as": str(lossy), "dirty": True, "base": base})
        check(back["dirty"] and opened_entries() == told, "a rescue copy keeps it")
        check(e.call("document.changes")["origin"] == "rescued", "by the base it carried")
        check(e.call("document.open", {"path": str(copy), "as": str(lossy), "dirty": True})["dirty"]
              and opened_entries() == [], "without its base: unsaved, the loss not known")
        # a save clears both, and the file it wrote opens clean
        e.call("document.open", {"path": str(lossy)})
        e.call("document.save")
        check(not e.call("document.get")["dirty"] and e.call("document.changes")["entries"] == [],
              "a save clears the mark and the list")
        snap = e.call("document.open", {"path": str(lossy)})
        check(not snap["dirty"] and snap["repairs"] == [], f"the saved file opens clean: {snap}")
        # a document that stands for no file is not unsaved by it; one that
        # stands for another file is
        snap = e.call("document.openBytes", {"data": b64(unknown)})
        check(not snap["dirty"] and kinds(snap) == {"unknownDropped": ("loss", 1)}
              and e.call("document.changes")["entries"] == [], f"bytes without a path: {snap}")
        lossy.write_bytes(unknown)
        snap = e.call("document.open", {"path": str(lossy), "as": None})
        check(not snap["dirty"] and e.call("document.changes")["entries"] == [], f"as none: {snap}")
        snap = e.call("document.open", {"path": str(lossy), "as": str(clean)})
        check(snap["dirty"] and opened_entries() == told, f"as another file: {snap}")
        # cleanups alone leave no mark
        bare.write_bytes(without_uids(versioned(saved, "1.0.0")))
        snap = e.call("document.open", {"path": str(bare)})
        check(not snap["dirty"] and e.call("document.changes")["entries"] == [], f"cleanups: {snap}")

        # burrTools: no release and no mark; a conversion (cell colors made
        # start marks), never saved on open
        fixture = FIXTURES / "sliding" / "slide_variable_crossed.xmpuzzle"
        snap = e.call("document.openBytes", {"data": b64(fixture.read_bytes()), "path": str(clean)})
        check(snap["origin"] == "burrTools" and snap["fileVersion"] == "2" and not snap["saveOnOpen"],
              f"a BurrTools file: {snap}")
        check(kinds(snap).get("slideColorStarts") == ("conversion", 1), f"its conversion: {snap['repairs']}")
        # unsaved at once: a save rewrites the file in ShapeLogic's format
        # (the list says so, and tells the conversion)
        burr = [("edit", "File", "From BurrTools (or ShapeLogic before 2.1): Save rewrites the file "
                 "in ShapeLogic’s format")]
        conversion = [("edit", "File", r["text"]) for r in snap["repairs"] if r["cls"] == "conversion"]
        check(snap["dirty"] and opened_entries() == burr + conversion,
              f"a BurrTools file is unsaved and listed: {e.call('document.changes')}")
        check(not e.call("document.openBytes", {"data": b64(fixture.read_bytes())})["dirty"],
              "but not as bytes that stand for no file (an example)")
        plain = pathlib.Path(tmp) / "plain.xmpuzzle"
        shutil.copy(FIXTURES / "PelikanBurr.xmpuzzle", plain)
        snap = e.call("document.open", {"path": str(plain)})
        check(snap["origin"] == "burrTools" and snap["dirty"] and opened_entries() == burr,
              f"a BurrTools file by its path: {snap['repairs']}")
        e.call("document.save")
        check(not e.call("document.get")["dirty"] and opened_entries() == [], "saved: clean")
        snap = e.call("document.open", {"path": str(plain)})
        check(snap["origin"] != "burrTools" and not snap["dirty"], f"and ShapeLogic's from then on: {snap}")

        # a tilted tray a shape does not fit: the notice as before, and the loss
        tray = b'<tray size="4" over="1" down="0" allowance="0" placement="best" shiftX="0" shiftY="0"/>'
        thick = (b'<?xml version="1.0"?>\n<puzzle version="1.0.0"><gridType type="0"/>' + tray
                 + b'<colors/><shapes><voxel x="1" y="1" z="1" type="0">#</voxel>'
                 b'<voxel x="1" y="1" z="2" type="0">##</voxel></shapes><problems/><comment/></puzzle>')
        snap = e.call("document.openBytes", {"data": b64(thick), "path": str(clean)})
        check(snap["tray"] is None and "tilted tray" in snap.get("notice", ""), f"the notice: {snap}")
        check(kinds(snap) == {"shapeUids": ("cleanup", 2), "trayDropped": ("loss", 1)}
              and not snap["saveOnOpen"], f"the tray dropped: {snap['repairs']}")
        # the base is the file's, tray and all: the list tells the tray twice,
        # why it went and that it is gone
        lines = [f'{c["subject"]}: {c["text"]}' for c in e.call("document.changes")["entries"]]
        check(snap["dirty"] and lines == [
            "File: Opened without its tray: a shape does not fit it (Save removes the tray from the file)",
            "Tray: removed"], f"the tray dropped is unsaved and listed: {lines}")
        check("notice" not in e.call("document.get"), "the notice only in the open's reply")


@test
def document_first_save(e):
    # what the first save over a file asks before it writes (the
    # FILE-REPAIRS audit's findings 5 and 6): held by the engine, in every
    # snapshot; kept by a grid conversion and a rescue copy, cleared by a
    # save and by a document that stands for no file
    release = e.call("engine.hello", {"protocol": 1})["version"]
    check(e.call("document.new", {"grid": "bricks"})["firstSave"] is None, "a new puzzle asks nothing")
    with tempfile.TemporaryDirectory() as tmp:
        burr = pathlib.Path(tmp) / "burr.xmpuzzle"
        shutil.copy(FIXTURES / "PelikanBurr.xmpuzzle", burr)
        snap = e.call("document.open", {"path": str(burr)})
        check(snap["origin"] == "burrTools" and snap["firstSave"] == "burrTools", f"a BurrTools file: {snap}")
        check(e.call("document.get")["firstSave"] == "burrTools", "in every snapshot")
        check(e.call("document.open", {"path": str(burr), "as": None})["firstSave"] is None,
              "a document that stands for no file asks nothing")
        check(e.call("document.open", {"path": str(burr), "as": str(burr) + ".other"})["firstSave"]
              == "burrTools", "one that stands for another file (Restore) asks")

        # kept by a grid conversion, whose Save writes over the file it was read from
        e.call("document.open", {"path": str(burr)})
        conv = e.call("document.convertGrid", {"grid": "rhombic"})
        check(conv["origin"] == "current" and conv["path"] == str(burr) and conv["firstSave"] == "burrTools",
              f"a conversion keeps it: {conv}")

        # a rescue copy carries it: in its base, and in the reply for its
        # record, which document.open takes back when there is no base
        copy = pathlib.Path(tmp) / "__rescue.xmpuzzle"
        written = e.call("document.saveRescue", {"path": str(copy), "revision": conv["revision"]})
        check(written["firstSave"] == "burrTools" and written["base"], f"the copy's reply: {written['firstSave']}")
        back = e.call("document.open", {"path": str(copy), "as": str(burr), "dirty": True,
                                        "base": written["base"]})
        check(back["origin"] == "current" and back["firstSave"] == "burrTools", "by its base")
        back = e.call("document.open", {"path": str(copy), "as": str(burr), "dirty": True})
        check(back["firstSave"] is None, "neither base nor record: not known")
        back = e.call("document.open", {"path": str(copy), "as": str(burr), "dirty": True,
                                        "firstSave": "burrTools"})
        check(back["firstSave"] == "burrTools", "by its record")
        data = base64.b64encode(copy.read_bytes()).decode()
        check(e.call("document.openBytes", {"data": data, "path": str(burr), "dirty": True,
                                            "firstSave": "newer"})["firstSave"] == "newer",
              "openBytes takes it too")
        e.fails("document.open", {"path": str(copy), "firstSave": "burrTools"}, "invalid_params")
        e.fails("document.open", {"path": str(copy), "dirty": True, "firstSave": "none"}, "invalid_params")
        e.fails("document.openBytes", {"data": data, "firstSave": "newer"}, "invalid_params")

        # a base past its longest (a shape's name of 1 MiB) is none: the reply
        # still carries the question
        big = pathlib.Path(tmp) / "big.xmpuzzle"
        big.write_text('<?xml version="1.0"?>\n<puzzle version="2"><gridType type="0"/><colors/><shapes>'
                       '<voxel x="1" y="1" z="1" type="0" name="' + "x" * (1 << 20) + '">#</voxel>'
                       '</shapes><problems/><comment/></puzzle>')
        snap = e.call("document.open", {"path": str(big)})
        written = e.call("document.saveRescue", {"path": str(copy), "revision": snap["revision"]})
        check(written["base"] == "" and written["firstSave"] == "burrTools",
              f"no base, the question kept: {written['firstSave']}")

        # a newer version's file asks, and so does its rescue copy (a build
        # without a release tells no file newer)
        newer = pathlib.Path(tmp) / "newer.xmpuzzle"
        newer.write_text('<?xml version="1.0"?>\n<puzzle version="9.0.0"><gridType type="0"/><colors/>'
                         '<shapes/><problems/><comment/></puzzle>')
        snap = e.call("document.open", {"path": str(newer)})
        want = "newer" if release != "0.0.0" else None
        check(snap["firstSave"] == want, f"a newer file: {snap['firstSave']}")
        written = e.call("document.saveRescue", {"path": str(copy), "revision": snap["revision"]})
        check(written["firstSave"] == want, "its copy's reply")
        back = e.call("document.open", {"path": str(copy), "as": str(newer), "dirty": True,
                                        "base": written["base"]})
        check(back["firstSave"] == want, f"its copy reopened: {back['firstSave']}")

        # a save clears it, and the file it wrote asks nothing
        e.call("document.open", {"path": str(burr)})
        e.call("document.save")
        check(e.call("document.get")["firstSave"] is None, "saved: nothing to ask")
        check(e.call("document.open", {"path": str(burr)})["firstSave"] is None, "nor its file")


@test
def document_play_states(e):
    # the Play tab's games, held beside the document (document.setPlayState),
    # written into the files it writes and given back as they were saved
    snap = e.call("document.new", {"grid": "sliding"})
    check(e.call("document.playStates") == {"play": []}, "a new puzzle has no game")
    check(snap["playUnsaved"] is False, "a new puzzle: no game unsaved")
    e.call("problem.create")
    e.call("problem.create")
    snap = e.call("document.get")
    p1, p2 = (p["id"] for p in snap["problems"])
    rev = snap["revision"]
    game = {"text": '{"format":"shapelogic-moves","text":"<&>"}', "moves": 34, "at": 20}
    # a game sent: no revision, no edit, unsaved beside dirty
    check(e.call("document.setPlayState", {"problem": p2, "revision": rev, "game": game}) == {"unsaved": True},
          "a game sent answers unsaved")
    after = e.call("document.get")
    check(after["revision"] == rev and after["playUnsaved"] and after["canUndo"] == snap["canUndo"]
          and after["dirty"] == snap["dirty"], "a game sent moves neither the revision, the undo nor dirty")
    check(e.call("document.playStates") == {"play": [{"problem": p2, **game, "saved": False}]},
          "the live game, not saved")
    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp) / "played.xmpuzzle"
        # the rescue copy holds the game, which a reopened copy gives back unsaved
        copy = pathlib.Path(tmp) / "__rescue.xmpuzzle"
        e.call("document.saveRescue", {"path": str(copy), "revision": rev})
        check(b'<play moves="34" at="20">' in gzip.decompress(copy.read_bytes()), "the copy holds the game")
        reopened = e.call("document.open", {"path": str(copy), "as": None, "dirty": True})
        q2 = reopened["problems"][1]["id"]
        check(reopened["playUnsaved"], "a reopened copy's games are unsaved")
        check(e.call("document.playStates") == {"play": [{"problem": q2, **game, "saved": False}]},
              "the copy's game with its counts")
        # a game sent with the revision of the document before: refused
        e.fails("document.setPlayState", {"problem": q2, "revision": rev, "game": None}, "invalid_state")
        e.fails("document.setPlayState", {"problem": q2, "revision": reopened["revision"] + 1, "game": None},
                "invalid_state")
        rev = reopened["revision"]
        # saved: the live games are the file's
        e.call("document.save", {"path": str(path)})
        check(not e.call("document.get")["playUnsaved"], "a save takes the games as the file's")
        check(e.call("document.playStates") == {"play": [{"problem": q2, **game, "saved": True}]},
              "the game saved")
        e.fails("document.save", {"play": []}, "invalid_params")
        e.fails("document.saveBytes", {"play": []}, "invalid_params")
        # the move shown alone is no unsaved change; none (Start Over) is
        rev = e.call("document.get")["revision"]
        shown = {**game, "at": 3}
        check(e.call("document.setPlayState", {"problem": q2, "revision": rev, "game": shown}) == {"unsaved": False},
              "the move shown alone")
        check(e.call("document.setPlayState", {"problem": q2, "revision": rev, "game": None}) == {"unsaved": True},
              "the file's game set aside")
        check(b"<play" not in base64.b64decode(e.call("document.saveBytes")["data"]), "saveBytes: no game")
        reread = e.call("document.open", {"path": str(path)})
        r1, r2 = (p["id"] for p in reread["problems"])
        check(e.call("document.playStates") == {"play": [{"problem": r2, **game, "saved": True}]},
              "the game read back")
        rev = reread["revision"]
        e.fails("document.setPlayState", {"problem": "p999", "revision": rev, "game": game}, "not_found")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev, "game": {**game, "text": "a\x01b"}},
                "invalid_argument")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev, "game": {**game, "at": 35}},
                "invalid_argument")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev, "game": {**game, "text": ""}},
                "invalid_params")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev, "game": {"text": "x"}}, "invalid_params")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev, "game": {**game, "extra": 1}},
                "invalid_params")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev}, "invalid_params")
        e.fails("document.setPlayState", {"problem": r1, "revision": rev, "game": "x"}, "invalid_params")
        check(e.call("document.playStates") == {"play": [{"problem": r2, **game, "saved": True}]},
              "a refused game sets nothing")
    e.fails("document.openBytes", {"data": "%%%"}, "invalid_argument")
    e.fails("document.openBytes", {"data": base64.b64encode(b"<puzzle").decode()}, "parse_error")
    e.call("document.new", {"grid": "bricks"})
    e.fails("document.save", {}, "invalid_argument")  # no path yet
    e.fails("document.new", {"grid": "hexagons"}, "invalid_params")
    # names and notes: what the file cannot hold is refused
    s1 = e.call("shape.create")["shape"]
    e.fails("shape.rename", {"shape": s1, "name": "line\nbreak"}, "invalid_argument")
    e.fails("shape.rename", {"shape": s1, "name": "a\x00b"}, "invalid_argument")
    e.fails("document.setNotes", {"text": "\x01"}, "invalid_argument")
    e.call("shape.rename", {"shape": s1, "name": "tab\there"})
    e.call("document.setNotes", {"text": "two\nlines"})


@test
def document_changes(e):
    # what changed since the save (document.changes): a query, worked out
    # by comparing the document with its saved state
    snap = e.call("document.new", {"grid": "bricks"})
    none = {"revision": snap["revision"], "dirty": False, "sameAsSaved": False, "origin": "new",
            "entries": [], "more": 0, "moreLost": 0}
    check(e.call("document.changes") == none, "a new puzzle: nothing")
    s1 = e.call("shape.create", {"size": [2, 2, 2]})["shape"]
    listed = e.call("document.changes")
    check(listed["dirty"] and listed["entries"] == [
        {"kind": "shapeAdded", "severity": "edit", "subject": "Shape S1", "text": "added", "shape": s1}],
        f"a shape added {listed}")
    check(listed["revision"] == e.call("document.get")["revision"], "the answer's revision is the document's")
    e.call("edit.undo")
    after = e.call("document.changes")
    check(not after["dirty"] and after["entries"] == [], f"undone: nothing {after}")
    check(e.call("document.changes", {"limit": 0}) == after, "limit 0")
    e.fails("document.changes", {"limit": 1001}, "invalid_params")
    e.fails("document.changes", {"limit": -1}, "invalid_params")
    e.fails("document.changes", {"what": 1}, "invalid_params")

    # a game sent: no revision, the game's line with its count
    e.call("document.new", {"grid": "sliding"})
    p = e.call("problem.create")["problem"]
    rev = e.call("document.get")["revision"]
    e.call("document.setPlayState", {"problem": p, "revision": rev,
                                     "game": {"text": "moves", "moves": 34, "at": 34}})
    listed = e.call("document.changes")
    game = [x for x in listed["entries"] if x["kind"] == "game"]
    check(listed["revision"] == rev and game == [
        {"kind": "game", "severity": "lost", "subject": "Problem P1",
         "text": "game played by hand, 34 moves, not saved", "problem": p, "moves": 34}],
        f"a game sent {listed}")
    check(e.call("document.changes", {"limit": 1})["more"] == len(listed["entries"]) - 1, "the rest counted")

    p, box, d = domino_box(e, 2, 4, 5)
    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp) / "box.xmpuzzle"
        e.call("document.save", {"path": str(path)})
        check(e.call("document.changes")["entries"] == [], "saved: nothing")
        # solutions found while a solve runs, with no revision
        start = len(e.events)
        rev = e.call("solve.start", {"problem": p, "options": {"disassemble": True, "threads": 1}})["revision"]
        e.wait_event("solve.solutionsAdded", lambda q: q["problem"] == p and q["saved"] > 0, start=start)
        listed = e.call("document.changes")
        kinds = [(x["kind"], x["severity"], x.get("problem")) for x in listed["entries"]]
        check(listed["revision"] == rev and ("solutions", "lost", p) in kinds, f"while solving {listed}")
        e.call("solve.pause", {"problem": p})
        check(wait_state(e, p, ("paused", "finished"), start) in ("paused", "finished"), "paused")
        # an edit beside it
        e.call("shape.rename", {"shape": d, "name": "Domino"})
        before = e.call("document.changes")
        check(len(before["entries"]) >= 2 and before["moreLost"] == 0, f"before the copy {before}")

        # the rescue copy's base, given back with the copy: the same list
        copy = pathlib.Path(tmp) / "__rescue.xmpuzzle"
        written = e.call("document.saveRescue", {"path": str(copy), "revision": before["revision"]})
        check(isinstance(written["base"], str) and written["base"], "saveRescue: a base")
        e.fails("document.open", {"path": str(copy), "as": str(path), "base": written["base"]}, "invalid_params")
        e.fails("document.open", {"path": str(copy), "as": str(path), "dirty": False, "base": written["base"]},
                "invalid_params")
        e.call("document.open", {"path": str(copy), "as": str(path), "dirty": True, "base": written["base"]})
        back = e.call("document.changes")
        q = e.call("document.get")["problems"][0]["id"]
        d2 = e.call("document.get")["shapes"][1]["id"]
        rekeyed = [{**x, **({"problem": q} if "problem" in x else {}), **({"shape": d2} if "shape" in x else {})}
                   for x in before["entries"]]
        check(back["origin"] == "rescued" and back["dirty"] and back["entries"] == rekeyed,
              f"the list after the copy reopened {back} against {before}")
        data = base64.b64encode(copy.read_bytes()).decode()
        e.fails("document.openBytes", {"data": data, "base": written["base"]}, "invalid_params")
        e.call("document.openBytes", {"data": data, "path": str(path), "dirty": True, "base": written["base"]})
        check(e.call("document.changes")["entries"] == back["entries"], "openBytes with the base")
        # a base that does not fit the copy, or none: not known, no error
        unknown = {"kind": "other", "severity": "lost"}
        for given in ({"base": "shapelogic-change-base 99"}, {"base": ""}, {}):
            e.call("document.open", {"path": str(copy), "dirty": True, **given})
            listed = e.call("document.changes")
            check(listed["origin"] == "rescuedUnknown" and len(listed["entries"]) == 1
                  and listed["entries"][0].items() >= unknown.items(), f"{given}: not known {listed}")
        # whose copy carries no base
        rev = e.call("document.get")["revision"]
        check(e.call("document.saveRescue", {"path": str(copy), "revision": rev})["base"] == "",
              "a copy of a document whose changes are not known: no base")


@test
def undo_redo_and_groups(e):
    e.call("document.new", {"grid": "bricks"})
    s1 = e.call("shape.create", {"size": [3, 3, 3]})["shape"]
    e.fails("edit.end", {}, "invalid_state")
    e.call("edit.begin", {"label": "Drag"})
    e.fails("edit.begin", {}, "invalid_state")
    for c in ([0, 0, 0], [1, 0, 0], [2, 0, 0]):
        r = e.call("shape.setCells", {"shape": s1, "tool": "fixed", "cells": [c]})
        check(r["changed"] == 1, "a cell set")
    e.fails("edit.undo", {}, "invalid_state")  # inside a group
    e.call("edit.end")
    h = e.call("edit.history")
    check(h["undo"] == ["New shape", "Drag"] and h["redo"] == [], f"history {h}")
    check(len(e.call("shape.get", {"shape": s1})["cells"]) == 3, "three cells")
    r = e.call("edit.undo")
    ev = changed_event(e, r["revision"])
    check("shapes" in ev["what"] and ev["shapes"] == [], f"undo's event {ev}")
    check(len(e.call("shape.get", {"shape": s1})["cells"]) == 0, "undone in one step")
    check(e.call("edit.history")["redo"] == ["Drag"], "redo")
    e.call("edit.redo")
    check(len(e.call("shape.get", {"shape": s1})["cells"]) == 3, "redone")
    e.call("edit.undo")
    e.call("edit.undo")
    e.fails("edit.undo", {}, "invalid_state")  # nothing left
    check(e.call("document.get")["shapes"] == [], "back to empty")
    e.call("edit.redo")
    e.fails("shape.get", {"shape": "s999"}, "not_found")
    # an empty group leaves no step
    e.call("edit.begin")
    e.call("edit.end")
    check(len(e.call("edit.history")["undo"]) == 1, "an empty group")


@test
def shape_edits_tell_dropped_results(e):
    """An edit of a shape that throws a problem's solutions away says so
    (document.changed's dropped), once a step: a group's with edit.end."""
    p, box, d = domino_box(e, 2, 2, 2)
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True, "threads": 1}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    e.drain()
    saved = e.call("problem.get", {"problem": p})["saved"]
    check(saved > 0, f"solutions saved {saved}")
    told = [{"problem": p, "solutions": saved, "paused": False, "ms": 0, "depth": 0}]
    r = e.call("shape.setCells", {"shape": d, "tool": "variable", "cells": [[0, 0, 0]]})
    ch = changed_event(e, r["revision"])
    check(ch.get("dropped") == told and "solutions" in ch["what"], f"the edit's event {ch}")
    r = e.call("edit.undo")
    ch = changed_event(e, r["revision"])
    check("dropped" not in ch, f"undo's event {ch}")
    check(e.call("problem.get", {"problem": p})["saved"] == saved, "undo gave them back")
    # a group: the commands inside tell nothing, edit.end tells it
    e.call("edit.begin", {"label": "Draw"})
    for c in ([0, 0, 0], [1, 0, 0]):
        r = e.call("shape.setCells", {"shape": d, "tool": "variable", "cells": [c]})
        ch = changed_event(e, r["revision"])
        check("dropped" not in ch, f"an edit inside the group {ch}")
    r = e.call("edit.end")
    ch = changed_event(e, r["revision"])
    check(ch.get("dropped") == told, f"edit.end's event {ch}")
    # nothing left to drop: a later edit tells nothing
    r = e.call("shape.setCells", {"shape": d, "tool": "fixed", "cells": [[0, 0, 0]]})
    check("dropped" not in changed_event(e, r["revision"]), "nothing left")
    # a shape no problem uses tells nothing either
    spare = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    r = e.call("shape.setCells", {"shape": spare, "tool": "fixed", "cells": [[0, 0, 0]]})
    check("dropped" not in changed_event(e, r["revision"]), "a spare shape")


# ---- shapes ------------------------------------------------------------------------------------

@test
def shapes(e):
    e.call("document.new", {"grid": "bricks"})
    a = e.call("shape.create")
    snap = e.call("document.get")
    check(snap["shapes"][0]["size"] == [4, 4, 4] and snap["shapes"][0]["label"] == "S1", "default size")
    s1 = a["shape"]
    ev = changed_event(e, a["revision"])
    check(ev["what"] == ["shapes"] and ev["shapes"] == [s1], f"create's event {ev}")

    r = e.call("shape.setCells", {"shape": s1, "tool": "fixed", "cells": [[0, 0, 0], [9, 9, 9], [-5, 0, 0]]})
    check(r["changed"] == 1, "cells outside are left out")
    r = e.call("shape.setCells", {"shape": s1, "tool": "variable", "mirror": ["x"], "cells": [[0, 1, 0]]})
    check(r["changed"] == 2, "mirrored")
    r = e.call("shape.setCells", {"shape": s1, "tool": "fixed", "span": ["z"], "cells": [[3, 3, 0]]})
    check(r["changed"] == 4, "a span")
    r = e.call("shape.setCells", {"shape": s1, "tool": "fixed", "cells": [[0, 0, 0]]})
    check(r["changed"] == 0, "nothing to change")
    got = e.call("shape.get", {"shape": s1})
    check(len(got["cells"]) == 7, f"cells {got['cells']}")
    check({tuple(c["at"]) for c in got["cells"] if c["state"] == "variable"} == {(0, 1, 0), (3, 1, 0)}, "variable cells")
    layer = e.call("shape.get", {"shape": s1, "layer": 2})
    check([c["at"] for c in layer["cells"]] == [[3, 3, 2]], "one layer")
    e.fails("shape.setCells", {"shape": s1, "tool": "fixed", "mirror": ["w"], "cells": []}, "invalid_params")
    e.fails("shape.setCells", {"shape": s1, "tool": "fixed", "cells": [[1, 2]]}, "invalid_params")
    e.fails("shape.setCells", {"shape": s1, "tool": "glue", "cells": []}, "invalid_params")

    r = e.call("shape.setBox", {"shape": s1, "tool": "fixed", "from": [0, 0, 1], "to": [3, 3, 1]})
    check(r["changed"] == 15, f"box fill {r}")
    r = e.call("shape.setBox", {"shape": s1, "tool": "erase", "from": [9, 9, 1], "to": [0, 0, 1]})
    check(r["changed"] == 16, f"box clear {r}")

    # colors
    c1 = e.call("color.add", {"rgb": "#FF0000"})["color"]
    check(e.call("color.list")["colors"] == [{"id": c1, "label": "C1", "rgb": "#ff0000"}], "color list")
    r = e.call("shape.setCells", {"shape": s1, "tool": "paint", "color": c1, "cells": [[0, 0, 0], [1, 1, 1]]})
    check(r["changed"] == 1, "paint changes only non-empty cells")
    painted = [c for c in e.call("shape.get", {"shape": s1})["cells"] if c.get("color")]
    check([(c["at"], c["color"]) for c in painted] == [([0, 0, 0], c1)], "the painted cell")
    e.call("color.edit", {"color": c1, "rgb": "#00ff00"})
    check(e.call("color.list")["colors"][0]["rgb"] == "#00ff00", "color edited")
    e.fails("color.add", {"rgb": "red"}, "invalid_params")
    e.fails("color.edit", {"color": "c999", "rgb": "#000000"}, "not_found")
    e.call("color.delete", {"color": c1})
    check(not any(c.get("color") for c in e.call("shape.get", {"shape": s1})["cells"]), "color deleted")

    # the list
    s2 = e.call("shape.duplicate", {"shape": s1})["shape"]
    e.call("shape.rename", {"shape": s2, "name": "copy"})
    e.call("shape.setWeight", {"shape": s2, "weight": 3})
    e.call("shape.setColor", {"shape": s2, "rgb": "#123456"})
    e.call("shape.move", {"shape": s2, "toIndex": 0})
    first = e.call("shape.list")["shapes"][0]
    check(first["id"] == s2 and first["label"] == "S1" and first["name"] == "copy"
          and first["weight"] == 3 and first["color"] == "#123456", f"the moved copy {first}")
    e.call("shape.setColor", {"shape": s2, "rgb": None})
    check(e.call("shape.list")["shapes"][0]["color"] is None, "default color")
    e.fails("shape.move", {"shape": s2, "toIndex": 5}, "invalid_argument")
    e.call("shape.delete", {"shape": s2})
    check([s["id"] for s in e.call("shape.list")["shapes"]] == [s1], "deleted")

    # size
    e.call("shape.resize", {"shape": s1, "size": [5, 4, 4]})
    check(e.call("shape.list")["shapes"][0]["size"] == [5, 4, 4], "resized")
    e.fails("shape.resize", {"shape": s1, "size": [0, 4, 4]}, "invalid_params")
    s3 = e.call("shape.create", {"size": [2, 2, 2]})["shape"]
    e.call("shape.resize", {"shape": s1, "size": [6, 4, 4], "toAll": True})
    sizes = {s["id"]: s["size"] for s in e.call("shape.list")["shapes"]}
    check(sizes[s3] == [3, 2, 2], f"apply to all grows the others {sizes}")


@test
def shape_tasks_and_views(e):
    default = {g["grid"]: g["defaultSize"] for g in e.call("engine.info")["grids"]}
    for grid in ("bricks", "prisms", "spheres", "rhombic", "tetraOcta", "hexagonal", "cairo"):
        e.call("document.new", {"grid": grid})
        tasks = e.call("shape.taskSet")["tasks"]
        check(tasks, f"{grid}: tasks")
        # room for a nudge (rhombic ones move by a block of 5 cells)
        s1 = e.call("shape.create", {"size": [2 * default[grid]] * 3})["shape"]
        size = e.call("shape.list")["shapes"][0]["size"]
        # one cell somewhere on the edge of the grid
        geo = e.call("grid.geometry", {"size": size, "layer": 0})
        check(geo["cells"], f"{grid}: a layer has cells")
        corner = geo["cells"][0]["at"]
        check(e.call("shape.setCells", {"shape": s1, "tool": "fixed", "cells": [corner]})["changed"] == 1,
              f"{grid}: a cell")
        nudges = [t["task"] for t in tasks if t["group"] == "Nudge"]
        results = []
        for t in nudges:
            try:
                results.append(e.call("shape.task", {"shape": s1, "task": t})["changed"])
                e.call("edit.undo")
            except Exception as x:  # noqa: BLE001
                check(getattr(x, "errc", None) == "invalid_argument", f"{grid} {t}: {x}")
                results.append("refused")
        check("refused" in results and True in results, f"{grid}: nudges {results}")
        before = e.call("shape.mesh", {"shape": s1})
        preview_ok = 0
        for t in nudges:
            try:
                pv = e.call("shape.taskPreview", {"shape": s1, "task": t})
                check(pv["triangles"] > 0, f"{grid} {t}: the preview has faces")
                preview_ok += 1
            except Exception as x:  # noqa: BLE001
                check(getattr(x, "errc", None) == "invalid_argument", f"{grid} {t} preview: {x}")
        check(preview_ok > 0, f"{grid}: no nudge previewed")
        check(e.call("shape.mesh", {"shape": s1})["vertices"] == before["vertices"], f"{grid}: a preview changed the shape")
        mesh = e.call("shape.mesh", {"shape": s1})
        f = e.frame(mesh["frame"])
        indices = f.array("indices")
        check(len(indices) == 3 * mesh["triangles"] and mesh["triangles"] > 0, f"{grid}: triangles")
        check(max(indices) < mesh["vertices"], f"{grid}: indices")
        check(len(f.array("positions")) == 3 * mesh["vertices"], f"{grid}: positions")
        check(len(f.array("voxel")) == mesh["triangles"], f"{grid}: per triangle")
        flat = e.call("shape.mesh", {"shape": s1, "style": "flat"})
        check(len(e.frame(flat["frame"]).array("edgeLines")) > 0, f"{grid}: edge lines")
        e.call("shape.mesh", {"shape": s1, "style": "wireframe"})
        stl = e.call("shape.mesh", {"shape": s1, "style": "stl"})
        check(stl["triangles"] > 0 and not e.frame(stl["frame"]).array("edgeLines"), f"{grid}: the STL style")
        info = e.call("shape.info", {"shape": s1})
        check(info["fixed"] == 1 and info["statusLine"], f"{grid}: info {info}")
        check(len(e.call("shape.table")["rows"]) == 1, f"{grid}: the table")
        cells = geo["cells"]
        if grid == "spheres":
            check(all("circle" in c for c in cells), "spheres are circles")
        else:
            for i, c in enumerate(cells):
                check(len(c["neighbors"]) == len(c["polygon"]), f"{grid}: neighbors per edge")
                for n in c["neighbors"]:
                    check(n == -1 or i in cells[n]["neighbors"], f"{grid}: mutual neighbors")
        e.fails("grid.geometry", {"size": size, "layer": size[2]}, "invalid_argument")
        # the cell across each side the mesh draws of the corner cell: a cell
        # of the space, or none past its edge
        across = [e.call("grid.neighbor", {"size": size, "cell": corner, "face": face})["cell"]
                  for face in sorted({fc for fc in f.array("voxelFace") if fc >= 0})]
        check(None in across, f"{grid}: a side toward the outside")
        check(any(c is not None and all(0 <= c[i] < size[i] for i in range(3)) for c in across),
              f"{grid}: a side toward the space {across}")
        e.fails("grid.neighbor", {"size": size, "cell": corner, "face": 99}, "invalid_argument")
        e.fails("grid.neighbor", {"size": size, "cell": [size[0], 0, 0], "face": 0}, "invalid_argument")

    e.call("document.new", {"grid": "bricks"})
    s1 = e.call("shape.create", {"size": [3, 3, 3]})["shape"]
    e.call("shape.setBox", {"shape": s1, "tool": "fixed", "from": [0, 0, 0], "to": [2, 2, 2]})
    e.call("shape.setCells", {"shape": s1, "tool": "erase", "cells": [[1, 1, 1]]})
    r = e.call("shape.task", {"shape": s1, "task": "fillHoles"})
    check(r["changed"] and r["cellsChanged"] == 1, f"fill holes {r}")
    check(e.call("shape.info", {"shape": s1})["fixed"] == 27, "the hole filled")
    r = e.call("shape.task", {"shape": s1, "task": "double"})
    check(e.call("shape.list")["shapes"][0]["size"] == [6, 6, 6], "doubled")
    r = e.call("shape.task", {"shape": s1, "task": "minimize"})
    # by 2, then by 3: a full cube is one cell
    check(e.call("shape.list")["shapes"][0]["size"] == [1, 1, 1], "minimized")
    e.fails("shape.task", {"shape": s1, "task": "nudge27"}, "unsupported")  # not a cube task
    e.fails("shape.task", {"shape": s1, "task": "jump"}, "invalid_params")


# ---- problems ----------------------------------------------------------------------------------

@test
def problems(e):
    e.call("document.new", {"grid": "bricks"})
    box = e.call("shape.create", {"size": [2, 1, 1]})["shape"]
    e.call("shape.setBox", {"shape": box, "tool": "fixed", "from": [0, 0, 0], "to": [1, 0, 0]})
    cube = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": cube, "tool": "fixed", "cells": [[0, 0, 0]]})
    made = e.call("problem.create")
    p1 = made["problem"]
    ev = changed_event(e, made["revision"])
    check(ev["problems"] == [p1], f"create's event {ev}")
    check(e.call("problem.fit", {"problem": p1})["verdict"] == "noResult", "no result")
    e.call("problem.setResult", {"problem": p1, "shape": box})
    e.call("problem.clearResult", {"problem": p1})
    check(e.call("problem.get", {"problem": p1})["result"] is None, "the result cleared")
    e.call("problem.clearResult", {"problem": p1})
    e.call("problem.setResult", {"problem": p1, "shape": box})
    e.call("problem.setPieceCount", {"problem": p1, "shape": cube, "min": 2, "max": 2})
    fit = e.call("problem.fit", {"problem": p1})
    check(fit["verdict"] == "fits" and fit["piecesMin"] == 2 and fit["statusLine"], f"fit {fit}")
    e.fails("problem.setPieceCount", {"problem": p1, "shape": cube, "min": 3, "max": 2}, "invalid_argument")
    e.fails("problem.setPieceCount", {"problem": p1, "shape": box, "min": 1, "max": 1}, "invalid_argument")
    e.call("problem.addPiece", {"problem": p1, "shape": cube})
    e.call("problem.removePiece", {"problem": p1, "shape": cube})
    detail = e.call("problem.get", {"problem": p1})
    check(detail["result"] == box and detail["parts"] == [{"shape": cube, "min": 2, "max": 2, "groups": [], "required": False, "placed": 0}],
          f"detail {detail}")
    check(detail["state"] == "unsolved" and detail["solve"] == "idle" and detail["pieces"] == 2, "state")
    e.call("problem.setGroup", {"problem": p1, "shape": cube, "group": 1})
    check(e.call("problem.get", {"problem": p1})["parts"][0]["groups"] == [{"group": 1, "count": 2}], "group")
    e.call("problem.setGroupCount", {"problem": p1, "shape": cube, "group": 2, "count": 1})
    e.call("problem.deleteGroup", {"problem": p1, "group": 1})
    check(e.call("problem.get", {"problem": p1})["parts"][0]["groups"] == [{"group": 2, "count": 1}], "groups")
    e.fails("problem.setGroup", {"problem": p1, "shape": box, "group": 1}, "invalid_argument")
    e.call("problem.setRangeAll", {"problem": p1, "min": 1, "max": 3})
    check(e.call("problem.get", {"problem": p1})["parts"][0]["max"] == 3, "range")
    e.call("problem.addOneOfEach", {"problem": p1})
    e.call("problem.removeAllPieces", {"problem": p1})
    check(e.call("problem.get", {"problem": p1})["parts"] == [], "no pieces")

    # colors and rules
    red = e.call("color.add", {"rgb": "#ff0000"})["color"]
    blue = e.call("color.add", {"rgb": "#0000ff"})["color"]
    rules = e.call("problem.get", {"problem": p1})["colorRules"]
    check(rules == [{"piece": red, "result": red}, {"piece": blue, "result": blue}], f"rules {rules}")
    e.call("problem.setColorRule", {"problem": p1, "pieceColor": red, "resultColor": blue, "allowed": True})
    check(len(e.call("problem.get", {"problem": p1})["colorRules"]) == 3, "a rule")
    e.call("problem.setColorRules", {"problem": p1, "preset": "clear"})
    check(e.call("problem.get", {"problem": p1})["colorRules"] == [], "cleared")
    e.call("problem.setColorRules", {"problem": p1, "preset": "allowAll"})
    check(len(e.call("problem.get", {"problem": p1})["colorRules"]) == 4, "all")

    # the stored solver settings
    settings = {"disassemble": True, "justCount": False, "solverType": "crowell", "sortBy": "level",
                "efficiency": True}
    e.call("problem.setSolverSettings", {"problem": p1, "settings": settings})
    check(e.call("problem.get", {"problem": p1})["solverSettings"] == settings, "solver settings")
    e.fails("problem.setSolverSettings", {"problem": p1, "settings": {"disassemble": "yes"}}, "invalid_params")
    check(e.call("problem.kind", {"problem": p1}) == {"kind": "brick", "supported": True}, "kind")

    # the list
    p2 = e.call("problem.duplicate", {"problem": p1})["problem"]
    e.call("problem.rename", {"problem": p2, "name": "second"})
    e.call("problem.move", {"problem": p2, "toIndex": 0})
    listed = e.call("problem.list")["problems"]
    check([p["id"] for p in listed] == [p2, p1] and listed[0]["label"] == "P1"
          and listed[0]["name"] == "second", f"moved {listed}")
    e.call("problem.delete", {"problem": p2})
    check([p["id"] for p in e.call("problem.list")["problems"]] == [p1], "deleted")
    e.fails("problem.get", {"problem": p2}, "not_found")
    e.call("problem.setPieceCount", {"problem": p1, "shape": cube, "min": 1, "max": 1})
    other = e.call("shape.create")["shape"]
    e.call("problem.setPieceCount", {"problem": p1, "shape": other, "min": 1, "max": 1})
    e.call("problem.movePart", {"problem": p1, "shape": other, "delta": -1})
    check(e.call("problem.get", {"problem": p1})["parts"][0]["shape"] == other, "part moved")
    e.fails("problem.movePart", {"problem": p1, "shape": other, "delta": 2}, "invalid_params")

    # sliding and stacking puzzles open and are solved
    snap = e.call("document.open", {"path": str(FIXTURES / "test_sliding_solver.xmpuzzle")})
    check(snap["grid"] == "sliding", "sliding opened")
    kind = e.call("problem.kind", {"problem": snap["problems"][0]["id"]})
    check(kind == {"kind": "sliding", "supported": True}, f"sliding kind {kind}")
    snap = e.call("document.open", {"path": str(FIXTURES / "test_stacking_hanoi.xmpuzzle")})
    kind = e.call("problem.kind", {"problem": snap["problems"][0]["id"]})
    check(kind == {"kind": "stacking", "supported": True}, f"stacking kind {kind}")


# ---- solving ----------------------------------------------------------------------------------

def wait_state(e, problem, states, start=0, timeout=600):
    return e.wait_event("solve.state", lambda p: p["problem"] == problem and p["state"] in states,
                        timeout=timeout, start=start)["state"]


def domino_box(e, x, y, z):
    """A box of x*y*z cells to fill with dominoes: many assemblies, all of
    which come apart; the run time grows fast with the size."""
    e.call("document.new", {"grid": "bricks"})
    box = e.call("shape.create", {"size": [x, y, z]})["shape"]
    e.call("shape.setBox", {"shape": box, "tool": "fixed", "from": [0, 0, 0], "to": [x - 1, y - 1, z - 1]})
    d = e.call("shape.create", {"size": [2, 1, 1]})["shape"]
    e.call("shape.setBox", {"shape": d, "tool": "fixed", "from": [0, 0, 0], "to": [1, 0, 0]})
    p = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": p, "shape": box})
    n = x * y * z // 2
    e.call("problem.setPieceCount", {"problem": p, "shape": d, "min": n, "max": n})
    return p, box, d


def sorted_by(rows, key, descending):
    values = [key(r) for r in rows]
    return values == sorted(values, reverse=descending)


@test
def solving_session(e):
    """The scripted session: solve with take-apart, page the solutions
    sorted, play one back, explore, analyse, turn into shapes, remove."""
    snap = e.call("document.open", {"path": str(FIXTURES / "DemoPieceGenerator.xmpuzzle")})
    p = snap["problems"][0]["id"]
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True, "keepAtMost": 0, "sortBy": "moves"}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    seen = [x["params"]["state"] for x in e.events[start:] if x["method"] == "solve.state"]
    check(seen[-1] == "finished", f"states {seen}")
    e.wait_event("solve.progress", lambda q: q["problem"] == p, start=start)
    e.wait_event("solve.solutionsAdded", lambda q: q["problem"] == p, start=start)
    e.drain()
    status = e.call("solve.status", {"problem": p})
    check(status["state"] == "finished" and status["failure"] is None, f"status {status['state']}")
    detail = e.call("problem.get", {"problem": p})
    check(detail["state"] == "solved" and detail["saved"] == detail["solutions"] > 1, f"solved {detail}")
    # the saved count never goes back (nothing is thinned here) and the
    # last solutionsAdded of the run carries the final count
    added = [x["params"] for x in e.events[start:]
             if x["method"] == "solve.solutionsAdded" and x["params"]["problem"] == p]
    check(all(a["saved"] <= b["saved"] for a, b in zip(added, added[1:])), f"saved counts {added}")
    check(added[-1]["saved"] == detail["saved"], f"the last solutionsAdded's count {added[-1]}")
    # the run's end came with a revision of its own (after solve.start's),
    # after the run's last solve.state
    changes = [x["params"] for x in e.events[start:] if x["method"] == "document.changed"]
    check(len(changes) >= 2 and changes[-1]["revision"] == e.call("document.get")["revision"]
          and p in changes[-1]["problems"], f"the run's end {changes}")
    order = [x["method"] for x in e.events[start:]
             if x["method"] in ("solve.state", "document.changed")]
    check(order[-1] == "document.changed" and order[-2] == "solve.state", f"the end's order {order}")
    total = detail["saved"]
    # a finished solve is not aborted (nothing is under way): the solutions stay
    e.fails("solve.abort", {"problem": p}, "invalid_state")
    check(e.call("problem.get", {"problem": p})["saved"] == total, "the solutions stay")

    # paging and sorting (a view: the stored order stays)
    page = e.call("solution.page", {"problem": p, "sortBy": "moves", "descending": True, "limit": total})
    check(page["total"] == total and len(page["rows"]) == total, "one page of all")
    check(page["disassembled"] == total, f"the rows with a disassembly {page['disassembled']}")
    check(page["solutionsVersion"] == added[-1]["solutionsVersion"], "the page is of the version told")
    check(sorted_by(page["rows"], lambda r: r["moves"], True), "by moves, descending")
    for key, field in (("level", None), ("assembly", "assembly"), ("pieces", None), ("list", "index")):
        rows = e.call("solution.page", {"problem": p, "sortBy": key, "limit": total})["rows"]
        check(len(rows) == total, f"sorted by {key}")
        if field:
            check(sorted_by(rows, lambda r: r[field], False), f"sorted by {key}")
    first = e.call("solution.page", {"problem": p, "limit": 5})
    second = e.call("solution.page", {"problem": p, "offset": 5, "limit": 5})
    check([r["index"] for r in first["rows"] + second["rows"]] == list(range(10)), "pages follow on")
    check(e.call("solution.page", {"problem": p, "offset": total})["rows"] == [], "past the end")
    row = page["rows"][0]
    check(row["disassembly"] == "tree" and row["movesText"], f"a row {row}")
    got = e.call("solution.get", {"problem": p, "solution": row["id"]})
    check(got["row"] == row and len(got["placements"]) == detail["pieces"], "solution.get")
    e.fails("solution.get", {"problem": p, "solution": "sol99999"}, "not_found")
    # a placed piece is drawn as its shape's mesh in the placement's transformation
    placed = got["placements"][0]
    shape = detail["parts"][0]["shape"]  # pieces are numbered part by part
    plain = e.call("shape.mesh", {"shape": shape})
    turned = e.call("shape.mesh", {"shape": shape, "transformation": placed["transformation"]})
    check(turned["triangles"] == plain["triangles"] and turned["vertices"] == plain["vertices"],
          "the turned shape has the same faces")
    flat = e.call("shape.mesh", {"shape": shape, "transformation": 1, "style": "flat"})
    check(e.frame(flat["frame"]).array("edgeLines"), "edge lines in an orientation")
    e.fails("shape.mesh", {"shape": shape, "transformation": 48}, "invalid_argument")

    # playback
    pb = e.call("playback.open", {"problem": p, "solution": row["id"]})
    n = len(pb["pieces"])
    check(pb["steps"] > 0 and n == detail["pieces"], f"playback {pb['steps']} {n}")
    mesh = e.call("playback.mesh", {"handle": pb["handle"], "piece": 0})
    check(e.frame(mesh["frame"]).array("indices"), "a piece mesh")
    poses = e.call("playback.poses", {"handle": pb["handle"], "samplesPerStep": 4})
    f = e.frame(poses["frame"])
    samples = pb["steps"] * 4 + 1
    check(poses["samples"] == samples and poses["pieces"] == n, "pose counts")
    check(len(f.array("translation")) == samples * n * 3 and len(f.array("rotation")) == samples * n * 4,
          "pose arrays")
    steps = f.array("step")
    check(steps[0] == 0 and abs(steps[-1] - pb["steps"]) < 1e-6, "steps")
    check(all(v == 1 for v in f.array("visible")[:n]), "all pieces shown assembled")
    assembled = f.array("translation")[:n * 3]
    # the assembled view without the player: each piece's mesh in its
    # placement's transformation, at the cell minus that mesh's hotspot (on
    # bricks a cell is a mesh unit), is where the player's first pose puts
    # it, relative to the result's center
    size = next(x["size"] for x in snap["shapes"] if x["id"] == detail["result"])
    at = {q["piece"]: q for q in got["placements"]}
    for i, piece in enumerate(pb["pieces"]):
        q = at[piece["piece"]]
        check(q["placed"] and q["transformation"] == piece["orientation"], f"piece {piece}")
        drawn = e.call("shape.mesh", {"shape": piece["shape"], "transformation": q["transformation"]})
        played = e.call("playback.mesh", {"handle": pb["handle"], "piece": i})
        check(drawn["hotspot"] == played["hotspot"], f"one hotspot {drawn['hotspot']} {played['hotspot']}")
        want = [q["at"][k] - drawn["hotspot"][k] - size[k] / 2 for k in range(3)]
        check(all(abs(assembled[3 * i + k] - want[k]) < 1e-5 for k in range(3)),
              f"piece {i} at {assembled[3 * i:3 * i + 3]}, drawn at {want}")
    track = e.call("playback.track", {"handle": pb["handle"], "samplesPerStep": 2, "reassemble": False})
    times = e.frame(track["frame"]).array("time")
    check(all(a <= b for a, b in zip(times, times[1:])) and len(times) == track["samples"], "track times")
    part = e.call("playback.poses", {"handle": pb["handle"], "from": 1, "to": 2, "samplesPerStep": 1})
    check(part["samples"] == 2, "a part of the poses")
    e.fails("playback.poses", {"handle": pb["handle"], "from": 2, "to": 1}, "invalid_argument")
    e.fails("playback.mesh", {"handle": pb["handle"], "piece": n}, "invalid_argument")
    e.call("playback.mesh", {"handle": pb["handle"], "piece": 0, "style": "wireframe"})
    e.call("playback.close", {"handle": pb["handle"]})
    e.fails("playback.close", {"handle": pb["handle"]}, "not_found")

    # the explorers
    ax = e.call("explore.openAssembly", {"problem": p})
    check(ax["pieces"] == detail["pieces"], "assembly explorer")
    ready = e.wait_event("explore.ready", lambda q: q["handle"] == ax["handle"])
    check(ready["ready"] and ready["message"] is None and ready["finished"] == 0, f"explore.ready {ready}")
    if ready["placementsSupported"]:
        check(e.call("explore.placements", {"handle": ax["handle"], "piece": 0})["placements"], "placements")
    stepped = e.call("explore.step", {"handle": ax["handle"], "steps": 100})
    check(len(stepped["placements"]) == detail["pieces"] and 0 <= stepped["finished"] <= 1, "a step")
    e.call("explore.step", {"handle": ax["handle"]})
    e.call("explore.close", {"handle": ax["handle"]})
    mx = e.call("explore.openMovements", {"problem": p, "solution": row["id"]})
    root = mx["root"]
    check(root["node"] == root["parent"] and len(root["pieces"]) == detail["pieces"], f"root {root['node']}")
    check(mx["directions"], "directions")
    check(len(mx["directions"]) == 2 * len(mx["vectors"]), "a vector per direction")
    children = e.call("explore.analyse", {"handle": mx["handle"], "node": root["node"]})["nodes"]
    check(children, "moves from the start")
    child = children[0]
    check(e.call("explore.node", {"handle": mx["handle"], "node": root["node"]})["children"], "the root's children")
    check(e.call("explore.node", {"handle": mx["handle"], "node": child["node"]}) == child, "explore.node")
    by_hand = {"handle": mx["handle"], "node": root["node"], "pieces": [root["pieces"][0]["piece"]],
               "direction": 0}
    moved = e.call("explore.addMove", by_hand)
    check(moved["parent"] == root["node"], "a move by hand")
    # a position already there is that node, not a second one
    check(e.call("explore.addMove", by_hand)["node"] == moved["node"], "the same move again")
    # a piece dragged one step: some piece can move some way
    found = []
    for q in root["pieces"]:
        for delta in [v for d in mx["vectors"] for v in (d, [-k for k in d])]:
            try:
                found.append(e.call("explore.findMatching", {"handle": mx["handle"], "node": root["node"],
                                                             "piece": q["piece"], "delta": delta}))
            except Exception as x:  # noqa: BLE001
                check(getattr(x, "errc", None) == "not_found", f"findMatching: {x}")
    check(found and all(n["parent"] == root["node"] for n in found), "matching moves")
    e.fails("explore.findMatching", {"handle": mx["handle"], "node": root["node"], "piece": 999,
                                     "delta": [1, 0, 0]}, "invalid_argument")
    # pruning a node keeps its path and drops its siblings; the node kept is
    # one other than the move by hand, which can be the analysis's own
    # first child (the solution shown is one of a parallel solve's, in no
    # set order)
    kept = next(c for c in children if c["node"] != moved["node"])
    e.call("explore.prune", {"handle": mx["handle"], "node": kept["node"]})
    check(e.call("explore.node", {"handle": mx["handle"], "node": kept["node"]}) == kept, "the path stays")
    e.fails("explore.node", {"handle": mx["handle"], "node": moved["node"]}, "not_found")
    e.call("explore.close", {"handle": mx["handle"]})
    e.fails("explore.close", {"handle": mx["handle"]}, "not_found")
    e.fails("explore.close", {"handle": "pb1"}, "invalid_params")

    # take apart afterwards
    e.call("solution.deleteDisassembly", {"problem": p})
    rows = e.call("solution.page", {"problem": p, "limit": total})["rows"]
    check(all(r["disassembly"] == "summary" for r in rows), "only the summaries left")
    # a solution without its moves still plays: the assembled pose alone
    pb = e.call("playback.open", {"problem": p, "solution": row["id"]})
    check(pb["steps"] == 0 and pb["movesText"] is None and len(pb["pieces"]) == n, f"a single pose {pb}")
    poses = e.call("playback.poses", {"handle": pb["handle"]})
    f = e.frame(poses["frame"])
    check(poses["samples"] == 1 and all(v == 1 for v in f.array("visible")), "assembled, all shown")
    check(all(abs(a - b) < 1e-5 for a, b in zip(f.array("translation"), assembled)),
          "the same pose as step 0 of the disassembly")
    check(e.call("playback.mesh", {"handle": pb["handle"], "piece": 0, "style": "flat"})["triangles"] > 0,
          "a piece mesh")
    e.call("playback.close", {"handle": pb["handle"]})
    start = len(e.events)
    r = e.call("solution.analyse", {"problem": p, "which": "missing"})
    check(r["total"] == total, f"to analyse {r}")
    end = e.wait_event("solution.analyseEnded", lambda q: q["problem"] == p, start=start)
    check(end["done"] == total and end["separated"] == total and not end["stopped"]
          and end["failure"] is None, f"analysed {end}")
    e.wait_event("document.changed", lambda q: p in q["problems"], start=start, timeout=10)
    rows = e.call("solution.page", {"problem": p, "limit": total})["rows"]
    check(all(r["disassembly"] == "tree" for r in rows), "the moves are back")
    check(e.call("solution.analyseStatus", {"problem": p})["active"] is False, "nothing running")
    e.fails("solution.analyseStop", {"problem": p}, "invalid_state")
    start = len(e.events)
    e.call("solution.analyse", {"problem": p, "which": "one", "solution": row["id"], "rotations": True})
    e.wait_event("solution.analyseEnded", lambda q: q["problem"] == p, start=start)
    e.fails("solution.analyse", {"problem": p, "which": "one"}, "invalid_argument")
    # an analysis stopped at once keeps what it finished
    start = len(e.events)
    e.call("solution.analyse", {"problem": p, "which": "all", "threads": 1})
    e.call("solution.analyseStatus", {"problem": p})
    try:
        e.call("solution.analyseStop", {"problem": p})
    except Exception as x:  # noqa: BLE001  (it may have ended already)
        check(getattr(x, "errc", None) == "invalid_state", f"stop: {x}")
    end = e.wait_event("solution.analyseEnded", lambda q: q["problem"] == p, start=start)
    check(end["stopped"] == (end["done"] < end["total"]), f"stopped {end}")

    # assemblies to shapes, then undone
    shapes_before = len(e.call("shape.list")["shapes"])
    made = e.call("solution.toShapes", {"problem": p, "solution": row["id"], "addTo": "newProblem"})
    check(len(made["shapes"]) == 1, "a shape from the assembly")
    check(len(e.call("shape.list")["shapes"]) == shapes_before + 1, "added")
    e.call("edit.undo")
    check(len(e.call("shape.list")["shapes"]) == shapes_before, "undone")

    # removing solutions: each removal is a new version of the list
    page = e.call("solution.page", {"problem": p, "limit": total})
    ids = [r["id"] for r in page["rows"]]
    e.call("solution.delete", {"problem": p, "which": "one", "solution": ids[1]})
    check(e.call("solution.page", {"problem": p})["solutionsVersion"] > page["solutionsVersion"],
          "the version moved")
    e.call("solution.delete", {"problem": p, "which": "before", "solution": ids[2]})
    e.call("solution.delete", {"problem": p, "which": "after", "solution": ids[4]})
    left = [r["id"] for r in e.call("solution.page", {"problem": p})["rows"]]
    check(left == [ids[2], ids[3], ids[4]], f"left {left}")
    e.call("solution.delete", {"problem": p, "which": "withoutDisassembly"})
    e.fails("solution.delete", {"problem": p, "which": "one"}, "invalid_argument")
    e.call("solution.delete", {"problem": p, "which": "all"})
    check(e.call("solution.page", {"problem": p})["total"] == 0, "all removed")
    e.call("edit.undo")
    check(e.call("solution.page", {"problem": p})["total"] == 3, "removing is undone")
    # Reset: the finished solve thrown away as a step
    e.call("solve.reset", {"problem": p})
    detail = e.call("problem.get", {"problem": p})
    check(detail["state"] == "unsolved" and detail["saved"] == 0, f"reset {detail['state']}")
    e.call("edit.undo")
    check(e.call("solution.page", {"problem": p})["total"] == 3, "the reset is undone")

    # saved and opened again, the solutions are there
    with tempfile.TemporaryDirectory() as tmp:
        path = str(pathlib.Path(tmp) / "solved.xmpuzzle")
        e.call("document.save", {"path": path})
        again = e.call("document.open", {"path": path})
        check(again["problems"][0]["saved"] == 3, "saved solutions")


@test
def solution_swaps(e):
    # the bevel tray: 43 solutions, 11 groups by two pieces, 8 by three
    snap = e.call("document.open", {"path": str(FIXTURES / "swaps" / "SquareDissection-bevel1.xmpuzzle")})
    p = snap["problems"][0]["id"]
    two = e.call("solution.swaps", {"problem": p, "limit": 2})
    found = two["found"]
    check(not two["job"] and two["comparisons"] == 43 * 16 * 45, f"in the reply {two['comparisons']}")
    check(found["total"] == 43 and found["remove"] == 32 and len(found["groups"]) == 11, "11 groups")
    check(found["groups"][0] == ["sol1", "sol12", "sol34", "sol37"], f"the first group {found['groups'][0]}")
    by_id = {r["solution"]: r for r in found["removed"]}
    check(by_id["sol3"]["like"] == "sol2" and not by_id["sol3"]["mirrored"] and not by_id["sol3"]["turned"]
          and [x["name"] for x in by_id["sol3"]["pieces"]] == ["24 x 25", "20 x 25"], f"#3 {by_id['sol3']}")
    # the flat tray turned over: mirrored as the user sees it
    check(by_id["sol34"]["like"] == "sol1" and by_id["sol34"]["mirrored"] and not by_id["sol34"]["turned"],
          f"#34 {by_id['sol34']}")
    three = e.call("solution.swaps", {"problem": p, "limit": 3, "sortBy": "list", "descending": True})["found"]
    check(len(three["groups"]) == 8 and three["remove"] == 35, "8 groups")
    check(three["groups"][0][0] == "sol43", "taken backward: the last of a group first")
    # as a job: the groups come in solution.swapsEnded
    start = len(e.events)
    job = e.call("solution.swaps", {"problem": p, "limit": 2, "background": True})
    check(job["job"] and job["found"] is None, f"a job {job}")
    end = e.wait_event("solution.swapsEnded", lambda q: q["problem"] == p, start=start)
    check(not end["stopped"] and end["failure"] is None and end["found"] == found, f"ended {end['stopped']}")
    e.fails("solution.swapsStop", {"problem": p}, "invalid_state")
    # stopped: told after the stop's reply, with no groups (unless it ended
    # and was told first: then tried again)
    stopped = False
    for _ in range(5):
        start = len(e.events)
        e.call("solution.swaps", {"problem": p, "limit": 3, "background": True})
        try:
            e.call("solution.swapsStop", {"problem": p})
            stopped = True
        except Exception as x:  # noqa: BLE001  (it may have ended already)
            check(getattr(x, "errc", None) == "invalid_state", f"stop: {x}")
        end = e.wait_event("solution.swapsEnded", lambda q: q["problem"] == p, start=start, timeout=10)
        check(end["stopped"] == stopped and (end["found"] is None) == stopped, f"stopped {end}")
        if stopped:
            break
    check(stopped, "a comparison stopped")
    # removed: one step each, undone
    e.fails("solution.delete", {"problem": p, "which": "all", "sortBy": "level"}, "invalid_argument")
    e.call("solution.delete", {"problem": p, "which": "swaps2"})
    left = sorted(r["id"] for r in e.call("solution.page", {"problem": p})["rows"])
    check(left == sorted(g[0] for g in found["groups"]), f"left {left}")
    check(e.call("edit.history")["undo"][-1] == "Remove swaps of 2 similar pieces", "the step")
    e.call("edit.undo")
    check(e.call("solution.page", {"problem": p})["total"] == 43, "undone")
    e.call("solution.delete", {"problem": p, "which": "swaps3", "sortBy": "list", "descending": True})
    left = sorted(r["id"] for r in e.call("solution.page", {"problem": p})["rows"])
    check(left == sorted(g[0] for g in three["groups"]), f"left {left}")
    check(e.call("edit.history")["undo"][-1] == "Remove swaps of 2 or 3 similar pieces", "the step")
    e.call("edit.undo")
    check(e.call("problem.get", {"problem": p})["saved"] == 43, "undone")


@test
def pause_continue_and_the_guards(e):
    # a 2x4x6 box on one thread runs for many seconds: the pause lands
    p, box, d = domino_box(e, 2, 4, 6)
    one = {"disassemble": True, "keepAtMost": 5, "threads": 1}
    other = e.call("problem.create")["problem"]
    c1 = e.call("color.add", {"rgb": "#ff0000"})["color"]
    e.fails("solve.abort", {"problem": p}, "invalid_state")  # nothing under way
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": one})
    state = wait_state(e, p, ("assembling", "finished"), start)
    check(state == "assembling", f"the run is long enough to be seen assembling ({state})")
    # frozen while a run is active (decision 0011)
    e.fails("shape.setCells", {"shape": d, "tool": "erase", "cells": [[0, 0, 0]]}, "invalid_state")
    e.fails("shape.create", {}, "invalid_state")
    e.fails("problem.delete", {"problem": other}, "invalid_state")
    e.fails("problem.move", {"problem": other, "toIndex": 0}, "invalid_state")
    e.fails("problem.rename", {"problem": p, "name": "x"}, "invalid_state")
    e.fails("edit.undo", {}, "invalid_state")
    e.fails("solve.start", {"problem": p}, "invalid_state")
    e.fails("solution.analyse", {"problem": p, "which": "all"}, "invalid_state")
    e.fails("solve.exportPaused", {"problem": p, "path": "/tmp/never.slsolve"}, "invalid_state")
    e.fails("document.convertGrid", {"grid": "rhombic"}, "invalid_state")
    # and what goes on: a save, the running problem as its save copy has it
    # (Document::save beside a run, SLIDE-RESUME-PAUSE-PLAN step 4.3)
    check(e.call("document.saveBytes")["data"], "the file's bytes beside the run")
    check("burr_plate" in e.call("document.exportPuzzlecad", {"problem": p})["text"], "the Puzzlecad export")
    e.call("document.setNotes", {"text": "while solving"})
    # the Play tab's game is sent while a run is active
    rev = e.call("document.get")["revision"]
    played = {"text": "g", "moves": 1, "at": 1}
    check(e.call("document.setPlayState", {"problem": p, "revision": rev, "game": played}) == {"unsaved": True},
          "a game sent while solving")
    e.call("color.edit", {"color": c1, "rgb": "#00ff00"})
    e.call("problem.rename", {"problem": other, "name": "not solving"})
    # a problem added at the end, new or a copy of the one being solved
    e.call("problem.create")
    copy = e.call("problem.duplicate", {"problem": p})["problem"]
    check(
        e.call("problem.get", {"problem": copy})["parts"] == e.call("problem.get", {"problem": p})["parts"],
        "the copy has the pieces",
    )
    check(e.call("problem.get", {"problem": p})["solve"] == "assembling", "the run goes on")
    e.call("shape.mesh", {"shape": d})
    e.call("problem.get", {"problem": p})
    e.call("solution.page", {"problem": p})
    check(e.call("document.get")["solving"], "the snapshot says so")
    e.call("solve.pause", {"problem": p})
    state = wait_state(e, p, ("paused", "finished"), start)
    check(state == "paused", f"the pause landed before the run ended ({state})")
    detail = e.call("problem.get", {"problem": p})
    check(detail["state"] == "solving" and detail["savedPosition"] and detail["solve"] == "paused", "paused")
    progress = e.call("solve.status", {"problem": p})["progress"]
    check(progress["stage"] == "paused" and progress["atSavePoint"] is False,
          f"stage {progress['stage']}, at a save point {progress['atSavePoint']}")
    with tempfile.TemporaryDirectory() as tmp:
        e.call("document.save", {"path": str(pathlib.Path(tmp) / "paused.xmpuzzle")})
    # carry on, pause at a save point, carry on, abort
    start = len(e.events)
    e.call("solve.continue", {"problem": p, "options": one})
    check(wait_state(e, p, ("assembling", "finished"), start) == "assembling", "carried on")
    e.call("solve.savePoint", {"problem": p})
    check(wait_state(e, p, ("paused", "finished"), start) == "paused", "paused at a save point")
    # the paused progress says it paused there (a pause's does not): whoever
    # asked for the save point saves and carries the solve on
    check(e.call("solve.status", {"problem": p})["progress"]["atSavePoint"] is True,
          "paused at the save point asked for")
    start = len(e.events)
    e.call("solve.continue", {"problem": p, "options": one})
    check(wait_state(e, p, ("assembling", "draining", "finished"), start) != "finished", "carried on again")
    r = e.call("solve.abort", {"problem": p})
    wait_state(e, p, ("idle",), start, timeout=30)
    detail = e.call("problem.get", {"problem": p})
    check(detail["state"] == "unsolved" and detail["saved"] == 0 and detail["solve"] == "idle", "aborted")
    # the abort's own document.changed, then the run's end from the poll
    e.drain()
    revisions = [x["params"]["revision"] for x in e.events[start:]
                 if x["method"] == "document.changed" and x["params"]["revision"] >= r["revision"]]
    check(len(revisions) == 2 and revisions[0] == r["revision"] and revisions[1] > r["revision"],
          f"two document.changed after an abort {revisions}")
    e.fails("solve.pause", {"problem": p}, "invalid_state")
    e.fails("solve.abort", {"problem": p}, "invalid_state")


@test
def assembly_saved_beside_its_run(e):
    """document.save beside an assembly run (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md,
    steps 4.5 and 4.8), which it never pauses: the problem as before Solve
    (left) until a save point, the solve as it stands at one (now), then as at
    that save point (savePoint) while the next run goes on; each run's
    progress tells how long a save point would take (savePointMs), and a save
    made with one asked and not yet reached says why (overran). The files
    opened in a second engine hold what the answers said."""
    p, _, _ = domino_box(e, 2, 4, 6)
    one = {"disassemble": True, "keepAtMost": 5, "threads": 1}
    status = lambda: e.call("solve.status", {"problem": p})
    with tempfile.TemporaryDirectory() as tmp:
        files = pathlib.Path(tmp)
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": one})
        check(wait_state(e, p, ("assembling", "finished"), start) == "assembling", "assembling")
        r = e.call("document.save", {"path": str(files / "left.xmpuzzle")})
        check(len(r["solving"]) == 1, f"one problem solving {r}")
        s = r["solving"][0]
        check(s["problem"] == p and s["kind"] == "left" and s["move"] is None and s["saved"] == 0
              and s["why"] in ("unknown", "preparing", "long", None), f"as before Solve {s}")
        check(status()["state"] in ("assembling", "draining"), "the run goes on")
        check(e.call("document.get")["dirty"], "unsaved while the run goes on")

        # the estimate, told once five take-aparts are through: never below 0
        g = e.wait_event("solve.progress", lambda x: x["problem"] == p and
                         x["progress"]["savePointMs"] is not None, start=start, timeout=600)["progress"]
        check(g["savePointMs"] >= 0 and g["stage"] in ("assemble", "disassemble"), f"the estimate {g}")
        told = [x["params"]["progress"] for x in e.events[start:]
                if x["method"] == "solve.progress" and x["params"]["problem"] == p]
        check(all(t["savePointMs"] is None or t["stage"] in ("assemble", "disassemble") for t in told),
              "an estimate only while it assembles or takes apart")

        # at a save point: the solve as it stands, the document clean
        e.call("solve.savePoint", {"problem": p})
        check(wait_state(e, p, ("paused", "finished"), start) == "paused", "paused at the save point")
        g = status()["progress"]
        check(g["atSavePoint"] and g["savePointMs"] is None, f"at the save point {g}")
        r = e.call("document.save", {"path": str(files / "now.xmpuzzle")})
        s = r["solving"][0]
        check(s["kind"] == "now" and s["why"] is None and s["ageMs"] == 0 and
              s["solutions"] == g["solutions"] and s["solutions"] > 0, f"as it stands {s} {g}")
        check(not e.call("document.get")["dirty"], "clean: the file holds the solve as it stands")
        solutions = s["solutions"]

        # carried on: as at that save point, the run going on
        start = len(e.events)
        e.call("solve.continue", {"problem": p})
        check(wait_state(e, p, ("assembling", "draining", "finished"), start) != "finished", "carried on")
        r = e.call("document.save", {"path": str(files / "at-save-point.xmpuzzle")})
        s = r["solving"][0]
        check(s["kind"] == "savePoint" and s["solutions"] == solutions and s["move"] is None and
              s["why"] in ("unknown", "long", None), f"as at the save point {s}")
        check(e.call("document.get")["dirty"], "unsaved again")

        # a save point asked for and a save before it is reached: why (or,
        # reached already, the solve as it stands)
        e.call("solve.savePoint", {"problem": p})
        s = e.call("document.save", {"path": str(files / "asked.xmpuzzle")})["solving"][0]
        check((s["kind"] == "savePoint" and s["why"] == "overran") or (s["kind"] == "now" and s["why"] is None),
              f"saved with a save point asked {s}")
        check(wait_state(e, p, ("paused", "finished"), start) == "paused", "then paused there")
        e.call("solve.abort", {"problem": p})

        # the files in a second engine: what each answer said
        e2 = Engine(e.proc.args[0], e.api)
        try:
            # (an unsolved problem's count is not known: null)
            for name, state, kept in (("left", "unsolved", None), ("now", "solving", solutions),
                                      ("at-save-point", "solving", solutions)):
                q = e2.call("document.open", {"path": str(files / f"{name}.xmpuzzle")})["problems"][0]["id"]
                d = e2.call("problem.get", {"problem": q})
                check(d["state"] == state and d["savedPosition"] == (state == "solving") and
                      d["solutions"] == kept, f"{name}: {d['state']}, {d['solutions']} solutions")
            e2.close()
        except Exception:
            if e2.proc.poll() is None:
                e2.proc.kill()
            raise


@test
def prepare_export_import(e):
    p, _, _ = domino_box(e, 2, 4, 4)
    e.fails("solve.exportPaused", {"problem": p, "path": "/tmp/never.slsolve"}, "invalid_state")
    start = len(e.events)
    e.call("solve.prepare", {"problem": p})
    check(wait_state(e, p, ("paused", "error"), start) == "paused", "prepared")
    with tempfile.TemporaryDirectory() as tmp:
        path = str(pathlib.Path(tmp) / "carry.slsolve")
        e.call("solve.exportPaused", {"problem": p, "path": path})
        check(pathlib.Path(path).read_bytes().startswith(b"BTSOLVE2"), "the file's magic")
        imported = e.call("solve.importPaused", {"path": path})
        q = imported["problem"]
        doc = imported["document"]
        check(doc["path"] is None and doc["dirty"], "a new, untitled document")
        check([x["id"] for x in doc["problems"]] == [q] and doc["problems"][0]["state"] == "solving", "paused")
        start = len(e.events)
        e.call("solve.continue", {"problem": q, "options": {"disassemble": True}})
        check(wait_state(e, q, ("finished", "error"), start) == "finished", "carried on")
        detail = e.call("problem.get", {"problem": q})
        check(detail["assemblies"] == 2856 and detail["solutions"] == 2856, f"the whole search {detail}")
        e.fails("solve.importPaused", {"path": str(FIXTURES / "PelikanBurr.xmpuzzle")}, "parse_error")
        e.fails("solve.importPaused", {"path": str(pathlib.Path(tmp) / "none.slsolve")}, "io_error")


@test
def document_replaced_while_working(e):
    """A new document ends the old one's runs and analyses: after the
    reply their problems get a last event, then nothing more of them."""
    p, _, _ = domino_box(e, 2, 4, 4)
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True, "keepAtMost": 0, "threads": 2}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    e.drain()
    # an analysis of this problem and a solve of a copy, under way
    q = e.call("problem.duplicate", {"problem": p})["problem"]
    start = len(e.events)
    check(e.call("solution.analyse", {"problem": p, "which": "all", "threads": 1})["total"] == 2856, "analysing")
    e.call("solve.start", {"problem": q, "options": {"disassemble": True, "threads": 1}})
    wait_state(e, q, ("assembling", "finished"), start)
    start = len(e.events)
    snap = e.call("document.new", {"grid": "bricks"})
    check(snap["problems"] == [] and not snap["solving"], "the new document")
    ended = e.wait_event("solution.analyseEnded", lambda x: x["problem"] == p, start=start, timeout=10)
    check(ended["stopped"] and ended["done"] <= ended["total"] == 2856, f"the analysis ended {ended}")
    e.wait_event("solve.state", lambda x: x["problem"] == q and x["state"] == "idle", start=start, timeout=10)
    e.drain()
    after = [x["method"] for x in e.events[start:]]
    check("document.changed" not in after, f"no document.changed for the replacement {after}")
    e.fails("solve.status", {"problem": q}, "not_found")
    e.fails("solution.analyseStatus", {"problem": p}, "not_found")


@test
def sliding_solve_pause_continue_and_play(e):
    with tempfile.TemporaryDirectory() as tmp:
        # a full search's levels in a folder of the test's own
        was = e.call("settings.get")["slideFolder"]
        e.call("settings.set", {"slideFolder": tmp})
        snap = e.call("document.open", {"path": str(FIXTURES / "test_sliding_solver.xmpuzzle")})
        p = snap["problems"][0]["id"]
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {"disassemble": True}})
        check(wait_state(e, p, ["finished", "error"], start) == "finished", "the sliding solve finished")
        st = e.call("solve.status", {"problem": p})
        check(st["note"] is None and st["progress"]["solutions"] == 1, f"its status {st}")
        page = e.call("solution.page", {"problem": p})
        check(len(page["rows"]) == 1 and page["rows"][0]["moves"] == 81, f"the solution {page['rows']}")
        pb = e.call("playback.open", {"problem": p, "solution": page["rows"][0]["id"]})
        check(pb["steps"] == 81 and pb["movesText"] == "81", f"the playback {pb}")
        poses = e.call("playback.poses", {"handle": pb["handle"], "from": 8, "to": 10, "samplesPerStep": 4})
        check(poses["samples"] == 9 and poses["pieces"] == 10, f"the poses {poses}")
        e.call("playback.close", {"handle": pb["handle"]})
        e.fails("solution.analyse", {"problem": p, "which": "all"}, "unsupported")

        # the nested puzzle: no solution without nested slides, and the note says so
        snap = e.call("document.open", {"path": str(FIXTURES / "sliding" / "test_sliding_nested.xmpuzzle")})
        p = snap["problems"][0]["id"]
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {"disassemble": True}})
        check(wait_state(e, p, ["finished", "error"], start) == "finished", "the nested solve finished")
        note = e.call("solve.status", {"problem": p})["note"]
        check(note is not None and "try Allow Nested Slides" in note, f"the note {note!r}")
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {"disassemble": True,
                                                          "sliding": {"nestedSlides": True}}})
        check(wait_state(e, p, ["finished", "error"], start) == "finished", "the nested solve finished")
        check(e.call("solution.page", {"problem": p})["rows"][0]["moves"] == 47, "47 moves nested")
        # one sliding solver: there is none to choose
        e.fails("solve.start", {"problem": p, "options": {"sliding": {"solver": "full"}}}, "invalid_params")
        e.fails("solve.start", {"problem": p, "options": {"sliding": {"depth": 3}}}, "invalid_params")

        # paused in the middle of a search, carried on: a search with no
        # solution and nowhere to write its levels stops at a small memory
        # limit, with its note (with a folder it would go on to the disk)
        memory = e.call("settings.get")["searchMemoryGB"]
        e.call("settings.set", {"searchMemoryGB": 0.2, "slideFolder": ""})
        snap = e.call("document.open",
                      {"path": str(FIXTURES / "sliding" / "slide_swapped_fifteen.xmpuzzle")})
        p = snap["problems"][0]["id"]
        find = {"disassemble": True}
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": find})
        # paused once it searches, unless it is through first
        ended = ["finished", "error"]
        method, params = e.wait_first(
            [("solve.progress", lambda x: x["problem"] == p and x["progress"]["stage"] == "search"
              and x["progress"]["searched"] > 0),
             ("solve.state", lambda x: x["problem"] == p and x["state"] in ended)],
            start=start, timeout=600)
        if method == "solve.progress":
            e.call("solve.pause", {"problem": p})
            state = wait_state(e, p, ["paused", *ended], start)
        else:
            state = params["state"]
        if state == "paused":
            # the start under way went back to be searched again: not counted yet
            check(e.call("problem.get", {"problem": p})["assemblies"] == 0, "the start not counted")
            # nothing saved by an earlier version: Continue has nothing to ask
            advice = e.call("sliding.resumeAdvice", {"problem": p, "options": find})
            check(not advice["fromStartAlone"] and advice["savedAs"] in ("full", "none"),
                  f"carried on as a new search would go {advice}")
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": find})
            state = wait_state(e, p, ["finished", "error"], start)
        check(state == "finished", f"carried on to its end: {state}")
        note = e.call("solve.status", {"problem": p})["note"]
        check(note is not None and "reached its memory limit of" in note and
              "Settings ▸ Solver can give it more Search memory" in note, f"the note {note!r}")
        e.call("settings.set", {"slideFolder": was, "searchMemoryGB": memory})


@test
def one_solve_of_a_problem_at_a_time(e):
    """Decision 0035: a solve holds its problem's search folders till its run
    ends; the problem in another engine with the same folder is refused
    meanwhile. A copy of it in the document has its own (decision 0044)."""
    with tempfile.TemporaryDirectory() as tmp:
        was = e.call("settings.get")["slideFolder"]
        e.call("settings.set", {"slideFolder": tmp})
        # a search with no solution, far too large to end while this runs
        puzzle = str(FIXTURES / "sliding" / "slide_swapped_fifteen.xmpuzzle")
        p = e.call("document.open", {"path": puzzle})["problems"][0]["id"]
        copy = e.call("problem.duplicate", {"problem": p})["problem"]
        find = {"disassemble": True}
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": find})
        # in one document a second sliding solve starts beside the first
        # (cleanup item 15.4: it was refused, from the time when setting a
        # sliding solve up repainted the shapes the other one reads); the
        # copy has a uid of its own, so search folders of its own
        # (decision 0044)
        second = len(e.events)
        e.call("solve.start", {"problem": copy, "options": find})
        active = ("preparing", "assembling", "draining")
        check(e.call("solve.status", {"problem": p})["state"] in active
              and e.call("solve.status", {"problem": copy})["state"] in active,
              "two sliding solves of one document at once")
        changed_event(e, e.call("solve.abort", {"problem": copy})["revision"])
        wait_state(e, copy, ("idle",), second, timeout=30)
        check(e.call("solve.status", {"problem": p})["state"] in active, "the first goes on")
        other = Engine(e.proc.args[0], e.api)
        try:
            other.call("settings.set", {"slideFolder": tmp})
            q = other.call("document.open", {"path": puzzle})["problems"][0]["id"]
            for method in ("solve.start", "solve.continue", "solve.prepare"):
                refused = other.fails(method, {"problem": q, "options": find}, "io_error")
                check("another solve of this problem is under way" in refused.error["message"],
                      f"{method} in the other engine: {refused}")
            check(other.call("problem.get", {"problem": q})["state"] == "unsolved", "untouched")
            # without the folder nothing is shared: no lock (aborted at once)
            other.call("settings.set", {"slideFolder": ""})
            other.call("solve.start", {"problem": q, "options": find})
            changed_event(other, other.call("solve.abort", {"problem": q})["revision"])
            other.call("settings.set", {"slideFolder": tmp})

            # paused, the first solve lets the folders go: the other engine
            # takes them, and now Continue is refused here
            e.call("solve.pause", {"problem": p})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused", "paused")
            other.call("solve.start", {"problem": q, "options": find})
            e.fails("solve.continue", {"problem": p, "options": find}, "io_error")
            # the copy has a uid of its own, so searches of its own (decision
            # 0044): no lock stands in its way
            e.call("solve.start", {"problem": copy, "options": find})
            changed_event(e, e.call("solve.abort", {"problem": copy})["revision"])
            changed_event(other, other.call("solve.abort", {"problem": q})["revision"])
            # the other's abort over, the copy solves
            e.call("solve.start", {"problem": copy, "options": find})
            changed_event(e, e.call("solve.abort", {"problem": copy})["revision"])
            changed_event(e, e.call("solve.abort", {"problem": p})["revision"])
            other.close()
            check(not other.problems, f"contract problems: {other.problems}")
        finally:
            if other.proc.poll() is None:
                other.proc.kill()
            e.called |= other.called
        e.call("settings.set", {"slideFolder": was})


@test
def sliding_grid_advice(e):
    e.call("document.new", {"grid": "sliding"})
    # three 2x2 blocks on a 4x4 board: a grid of 2 cells
    blocks = []
    for _ in range(3):
        b = e.call("shape.create", {"size": [2, 2, 1]})["shape"]
        e.call("shape.setCells", {"shape": b, "tool": "fixed",
                                  "cells": [[0, 0, 0], [1, 0, 0], [0, 1, 0], [1, 1, 0]]})
        blocks.append(b)
    tray = e.call("sliding.addStartGoal", {"size": [4, 4]})["shape"]
    p = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": p, "shape": tray})
    check(e.call("sliding.gridAdvice", {"problem": p}) == {"grid": 0, "stops": 0, "gridStops": 0,
                                                           "relaxed": False, "relaxedWhy": None},
          "no starts: no grid")
    for b, start, goal in zip(blocks, ([0, 1], [2, 1], [0, 3]), ([2, 3], [0, 3], [2, 1])):
        check(e.call("sliding.place", {"tray": tray, "problem": p, "piece": b, "at": start,
                                       "goal": False})["placed"], "a start")
        check(e.call("sliding.place", {"tray": tray, "problem": p, "piece": b, "at": goal,
                                       "goal": True})["placed"], "a goal")
    a = e.call("sliding.gridAdvice", {"problem": p})
    # each block stops at 9 places on the empty board, 4 of them on the grid
    check({k: a[k] for k in ("grid", "stops", "gridStops")} == {"grid": 2, "stops": 27,
                                                                "gridStops": 12},
          f"the advice {a}")
    # three blocks and no small piece: the relaxed puzzle is the board's own
    check(a["relaxed"] is (a["relaxedWhy"] is None), f"relaxed or why {a}")
    check(e.call("document.get")["problems"][0]["slideGrid"] == 0, "no solve, no grid kept")
    e.fails("sliding.gridAdvice", {"problem": "p999"}, "not_found")
    # no paused solve, so no saved search to carry on from the start alone
    nested = {"disassemble": True, "sliding": {"nestedSlides": True, "optimizedPaths": True}}
    nothing = {"fromStartAlone": False, "savedAs": "none", "fullSaved": False, "carryOn": "none",
               "carry": None, "carryWhy": None, "found": None, "halfBuilt": None}
    check(e.call("sliding.resumeAdvice", {"problem": p}) == nothing, "nothing paused")
    check(e.call("sliding.resumeAdvice", {"problem": p, "options": nested}) == nothing,
          "nothing paused, with nested slides on the grid")
    e.fails("sliding.resumeAdvice", {"problem": "p999"}, "not_found")
    e.fails("sliding.resumeAdvice", {"problem": p, "options": {"sliding": {"nestedSlides": 1}}},
            "invalid_params")

    # a fixed 2x2 block in a corner gives the board a grid of 2; units a and
    # b swap along the bottom row only by b waiting in the pocket above its
    # second cell, which is off the grid
    e.call("document.new", {"grid": "sliding"})
    block = e.call("shape.create", {"size": [2, 2, 1]})["shape"]
    e.call("shape.setCells", {"shape": block, "tool": "fixed",
                              "cells": [[0, 0, 0], [1, 0, 0], [0, 1, 0], [1, 1, 0]]})
    units = []
    for _ in range(2):
        u = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
        e.call("shape.setCells", {"shape": u, "tool": "fixed", "cells": [[0, 0, 0]]})
        units.append(u)
    tray = e.call("sliding.addStartGoal", {"size": [4, 4]})["shape"]
    e.call("shape.setCells", {"shape": tray, "tool": "erase", "cells": [
        [0, 1, 0], [2, 1, 0], [3, 1, 0], [0, 2, 0], [1, 2, 0], [0, 3, 0], [1, 3, 0]]})
    p = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": p, "shape": tray})
    a, b = units
    for piece, start, goal in ((block, [2, 3], [2, 3]), (a, [0, 0], [1, 0]), (b, [1, 0], [0, 0])):
        e.call("sliding.place", {"tray": tray, "problem": p, "piece": piece, "at": start, "goal": False})
        e.call("sliding.place", {"tray": tray, "problem": p, "piece": piece, "at": goal, "goal": True})
    check(e.call("sliding.tray", {"tray": tray, "problem": p})["error"] is None, "solvable")
    a = e.call("sliding.gridAdvice", {"problem": p})
    check(a["grid"] == 2, "a grid of 2")
    check(a["relaxed"] is (a["relaxedWhy"] is None), f"relaxed or why {a}")
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True,
                                                     "sliding": {"optimizedPaths": True}}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved on the grid")
    detail = e.call("problem.get", {"problem": p})
    check(detail["slideGrid"] == 2 and detail["solutions"] == 0, f"no path on the grid {detail}")
    note = e.call("solve.status", {"problem": p})["note"]
    check(note is not None and "2-cell grid" in note and "A full search" in note, f"the note {note}")
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved in full")
    detail = e.call("problem.get", {"problem": p})
    check(detail["slideGrid"] == 0 and detail["solutions"] == 1, f"the full search {detail}")
    rows = e.call("solution.page", {"problem": p, "sortBy": "list", "limit": 10})["rows"]
    check([r["moves"] for r in rows] == [4], f"four moves {rows}")
    e.call("document.new", {"grid": "bricks"})
    q = e.call("problem.create")["problem"]
    e.fails("sliding.gridAdvice", {"problem": q}, "unsupported")
    e.fails("sliding.resumeAdvice", {"problem": q}, "unsupported")


@test
def sliding_resume_advice(e):
    # a board as release v1.8.1 paused it (nested slides, optimized paths): its saved search
    # goes on from the start alone, where this build would search from both ends
    paused = ROOT / "tests" / "data" / "slide_paused_by_v1.8.1"
    name = "slide-cafc026be534476e"
    nested = {"disassemble": True, "sliding": {"nestedSlides": True, "optimizedPaths": True}}
    was = e.call("settings.get")["slideFolder"]
    for again in (False, True):
        with tempfile.TemporaryDirectory() as tmp:
            shutil.copytree(paused / name, pathlib.Path(tmp) / name)
            e.call("settings.set", {"slideFolder": tmp})
            snap = e.call("document.open", {"path": str(paused / "cup_and_blocks.xmpuzzle")})
            p = snap["problems"][0]["id"]
            check(snap["problems"][0]["slideGrid"] == 3, "the grid it was paused with")
            # (the switch to newest moves only would refuse it, and says why)
            alone_why = (f"The saved search in {os.path.join(tmp, name)} cannot be carried on with "
                         "a window of levels: it goes from the start alone, and a window needs a "
                         "search from both ends. It is kept as it is.")
            advice = e.call("sliding.resumeAdvice", {"problem": p, "options": nested})
            check(advice ==
                  {"fromStartAlone": True, "savedAs": "full", "fullSaved": True, "carryOn": "none",
                   "carry": None, "carryWhy": alone_why, "found": None,
                   "halfBuilt": None},
                  f"saved from the start alone {advice}")
            # no move half built in it (a pause at a move's end): nothing told,
            # nothing to drop; a folder not in slideFolder is refused
            folder = os.path.join(tmp, name)
            check(e.call("sliding.halfBuilt", {"folder": folder}) == {"halfBuilt": None},
                  "no half-built move")
            check(e.call("sliding.dropHalfBuilt", {"folder": folder}) ==
                  {"dropped": False, "freedBytes": 0}, "nothing dropped")
            check(sorted(os.listdir(folder)) == sorted(os.listdir(paused / name)) and
                  os.listdir(tmp) == [name], "the saved search as it was")
            e.fails("sliding.halfBuilt", {"folder": str(paused / name)}, "invalid_argument")
            e.fails("sliding.dropHalfBuilt", {"folder": tmp}, "invalid_argument")
            # not the search a solve without the grid looks for: the saved one is
            # found under the boxes that name it (found), nearest first
            plain = {"disassemble": True}
            found = {"options": {"nestedSlides": True, "partialNested": False,
                                 "verticalMoves": False, "anyOrientation": False,
                                 "mirroredOrientations": False, "optimizedPaths": True,
                                 "relaxed": False},
                     "type": "optimized", "storage": "full", "folders": [os.path.join(tmp, name)],
                     "differ": ["nested slides", "optimized paths"]}
            advice = e.call("sliding.resumeAdvice", {"problem": p, "options": plain})
            check({k: v for k, v in advice.items() if k != "found"} ==
                  {"fromStartAlone": False, "savedAs": "none", "fullSaved": False, "carryOn": "none",
                   "carry": None, "carryWhy": None, "halfBuilt": None},
                  f"another search without optimized paths {advice}")
            got = advice["found"]
            check(got is not None and {k: got[k] for k in found} == found and
                  got["depth"] >= 1 and got["bytes"] > 0, f"the search found {got}")
            # another saved search of the problem beside it (a copy, which no
            # box names): the one found is told alone, its own folder and disk
            if got is not None:
                other = pathlib.Path(tmp) / "slide-0123456789abcdef"
                shutil.copytree(paused / name, other)
                beside = e.call("sliding.resumeAdvice", {"problem": p, "options": plain})["found"]
                check(beside == got, f"the search found alone, another beside it {beside} {got}")
                shutil.rmtree(other)
            # one box nearer: only the grid differs
            near = e.call("sliding.resumeAdvice",
                          {"problem": p, "options": {"disassemble": True,
                                                     "sliding": {"nestedSlides": True}}})["found"]
            check(near is not None and near["differ"] == ["optimized paths"] and
                  near["options"] == found["options"], f"found nearer {near}")
            # A solve a file left solving has no run paused in memory, so no
            # refusal of its own: Continue with these options searched from the
            # first move beside the saved search, and threw it away once
            # through. It is refused now, as a solve paused in memory is, and
            # the saved search is kept.
            if not again:
                why = e.fails("solve.continue", {"problem": p, "options": plain},
                              "invalid_argument")
                check("(nested slides, optimized paths)" in str(why) and
                      "Abort, then Solve" in str(why), f"the refusal {why}")
                check(os.listdir(tmp) == [name], "the saved search kept after the refusal")
                check(e.call("problem.get", {"problem": p})["state"] == "solving",
                      "still paused")
            # Efficiency mode: saved with it off; carried on in it, the search from
            # the start alone is refused (it needs one from both ends that keeps
            # every level), nothing searched, the saved search kept: nothing it
            # would make of it (carryOn none, whatever the options say)
            efficient = {"disassemble": True, "sliding": {"nestedSlides": True,
                                                          "optimizedPaths": True,
                                                          "efficiency": True}}
            from_saved = {"disassemble": True, "sliding": {**efficient["sliding"],
                                                           "windowFromSaved": True}}
            for options in (efficient, from_saved):
                check(e.call("sliding.resumeAdvice", {"problem": p, "options": options}) ==
                      {"fromStartAlone": False, "savedAs": "full", "fullSaved": True,
                       "carryOn": "none", "carry": None, "carryWhy": alone_why, "found": None,
                   "halfBuilt": None},
                      f"saved with it off {options}")
            if not again:
                start = len(e.events)
                e.call("solve.continue", {"problem": p, "options": from_saved})
                check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused",
                      "refused, paused")
                note = e.call("solve.status", {"problem": p})["note"]
                check(note is not None and
                      note.startswith("The paused search could not be switched.") and
                      alone_why in note and
                      "Continue it without the switch" in note, f"the note {note!r}")
                check(os.listdir(tmp) == [name], "the saved search kept")
            start = len(e.events)
            e.call("solve.start" if again else "solve.continue", {"problem": p, "options": nested})
            check(wait_state(e, p, ["finished", "error"], start) == "finished", "solved")
            page = e.call("solution.page", {"problem": p})
            check(len(page["rows"]) == 1 and page["rows"][0]["moves"] == 3, f"the solution {page['rows']}")
            check(not os.listdir(tmp), "no saved search left")
            check(e.call("sliding.resumeAdvice", {"problem": p, "options": nested}) ==
                  {"fromStartAlone": False, "savedAs": "none", "fullSaved": False, "carryOn": "none",
                   "carry": None, "carryWhy": None, "found": None, "halfBuilt": None},
                  "nothing paused any more")
            if again:
                # solved again in Efficiency mode: the same moves, its halves told
                # in the progress or not at all (the search is quick)
                start = len(e.events)
                e.call("solve.start", {"problem": p, "options": efficient})
                check(wait_state(e, p, ["finished", "error"], start) == "finished",
                      "solved in Efficiency mode")
                page = e.call("solution.page", {"problem": p})
                check([r["moves"] for r in page["rows"]] == [3], f"the solution {page['rows']}")
                halves = [x["params"]["progress"]["slideHalf"] for x in e.events[start:]
                          if x["method"] == "solve.progress" and x["params"]["problem"] == p]
                check(all(h is None or h["half"] in ("first", "second") for h in halves),
                      f"the halves {halves}")
                check(not os.listdir(tmp), "no saved search left")
            e.call("settings.set", {"slideFolder": was})


@test
def sliding_carried_on_as_relaxed(e):
    # a full search of a board that has the relaxed puzzle, paused with its
    # levels saved (budgets of a byte: out of disk at its first level): what
    # Continue in Efficiency mode would make of it, told before
    # (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md: carryOn relaxed, its depths, the
    # levels and the room), nothing written; then carried on so, its cuts in
    # the progress (slideCarriedFrom), to the board's path; the saved search,
    # no longer needed once the ends of the search made from it have met, is
    # deleted by that search, and the progress and the note say so
    # (slideFreed: the folder and the bytes its files took)
    heart = FIXTURES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    was = e.call("settings.get")
    nested = {"disassemble": True, "sliding": {"nestedSlides": True, "optimizedPaths": True}}
    efficient = {"disassemble": True, "sliding": {**nested["sliding"], "efficiency": True}}
    from_saved = {"disassemble": True, "sliding": {**efficient["sliding"], "windowFromSaved": True}}
    # Free Disk and Continue (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md): with
    # room for the switch beside the saved search, the switch as without it
    free_disk = {"disassemble": True, "sliding": {**from_saved["sliding"], "freeDisk": True}}
    with tempfile.TemporaryDirectory() as tmp:
        def tree():
            return sorted((os.path.relpath(os.path.join(d, n), tmp),
                           os.stat(os.path.join(d, n)).st_size, os.stat(os.path.join(d, n)).st_mtime_ns)
                          for d, dirs, files in os.walk(tmp) for n in dirs + files)
        try:
            p = e.call("document.open", {"path": str(heart)})["problems"][0]["id"]
            # the board has the relaxed puzzle, told before any solve
            grid = e.call("sliding.gridAdvice", {"problem": p})
            check(grid["relaxed"] is True and grid["relaxedWhy"] is None, f"relaxed {grid}")
            # a budget of a few hundred bytes stops it once both ends have a
            # move (at a byte it stops before the goal end began: a search
            # from the start alone, which no window is made from)
            for budget in (3.5e-7, 3e-7, 4e-7, 2.5e-7, 4.5e-7):
                e.call("settings.set", {"slideFolder": tmp, "slideDiskGB": budget,
                                        "searchMemoryGB": 1e-9})
                start = len(e.events)
                e.call("solve.start", {"problem": p, "options": nested})
                check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused",
                      "out of disk, paused")
                advice = e.call("sliding.resumeAdvice", {"problem": p, "options": efficient})
                if advice["carryOn"] != "none":
                    break
                # (paused, an abort throws it all away, as ever)
                e.call("solve.abort", {"problem": p})
            saved = [n for n in os.listdir(tmp) if n.startswith("slide-")]
            check(len(saved) == 1, f"its search saved {saved}")
            status = e.call("solve.status", {"problem": p})
            check(status["progress"]["slideCarriedFrom"] is None and
                  status["progress"]["slideFreed"] is None, "not carried on, nothing deleted")
            # (paused: no level under way, in parts or at once)
            check(status["progress"]["slideParts"] is None, "paused, no level made in parts")
            # (no window of 4 levels or more: no edge to count)
            check(status["progress"]["slideWindowEdge"] is None, "no window's edge")
            check(status["abortKeepsPaused"] is False, "paused: an abort throws it away")
            before = tree()
            full_bytes = sum(size for name, size, _ in before
                             if os.path.dirname(name) == saved[0])
            advice = e.call("sliding.resumeAdvice", {"problem": p, "options": efficient})
            carry = advice["carry"] or {}
            check(advice["savedAs"] == "full" and advice["fullSaved"] is True and
                  advice["carryOn"] == "relaxed" and
                  sum(carry.get("from", [])) >= 1 and carry.get("levels", 0) >= 2 and
                  carry.get("wallLevels") == 0 and carry.get("bytes", 0) > 0 and
                  # (saved in ranked keys, as a solve without the mode saves it on
                  # this board: the switch is one pass, its room the levels' bytes)
                  carry.get("room", 0) == carry.get("bytes", 0) and
                  carry.get("roomFree", 0) < carry.get("room", 0) and
                  "have to be written again in the relaxed puzzle's keys" in (carry.get("roomWhy") or ""),
                  f"the relaxed switch, no room for it {advice}")
            # the disk stop tells Free Disk and Continue, each switch by its own
            # room check: the relaxed one as Continue's plan of it does
            stop = status["slideDiskStop"] or {}
            told = stop.get("freeDiskRelaxed") or {}
            own = stop.get("freeDisk") or {}
            check(stop.get("byLimit") is True and told == carry.get("freeDisk") and
                  all(f.get("helps") is (f.get("needBytes", 1) <= f.get("roomBytes", 0)) and
                      (f.get("helps") or f.get("cuts")) for f in (told, own)) and
                  # (a budget of a few hundred bytes: no room even with the cut)
                  told.get("helps") is False and told.get("needBytes", 0) > told.get("roomBytes", 0) and
                  # (optimized paths: Efficiency mode's window of 3, both)
                  told.get("window") == 3 and own.get("window") == 3,
                  f"Free Disk and Continue told at the stop {stop} {carry}")
            # the same whatever the options say of windowFromSaved, and none
            # where Efficiency mode plays no part (no nested slides)
            check(e.call("sliding.resumeAdvice", {"problem": p, "options": from_saved}) == advice,
                  "with windowFromSaved")
            plain = e.call("sliding.resumeAdvice",
                           {"problem": p, "options": {"disassemble": True,
                                                      "sliding": {"optimizedPaths": True}}})
            check(plain["carryOn"] == "none" and plain["carry"] is None, f"no nested slides {plain}")
            e.call("settings.set", {"slideDiskGB": 0, "searchMemoryGB": was["searchMemoryGB"]})
            roomy = e.call("sliding.resumeAdvice", {"problem": p, "options": efficient})
            check(roomy["carryOn"] == "relaxed" and roomy["carry"]["roomWhy"] is None and
                  roomy["carry"]["roomFree"] >= roomy["carry"]["room"] and
                  roomy["carry"]["from"] == carry.get("from"), f"room for it {roomy}")
            check(tree() == before, "nothing written by the advice")
            check(roomy["carry"]["freeDisk"]["helps"] is True and
                  roomy["carry"]["freeDisk"]["cuts"] is False, f"room beside it {roomy}")
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": free_disk})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "finished",
                  "carried on to its end")
            status = e.call("solve.status", {"problem": p})
            progress = status["progress"]
            check(progress["slideCarriedFrom"] == carry.get("from") and progress["slideRewrite"] is None,
                  f"carried on from the saved search's depths {progress['slideCarriedFrom']}")
            check(progress["slideFreed"] == {"folder": os.path.join(tmp, saved[0]), "bytes": full_bytes,
                                             "window": 0}
                  and full_bytes > 0, f"the saved search deleted, and told {progress['slideFreed']}")
            check(status["abortKeepsPaused"] is False, "finished: nothing to keep")
            check(e.call("sliding.resumeAdvice", {"problem": p, "options": nested})["fullSaved"] is False,
                  "nothing saved with Efficiency mode off any more")
            check((status["note"] or "").endswith(
                f" in {os.path.join(tmp, saved[0])}) is no longer needed and was deleted."),
                f"and in the note {status['note']!r}")
            freed = [x["params"]["progress"]["slideFreed"] for x in e.events[start:]
                     if x["method"] == "solve.progress" and x["params"]["problem"] == p]
            check(all(f is None or f == progress["slideFreed"] for f in freed),
                  f"told in the progress events as it is {freed}")
            told = [x["params"]["progress"]["slideRewrite"] for x in e.events[start:]
                    if x["method"] == "solve.progress" and x["params"]["problem"] == p]
            check(all(r is None or (r["end"] in ("start", "goal") and r["written"] < r["levels"])
                      for r in told), f"the levels told as they are written again {told}")
            page = e.call("solution.page", {"problem": p})
            check([r["moves"] for r in page["rows"]] == [3], f"the board's path {page['rows']}")
            check(not os.listdir(tmp), "no saved search left")
        finally:
            e.call("settings.set", {"slideFolder": was["slideFolder"], "slideDiskGB": was["slideDiskGB"],
                                    "searchMemoryGB": was["searchMemoryGB"]})


def _stopped_by_disk(e, p, tmp, options, advice_options, wanted, budgets):
    """Solves `p` with `options` on disk budgets of a few hundred bytes until
    one pauses it with a search saved that resumeAdvice with `advice_options`
    tells `wanted` of (carryOn); its advice. Each that does not is aborted."""
    for budget in budgets:
        e.call("settings.set", {"slideFolder": tmp, "slideDiskGB": budget, "searchMemoryGB": 1e-9})
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": options})
        if wait_state(e, p, ["paused", "finished", "error"], start) != "paused":
            # (through on this budget, or stopped before both ends began)
            continue
        advice = e.call("sliding.resumeAdvice", {"problem": p, "options": advice_options})
        if advice["carryOn"] == wanted:
            return advice
        e.call("solve.abort", {"problem": p})
    raise ContractError(f"no budget stopped it so that the switch is {wanted}")


@test
def sliding_switches_by_type_and_storage(e):
    # The search type apart from its storage (docs/PLAN_FINISHED/SLIDE-SWITCH-
    # PLAN.md, stage 6a): relaxed and newestOnly. Efficiency mode is the two
    # together: Continue's advice is the same for both, and a search saved with
    # the mode is carried on by them. At a disk stop, Free Disk and Continue
    # that keeps the board's puzzle is newestOnly with windowFromSaved and
    # freeDisk: told by the stop as by the advice, then carried on so to the
    # path, the saved search deleted (slideFreed, window 0).
    heart = FIXTURES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    was = e.call("settings.get")
    nested = {"disassemble": True, "sliding": {"nestedSlides": True, "optimizedPaths": True}}
    efficient = {"disassemble": True, "sliding": {**nested["sliding"], "efficiency": True}}
    split = {"disassemble": True, "sliding": {**nested["sliding"], "relaxed": True, "newestOnly": True}}
    newest = {"disassemble": True, "sliding": {**nested["sliding"], "newestOnly": True}}
    own_switch = {"disassemble": True, "sliding": {**newest["sliding"], "windowFromSaved": True,
                                                   "freeDisk": True}}
    budgets = (3.5e-7, 3e-7, 4e-7, 2.5e-7, 4.5e-7)
    try:
        with tempfile.TemporaryDirectory() as tmp:
            p = e.call("document.open", {"path": str(heart)})["problems"][0]["id"]
            relaxed_advice = _stopped_by_disk(e, p, tmp, nested, efficient, "relaxed", budgets)
            check(e.call("sliding.resumeAdvice", {"problem": p, "options": split}) == relaxed_advice,
                  "Efficiency mode's advice is the relaxed puzzle's with newest moves only")
            advice = e.call("sliding.resumeAdvice", {"problem": p, "options": newest})
            carry = advice["carry"] or {}
            stop = e.call("solve.status", {"problem": p})["slideDiskStop"] or {}
            check(advice["savedAs"] == "full" and advice["fullSaved"] is True and
                  advice["carryOn"] == "linked" and advice["carryWhy"] is None and
                  carry.get("window") == 0 and (carry.get("freeDisk") or {}).get("window") == 3 and
                  stop.get("freeDisk") == carry.get("freeDisk") and
                  stop.get("freeDiskRelaxed") == (relaxed_advice["carry"] or {}).get("freeDisk"),
                  f"the board's own window, told as the stop tells it {advice} {stop}")
            e.call("settings.set", {"slideDiskGB": 0, "searchMemoryGB": was["searchMemoryGB"]})
            saved = os.listdir(tmp)
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": own_switch})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "finished",
                  "Free Disk and Continue, the board's own window, to the path")
            status = e.call("solve.status", {"problem": p})
            freed = status["progress"]["slideFreed"] or {}
            check(freed.get("folder") == os.path.join(tmp, saved[0]) and freed.get("window") == 0,
                  f"the saved search deleted {freed}")
            check("other search options" not in (status["note"] or ""), f"the note {status['note']!r}")
            page = e.call("solution.page", {"problem": p})
            check([r["moves"] for r in page["rows"]] == [3], f"the board's path {page['rows']}")
            check(not os.listdir(tmp), "no saved search left")
            # saved with Efficiency mode, carried on with the relaxed puzzle and
            # newest moves only: the same search, nothing refused or made beside it
            _stopped_by_disk(e, p, tmp, efficient, split, "none",
                             (1e-7, 1.5e-7, 2e-7) + budgets)
            advice = e.call("sliding.resumeAdvice", {"problem": p, "options": split})
            check(advice["savedAs"] == "efficiency" and advice["carryWhy"] is None,
                  f"saved with the mode, found by the two {advice}")
            check(e.call("sliding.resumeAdvice", {"problem": p, "options": efficient}) == advice,
                  "and told the same as the mode")
            saved = os.listdir(tmp)
            check(len(saved) == 1, f"the mode's search saved {saved}")
            e.call("settings.set", {"slideDiskGB": 0, "searchMemoryGB": was["searchMemoryGB"]})
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": split})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "finished",
                  "carried on by the two to the path")
            note = e.call("solve.status", {"problem": p})["note"] or ""
            check("other search options" not in note and "could not be carried on" not in note,
                  f"the note {note!r}")
            page = e.call("solution.page", {"problem": p})
            check([r["moves"] for r in page["rows"]] == [3], f"the path {page['rows']}")
            check(not os.listdir(tmp), "no saved search left")
    finally:
        e.call("settings.set", {"slideFolder": was["slideFolder"], "slideDiskGB": was["slideDiskGB"],
                                "searchMemoryGB": was["searchMemoryGB"]})


@test
def sliding_full_search_window_of_four(e):
    # A full search (no optimized paths) with nested slides from both ends,
    # stopped by the disk: its stop offers Free Disk and Continue with a
    # window of 4, which newestOnly with windowFromSaved and freeDisk makes
    # (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 4): told by the advice as
    # by the stop, carried on to the full search's 47 moves, the window's edge
    # told (slideWindowEdge, its count 0).
    nested_board = FIXTURES / "sliding" / "test_sliding_nested.xmpuzzle"
    was = e.call("settings.get")
    full = {"disassemble": True, "sliding": {"nestedSlides": True}}
    newest = {"disassemble": True, "sliding": {"nestedSlides": True, "newestOnly": True}}
    switch = {"disassemble": True, "sliding": {**newest["sliding"], "windowFromSaved": True,
                                               "freeDisk": True}}
    try:
        with tempfile.TemporaryDirectory() as tmp:
            p = e.call("document.open", {"path": str(nested_board)})["problems"][0]["id"]
            advice = _stopped_by_disk(e, p, tmp, full, newest, "linked", (3e-5, 2e-5, 5e-5))
            carry = advice["carry"] or {}
            stop = e.call("solve.status", {"problem": p})["slideDiskStop"] or {}
            check((carry.get("freeDisk") or {}).get("window") == 4 and
                  stop.get("freeDisk") == carry.get("freeDisk") and stop.get("freeDiskRelaxed") is None,
                  f"the window of 4, told as the stop tells it {advice} {stop}")
            e.call("settings.set", {"slideDiskGB": 0, "searchMemoryGB": was["searchMemoryGB"]})
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": switch})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "finished",
                  "carried on with a window of 4 to the path")
            edges = [x["params"]["progress"]["slideWindowEdge"] for x in e.events[start:]
                     if x["method"] == "solve.progress" and x["params"]["problem"] == p]
            check(any(x is not None for x in edges) and
                  all(x is None or x == {"window": 4, "repeats": 0} for x in edges),
                  f"the window's edge told {edges[-5:]}")
            page = e.call("solution.page", {"problem": p})
            check([r["moves"] for r in page["rows"]] == [47], f"the full search's moves {page['rows']}")
            check(not os.listdir(tmp), "no saved search left")
    finally:
        e.call("settings.set", {"slideFolder": was["slideFolder"], "slideDiskGB": was["slideDiskGB"],
                                "searchMemoryGB": was["searchMemoryGB"]})


@test
def sliding_relaxed_from_window(e):
    # The later relaxed switch (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer
    # 2): a search with newest moves only of the heart (one or two empty
    # cells), stopped by the disk, then Continue with the type changed to
    # Relaxed (relaxed, relaxedFromWindow, windowFromSaved): told before
    # (carryOn relaxed, its window 3), carried on as the relaxed puzzle's from
    # its depths (slideCarriedFrom) to the path, the search it was made from
    # deleted and told so (slideFreed, window 3; the note's words).
    heart = FIXTURES / "sliding" / "slide_relaxed_heart.xmpuzzle"
    was = e.call("settings.get")
    newest = {"disassemble": True, "sliding": {"nestedSlides": True, "optimizedPaths": True,
                                               "newestOnly": True}}
    relaxed = {"disassemble": True, "sliding": {**newest["sliding"], "relaxed": True}}
    switch = {"disassemble": True, "sliding": {**relaxed["sliding"], "windowFromSaved": True,
                                               "relaxedFromWindow": True}}
    try:
        with tempfile.TemporaryDirectory() as tmp:
            p = e.call("document.open", {"path": str(heart)})["problems"][0]["id"]
            advice = _stopped_by_disk(e, p, tmp, newest, switch, "relaxed",
                                      (3.5e-7, 3e-7, 4e-7, 2.5e-7, 4.5e-7, 5e-7, 6e-7))
            carry = advice["carry"] or {}
            check(advice["savedAs"] == "window" and carry.get("window") == 3 and
                  carry.get("levels", 0) >= 2 and carry.get("freeDisk") is None and
                  advice["carryWhy"] is None,
                  f"told before {advice}")
            # (without relaxedFromWindow it would be carried on as it is)
            plain = e.call("sliding.resumeAdvice", {"problem": p, "options": relaxed})
            check(plain["carryOn"] == "none" and plain["savedAs"] == "window", f"as it is {plain}")
            saved = os.listdir(tmp)
            e.call("settings.set", {"slideDiskGB": 0, "searchMemoryGB": was["searchMemoryGB"]})
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": switch})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "finished",
                  "carried on as the relaxed puzzle's to the path")
            status = e.call("solve.status", {"problem": p})
            progress = status["progress"]
            freed = progress["slideFreed"] or {}
            check(progress["slideCarriedFrom"] == carry.get("from") and
                  freed.get("folder") == os.path.join(tmp, saved[0]) and freed.get("window") == 3,
                  f"carried on from its depths, the search deleted {progress}")
            check("The search that kept only its newest 3 levels at each end (" in (status["note"] or ""),
                  f"the note {status['note']!r}")
            page = e.call("solution.page", {"problem": p})
            check([r["moves"] for r in page["rows"]] == [3], f"the board's path {page['rows']}")
            check(not os.listdir(tmp), "no saved search left")
    finally:
        e.call("settings.set", {"slideFolder": was["slideFolder"], "slideDiskGB": was["slideDiskGB"],
                                "searchMemoryGB": was["searchMemoryGB"]})


@test
def sliding_continue_starts_over(e):
    # the board v1.8.1 paused, its one start waiting: Continue carries its saved
    # search on while the folder holds it, and would search all over again once
    # the folder is gone (deleted from the cache), as Solve would
    paused = ROOT / "tests" / "data" / "slide_paused_by_v1.8.1"
    name = "slide-cafc026be534476e"
    was = e.call("settings.get")["slideFolder"]
    try:
        for kept in (True, False):
            with tempfile.TemporaryDirectory() as tmp:
                if kept:
                    shutil.copytree(paused / name, pathlib.Path(tmp) / name)
                e.call("settings.set", {"slideFolder": tmp})
                snap = e.call("document.open", {"path": str(paused / "cup_and_blocks.xmpuzzle")})
                p = snap["problems"][0]["id"]
                check(e.call("problem.get", {"problem": p})["state"] == "solving", "left solving")
                st = e.call("solve.status", {"problem": p})
                check(st["continueStartsOver"] is (not kept),
                      f"the saved search {'kept' if kept else 'gone'}: {st['continueStartsOver']}")
                if not kept:
                    # Continue searches the start from the beginning, to its end
                    start = len(e.events)
                    e.call("solve.continue", {"problem": p, "options": {"disassemble": True}})
                    check(wait_state(e, p, ["finished", "error"], start) == "finished", "solved")
                    check(e.call("solve.status", {"problem": p})["continueStartsOver"] is False,
                          "nothing paused any more")
        e.call("document.new", {"grid": "bricks"})
        q = e.call("problem.create")["problem"]
        check(e.call("solve.status", {"problem": q})["continueStartsOver"] is False, "another grid")
    finally:
        e.call("settings.set", {"slideFolder": was})


@test
def sliding_disk_stop(e):
    # a search whose next level would not fit the disk it may take stops,
    # saved, and solve.status says what that level needs (decision 0054)
    was = e.call("settings.get")
    try:
        with tempfile.TemporaryDirectory() as tmp:
            e.call("settings.set", {"slideFolder": tmp, "slideDiskGB": 0.000001, "searchMemoryGB": 0.000001})
            snap = e.call("document.open", {"path": str(FIXTURES / "test_sliding_solver.xmpuzzle")})
            p = snap["problems"][0]["id"]
            check(e.call("solve.status", {"problem": p})["slideDiskStop"] is None, "none before a run")
            start = len(e.events)
            e.call("solve.start", {"problem": p, "options": {"disassemble": True}})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused", "paused for the disk")
            st = e.call("solve.status", {"problem": p})
            stop = st["slideDiskStop"]
            check(stop is not None and stop["byLimit"] is True and stop["needBytes"] > 0 and
                  stop["freeBytes"] == 0 and isinstance(stop["offload"], bool) and stop["movableBytes"] >= 0,
                  f"the stop {stop}")
            # (no nested slides: no switch to newest moves only)
            check(stop["freeDisk"] is None and stop["freeDiskRelaxed"] is None,
                  f"no Free Disk and Continue {stop}")
            check(st["note"] is not None and "its next move needs about" in st["note"], f"the note {st['note']!r}")
            e.call("solve.abort", {"problem": p})
            check(e.call("solve.status", {"problem": p})["slideDiskStop"] is None, "none once aborted")
    finally:
        e.call("settings.set", {"slideFolder": was["slideFolder"], "slideDiskGB": was["slideDiskGB"],
                                "searchMemoryGB": was["searchMemoryGB"]})


@test
def sliding_continue_as_it_ran(e):
    # a search paused in memory with its levels saved: solve.continue without
    # options carries it on as it ran, and options that name another search
    # (it would begin at the first move, the saved one left behind) are refused
    was = e.call("settings.get")["slideFolder"]
    with tempfile.TemporaryDirectory() as tmp:
        folders = lambda: sorted(n for n in os.listdir(tmp)
                                 if n.startswith("slide-") and os.path.isdir(os.path.join(tmp, n)))
        try:
            e.call("settings.set", {"slideFolder": tmp})
            snap = e.call("document.open",
                          {"path": str(FIXTURES / "sliding" / "slide_swapped_fifteen.xmpuzzle")})
            p = snap["problems"][0]["id"]
            # nested slides are not the default: the defaults name another search
            ran = {"disassemble": True, "sliding": {"nestedSlides": True}}
            searching = lambda x: (x["problem"] == p and x["progress"]["stage"] == "search"
                                   and x["progress"]["searched"] > 0)

            def to_save_point(start):
                e.wait_event("solve.progress", searching, timeout=600, start=start)
                e.call("solve.savePoint", {"problem": p})
                check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused",
                      "paused at the save point")
                progress = e.call("solve.status", {"problem": p})["progress"]
                check(progress["atSavePoint"] and progress["slidePickingUp"] is False and
                      progress["slidePickingUpMs"] == 0 and progress["slidePhase"] is None,
                      f"at the save point {progress}")
                # the parts of a move that visit nothing, as the run told them:
                # never more done than their total
                parts = [x["params"]["progress"]["slidePhase"] for x in e.events[start:]
                         if x["method"] == "solve.progress" and x["params"]["problem"] == p]
                check(all(ph is None or ph["done"] <= ph["total"] for ph in parts),
                      f"the parts told {[ph for ph in parts if ph is not None]}")

            start = len(e.events)
            e.call("solve.start", {"problem": p, "options": ran})
            to_save_point(start)
            one = folders()
            check(len(one) == 1, f"its search saved {one}")
            deep = e.call("problem.get", {"problem": p})["searchDepth"]
            check(deep > 0, "some moves deep")

            # other search options: refused, and nothing is touched
            for other in ({"disassemble": True},
                          {"disassemble": True, "sliding": {"nestedSlides": True, "verticalMoves": True}}):
                err = e.fails("solve.continue", {"problem": p, "options": other}, "invalid_argument")
                check("the paused search was made with other search options" in str(err) and
                      "Abort, then Solve" in str(err), f"told why {err}")
            check(e.call("solve.status", {"problem": p})["state"] == "paused", "still paused")
            check(folders() == one, "the saved search as it was")

            # without options: as it ran, the same search a level further
            start = len(e.events)
            e.call("solve.continue", {"problem": p})
            to_save_point(start)
            check(folders() == one, f"the same search carried on {folders()}")
            check(e.call("problem.get", {"problem": p})["searchDepth"] > deep, "deeper")

            # its own options again, with what names no search changed: taken
            start = len(e.events)
            e.call("solve.continue", {"problem": p, "options": {**ran, "keepAtMost": 5}})
            to_save_point(start)
            check(folders() == one, "the same search with another limit")

            e.call("solve.abort", {"problem": p})
            check(folders() == [], "thrown away with the solve")
            # nothing paused in memory: without options the defaults, as solve.start has them.
            # They search no path (Find Solutions is off), so the run is over at once: its end
            # is waited for. An abort sent after its first state raced that end, and lost on a
            # loaded machine ("no solve under way").
            start = len(e.events)
            e.call("solve.continue", {"problem": p})
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "finished",
                  "the defaults' run ends")
        finally:
            e.call("settings.set", {"slideFolder": was})


def check_slide_move(progress):
    """A progress's move under way (SolveProgress.slideMove) holds together."""
    m = progress["slideMove"]
    check(m["level"] >= 1, f"the move {m}")
    forecast = progress["slideForecast"]
    depth = forecast["depth"] if forecast is not None else 0
    if m["made"]:
        # the move just made, the search not past its end (its time is told
        # a moment after the move is told as made)
        check(m["part"] == 0 and m["level"] in (depth, depth + 1),
              f"the move made last {m} {forecast}")
    else:
        check(m["level"] == depth + 1, f"the move after the moves timed {m} {forecast}")
    if m["kept"] is not None:
        # a pause keeps the move's work (D.8): it cuts the move, loses no more than its time,
        # and keeps at least this run's work on it
        check(m["cut"] and m["lostMs"] <= m["runningMs"] and m["kept"]["workMs"] >= m["runningMs"],
              f"what a pause keeps {m}")
    else:
        check(m["lostMs"] == (m["runningMs"] if m["cut"] else 0), f"what a pause loses {m}")
    check((m["leftMs"] is None) == (m["leftFrom"] is None), f"the time left and its basis {m}")
    check(m["leftMs"] is None or m["leftMs"] > 0, f"never nothing left of a move under way {m}")
    check(m["done"] <= m["total"] and m["part"] <= m["parts"], f"the counts {m}")
    check((m["parts"] == 0) == (m["part"] == 0) and (m["parts"] != 0 or m["total"] == 0),
          f"between two moves, or in one {m}")
    if m["part"] == 0:
        check(m["runningMs"] == 0 and not m["cut"] and m["leftMs"] is None,
              f"between two moves nothing runs, nothing is lost, no time left is told {m}")
    else:
        # the move's own time: no more than the time since the move before ended
        check(forecast is None or m["runningMs"] <= forecast["runningMs"],
              f"the move's own time {m} {forecast}")


@test
def sliding_pause_at_level_end(e):
    """solve.pauseAtLevelEnd (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md,
    stage 2): asked and taken back while a level runs; the run then pauses at
    a level's end, saved, and says so (pausedAtLevelEnd, never atSavePoint);
    solve.pause meanwhile wins; refused with no run, on another grid and
    where the run cannot wait. The tray of fifteen with a swap no sliding
    makes searches on: its levels are long enough to ask in."""
    was = e.call("settings.get")["slideFolder"]
    snap = e.call("document.open", {"path": str(FIXTURES / "sliding" / "slide_swapped_fifteen.xmpuzzle")})
    p = snap["problems"][0]["id"]
    find = {"disassemble": True}
    for on in (True, False):
        e.fails("solve.pauseAtLevelEnd", {"problem": p, "on": on}, "invalid_state")
    e.fails("solve.pauseAtLevelEnd", {"problem": "p999", "on": True}, "not_found")
    status = lambda: e.call("solve.status", {"problem": p})
    progress = lambda: status()["progress"]

    def ask(on):
        """solve.pauseAtLevelEnd while the run goes, which may have paused
        at a level's end just before (then no run is under way)."""
        try:
            e.call("solve.pauseAtLevelEnd", {"problem": p, "on": on})
        except RpcFailure as f:
            check(f.errc == "invalid_state" and status()["state"] == "paused", f"refused: {f}")
    with tempfile.TemporaryDirectory() as tmp:
        try:
            e.call("settings.set", {"slideFolder": tmp})
            start = len(e.events)
            e.call("solve.start", {"problem": p, "options": find})
            # the move under way, told while a level expands
            told = e.wait_event("solve.progress", lambda x: x["problem"] == p and
                                x["progress"]["slideMove"] is not None and
                                x["progress"]["slideMove"]["total"] > 0 and
                                x["progress"]["slideCanWait"], start=start, timeout=600)["progress"]
            check(told["stage"] == "search" and told["slidePauseAtEnd"] is False, f"searching {told}")
            check(told["slideMove"]["part"] >= 1, f"a part under way {told['slideMove']}")
            check_slide_move(told)
            # with a slideFolder a pause keeps the work of the level it cuts (D.8)
            check(told["slideMove"]["kept"] is not None or not told["slideMove"]["cut"],
                  f"a pause keeps the level's work {told['slideMove']}")

            # asked, then taken back before the level ends: the run goes on as
            # if it had never been asked (a level that ends between the two
            # pauses the run there, as it must: carried on, and asked again)
            for attempt in range(20):
                e.call("solve.pauseAtLevelEnd", {"problem": p, "on": True})
                # asked again: taken, nothing changes
                ask(True)
                ask(False)
                g = progress()
                if g["stage"] == "search" and not g["slidePauseAtEnd"]:
                    break
                check(g["stage"] in ("stopping", "paused") and g["slideCanWait"] is False,
                      f"the level ended between the two: pausing there {g}")
                if g["stage"] == "stopping":
                    check(g["stopKind"] == "pause" and g["slidePauseAtEnd"], f"a pause {g}")
                check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused", "paused")
                check(progress()["pausedAtLevelEnd"], "at the level's end")
                start = len(e.events)
                e.call("solve.continue", {"problem": p})
                e.wait_event("solve.progress", lambda x: x["problem"] == p and x["progress"]["slideCanWait"],
                             start=start, timeout=600)
            else:
                raise ContractError("every level ended between the call and its taking back")
            check(g["slideCanWait"] and g["stage"] == "search", f"taken back {g}")
            # two more levels, and no pause
            level = g["slideMove"]["level"] if g["slideMove"] is not None else 1
            went = start
            start = len(e.events)
            method, params = e.wait_first(
                [("solve.progress", lambda x: x["problem"] == p and x["progress"]["slideMove"] is not None
                  and x["progress"]["slideMove"]["level"] >= level + 2),
                 ("solve.state", lambda x: x["problem"] == p and x["state"] in ("paused", "finished", "error"))],
                start=start, timeout=600)
            check(method == "solve.progress", f"the run went on {method} {params}")
            # every move it told held together
            moves = [x["params"]["progress"] for x in e.events[went:]
                     if x["method"] == "solve.progress" and x["params"]["problem"] == p
                     and x["params"]["progress"]["slideMove"] is not None]
            for g in moves:
                check_slide_move(g)

            # asked, and kept: the run pauses at the end of the level under way
            g = progress()
            check(g["slideMove"] is not None and g["slideCanWait"], f"a level under way {g}")
            level = g["slideMove"]["level"]
            start = len(e.events)
            e.call("solve.pauseAtLevelEnd", {"problem": p, "on": True})
            # asked; or, on a busy machine, the level already ended and the
            # run paused there before this status
            g = progress()
            check(g["slidePauseAtEnd"] or g["pausedAtLevelEnd"], f"asked {g}")
            # the level under way now, if the run still goes: it pauses at
            # this one's end at the latest (one more where a level ended as
            # the progress was read, before it named the next)
            last = g["slideMove"]["level"] if g["slideMove"] is not None else None
            check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused", "paused at the level's end")
            st = status()
            g = st["progress"]
            check(g["stage"] == "paused" and g["pausedAtLevelEnd"] is True and g["atSavePoint"] is False,
                  f"paused at the level's end {g}")
            check(g["slideMove"] is None and not g["slideCanWait"] and not g["slidePauseAtEnd"],
                  f"no run: no move, nothing asked {g}")
            # the move the progress named finished: the pause is taken at
            # its end, whether it was under way, to come or just made as the
            # progress was read. Levels may end between the progress and the
            # call on a busy machine, so the move seen after the call bounds
            # it from above, where there is one (one more where the wish
            # landed in the moment between a move's end let pass and the
            # progress naming the next)
            depth = e.call("problem.get", {"problem": p})["searchDepth"]
            check(depth >= level and (last is None or depth <= last + 1),
                  f"saved after move {level} (then {last}): {depth}")
            for on in (True, False):
                e.fails("solve.pauseAtLevelEnd", {"problem": p, "on": on}, "invalid_state")

            # carried on, asked, then paused: solve.pause wins, and the run's end
            # does not say it paused at the level's end (a level that ends
            # between the two calls pauses the run there first, as it must:
            # carried on, and asked again)
            for attempt in range(20):
                start = len(e.events)
                e.call("solve.continue", {"problem": p})
                e.wait_event("solve.progress", lambda x: x["problem"] == p and x["progress"]["slideCanWait"],
                             start=start, timeout=600)
                e.call("solve.pauseAtLevelEnd", {"problem": p, "on": True})
                try:
                    e.call("solve.pause", {"problem": p})
                except RpcFailure as f:
                    check(f.errc == "invalid_state" and status()["state"] == "paused", f"refused: {f}")
                check(wait_state(e, p, ["paused", "finished", "error"], start) == "paused", "paused")
                g = progress()
                if not g["pausedAtLevelEnd"]:
                    break
            else:
                raise ContractError("every level ended between the wish and solve.pause")
            check(g["pausedAtLevelEnd"] is False and g["atSavePoint"] is False, f"paused by solve.pause {g}")
            e.call("solve.abort", {"problem": p})

            # a run with no folder to save in cannot wait: refused, and taking
            # back (nothing) is taken
            e.call("settings.set", {"slideFolder": ""})
            start = len(e.events)
            e.call("solve.start", {"problem": p, "options": find})
            g = e.wait_event("solve.progress", lambda x: x["problem"] == p and x["progress"]["searched"] > 0,
                             start=start, timeout=600)["progress"]
            check(g["slideCanWait"] is False, f"no folder: it cannot wait {g}")
            e.fails("solve.pauseAtLevelEnd", {"problem": p, "on": True}, "unsupported")
            e.call("solve.pauseAtLevelEnd", {"problem": p, "on": False})
            check(progress()["slidePauseAtEnd"] is False, "nothing asked")
            e.call("solve.abort", {"problem": p})
        finally:
            e.call("settings.set", {"slideFolder": was})

    # another grid: refused, with a run or not
    q, _, _ = domino_box(e, 2, 4, 5)
    e.fails("solve.pauseAtLevelEnd", {"problem": q, "on": True}, "unsupported")
    start = len(e.events)
    e.call("solve.start", {"problem": q, "options": {"disassemble": True, "threads": 1}})
    if wait_state(e, q, ("assembling", "finished"), start) == "assembling":
        e.fails("solve.pauseAtLevelEnd", {"problem": q, "on": True}, "unsupported")
        e.fails("solve.pauseAtLevelEnd", {"problem": q, "on": False}, "unsupported")
        g = e.call("solve.status", {"problem": q})["progress"]
        check(g["slideMove"] is None and not g["slideCanWait"] and not g["slidePauseAtEnd"],
              f"an assembly run tells no move {g}")
        e.call("solve.abort", {"problem": q})


@test
def sliding_saved_while_searching(e):
    """document.save beside a sliding search (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md,
    step 4.5): the search goes on, never paused by it, and the file holds the
    solve as of its last finished move (kind move); a rescue copy is written
    beside it too. The file opened in a second engine on the same folder,
    once the first engine's run is paused (decision 0035: one solve of a
    problem in a folder at a time): paused at the move written, and its
    Continue takes the saved search up from the folder, deeper than the
    file, not from the first move. The tray of fifteen with a swap no
    sliding makes searches on, a move at a time."""
    was = e.call("settings.get")["slideFolder"]
    with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as out:
        folders = lambda: sorted(n for n in os.listdir(tmp)
                                 if n.startswith("slide-") and os.path.isdir(os.path.join(tmp, n)))
        saved = pathlib.Path(out) / "searching.xmpuzzle"
        try:
            e.call("settings.set", {"slideFolder": tmp})
            snap = e.call("document.open",
                          {"path": str(FIXTURES / "sliding" / "slide_swapped_fifteen.xmpuzzle")})
            p = snap["problems"][0]["id"]
            find = {"disassemble": True}
            start = len(e.events)
            e.call("solve.start", {"problem": p, "options": find})
            e.wait_event("solve.progress", lambda x: x["problem"] == p and x["progress"]["searchDepth"] >= 3,
                         start=start, timeout=600)
            r = e.call("document.save", {"path": str(saved)})
            check(len(r["solving"]) == 1, f"one problem solving {r}")
            s = r["solving"][0]
            # (the search tells its depth a moment before the session counts the move)
            check(s["problem"] == p and s["kind"] == "move" and s["why"] is None and
                  s["move"] is not None and s["move"] >= 2 and s["ageMs"] > 0, f"as of its last move {s}")
            written = s["move"]
            st = e.call("solve.status", {"problem": p})
            check(st["state"] == "assembling" and st["progress"]["stage"] == "search", f"the search goes on {st}")
            check(e.call("document.get")["dirty"], "unsaved: the search goes on past the file")
            rev = e.call("document.get")["revision"]
            e.call("document.saveRescue", {"path": str(pathlib.Path(out) / "rescue.xmpuzzle"), "revision": rev})
            # two moves more, never paused
            method, params = e.wait_first(
                [("solve.progress", lambda x: x["problem"] == p and x["progress"]["searchDepth"] >= written + 2),
                 ("solve.state", lambda x: x["problem"] == p and x["state"] in ("paused", "finished", "error"))],
                start=start, timeout=600)
            check(method == "solve.progress", f"the search went on after the save {method} {params}")
            e.call("solve.pause", {"problem": p})
            check(wait_state(e, p, ("paused", "finished", "error"), start) == "paused", "paused")
            searches = folders()
            check(len(searches) == 1, f"its search saved {searches}")
            deeper = e.call("problem.get", {"problem": p})["searchDepth"]
            check(deeper > written, f"paused deeper than the file: {deeper} after {written}")

            e2 = Engine(e.proc.args[0], e.api)
            try:
                e2.call("settings.set", {"slideFolder": tmp})
                q = e2.call("document.open", {"path": str(saved)})["problems"][0]["id"]
                d = e2.call("problem.get", {"problem": q})
                check(d["state"] == "solving" and d["savedPosition"] and d["searchDepth"] == written,
                      f"paused at the move written: {d['state']}, depth {d['searchDepth']}")
                start2 = len(e2.events)
                e2.call("solve.continue", {"problem": q, "options": find})
                g = e2.wait_event("solve.progress", lambda x: x["problem"] == q and
                                  x["progress"]["slideMove"] is not None, start=start2, timeout=600)["progress"]
                check(g["slideMove"]["level"] > deeper, f"the folder's search taken up {g['slideMove']}")
                check(folders() == searches, f"the same search carried on {folders()}")
                e2.call("solve.pause", {"problem": q})
                check(wait_state(e2, q, ("paused", "finished", "error"), start2) == "paused", "paused again")
                e2.close()
            except Exception:
                if e2.proc.poll() is None:
                    e2.proc.kill()
                raise
            e.call("solve.abort", {"problem": p})
        finally:
            e.call("settings.set", {"slideFolder": was})


@test
def sliding_start_goal_shapes(e):
    e.call("document.new", {"grid": "sliding"})
    # two pieces: one cell, and two cells side by side
    one = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": one, "tool": "fixed", "cells": [[0, 0, 0]]})
    two = e.call("shape.create", {"size": [2, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": two, "tool": "fixed", "cells": [[0, 0, 0], [1, 0, 0]]})
    made = e.call("sliding.addStartGoal", {"size": [4, 3]})
    tray = made["shape"]
    snap = e.call("document.get")
    row = next(s for s in snap["shapes"] if s["id"] == tray)
    check(row["startGoal"] == 1 and row["name"] == "" and row["size"] == [4, 3, 1], f"the tray {row}")
    check(all(s["startGoal"] is None for s in snap["shapes"] if s["id"] != tray), "pieces have no number")
    check(snap["problems"] == [], f"no problem comes with it {snap['problems']}")
    # the board goes above the pieces, labeled B1; the pieces are S1 and S2
    check([s["label"] for s in snap["shapes"]] == ["B1", "S1", "S2"] and snap["shapes"][0]["id"] == tray,
          f"the labels {snap['shapes']}")
    # the user makes a problem and chooses the board as its result (a piece is refused)
    p = e.call("problem.create")["problem"]
    e.fails("problem.setResult", {"problem": p, "shape": one}, "invalid_argument")
    e.call("problem.setResult", {"problem": p, "shape": tray})
    e.call("shape.rename", {"shape": tray, "name": "Corner"})
    check(e.call("document.get")["problems"][0]["name"] == "", "the problem keeps its own name")
    e.fails("shape.move", {"shape": one, "toIndex": 0}, "invalid_argument")
    e.fails("problem.addPiece", {"problem": p, "shape": tray}, "invalid_argument")
    # shapes may have layers: the tasks that add them are offered; no piece named as a tray
    tasks = {t["task"] for t in e.call("shape.taskSet")["tasks"]}
    deep = {"nudge4", "nudge5", "rotate6", "rotate7", "rotate8", "rotate9", "double", "triple", "gridScale"}
    check(deep <= tasks, f"the tasks {tasks}")
    e.fails("shape.rename", {"shape": two, "name": "sg:2:"}, "invalid_argument")
    t = e.call("sliding.tray", {"tray": tray})
    check(t["number"] == 1 and t["name"] == "Corner" and t["floor"] == 12, f"the tray {t}")
    check(t["starts"] == [None] * 12 and t["goals"] == [None] * 12, "nothing stamped")
    check(t["error"] is not None and t["overflow"] is None, f"not solvable yet {t}")
    # a wall in the top-right corner (cells are x + 4*y, y up)
    e.call("shape.setCells", {"shape": tray, "tool": "erase", "cells": [[3, 2, 0]]})
    check(e.call("sliding.tray", {"tray": tray})["floor"] == 11, "a wall")

    # the editor's preview and click
    pv = e.call("sliding.preview", {"tray": tray, "piece": two, "at": [2, 2], "goal": False})
    check(pv["cells"] == [[2, 2, 0], [3, 2, 0]] and not pv["fits"] and pv["why"] and not pv["there"],
          f"onto the wall {pv}")
    e.fails("sliding.place", {"tray": tray, "piece": two, "at": [2, 2], "goal": False}, "invalid_argument")
    pv = e.call("sliding.preview", {"tray": tray, "piece": two, "at": [0, 0], "goal": False})
    check(pv["fits"] and pv["why"] is None and not pv["there"], f"fits {pv}")
    placed = e.call("sliding.place", {"tray": tray, "problem": p, "piece": two, "at": [0, 0], "goal": False})
    check(placed["placed"], "placed")
    ch = changed_event(e, placed["revision"])
    check("problems" in ch["what"] and "shapes" in ch["what"] and "notice" not in ch, f"the event {ch}")
    check(e.call("sliding.preview", {"tray": tray, "piece": two, "at": [0, 0], "goal": False})["there"],
          "the piece is there")
    e.call("sliding.place", {"tray": tray, "piece": two, "at": [1, 2], "goal": True})
    e.call("sliding.place", {"tray": tray, "piece": one, "at": [3, 0], "goal": False})
    t = e.call("sliding.tray", {"tray": tray})
    check(t["starts"][0] == two and t["starts"][1] == two and t["starts"][3] == one, f"starts {t['starts']}")
    check(t["goals"][9] == two and t["goals"][10] == two and t["error"] is None, f"goals {t}")
    parts = {x["shape"]: x for x in e.call("problem.get", {"problem": p})["parts"]}
    check(parts[two]["required"] and parts[one]["required"], f"required parts {parts}")
    check(parts[two]["placed"] == 1 and parts[one]["placed"] == 1, f"placed copies {parts}")
    check(sorted((x["piece"], x["goal"], len(x["cells"])) for x in t["placed"])
          == sorted([(two, False, 2), (two, True, 2), (one, False, 1)]), f"the copies {t['placed']}")
    # a placed copy keeps its count while the piece stays (a count of 0
    # takes it out, its starts and goals along)
    e.fails("problem.setPieceCount", {"problem": p, "shape": two, "min": 0, "max": 3}, "invalid_argument")
    e.fails("problem.setResult", {"problem": p, "shape": one}, "invalid_argument")
    # the colors are the user's, as on every grid (the original kept the
    # marks in them): none from the marks; one added and deleted leaves them
    check(e.call("document.get")["colors"] == [], "no colors from the marks")
    red = e.call("color.add", {"rgb": "#ff0000"})["color"]
    e.call("color.delete", {"color": red})
    check(e.call("sliding.tray", {"tray": tray})["starts"][0] == two, "the marks stay")
    # a copy of the problem shares the board, with starts and goals of its
    # own (a copy of the first's); the calls that name a problem act on its
    # own, with its counts, and refuse one not on the board
    q = e.call("problem.duplicate", {"problem": p})["problem"]
    before = e.call("sliding.tray", {"tray": tray, "problem": p})
    t = e.call("sliding.tray", {"tray": tray, "problem": q})
    check(t["starts"] == before["starts"] and t["goals"] == before["goals"], f"q starts as p {t}")
    e.call("problem.setPieceCount", {"problem": q, "shape": two, "min": 2, "max": 2})
    pv = e.call("sliding.preview", {"tray": tray, "problem": q, "piece": two, "at": [2, 1], "goal": False})
    check(pv["fits"] and not pv["there"], f"a second copy in q {pv}")
    t = e.call("sliding.tray", {"tray": tray, "problem": q})
    check(t["error"] is not None, f"q has a copy of S2 without a start and goal {t}")
    e.call("sliding.place", {"tray": tray, "problem": q, "piece": two, "at": [2, 1], "goal": False})
    check(e.call("sliding.clearAt", {"tray": tray, "at": [3, 0], "goal": False, "problem": q})["cleared"],
          "S1 off q's start")
    e.call("sliding.clone", {"tray": tray, "toGoal": True, "problem": q})
    t = e.call("sliding.tray", {"tray": tray, "problem": q})
    check(t["starts"][6] == two and t["starts"][3] is None and t["goals"] == t["starts"], f"q's own {t}")
    after = e.call("sliding.tray", {"tray": tray, "problem": p})
    check(after["starts"] == before["starts"] and after["goals"] == before["goals"], f"p as it was {after}")
    check(e.call("sliding.tray", {"tray": tray})["starts"] == before["starts"], "without one: the first problem")
    check(after["error"] is None, "p is valid")
    e.call("problem.clearResult", {"problem": q})
    e.fails("sliding.tray", {"tray": tray, "problem": q}, "invalid_argument")
    e.fails("sliding.place", {"tray": tray, "problem": q, "piece": one, "at": [2, 0], "goal": False},
            "invalid_argument")
    e.call("problem.delete", {"problem": q})
    check(len(e.call("document.get")["problems"]) == 1, "one problem again")
    # a piece of two copies: a second start beside the first, then no third
    e.call("problem.setPieceCount", {"problem": p, "shape": one, "min": 2, "max": 2})
    e.call("sliding.place", {"tray": tray, "piece": one, "at": [2, 0], "goal": False})
    e.fails("sliding.place", {"tray": tray, "piece": one, "at": [1, 1], "goal": False}, "invalid_argument")
    e.fails("problem.setPieceCount", {"problem": p, "shape": one, "min": 1, "max": 1}, "invalid_argument")
    check(e.call("sliding.clearAt", {"tray": tray, "at": [2, 0], "goal": False})["cleared"], "one copy off")
    check(e.call("sliding.tray", {"tray": tray})["starts"][3] == one, "the other copy stays")
    e.call("problem.setPieceCount", {"problem": p, "shape": one, "min": 1, "max": 1})
    # clicking where it is takes it off; undo puts it back
    off = e.call("sliding.place", {"tray": tray, "piece": one, "at": [3, 0], "goal": False})
    check(not off["placed"], "taken off")
    e.call("edit.undo")
    check(e.call("sliding.tray", {"tray": tray})["starts"][3] == one, "undone")
    # the right click
    check(not e.call("sliding.clearAt", {"tray": tray, "at": [2, 1], "goal": False})["cleared"], "nothing there")
    check(e.call("sliding.clearAt", {"tray": tray, "at": [3, 0], "goal": False})["cleared"], "cleared")
    parts = {x["shape"]: x for x in e.call("problem.get", {"problem": p})["parts"]}
    check(not parts[one]["required"], f"no longer required {parts[one]}")
    # the starts cloned to the goals; undone, as it was
    e.call("sliding.place", {"tray": tray, "piece": one, "at": [3, 0], "goal": False})
    e.call("sliding.clone", {"tray": tray, "toGoal": True})
    t = e.call("sliding.tray", {"tray": tray})
    check(t["goals"] == t["starts"] and t["goals"][3] == one, f"cloned {t['goals']}")
    e.fails("sliding.clone", {"tray": one, "toGoal": False}, "invalid_argument")
    # the goals cleared, the starts kept; again: nothing to clear; undone
    check(e.call("sliding.clear", {"tray": tray, "goal": True})["cleared"], "goals cleared")
    t = e.call("sliding.tray", {"tray": tray})
    check(all(g is None for g in t["goals"]) and t["starts"][3] == one, f"only the goals {t}")
    check(not e.call("sliding.clear", {"tray": tray, "goal": True})["cleared"], "nothing left")
    e.fails("sliding.clear", {"tray": one, "goal": False}, "invalid_argument")
    e.call("edit.undo")
    check(e.call("sliding.tray", {"tray": tray})["goals"][3] == one, "the goals back")
    e.call("edit.undo")
    e.call("edit.undo")

    # an edit that changes a piece's shape takes its stamps off, and says so
    r = e.call("shape.setCells", {"shape": two, "tool": "erase", "cells": [[1, 0, 0]]})
    ch = changed_event(e, r["revision"])
    check(ch.get("notice") == "S2 changed shape: its start and goal were removed from B1.", f"the notice {ch}")
    t = e.call("sliding.tray", {"tray": tray})
    check(t["starts"] == [None] * 12 and t["goals"] == [None] * 12, "its stamps are gone")

    # refusals
    e.fails("sliding.tray", {"tray": one}, "invalid_argument")
    e.fails("sliding.place", {"tray": one, "piece": two, "at": [0, 0], "goal": False}, "invalid_argument")
    e.fails("sliding.place", {"tray": tray, "piece": tray, "at": [0, 0], "goal": False}, "invalid_argument")
    e.fails("sliding.preview", {"tray": tray, "piece": tray, "at": [0, 0], "goal": False}, "invalid_argument")
    e.fails("sliding.clearAt", {"tray": one, "at": [0, 0], "goal": True}, "invalid_argument")
    e.fails("sliding.tray", {"tray": "s999"}, "not_found")
    e.fails("sliding.addStartGoal", {"size": [0, 3]}, "invalid_params")
    e.fails("sliding.place", {"tray": tray, "piece": one, "at": [0, 0, 0, 0], "goal": False}, "invalid_params")
    e.fails("sliding.addStartGoal", {"size": [2, 2, 0]}, "invalid_params")

    # a tray of layers: a stamp marks every layer of its piece, at [x, y, z]
    deep = e.call("shape.create", {"size": [1, 1, 2]})["shape"]
    e.call("shape.setCells", {"shape": deep, "tool": "fixed", "cells": [[0, 0, 0], [0, 0, 1]]})
    box = e.call("sliding.addStartGoal", {"size": [2, 1, 3]})["shape"]
    # the starts and goals are a problem's: a board of none takes none
    e.fails("sliding.place", {"tray": box, "piece": deep, "at": [1, 0, 2], "goal": False}, "invalid_argument")
    e.call("problem.setResult", {"problem": e.call("problem.create")["problem"], "shape": box})
    # a click on the top layer: the piece's top there, the lowest height that fits
    pv = e.call("sliding.preview", {"tray": box, "piece": deep, "at": [1, 0, 2], "goal": False})
    check(pv["fits"] and pv["cells"] == [[1, 0, 1], [1, 0, 2]], f"from the top layer {pv}")
    pv = e.call("sliding.preview", {"tray": box, "piece": deep, "at": [2, 0, 2], "goal": False})
    check(not pv["fits"] and pv["cells"] == [[2, 0, 1], [2, 0, 2]], f"off the side {pv}")
    e.call("sliding.place", {"tray": box, "piece": deep, "at": [1, 0, 2], "goal": False})
    t = e.call("sliding.tray", {"tray": box})
    check(t["size"] == [2, 1, 3] and t["floor"] == 6, f"the box {t}")
    check([i for i, s in enumerate(t["starts"]) if s == deep] == [3, 5], f"both layers {t['starts']}")
    check(e.call("sliding.clearAt", {"tray": box, "at": [1, 0, 2], "goal": False})["cleared"], "cleared")

    # opening a file keeps a sliding shape's layers, and says nothing
    data = e.call("document.saveBytes")["data"]
    snap = e.call("document.openBytes", {"data": data})
    row = snap["shapes"][4]  # S3, after the boards B1 and B2; reopened shapes have new ids
    check("notice" not in snap and not snap["dirty"] and row["size"] == [1, 1, 2], f"the open {row}")

    # other grids have none
    e.call("document.new", {"grid": "bricks"})
    e.fails("sliding.addStartGoal", {}, "unsupported")
    s = e.call("shape.create")["shape"]
    e.fails("sliding.tray", {"tray": s}, "unsupported")
    e.fails("sliding.place", {"tray": s, "piece": s, "at": [0, 0], "goal": False}, "unsupported")
    e.fails("sliding.clearAt", {"tray": s, "at": [0, 0], "goal": False}, "unsupported")
    e.fails("sliding.preview", {"tray": s, "piece": s, "at": [0, 0], "goal": False}, "unsupported")
    check(e.call("document.get")["shapes"][0]["startGoal"] is None, "no start/goal shapes")


@test
def sliding_play(e):
    # a 3x2 board: a domino along the bottom left, a unit above its left
    # cell whose goal is the top right corner
    e.call("document.new", {"grid": "sliding"})
    one = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": one, "tool": "fixed", "cells": [[0, 0, 0]]})
    two = e.call("shape.create", {"size": [2, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": two, "tool": "fixed", "cells": [[0, 0, 0], [1, 0, 0]]})
    tray = e.call("sliding.addStartGoal", {"size": [3, 2]})["shape"]
    p = e.call("problem.create")["problem"]
    # no board yet: not played, and no error of the call
    start = e.call("sliding.playStart", {"problem": p})
    check(start["error"] and start["board"] is None and start["pieces"] == [] and start["goals"] == []
          and not start["hasGoal"] and not start["solved"], f"no board {start}")
    e.call("problem.setResult", {"problem": p, "shape": tray})
    check("no pieces" in e.call("sliding.playStart", {"problem": p})["error"], "no pieces yet")
    e.call("sliding.place", {"tray": tray, "problem": p, "piece": two, "at": [0, 0], "goal": False})
    e.call("sliding.place", {"tray": tray, "problem": p, "piece": one, "at": [2, 1], "goal": True})
    check("no start" in e.call("sliding.playStart", {"problem": p})["error"], "the unit has no start")
    e.call("sliding.place", {"tray": tray, "problem": p, "piece": one, "at": [0, 1], "goal": False})

    start = e.call("sliding.playStart", {"problem": p})
    check(start["error"] is None and start["hasGoal"] and not start["solved"], f"played {start}")
    check(start["board"]["shape"] == tray and start["board"]["size"] == [3, 2, 1], f"the board {start['board']}")
    check(sorted(tuple(c["at"]) for c in start["board"]["cells"]) ==
          sorted((x, y, 0) for x in range(3) for y in range(2)) and
          all(c["state"] == "fixed" for c in start["board"]["cells"]), f"the floor {start['board']}")
    check(start["goals"] == [{"piece": one, "cells": [[2, 1, 0]]}], f"the goals {start['goals']}")
    pieces = {x["piece"]: x for x in start["pieces"]}
    check(len(start["pieces"]) == 2 and
          pieces[one] == {"piece": one, "at": [0, 1, 0], "cells": [[0, 0, 0]], "origin": [0, 0, 0]} and
          pieces[two] == {"piece": two, "at": [0, 0, 0], "cells": [[0, 0, 0], [1, 0, 0]], "origin": [0, 0, 0]},
          f"the pieces {start['pieces']}")
    places = [x["at"] for x in start["pieces"]]
    i_one = [x["piece"] for x in start["pieces"]].index(one)
    i_two = 1 - i_one

    # one move takes the unit along the top row or round the corner; only its goal solves
    reach = e.call("sliding.playReach", {"problem": p, "places": places, "piece": i_one})
    check(len(reach["groups"]) == 1 and reach["groups"][0]["movers"] == [i_one], f"alone {reach}")
    stops = {tuple(s["by"]): s["solved"] for s in reach["groups"][0]["stops"]}
    check(stops == {(1, 0, 0): False, (2, 0, 0): True, (2, -1, 0): False}, f"the unit's stops {stops}")
    reach = e.call("sliding.playReach", {"problem": p, "places": places, "piece": i_two,
                                         "rules": {"nestedSlides": True, "partialNested": True,
                                                   "verticalMoves": True}})
    # the domino goes right, and from there up beside the unit
    check([tuple(s["by"]) for g in reach["groups"] for s in g["stops"]] == [(1, 0, 0), (1, 1, 0)],
          f"the domino's stops {reach}")

    # moves made one after another, each with its route
    replay = e.call("sliding.playReplay", {"problem": p, "places": places, "moves": [
        {"movers": [i_one], "by": [2, -1, 0]}, {"movers": [i_one], "by": [0, 1, 0]}]})
    check(not replay["solved"] and replay["illegal"] is None and replay["why"] is None, f"made {replay}")
    check([st["solved"] for st in replay["steps"]] == [False, True], f"solved at the end {replay}")
    check(replay["steps"][0]["route"] == [[0, 0, 0], [2, 0, 0], [2, -1, 0]] and
          replay["steps"][1]["route"] == [[0, 0, 0], [0, 1, 0]], f"the routes {replay['steps']}")
    # the first that cannot be made, and the moves before it
    replay = e.call("sliding.playReplay", {"problem": p, "places": places, "rules": {}, "moves": [
        {"movers": [i_one], "by": [1, 0, 0]}, {"movers": [i_two], "by": [0, 1, 0]},
        {"movers": [i_one], "by": [1, 0, 0]}]})
    check(len(replay["steps"]) == 1 and replay["illegal"] == 1 and "cannot get there" in replay["why"],
          f"stopped {replay}")
    replay = e.call("sliding.playReplay", {"problem": p, "places": places, "moves": [
        {"movers": [i_one, i_two], "by": [1, 0, 0]}]})
    check(replay["steps"] == [] and replay["illegal"] == 0 and "as one" in replay["why"], f"no group {replay}")
    # no moves: whether the position is the goal
    solved = [[2, 1, 0] if i == i_one else places[i] for i in range(2)]
    replay = e.call("sliding.playReplay", {"problem": p, "places": solved, "moves": []})
    check(replay == {"solved": True, "steps": [], "illegal": None, "why": None}, f"the goal {replay}")

    # what is no position, and what is malformed
    over = [[0, 0, 0], [0, 0, 0]]
    for method, more in (("sliding.playReach", {"piece": 0}), ("sliding.playReplay", {"moves": []})):
        e.fails(method, {"problem": p, "places": over, **more}, "invalid_argument")
        e.fails(method, {"problem": p, "places": places[:1], **more}, "invalid_argument")
        e.fails(method, {"problem": p, "places": [[0, 0], [0, 1]], **more}, "invalid_params")
        e.fails(method, {"problem": p, "places": places, "rules": {"fast": True}, **more}, "invalid_params")
        e.fails(method, {"problem": p, "places": places, "rules": {"nestedSlides": 1}, **more},
                "invalid_params")
        e.fails(method, {"problem": "p999", "places": places, **more}, "not_found")
    e.fails("sliding.playReach", {"problem": p, "places": places, "piece": 2}, "invalid_argument")
    e.fails("sliding.playReach", {"problem": p, "places": places, "piece": -1}, "invalid_params")
    e.fails("sliding.playReplay", {"problem": p, "places": places, "moves": [{"movers": [], "by": [1, 0, 0]}]},
            "invalid_params")
    e.fails("sliding.playReplay", {"problem": p, "places": places, "moves": [{"movers": [0], "by": [1, 0]}]},
            "invalid_params")
    e.fails("sliding.playReplay", {"problem": p, "places": places,
                                   "moves": [{"movers": [0], "by": [1, 0, 0], "to": [1, 0, 0]}]},
            "invalid_params")
    e.fails("sliding.playStart", {"problem": "p999"}, "not_found")

    # the position as the problem's start, then as its goal
    moved = [[1, 1, 0] if i == i_one else places[i] for i in range(2)]
    check(e.call("sliding.setLayout", {"problem": p, "goal": False, "places": places})["changed"] is False,
          "the start it has")
    made = e.call("sliding.setLayout", {"problem": p, "goal": False, "places": moved})
    check(made["changed"] is True, f"a new start {made}")
    ch = changed_event(e, made["revision"])
    check("problems" in ch["what"], f"the event {ch}")
    check(e.call("edit.history")["undo"][-1] == "Set start position", "one undo step")
    check([x["at"] for x in e.call("sliding.playStart", {"problem": p})["pieces"]] == moved, "starts there")
    made = e.call("sliding.setLayout", {"problem": p, "goal": True, "places": moved})
    check(made["changed"] is True, f"a new goal {made}")
    start = e.call("sliding.playStart", {"problem": p})
    check(start["solved"] and len(start["goals"]) == 2, f"the start is the goal {start}")
    t = e.call("sliding.tray", {"tray": tray, "problem": p})
    check(t["goals"] == t["starts"] and t["starts"][4] == one, f"the marks {t}")
    e.fails("sliding.setLayout", {"problem": p, "goal": False, "places": over}, "invalid_argument")
    e.fails("sliding.setLayout", {"problem": p, "goal": True, "places": [[3, 0, 0], [0, 1, 0]]},
            "invalid_argument")
    e.fails("sliding.setLayout", {"problem": "p999", "goal": False, "places": moved}, "not_found")
    e.fails("sliding.setLayout", {"problem": p, "goal": False, "places": "here"}, "invalid_params")
    # a goal cannot be on a corridor
    e.call("shape.setCells", {"shape": tray, "tool": "variable", "cells": [[2, 1, 0]]})
    corridor = [[2, 1, 0] if i == i_one else places[i] for i in range(2)]
    e.fails("sliding.setLayout", {"problem": p, "goal": True, "places": corridor}, "invalid_argument")
    check(e.call("sliding.setLayout", {"problem": p, "goal": False, "places": corridor})["changed"],
          "a start on a corridor")
    cells = {tuple(c["at"]): c["state"] for c in e.call("sliding.playStart", {"problem": p})["board"]["cells"]}
    check(cells[(2, 1, 0)] == "variable" and cells[(0, 0, 0)] == "fixed", f"the corridor {cells}")

    # a push: on a row of four, the domino at the left pushes the unit into
    # the free cell at the right end, its goal: the unit first, then the domino
    e.call("document.new", {"grid": "sliding"})
    one = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": one, "tool": "fixed", "cells": [[0, 0, 0]]})
    two = e.call("shape.create", {"size": [2, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": two, "tool": "fixed", "cells": [[0, 0, 0], [1, 0, 0]]})
    tray = e.call("sliding.addStartGoal", {"size": [4, 1]})["shape"]
    p = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": p, "shape": tray})
    e.call("sliding.place", {"tray": tray, "problem": p, "piece": two, "at": [0, 0], "goal": False})
    e.call("sliding.place", {"tray": tray, "problem": p, "piece": one, "at": [2, 0], "goal": False})
    e.call("sliding.place", {"tray": tray, "problem": p, "piece": one, "at": [3, 0], "goal": True})
    start = e.call("sliding.playStart", {"problem": p})
    check(start["error"] is None, f"played {start}")
    places = [x["at"] for x in start["pieces"]]
    i_one = [x["piece"] for x in start["pieces"]].index(one)
    i_two = 1 - i_one
    push = e.call("sliding.playPush", {"problem": p, "places": places, "movers": [i_two],
                                       "direction": [1, 0, 0], "rules": {"nestedSlides": True}})
    check(push == {"lengths": [{"by": 1, "moves": [
        {"movers": [i_one], "by": [1, 0, 0], "solved": True},
        {"movers": [i_two], "by": [1, 0, 0], "solved": True}]}],
        "refused": "A piece would be pushed into a wall."}, f"the push {push}")
    push = e.call("sliding.playPush", {"problem": p, "places": places, "movers": [i_one], "direction": [-1, 0, 0]})
    check(push["lengths"] == [] and "wall" in push["refused"], f"into the wall {push}")
    e.fails("sliding.playPush", {"problem": p, "places": places, "movers": [i_one], "direction": [0, 0, 1]},
            "invalid_argument")
    e.fails("sliding.playPush", {"problem": p, "places": places, "movers": [0, 1], "direction": [1, 0, 0]},
            "invalid_argument")
    e.fails("sliding.playPush", {"problem": p, "places": places, "movers": [2], "direction": [1, 0, 0]},
            "invalid_argument")
    e.fails("sliding.playPush", {"problem": p, "places": places, "movers": [], "direction": [1, 0, 0]},
            "invalid_params")
    e.fails("sliding.playPush", {"problem": p, "places": places, "movers": [0], "direction": [1, 0]},
            "invalid_params")
    e.fails("sliding.playPush", {"problem": p, "places": places[:1], "movers": [0], "direction": [1, 0, 0]},
            "invalid_argument")

    # other grids are not played
    e.call("document.new", {"grid": "bricks"})
    q = e.call("problem.create")["problem"]
    e.fails("sliding.playStart", {"problem": q}, "unsupported")
    e.fails("sliding.playReach", {"problem": q, "places": [], "piece": 0}, "unsupported")
    e.fails("sliding.playReplay", {"problem": q, "places": [], "moves": []}, "unsupported")
    e.fails("sliding.playPush", {"problem": q, "places": [], "movers": [0], "direction": [1, 0, 0]},
            "unsupported")
    e.fails("sliding.setLayout", {"problem": q, "goal": False, "places": []}, "unsupported")


@test
def stacking_rod_sets_discs_and_stacks(e):
    """Hanoi built from a new stacking document through stacking.*, equal to
    the fixture; then the rod sets, the discs and the stacks edited, undone,
    and what the original hid refused."""
    snap = e.call("document.new", {"grid": "stacking"})
    check(len(snap["rodSets"]) == 1 and snap["rodSets"][0]["label"] == "R1", f"one board {snap['rodSets']}")
    board = snap["rodSets"][0]["id"]
    check(snap["rodSets"][0] == {"id": board, "label": "R1", "name": "", "rodCount": 3, "rods": 3,
                                 "growHeight": True, "definedHeight": 8, "sizeMatters": True,
                                 "distanceMatters": False, "panexColumns": False, "pocketColumn": False,
                                 "pocketHeight": 1, "outsideChannel": False}, f"the default board {snap['rodSets'][0]}")
    discs = []
    for size in (3, 2, 1):
        made = e.call("shape.create")
        discs.append(made["shape"])
        rev = e.call("stacking.setDiscSize", {"shape": made["shape"], "size": size})["revision"]
    ev = changed_event(e, rev)
    check(ev["what"] == ["shapes"] and ev["shapes"] == [discs[-1]], f"the size's change {ev}")
    shapes = e.call("document.get")["shapes"]
    check([x["disc"] for x in shapes] == [3, 2, 1] and shapes[0]["size"] == [7, 7, 1], f"the discs {shapes}")
    check([x["discColor"] for x in shapes] == [None] * 3, f"no disc colors {shapes}")
    e.fails("shape.create", {"size": [3, 3, 1]}, "invalid_argument")
    e.fails("shape.setCells", {"shape": discs[0], "tool": "erase", "cells": [[0, 0, 0]]}, "invalid_argument")
    e.fails("stacking.setDiscSize", {"shape": discs[0], "size": 101}, "invalid_params")
    p = e.call("problem.create")["problem"]
    e.call("problem.rename", {"problem": p, "name": "Tower of Hanoi"})
    e.call("stacking.renameRodSet", {"rodSet": board, "name": "Hanoi"})
    e.fails("stacking.placeDisc", {"problem": p, "shape": discs[0], "rod": 0, "goal": False}, "invalid_argument")
    e.call("stacking.setProblemRodSet", {"problem": p, "rodSet": board})
    placed = e.call("stacking.placeAll", {"problem": p, "rod": 0, "goal": False})
    check(placed["placed"] == 3 and placed["error"] is None, f"all placed {placed}")
    for d in discs:
        e.call("stacking.placeDisc", {"problem": p, "shape": d, "rod": 2, "goal": True})
    detail = e.call("problem.get", {"problem": p})
    check(detail["rodSet"] == board and detail["result"] is None, f"the problem's board {detail}")
    hanoi = FIXTURES / "test_stacking_hanoi.xmpuzzle"
    check(without_uids(base64.b64decode(e.call("document.saveBytes")["data"]))
          == as_engine_writes(e, read_puzzle_bytes(hanoi)), "Hanoi built through the commands is the fixture")
    check(detail["stacks"]["start"] == [[{"shape": d, "instance": 0} for d in discs], [], []],
          f"the start {detail['stacks']['start']}")

    def by_place(stacks, shapes):
        return {k: [[(shapes.index(x["shape"]), x["instance"]) for x in rod] for rod in v]
                for k, v in stacks.items()}

    built = by_place(detail["stacks"], discs)
    on_file = e.call("document.open", {"path": str(hanoi)})
    check(by_place(e.call("problem.get", {"problem": on_file["problems"][0]["id"]})["stacks"],
                   [x["id"] for x in on_file["shapes"]]) == built, "the stacks as the fixture's")

    # the board as the Problems tab showed it
    snap = e.call("document.open", {"path": str(hanoi)})
    p = snap["problems"][0]["id"]
    board = snap["rodSets"][0]["id"]
    discs = [x["id"] for x in snap["shapes"]]
    b = e.call("stacking.board", {"problem": p, "goal": False})
    check(b["rodSet"] == board and b["error"] is None and [r["name"] for r in b["rods"]] ==
          ["rod 1", "rod 2", "rod 3"] and b["rods"][0]["capacity"] == 3, f"the board {b}")
    lay = b["layout"]
    check(lay["rodX"] == [0, 7, 14] and lay["spacing"] == 7 and
          [x["at"] is not None for x in lay["discs"]] == [True, True, True], f"the layout {lay}")
    check(b["center"] == [7.5, 0.5, lay["rodHeight"] / 2], f"the center {b['center']}")
    alone = e.call("stacking.rodSetLayout", {"rodSet": board})
    check(alone["rodHeight"] == 5 and alone["discs"] == [], f"the rod set alone {alone}")

    # the stacks: moved, taken off, a copy more, cleared, and undone
    moved = e.call("stacking.moveDisc", {"problem": p, "goal": False, "rod": 0, "index": 0, "delta": 1})
    check(moved["index"] == 1, f"moved {moved}")
    b = e.call("stacking.board", {"problem": p, "goal": False})
    check(b["error"] == "On rod 1 of the start, S1 (size 3) sits on the smaller S2 (size 2), but size "
          "matters is on.", f"the size rule broken, told {b['error']!r}")
    e.fails("stacking.moveDisc", {"problem": p, "goal": False, "rod": 0, "index": 2, "delta": 1},
            "invalid_argument")
    e.call("edit.undo")
    e.call("stacking.placeDisc", {"problem": p, "shape": discs[2], "rod": 1, "goal": False})
    check(e.call("problem.get", {"problem": p})["pieces"] == 4, "a copy more")
    e.call("stacking.removeDisc", {"problem": p, "goal": False, "rod": 1, "index": 0})
    check(e.call("problem.get", {"problem": p})["pieces"] == 3, "a copy fewer")
    e.fails("stacking.removeDisc", {"problem": p, "goal": False, "rod": 1, "index": 0}, "invalid_argument")
    e.call("stacking.clear", {"problem": p, "goal": True})
    check(e.call("problem.get", {"problem": p})["stacks"]["goal"] == [[], [], []], "the goal cleared")
    e.call("edit.undo")
    check(e.call("stacking.board", {"problem": p, "goal": True})["error"] is None, "undone")

    # the rod sets: a copy, its rules (only what is given changes), moved, deleted
    copy = e.call("stacking.duplicateRodSet", {"rodSet": board})["rodSet"]
    rev = e.call("stacking.setRules", {"rodSet": copy, "rules": {"panexColumns": True, "pocketColumn": True,
                                                                  "rodCount": 4}})["revision"]
    ev = changed_event(e, rev)
    check(ev["what"] == ["rodSets"], f"the rules' change {ev}")
    r = e.call("document.get")["rodSets"][1]
    check(r["name"] == "Hanoi" and r["rodCount"] == 4 and r["rods"] == 5 and r["pocketColumn"]
          and r["sizeMatters"] and r["growHeight"], f"the copy's rules {r}")
    e.fails("stacking.setRules", {"rodSet": copy, "rules": {"rodCount": 17}}, "invalid_params")
    e.fails("stacking.setRules", {"rodSet": copy, "rules": {"color": 1}}, "invalid_params")
    added = e.call("stacking.addRodSet")["rodSet"]
    e.call("stacking.moveRodSet", {"rodSet": added, "toIndex": 0})
    check([x["id"] for x in e.call("document.get")["rodSets"]] == [added, board, copy], "moved")
    e.call("stacking.setProblemRodSet", {"problem": p, "rodSet": copy})
    e.call("stacking.deleteRodSet", {"rodSet": copy})
    check(e.call("problem.get", {"problem": p})["rodSet"] is None, "the problem lost its board")
    e.call("stacking.deleteRodSet", {"rodSet": added})
    e.fails("stacking.deleteRodSet", {"rodSet": board}, "invalid_argument")
    e.fails("stacking.renameRodSet", {"rodSet": "r999", "name": "x"}, "not_found")
    e.fails("stacking.renameRodSet", {"rodSet": board, "name": "two\nlines"}, "invalid_argument")

    # the brick commands are refused; stacking commands on other grids too
    e.fails("problem.setResult", {"problem": p, "shape": discs[0]}, "invalid_argument")
    e.fails("problem.setPieceCount", {"problem": p, "shape": discs[0], "min": 2, "max": 2}, "invalid_argument")
    e.fails("problem.addOneOfEach", {"problem": p}, "invalid_argument")
    e.call("document.new", {"grid": "bricks"})
    e.fails("stacking.addRodSet", {}, "unsupported")
    check(e.call("document.get")["rodSets"] == [], "no rod sets on bricks")


@test
def stacking_play(e):
    """A stacking problem played by hand: how its game starts, the transfers
    a position allows, a list of transfers made and where it stops, a
    position saved as the start and as the goal, and a Panex board's
    heights."""
    e.call("document.new", {"grid": "stacking"})
    p = e.call("problem.create")["problem"]
    # no board yet: not played, and no error of the call
    start = e.call("stacking.playStart", {"problem": p})
    check(start["error"] == "Choose a rod set with Set Start/Goal Rods." and start["rods"] == []
          and start["discs"] == [] and start["stacks"] == [] and start["goal"] is None
          and start["goalError"] is None and not start["solved"] and not start["panex"], f"no board {start}")

    snap = e.call("document.open", {"path": str(FIXTURES / "test_stacking_hanoi.xmpuzzle")})
    p = snap["problems"][0]["id"]
    discs = [x["id"] for x in snap["shapes"]]
    start = e.call("stacking.playStart", {"problem": p})
    check(start["error"] is None and not start["solved"] and not start["panex"]
          and start["goalError"] is None, f"played {start}")
    check([r["name"] for r in start["rods"]] == ["rod 1", "rod 2", "rod 3"]
          and [r["capacity"] for r in start["rods"]] == [3, 3, 3], f"the rods {start['rods']}")
    check(start["discs"] == [{"shape": d, "instance": 0, "size": n} for d, n in zip(discs, (3, 2, 1))],
          f"the discs {start['discs']}")
    tower = [{"disc": 0, "z": 0}, {"disc": 1, "z": 1}, {"disc": 2, "z": 2}]
    check(start["stacks"] == [tower, [], []] and start["goal"] == [[], [], tower],
          f"the start and the goal {start}")
    stacks = [[x["disc"] for x in rod] for rod in start["stacks"]]

    # the smallest disc goes to either empty rod
    moves = e.call("stacking.playMoves", {"problem": p, "stacks": stacks})["moves"]
    check(moves == [{"from": 0, "to": 1, "z": 0, "solved": False},
                    {"from": 0, "to": 2, "z": 0, "solved": False}], f"the first moves {moves}")
    moves = e.call("stacking.playMoves", {"problem": p, "stacks": [[2], [], [0, 1]]})["moves"]
    check({"from": 0, "to": 2, "z": 2, "solved": True} in moves
          and sum(m["solved"] for m in moves) == 1, f"the last move solves {moves}")

    # the seven transfers; a transfer the rules refuse stops the list
    seven = [(0, 2), (0, 1), (2, 1), (0, 2), (1, 0), (1, 2), (0, 2)]
    replay = e.call("stacking.playReplay", {"problem": p, "stacks": stacks,
                                            "moves": [{"from": a, "to": b} for a, b in seven]})
    check(replay["illegal"] is None and replay["why"] is None and not replay["solved"]
          and [x["disc"] for x in replay["steps"]] == [2, 1, 2, 0, 2, 1, 2]
          and [x["z"] for x in replay["steps"]] == [0, 0, 1, 0, 0, 1, 2]
          and [x["solved"] for x in replay["steps"]] == [False] * 6 + [True], f"the game {replay}")
    replay = e.call("stacking.playReplay", {"problem": p, "stacks": stacks,
                                            "moves": [{"from": 0, "to": 2}, {"from": 0, "to": 2}]})
    check(replay["illegal"] == 1 and replay["why"] == "A larger disc cannot sit on a smaller one."
          and len(replay["steps"]) == 1, f"refused {replay}")
    replay = e.call("stacking.playReplay", {"problem": p, "stacks": stacks, "moves": [{"from": 1, "to": 9}]})
    check(replay["illegal"] == 0 and replay["why"] == "That rod is not on this board.", f"no such rod {replay}")
    check(e.call("stacking.playReplay", {"problem": p, "stacks": [[], [], [0, 1, 2]], "moves": []})["solved"],
          "the goal is told with no moves")

    # what is no position, and what is no request
    for method, more in (("stacking.playMoves", {}), ("stacking.playReplay", {"moves": []})):
        bad = e.fails(method, {"problem": p, "stacks": [[0, 1], [], []], **more}, "invalid_argument")
        check("S3 is not on the position" in str(bad), f"{method}: a disc missing, told {bad}")
        e.fails(method, {"problem": p, "stacks": [[1, 0, 2], [], []], **more}, "invalid_argument")
        e.fails(method, {"problem": p, "stacks": [[0, 1, 2], []], **more}, "invalid_argument")
        e.fails(method, {"problem": p, "stacks": [[0, 1, -1], [], []], **more}, "invalid_params")
        e.fails(method, {"problem": p, "stacks": "here", **more}, "invalid_params")
        e.fails(method, {"problem": "p999", "stacks": stacks, **more}, "not_found")
    e.fails("stacking.playReplay", {"problem": p, "stacks": stacks, "moves": [{"from": 0}]}, "invalid_params")
    e.fails("stacking.playReplay", {"problem": p, "stacks": stacks, "moves": [{"from": 0, "to": 1, "by": 2}]},
            "invalid_params")
    e.fails("stacking.playStart", {"problem": "p999"}, "not_found")

    # a position saved as the start: nothing when it is the start already,
    # else one undo step
    check(e.call("stacking.setStacks", {"problem": p, "goal": False, "stacks": stacks})["changed"] is False,
          "the start it has changes nothing")
    made = e.call("stacking.setStacks", {"problem": p, "goal": False, "stacks": [[0], [1], [2]]})
    check(made["changed"] is True, f"the start set {made}")
    ev = changed_event(e, made["revision"])
    check("problems" in ev["what"] and ev["problems"] == [p], f"the start's change {ev}")
    check(e.call("stacking.playStart", {"problem": p})["stacks"] ==
          [[{"disc": 0, "z": 0}], [{"disc": 1, "z": 0}], [{"disc": 2, "z": 0}]], "starts there")
    check(e.call("edit.history")["undo"][-1] == "Set start position", "the step's name")
    e.call("edit.undo")
    check(e.call("stacking.playStart", {"problem": p})["stacks"] == [tower, [], []], "undone")
    made = e.call("stacking.setStacks", {"problem": p, "goal": True, "stacks": [[], [0, 1, 2], []]})
    check(made["changed"] is True, f"the goal set {made}")
    start = e.call("stacking.playStart", {"problem": p})
    check(start["goal"] == [[], tower, []] and start["stacks"] == [tower, [], []], f"the goal there {start}")
    bad = e.fails("stacking.setStacks", {"problem": p, "goal": False, "stacks": [[0, 1], [], []]},
                  "invalid_argument")
    check("S3 is not on the position" in str(bad), f"a disc missing, told {bad}")
    e.fails("stacking.setStacks", {"problem": p, "goal": True, "stacks": [[2, 1, 0], [], []]}, "invalid_argument")
    e.fails("stacking.setStacks", {"problem": "p999", "goal": False, "stacks": stacks}, "not_found")
    e.fails("stacking.setStacks", {"problem": p, "goal": False, "stacks": "here"}, "invalid_params")

    # a goal with a disc missing is not played to, and says why; a start
    # with one missing is not played
    e.call("stacking.clear", {"problem": p, "goal": True})
    start = e.call("stacking.playStart", {"problem": p})
    check(start["error"] is None and start["goal"] is None and start["goalError"] is None,
          f"an empty goal: free play {start}")
    e.call("stacking.placeDisc", {"problem": p, "shape": discs[0], "rod": 2, "goal": True})
    start = e.call("stacking.playStart", {"problem": p})
    check(start["error"] is None and start["goal"] is None and
          start["goalError"] == e.call("stacking.board", {"problem": p, "goal": True})["error"],
          f"half a goal {start}")
    e.call("stacking.clear", {"problem": p, "goal": False})
    start = e.call("stacking.playStart", {"problem": p})
    check(start["error"] == "S1 is not on the start." and start["stacks"] == [] and len(start["discs"]) == 3
          and len(start["rods"]) == 3, f"an empty start {start}")

    # a Panex board: a disc rests where its size lets it fall to, one disc
    # more than a column's height waits raised into the bridge
    with tempfile.TemporaryDirectory() as tmp:
        puzzle = pathlib.Path(tmp) / "swap3.xmpuzzle"
        puzzle.write_text(panex_swap(3))
        p = e.call("document.open", {"path": str(puzzle)})["problems"][0]["id"]
        start = e.call("stacking.playStart", {"problem": p})
        check(start["error"] is None and start["panex"] and [r["capacity"] for r in start["rods"]] == [4, 4, 4],
              f"the swap {start}")
        check([x["z"] for x in start["stacks"][0]] == [0, 1, 2], f"the tower's heights {start['stacks']}")
        stacks = [[x["disc"] for x in rod] for rod in start["stacks"]]
        moves = e.call("stacking.playMoves", {"problem": p, "stacks": stacks})["moves"]
        # the size 1 discs: onto the empty middle column they fall to one below the bridge
        check({"from": 0, "to": 1, "z": 2, "solved": False} in moves, f"the swap's first moves {moves}")
        raised = [m for m in moves if m["to"] == 2]
        check(raised == [{"from": 0, "to": 2, "z": 3, "solved": False}], f"raised into the bridge {moves}")
        replay = e.call("stacking.playReplay", {"problem": p, "stacks": stacks,
                                                "moves": [{"from": 2, "to": 1}, {"from": 2, "to": 1},
                                                          {"from": 0, "to": 2}]})
        check(replay["illegal"] == 2 and "raised on rod 2" in replay["why"], f"blocked by the raised disc {replay}")

    e.call("document.new", {"grid": "bricks"})
    q = e.call("problem.create")["problem"]
    e.fails("stacking.playStart", {"problem": q}, "unsupported")
    e.fails("stacking.playMoves", {"problem": q, "stacks": []}, "unsupported")
    e.fails("stacking.playReplay", {"problem": q, "stacks": [], "moves": []}, "unsupported")
    e.fails("stacking.setStacks", {"problem": q, "goal": False, "stacks": []}, "unsupported")


def panex_swap(n):
    """A Panex swap of two towers of n discs as plain XML: the corpus's
    stack_panex_swap_<n> (made by the original's code) for any n."""
    def disc(size):
        d = 2 * size + 1
        cells = "#" * (d * d // 2) + "_" + "#" * (d * d // 2)
        return (f'  <voxel x="{d}" y="{d}" z="1" hx="{size}" hy="{size}" diskSize="{size}" '
                f'type="0">{cells}</voxel>\n')
    shapes = "".join(disc(s) for s in range(n, 0, -1)) * 2
    parts = "".join(f'    <shape id="{i}" count="1"/>\n' for i in range(2 * n))
    left = ",".join(f"{i}:0" for i in range(n))
    right = ",".join(f"{i}:0" for i in range(n, 2 * n))
    return ('<?xml version="1.0"?>\n<puzzle version="2">\n <gridType type="6"/>\n <colors/>\n'
            ' <shapes>\n' + shapes + ' </shapes>\n <rodSets>\n'
            f'  <rodSet rods="3" grow="0" height="{n}" sizeMatters="0" distanceMatters="0" '
            'moveOver="0" panex="1"/>\n </rodSets>\n <problems>\n  <problem state="0">\n'
            '   <shapes>\n' + parts + '   </shapes>\n   <result id="4294967295"/>\n'
            '   <stacking rodSet="0">\n    <start>\n'
            f'     <rod pieces="{left}"/>\n     <rod/>\n     <rod pieces="{right}"/>\n'
            '    </start>\n    <goal>\n'
            f'     <rod pieces="{right}"/>\n     <rod/>\n     <rod pieces="{left}"/>\n'
            '    </goal>\n   </stacking>\n   <bitmap/>\n  </problem>\n </problems>\n'
            ' <comment/>\n</puzzle>\n')


@test
def stacking_disc_colors(e):
    """A disc's color is its first colored cell's palette color (the
    original's diskTint; the Panex example's shades)."""
    tower = read_puzzle_bytes(FIXTURES / "stacking" / "stack_tower_2.xmpuzzle").decode()
    tower = (tower.replace("<colors/>", '<colors><color red="255" green="220" blue="90"/>'
                           '<color red="170" green="25" blue="25"/></colors>')
             .replace(">############_############<", ">" + "#2" * 12 + "_" + "#2" * 12 + "<")
             .replace(">####_####<", ">####_####1<"))
    tinted = e.call("document.openBytes", {"data": base64.b64encode(tower.encode()).decode()})
    colors = [c["id"] for c in tinted["colors"]]
    check([x["discColor"] for x in tinted["shapes"]] == [colors[1], colors[0]],
          f"the discs' colors {tinted['shapes']}")


@test
def solve_preview(e):
    """The live preview: with solve.preview on, a running search's
    arrangement follows its progress (a Panex search's stacking, a
    take-apart's position); off, none comes."""
    with tempfile.TemporaryDirectory() as tmp:
        e.call("settings.set", {"panexFolder": str(pathlib.Path(tmp) / "panex")})
        puzzle = pathlib.Path(tmp) / "swap6.xmpuzzle"
        puzzle.write_text(panex_swap(6))
        p = e.call("document.open", {"path": str(puzzle)})["problems"][0]["id"]
        e.fails("solve.preview", {"problem": "p999", "on": True}, "not_found")
        e.call("solve.preview", {"problem": p, "on": True})
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {"disassemble": True, "threads": 1}})
        shot = e.wait_event("solve.preview", lambda x: x["problem"] == p, start=start, timeout=600)
        pl = shot["placements"]
        check(shot["source"] == "search" and len(pl) == 12 and
              [x["piece"] for x in pl] == list(range(12)) and all(x["placed"] for x in pl),
              f"a stacking of the Panex search {shot}")
        # the twelve discs on the rods: no two in one place
        check(len({tuple(x["at"]) for x in pl}) == 12, f"the discs' places {pl}")
        e.call("solve.preview", {"problem": p, "on": False})
        quiet = len(e.events)
        for _ in range(3):
            e.wait_event("solve.progress", lambda x: x["problem"] == p, start=len(e.events), timeout=60)
        check(not any(x["method"] == "solve.preview" for x in e.events[quiet:]), "off, no pictures")
        e.call("solve.abort", {"problem": p})

    # a take-apart under way: the dominoes of the part it takes apart
    p, _, _ = domino_box(e, 2, 4, 6)
    e.call("solve.preview", {"problem": p, "on": True})
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True, "threads": 1}})
    shot = e.wait_event("solve.preview", lambda x: x["problem"] == p, start=start, timeout=600)
    pl = shot["placements"]
    check(shot["source"] == "takeApart" and len(pl) == 24 and sum(x["placed"] for x in pl) >= 2,
          f"a take-apart's position {shot}")
    e.call("solve.abort", {"problem": p})


@test
def stacking_solve_pause_saved_search_continue(e):
    """A Panex solve paused, its saved search told, exported with and
    without its levels, carried on by another engine (as after a restart),
    imported, and thrown away by an abort no session holds."""
    check(panex_swap(5).encode() == read_puzzle_bytes(FIXTURES / "stacking" / "stack_panex_swap_5.xmpuzzle"),
          "the generated swap is the corpus's")
    with tempfile.TemporaryDirectory() as tmp:
        work = str(pathlib.Path(tmp) / "panex")
        puzzle = pathlib.Path(tmp) / "swap6.xmpuzzle"
        puzzle.write_text(panex_swap(6))
        e.call("settings.set", {"panexFolder": work})
        snap = e.call("document.open", {"path": str(puzzle)})
        p = snap["problems"][0]["id"]
        check(snap["problems"][0]["result"] is None, "a stacking problem has no result")

        # the default solver is the Panex Solver for Panex columns (the
        # original's menu); one thread, so the pause comes long before the end
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {"disassemble": True, "threads": 1}})
        prog = e.wait_event("solve.progress", lambda x: x["problem"] == p and
                            x["progress"]["searched"] > 0, start=start, timeout=600)["progress"]
        check(prog["stage"] == "search" and prog["panexSearch"] and prog["searchDepth"] > 0,
              f"the Panex search's progress {prog}")
        # the running search's folder, in use (the pause below lands while it
        # runs, so it ran when this was asked)
        running = e.call("solve.searchFolders", {"problem": p})
        check(len(running["searches"]) == 1 and running["searches"][0]["inUse"] is True
              and running["searches"][0]["offloaded"] == []
              and running["folders"] == [running["searches"][0]["folder"]]
              and pathlib.Path(running["folders"][0]).parent == pathlib.Path(work),
              f"the running search's folder {running}")
        e.fails("solve.savePoint", {"problem": p}, "unsupported")
        e.fails("solve.prepare", {"problem": p}, "invalid_state")
        e.call("solve.pause", {"problem": p})
        check(wait_state(e, p, ("paused", "finished", "error"), start) == "paused", "paused")
        st = e.call("solve.status", {"problem": p})
        saved = st["savedSearch"]
        check(saved is not None and saved["description"].startswith("a saved search")
              and saved["levelBytes"] > 0, f"the saved search {saved}")
        check(st["note"] is not None and st["note"].startswith("Paused"), f"the note {st['note']!r}")
        folders = e.call("solve.searchFolders", {"problem": p})["folders"]
        check(len(folders) == 1 and pathlib.Path(folders[0]).parent == pathlib.Path(work)
              and (pathlib.Path(folders[0]) / "state.bin").is_file(), f"the search's folder {folders}")
        searches = e.call("solve.searchFolders", {"problem": p})["searches"]
        check(searches == [{"folder": folders[0], "inUse": False, "offloaded": []}]
              and folders == running["folders"], f"the paused search's folder, not in use {searches}")
        detail = e.call("problem.get", {"problem": p})
        check(detail["state"] == "solved" and detail["saved"] == 0, f"the problem as the original wrote it {detail}")

        with_levels = str(pathlib.Path(tmp) / "with.slsolve")
        without = str(pathlib.Path(tmp) / "without.slsolve")
        e.call("solve.exportPaused", {"problem": p, "path": with_levels})
        e.call("solve.exportPaused", {"problem": p, "path": without, "withLevels": False})
        check(pathlib.Path(without).stat().st_size < pathlib.Path(with_levels).stat().st_size,
              "the levels left out")

        # the engine ends: the search stays saved, and another carries it on
        e.close()
        f = Engine(e.proc.args[0], e.api)
        try:
            f.call("settings.set", {"panexFolder": work})
            q = f.call("document.open", {"path": str(puzzle)})["problems"][0]["id"]
            check(f.call("solve.status", {"problem": q})["savedSearch"] == saved,
                  "the saved search after the engine ended")
            start = len(f.events)
            f.call("solve.continue", {"problem": q, "options": {"disassemble": True}})
            check(wait_state(f, q, ("finished", "error"), start) == "finished", "carried on to the end")
            page = f.call("solution.page", {"problem": q})
            check(len(page["rows"]) == 1 and page["rows"][0]["moves"] == 881
                  and page["rows"][0]["movesText"] == "881", f"881 transfers {page['rows']}")
            pb = f.call("playback.open", {"problem": q, "solution": page["rows"][0]["id"]})
            check(pb["steps"] == 881, f"the playback in transfers {pb}")
            f.call("playback.close", {"handle": pb["handle"]})
            check(f.call("solve.status", {"problem": q})["savedSearch"] is None, "a finished search keeps nothing")
            check(f.call("solve.searchFolders", {"problem": q})["folders"] == [], "no folder kept")

            # imported: the saved search back in its folder, with or without levels
            for path, levels in ((with_levels, True), (without, False)):
                imported = f.call("solve.importPaused", {"path": path})
                r = imported["problem"]
                held = f.call("solve.status", {"problem": r})["savedSearch"]
                check(held is not None and held["description"] == saved["description"]
                      and (held["levelBytes"] > 0) == levels, f"imported {held}")
            # an abort throws away a search no session holds, with the results
            start = len(f.events)
            rev = f.call("solve.abort", {"problem": r})["revision"]
            changed_event(f, rev)
            check(f.call("solve.status", {"problem": r})["savedSearch"] is None, "thrown away")
            check(f.call("problem.get", {"problem": r})["state"] == "unsolved", "unsolved")
            f.fails("solve.abort", {"problem": r}, "invalid_state")
            f.fails("solve.exportPaused", {"problem": r, "path": without}, "invalid_state")
            # without a Panex folder such a file has no place
            f.call("settings.set", {"panexFolder": ""})
            f.fails("solve.importPaused", {"path": with_levels}, "parse_error")
            f.close()
            check(not f.problems, f"contract problems: {f.problems}")
        finally:
            if f.proc.poll() is None:
                f.proc.kill()
            e.called |= f.called


@test
def stacking_import_refused_while_solving(e):
    """solve.importPaused is refused while the open stacking document
    solves: the import empties and fills the folder of the search it
    carries, then the old document goes, and its run, stopping, wrote over
    the imported search (an audit finding; the original refused an import
    while it solved)."""
    with tempfile.TemporaryDirectory() as tmp:
        work = str(pathlib.Path(tmp) / "panex")
        puzzle = pathlib.Path(tmp) / "swap6.xmpuzzle"
        puzzle.write_text(panex_swap(6))
        e.call("settings.set", {"panexFolder": work})
        p = e.call("document.open", {"path": str(puzzle)})["problems"][0]["id"]
        options = {"disassemble": True, "threads": 1}
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": options})
        e.call("solve.pause", {"problem": p})
        check(wait_state(e, p, ("paused", "finished", "error"), start) == "paused", "paused")
        saved = e.call("solve.status", {"problem": p})["savedSearch"]
        exported = str(pathlib.Path(tmp) / "swap6.slsolve")
        e.call("solve.exportPaused", {"problem": p, "path": exported})

        # the same puzzle carried on: no import while its search runs
        start = len(e.events)
        e.call("solve.continue", {"problem": p, "options": options})
        e.fails("solve.importPaused", {"path": exported}, "invalid_state")
        check(e.call("problem.get", {"problem": p})["id"] == p, "the document stays")
        e.call("solve.pause", {"problem": p})
        check(wait_state(e, p, ("paused", "finished", "error"), start) == "paused", "paused again")

        # nothing runs: the import goes through, its search in the folder
        r = e.call("solve.importPaused", {"path": exported})["problem"]
        held = e.call("solve.status", {"problem": r})["savedSearch"]
        check(held is not None and held["description"] == saved["description"],
              f"the imported search {held} (exported {saved})")


# ---- the STL export ----------------------------------------------------------------------------

def same_stl(a, b):
    """Two binary STL files alike: the header, the count, every corner and attribute the
    same bytes, the facet normals within 1e-5 (an x86-64 build without fused multiply-add
    rounds them a little differently from the arm64 build the recording comes from)."""
    if len(a) != len(b) or a[:84] != b[:84]:
        return False
    for t in range(struct.unpack_from("<I", a, 80)[0]):
        at = 84 + 50 * t
        if a[at + 12:at + 50] != b[at + 12:at + 50]:
            return False
        na, nb = struct.unpack_from("<3f", a, at), struct.unpack_from("<3f", b, at)
        if any(abs(u - v) > 1e-5 for u, v in zip(na, nb)):
            return False
    return True


@test
def stl_exports(e):
    params = e.call("export.stlParameters", {"grid": "spheres"})["parameters"]
    check([q["name"] for q in params] == ["Sphere radius", "Connection radius", "Curvature radius",
                                           "Offset", "Recursions", "Inner radius", "Hole diameter",
                                           "Square Hole"], f"the sphere grid's parameters {params}")
    check(params[4]["type"] == "positiveInteger" and params[4]["default"] == 2, f"recursions {params[4]}")
    e.fails("export.stlParameters", {"grid": "hexagons"}, "invalid_params")

    recorded = ROOT / "tests" / "data" / "stl_solution_by_original" / "CubeInCage"
    snap = e.call("document.open", {"path": str(FIXTURES / "CubeInCage.xmpuzzle")})
    params = e.call("export.stlParameters")["parameters"]
    check([q["name"] for q in params] == ["Unit Size", "Unit Size Y", "Unit Size Z", "Bevel", "Offset",
                                           "Interior chamfers", "Uniform bevels", "Unit Beveled"],
          f"the cube grid's parameters {params}")
    defaults = [q["default"] for q in params]
    check(defaults == [10, 0, 0, 0.3, 0.01, 1, 0, 0], f"the defaults {defaults}")
    shapes = [x["id"] for x in snap["shapes"]]

    # the pieces of the first solution, and their files as the original wrote them
    p = snap["problems"][0]["id"]
    sol = e.call("solution.page", {"problem": p, "limit": 1})["rows"][0]["id"]
    pieces = e.call("export.solutionPieces", {"problem": p, "solution": sol})["pieces"]
    listed = (recorded / "pieces.txt").read_text().splitlines()
    check([f"{shapes.index(x['shape'])} {x['count']} {x['fileName']}" for x in pieces] == listed,
          f"the pieces {pieces}")
    for x in pieces:
        r = e.call("export.stl", {"shape": x["shape"], "name": x["fileName"]})
        data = bytes(e.frame(r["frame"]).array("file"))
        check(same_stl(data, (recorded / x["fileName"]).read_bytes()), f"{x['fileName']} as the original's")

    # the preview and its volume; the text file
    preview = e.call("export.stlMesh", {"shape": pieces[0]["shape"], "parameters": defaults})
    check(preview["triangles"] > 0 and preview["volume"] > 0, f"the preview {preview}")
    plain = e.call("export.stlMesh", {"shape": pieces[0]["shape"], "parameters": [1, 0, 0, 0, 0, 1, 0, 0]})
    cells = e.call("shape.info", {"shape": pieces[0]["shape"]})["fixed"]
    check(abs(plain["volume"] - cells) < 1e-3, f"plain cells of unit size: {plain['volume']} for {cells}")
    r = e.call("export.stl", {"shape": pieces[0]["shape"], "binary": False, "name": "frame"})
    text = bytes(e.frame(r["frame"]).array("file")).decode()
    check(text.startswith("solid frame\n  facet normal ") and text.endswith("endsolid\n"), "a text STL")

    # refusals
    e.fails("export.stl", {"shape": shapes[0]}, "invalid_argument")  # the result has variable cells
    e.fails("export.stlMesh", {"shape": pieces[0]["shape"], "parameters": [10, 0, 0]}, "invalid_argument")
    e.fails("export.stlMesh", {"shape": pieces[0]["shape"], "parameters": [0, 0, 0, 0.3, 0.01, 1, 0, 0]},
            "invalid_argument")
    e.fails("export.stlMesh", {"shape": pieces[0]["shape"], "parameters": ["10"]}, "invalid_params")
    e.fails("export.stl", {"shape": pieces[0]["shape"], "name": "a\nb"}, "invalid_argument")
    e.fails("export.stl", {"shape": pieces[0]["shape"], "name": "x" * 256}, "invalid_argument")
    e.fails("export.stl", {"shape": "s999"}, "not_found")
    e.fails("export.solutionPieces", {"problem": p, "solution": "sol99999"}, "not_found")
    # several shapes' files: named as the pieces are
    names = e.call("export.stlFileNames", {"shapes": [x["shape"] for x in pieces]})["fileNames"]
    check(names == [x["fileName"] for x in pieces], f"the shapes' file names {names}")
    e.fails("export.stlFileNames", {"shapes": []}, "invalid_params")
    e.fails("export.stlFileNames", {"shapes": ["s999"]}, "not_found")

    # the sphere grid: the original's mesh fails at 6 recursions, more are not built
    snap = e.call("document.open", {"path": str(FIXTURES / "BallRoom.xmpuzzle")})
    ball = snap["shapes"][1]["id"]
    values = [q["default"] for q in e.call("export.stlParameters")["parameters"]]
    values[4] = 6
    # the mesh is built before it is refused: about 20 s alone under ASan, more
    # beside the other tests
    e.fails("export.stlMesh", {"shape": ball, "parameters": values}, "invalid_argument", timeout=300)
    values[4] = 1
    check(e.call("export.stlMesh", {"shape": ball, "parameters": values})["triangles"] > 0,
          "a ball at one recursion")


IMPORTS = ROOT / "tests" / "data" / "imports"
IMPORTED = ROOT / "tests" / "data" / "imports_by_original"


@test
def imports_exports_conversions(e):
    """Other programs' files imported (deferred part 6): each the puzzle the original's import
    saved, a new untitled document with unsaved changes."""
    for name, fmt in (("pieces.puz", "puzzleSolver3D"), ("plate.scad", "puzzlecad")):
        recorded = as_engine_writes(e, read_puzzle_bytes(IMPORTED / (name.replace(".", "_") + ".xmpuzzle")))
        snap = e.call("document.import", {"format": fmt, "path": str(IMPORTS / name)})
        check(snap["grid"] == "bricks" and snap["path"] is None and snap["dirty"], f"{name} imported {snap}")
        check(not snap["canUndo"], "nothing to undo")
        saved = without_uids(base64.b64decode(e.call("document.saveBytes")["data"]))
        check(saved == recorded, f"{name} saves as the original's import")
        data = base64.b64encode((IMPORTS / name).read_bytes()).decode()
        e.call("document.import", {"format": fmt, "data": data})
        check(without_uids(base64.b64decode(e.call("document.saveBytes")["data"])) == recorded,
              f"{name} from its bytes")
        e.fails("document.save", {}, "invalid_argument")  # Save asks where
    e.fails("document.import", {"format": "puzzleSolver3D", "path": str(IMPORTS / "comma.puz")}, "parse_error")
    e.fails("document.import", {"format": "puzzlecad", "path": str(IMPORTS / "nopieces.scad")}, "parse_error")
    e.fails("document.import", {"format": "puzzlecad", "path": str(IMPORTS / "no such file.scad")}, "io_error")
    e.fails("document.import", {"format": "puzzlecad"}, "invalid_argument")
    e.fails("document.import", {"format": "puzzlecad", "path": "x", "data": ""}, "invalid_argument")
    e.fails("document.import", {"format": "puzzlecad", "data": "%%%"}, "invalid_argument")
    e.fails("document.import", {"format": "stl", "data": ""}, "invalid_params")

    # the Puzzlecad export: the text the original wrote, naming the puzzle's file
    snap = e.call("document.open", {"path": str(FIXTURES / "PelikanBurr.xmpuzzle")})
    p = snap["problems"][0]["id"]
    text = e.call("document.exportPuzzlecad", {"problem": p, "name": "ignored.scad"})["text"]
    check(text == (IMPORTED / "PelikanBurr.p0.scad").read_text(), "PelikanBurr's export as the original's")
    check(e.call("document.exportPuzzlecad")["text"] == (IMPORTED / "PelikanBurr.p1.scad").read_text(),
          "every shape without a problem")
    # the copies, and the result as a tray with a lip after the pieces
    copies = e.call("document.exportPuzzlecad", {"problem": p, "copies": True})["text"]
    check(copies == text, "PelikanBurr has one of each piece")
    e.fails("document.exportPuzzlecad", {"problem": p, "tray": True, "lip": 2}, "invalid_argument")
    e.fails("document.exportPuzzlecad", {"lip": 17}, "invalid_params")
    # the shapes chosen as the pieces
    shapes = [x["id"] for x in snap["shapes"]]
    one = e.call("document.exportPuzzlecad", {"shapes": shapes[1:2]})["text"]
    check(one.count('    [ "') == 1, f"one shape chosen: {one}")
    e.fails("document.exportPuzzlecad", {"problem": p, "shapes": shapes[1:2]}, "invalid_params")
    e.fails("document.exportPuzzlecad", {"shapes": []}, "invalid_params")
    e.fails("document.exportPuzzlecad", {"shapes": ["s99999"]}, "not_found")
    # a document without a file names the export's
    e.call("document.import", {"format": "puzzlecad", "path": str(IMPORTS / "plate.scad")})
    text = e.call("document.exportPuzzlecad", {"name": "/some/where/plate.scad"})["text"]
    check("// plate.scad\n" in text and text.count('    [ "') == 5, f"the header, the pieces and the box: {text}")
    check("// unknown\n" in e.call("document.exportPuzzlecad")["text"], "no name")
    e.fails("document.exportPuzzlecad", {"name": "a\nb"}, "invalid_argument")
    e.fails("document.exportPuzzlecad", {"name": "x" * 256}, "invalid_argument")
    e.fails("document.exportPuzzlecad", {"problem": "p99999"}, "not_found")
    e.call("document.open", {"path": str(FIXTURES / "Bermuda.xmpuzzle")})
    e.fails("document.exportPuzzlecad", {}, "invalid_argument")  # not the cube grid
    e.call("document.new", {"grid": "bricks"})
    e.fails("document.exportPuzzlecad", {}, "invalid_argument")  # no shapes

    # grid conversion: the grids engine.info offers, the original's shapes
    grids = {g["grid"]: g["convertsTo"] for g in e.call("engine.info")["grids"]}
    check(grids["bricks"] == ["rhombic", "tetraOcta"] and all(v == [] for k, v in grids.items() if k != "bricks"),
          f"the grids converted to {grids}")
    with tempfile.TemporaryDirectory() as tmp:
        copy = pathlib.Path(tmp) / "CubeInCage.xmpuzzle"
        shutil.copy(FIXTURES / "CubeInCage.xmpuzzle", copy)
        before = e.call("document.open", {"path": str(copy)})
        for grid, name in (("rhombic", "rhombic"), ("tetraOcta", "tetra-octa")):
            e.call("document.open", {"path": str(copy)})
            snap = e.call("document.convertGrid", {"grid": grid})
            check(snap["grid"] == grid and snap["dirty"] and not snap["canUndo"], f"converted {snap}")
            check(snap["path"] == str(copy), "the path kept, as the original kept its file name")
            check([x["name"] for x in snap["shapes"]] == [x["name"] for x in before["shapes"]], "the names")
            check(without_uids(base64.b64decode(e.call("document.saveBytes")["data"]))
                  == as_engine_writes(e, read_puzzle_bytes(IMPORTED / f"CubeInCage.{name}.xmpuzzle")),
                  f"{grid} as the original's")
        e.call("document.save")
        check(e.call("document.open", {"path": str(copy)})["grid"] == "tetraOcta", "saved over its file")
    e.fails("document.convertGrid", {"grid": "prisms"}, "unsupported")
    e.fails("document.convertGrid", {"grid": "hexagons"}, "invalid_params")


@test
def tilted_tray(e):
    """A Tilted Square puzzle (decision 0045): a cube-grid puzzle with a
    tray. Triple Play (three pieces of seven cells in a 6 by 6 tray with two
    corner walls) is made, solved and changed."""
    prev = e.call("tray.preview", {"tray": {"size": 8, "over": 4, "down": 2}})
    check(prev["whole"] == 45 and prev["over"] == 2 and prev["down"] == 1
          and abs(prev["degrees"] - 26.565) < 0.001, f"the 8 by 8 tray at 1 down 2 over {prev}")
    check(e.call("tray.preview", {"tray": {"size": 8, "over": 2, "down": 1, "allowance": 0.05}})["whole"] == 52,
          "with an allowance")
    check(len(prev["cells"]) == prev["box"][0] * prev["box"][1] and prev["cells"].count("w") == 45
          and len(prev["corners"]) == 4 and prev["placement"] == "best", "the preview's board")
    e.fails("tray.preview", {"tray": {"over": 1, "down": 2}}, "invalid_argument")
    e.fails("tray.preview", {"tray": {"size": 65}}, "invalid_params")
    check(prev["width"] == 8 and prev["height"] == 8 and "size" not in prev, "a square tray's sides")
    # a rectangle (stage E): width and height; size sets both, a side given with it goes over it
    rect = e.call("tray.preview", {"tray": {"width": 6, "height": 8, "over": 2, "down": 1}})
    check(rect["width"] == 6 and rect["height"] == 8 and rect["cells"].count("w") == rect["whole"],
          f"the 6 by 8 tray {rect}")
    lying = e.call("tray.preview", {"tray": {"width": 8, "height": 6, "over": 2, "down": 1}})
    check(lying["whole"] == rect["whole"] and 30 <= rect["whole"] < 45, "turned a quarter it holds as many cells")
    mixed = e.call("tray.preview", {"tray": {"size": 5, "height": 7}})
    check(mixed["width"] == 5 and mixed["height"] == 7, "a height over the size")
    e.fails("tray.preview", {"tray": {"width": 0}}, "invalid_params")
    e.fails("tray.preview", {"tray": {"height": 65}}, "invalid_params")
    e.fails("tray.preview", {"tray": {"color": 1}}, "invalid_params")

    # only a tilted puzzle has a tray
    snap = e.call("document.new", {"grid": "bricks"})
    check(snap["tray"] is None, "a brick puzzle has no tray")
    e.fails("tray.set", {"tray": {"size": 4}}, "unsupported")
    e.fails("tray.setWalls", {"squares": [[0, 0]], "wall": True}, "unsupported")
    e.fails("document.new", {"grid": "sliding", "tray": {}}, "invalid_argument")
    e.fails("document.new", {"grid": "bricks", "tray": {"over": 1, "down": 2}}, "invalid_argument")

    snap = e.call("document.new", {"grid": "bricks", "tray": {"size": 6, "over": 3, "down": 1,
                                                               "allowance": 0.05}})
    tray = snap["tray"]
    check(snap["grid"] == "bricks" and tray["width"] == 6 and tray["height"] == 6
          and tray["placement"] == "best"
          and tray["whole"] == 26 and tray["walls"] == [], f"the new tray {tray}")
    board = snap["shapes"][0]
    check(len(snap["shapes"]) == 1 and board["board"] and board["fits"] and board["label"] == "B"
          and board["variable"] == 26 and board["fixed"] == 0
          and board["size"] == tray["box"] + [1], f"the board {board}")
    check(len(snap["problems"]) == 1, "one problem")
    p = snap["problems"][0]["id"]
    check(e.call("problem.get", {"problem": p})["result"] == board["id"], "its result is the board")

    # the corner walls: they belong to the tray
    r = e.call("tray.setWalls", {"squares": [[5, 0], [0, 5]], "wall": True})
    check(r["changed"] == 2, "two walls")
    ev = changed_event(e, r["revision"])
    check("tray" in ev["what"] and "shapes" in ev["what"], f"the walls' event {ev}")
    check(e.call("tray.setWalls", {"squares": [[5, 0]], "wall": True})["changed"] == 0, "a wall already")
    e.fails("tray.setWalls", {"squares": [[6, 0]], "wall": True}, "invalid_argument")
    tray = e.call("document.get")["tray"]
    x, y = tray["box"]
    check(tray["whole"] == 24 and tray["walls"] == [[5, 0], [0, 5]] and len(tray["cells"]) == x * y
          and tray["cells"].count("w") == 24 and tray["cells"].count("c") == tray["cut"]
          and len(tray["corners"]) == 4 and len(tray["wallPolygons"]) == 2, f"the walled tray {tray}")

    def draw(art, tray=tray):
        """A new piece with a 4 by 4 picture's cells, at the first place
        where they are all whole cells of the tray's board."""
        x, y = tray["box"]
        cells = [(k % 4, k // 4) for k in range(16) if art[k] == "#"]
        shape = e.call("shape.create")["shape"]
        for oy in range(-3, y):
            for ox in range(-3, x):
                at = [(ox + cx, oy + cy) for cx, cy in cells]
                if all(0 <= ax < x and 0 <= ay < y and tray["cells"][ay * x + ax] == "w" for ax, ay in at):
                    n = e.call("shape.setCells", {"shape": shape, "tool": "fixed",
                                                  "cells": [[ax, ay, 0] for ax, ay in at]})["changed"]
                    check(n == len(cells), "the piece's cells")
                    return shape
        check(False, "the piece fits nowhere")

    pieces = [draw(art) for art in ("_#___###_#__##__", "_#___#___#####__", "_#___#####___#__")]
    snap = e.call("document.get")
    check([s["label"] for s in snap["shapes"]] == ["B", "S1", "S2", "S3"]
          and all(s["size"] == board["size"] and s["fits"] and not s["board"] for s in snap["shapes"][1:]),
          "the pieces have the board's size")
    for s in pieces:
        e.call("problem.setPieceCount", {"problem": p, "shape": s, "min": 1, "max": 1})
    # the other tilts are tilted_tilts' matter: off, a finished solve starts nothing
    e.call("problem.setSolverSettings", {"problem": p, "settings": {"otherTilts": False}})

    # off the whole cells an edit changes nothing
    cut = [[k % x, k // x, 0] for k in range(x * y) if tray["cells"][k] != "w"]
    check(e.call("shape.setCells", {"shape": pieces[0], "tool": "fixed", "cells": cut})["changed"] == 0,
          "cut cells take no piece")

    # solved: 21 cells on a board of 24, one assembly (the two ways are one
    # another turned half round)
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    e.drain()
    check(e.call("problem.get", {"problem": p})["assemblies"] == 1, "Triple Play has one assembly")
    # not turned over the pieces as drawn do not go
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"flipPieces": False}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved again")
    e.drain()
    check(e.call("problem.get", {"problem": p})["assemblies"] <= 2, "without turning over")

    # the Transform preview of a piece shows where the task leaves it; the
    # board has none
    e.fails("shape.taskPreview", {"shape": board["id"], "task": "rotate10"}, "invalid_argument")
    # what the board and the sizes refuse
    b = board["id"]
    e.fails("shape.delete", {"shape": b}, "invalid_argument")
    e.fails("shape.duplicate", {"shape": b}, "invalid_argument")
    e.fails("shape.move", {"shape": b, "toIndex": 1}, "invalid_argument")
    e.fails("shape.setCells", {"shape": b, "tool": "fixed", "cells": [[2, 2, 0]]}, "invalid_argument")
    e.fails("shape.resize", {"shape": pieces[0], "size": [4, 4, 1]}, "invalid_argument")
    e.fails("problem.setResult", {"problem": p, "shape": pieces[0]}, "invalid_argument")
    e.fails("problem.clearResult", {"problem": p}, "invalid_argument")
    e.fails("problem.setPieceCount", {"problem": p, "shape": b, "min": 1, "max": 1}, "invalid_argument")
    second = e.call("problem.create")["problem"]
    check(e.call("problem.get", {"problem": second})["result"] == b, "a new problem's result is the board")

    # another tilt, strict: the board again, the pieces kept, the solutions
    # gone; one step back
    rev = e.call("tray.set", {"tray": {"over": 4, "down": 2, "allowance": 0}})["revision"]
    ev = changed_event(e, rev)
    check(set(ev["what"]) >= {"tray", "shapes", "problems"} and len(ev["shapes"]) == 4, f"the tilt's event {ev}")
    snap = e.call("document.get")
    check(snap["tray"]["over"] == 2 and snap["tray"]["down"] == 1 and snap["tray"]["allowance"] == 0
          and snap["tray"]["walls"] == [[5, 0], [0, 5]]
          and snap["shapes"][0]["variable"] == snap["tray"]["whole"]
          and all(s["fixed"] == 7 and s["size"] == snap["tray"]["box"] + [1] for s in snap["shapes"][1:]),
          f"the new tilt {snap['tray']}")
    check(e.call("problem.get", {"problem": p})["state"] == "unsolved", "the solutions went")
    check(e.call("tray.set", {"tray": {"over": 2, "down": 1}})["revision"] == rev, "the same again: no step")
    e.fails("tray.set", {"tray": {"size": 2}}, "invalid_argument")
    e.call("edit.undo")
    snap = e.call("document.get")
    check(snap["tray"]["over"] == 3 and snap["tray"]["allowance"] == 0.05, "undone")

    # saved and opened again
    data = e.call("document.saveBytes")["data"]
    again = e.call("document.openBytes", {"data": data})
    check(again["tray"] == snap["tray"] and [s["size"] for s in again["shapes"]] == [s["size"] for s in snap["shapes"]],
          "the same tray from the file")

    # a rectangular tray (stage E): 6 by 8 at 1 down 2 over. It is the 8 by
    # 8 tray with its last two columns walled, so the same pieces go into
    # both in as many ways.
    arts = ("_#___###_#__##__", "_#___#___#####__", "_#___#####___#__")

    def solved(settings, walls):
        """A new puzzle with the tray and Triple Play's pieces, solved:
        its tray and its assemblies."""
        made = e.call("document.new", {"grid": "bricks", "tray": settings})
        if walls:
            check(e.call("tray.setWalls", {"squares": walls, "wall": True})["changed"] == len(walls), "walled")
        tray = e.call("document.get")["tray"]
        problem = made["problems"][0]["id"]
        for art in arts:
            e.call("problem.setPieceCount", {"problem": problem, "shape": draw(art, tray), "min": 1, "max": 1})
        e.call("problem.setSolverSettings", {"problem": problem, "settings": {"otherTilts": False}})
        start = len(e.events)
        e.call("solve.start", {"problem": problem, "options": {}})
        check(wait_state(e, problem, ("finished", "error"), start) == "finished", "the tray solved")
        e.drain()
        return tray, e.call("problem.get", {"problem": problem})["assemblies"]

    square, in_square = solved({"size": 8, "over": 2, "down": 1},
                               [[x, y] for y in range(8) for x in (6, 7)])
    rect, in_rect = solved({"width": 6, "height": 8, "over": 2, "down": 1}, [])
    check(rect["width"] == 6 and rect["height"] == 8 and rect["walls"] == [] and rect["wallPolygons"] == []
          and len(rect["cells"]) == rect["box"][0] * rect["box"][1], f"the rectangular tray {rect}")
    check(rect["whole"] == square["whole"] and len(square["walls"]) == 16, "the rectangle's board is the walled square's")
    check(in_rect == in_square and in_rect > 0, f"as many assemblies: {in_rect} and {in_square}")
    # its corners: 6 along the first side, 8 along the second
    c = rect["corners"]
    side = lambda a, b: ((c[a][0] - c[b][0]) ** 2 + (c[a][1] - c[b][1]) ** 2) ** 0.5
    check(abs(side(0, 1) - 6) < 1e-9 and abs(side(1, 2) - 8) < 1e-9, "the tray's corners")

    # walls are the rectangle's squares; a new width or height keeps those still inside
    check(e.call("tray.setWalls", {"squares": [[5, 7], [0, 0]], "wall": True})["changed"] == 2, "walls of the rectangle")
    e.fails("tray.setWalls", {"squares": [[6, 0]], "wall": True}, "invalid_argument")
    e.fails("tray.setWalls", {"squares": [[0, 8]], "wall": True}, "invalid_argument")
    e.call("tray.set", {"tray": {"width": 9}})
    t = e.call("document.get")["tray"]
    check(t["width"] == 9 and t["height"] == 8 and t["walls"] == [[0, 0], [5, 7]], f"wider {t}")
    e.call("tray.set", {"tray": {"height": 7}})
    t = e.call("document.get")["tray"]
    check(t["width"] == 9 and t["height"] == 7 and t["walls"] == [[0, 0]], f"lower {t}")
    rev = e.call("tray.set", {"tray": {"size": 9, "height": 7}})["revision"]
    check(rev == e.call("document.get")["revision"] and e.call("document.get")["tray"] == t, "the same again")
    e.call("tray.set", {"tray": {"size": 10}})
    t = e.call("document.get")["tray"]
    check(t["width"] == 10 and t["height"] == 10 and t["walls"] == [[0, 0]], f"a square again {t}")
    e.call("edit.undo")
    e.call("edit.undo")
    snap = e.call("document.get")
    check(snap["tray"]["width"] == 9 and snap["tray"]["height"] == 8
          and snap["tray"]["walls"] == [[0, 0], [5, 7]], "two steps back")
    # saved and opened again: width and height in the file
    again = e.call("document.openBytes", {"data": e.call("document.saveBytes")["data"]})
    check(again["tray"] == snap["tray"] and [s["size"] for s in again["shapes"]] == [s["size"] for s in snap["shapes"]],
          "the same rectangular tray from the file")


@test
def tilted_placements(e):
    """Every placement of a tilted tray (stage G of
    docs/PLAN_FINISHED/TILTED-SQUARE-PLAN.md): the boards the tray can give, and the job
    that counts a problem's assemblies on each. Triple Play with its walls
    on the other diagonal: the best placement takes no pieces, others do."""
    e.call("document.new", {"grid": "bricks"})
    e.fails("tray.placements", {}, "unsupported")
    plain = e.call("problem.create")["problem"]
    e.fails("tray.fitPlacements", {"problem": plain}, "unsupported")

    snap = e.call("document.new", {"grid": "bricks", "tray": {"size": 6, "over": 3, "down": 1,
                                                                "allowance": 0.05}})
    p = snap["problems"][0]["id"]
    e.call("tray.setWalls", {"squares": [[0, 0], [5, 5]], "wall": True})
    tray = e.call("document.get")["tray"]

    def draw(art, tray):
        x, y = tray["box"]
        cells = [(k % 4, k // 4) for k in range(16) if art[k] == "#"]
        shape = e.call("shape.create")["shape"]
        for oy in range(-3, y):
            for ox in range(-3, x):
                at = [(ox + cx, oy + cy) for cx, cy in cells]
                if all(0 <= ax < x and 0 <= ay < y and tray["cells"][ay * x + ax] == "w" for ax, ay in at):
                    e.call("shape.setCells", {"shape": shape, "tool": "fixed",
                                              "cells": [[ax, ay, 0] for ax, ay in at]})
                    return shape
        check(False, "the piece fits nowhere")

    e.fails("tray.fitPlacements", {"problem": p}, "invalid_argument")  # no pieces yet
    for art in ("_#___###_#__##__", "_#___#___#####__", "_#___#####___#__"):
        e.call("problem.setPieceCount", {"problem": p, "shape": draw(art, tray), "min": 1, "max": 1})
    # the other tilts are tilted_tilts' matter: off, a finished solve starts nothing
    e.call("problem.setSolverSettings", {"problem": p, "settings": {"otherTilts": False}})
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    e.drain()
    check(e.call("problem.get", {"problem": p})["assemblies"] == 0, "the best placement takes no pieces")

    # the boards: the one in use (the best) first, the most cells first,
    # each drawn by tray.preview at its shift
    placed = e.call("tray.placements")
    boards = placed["boards"]
    check(len(boards) == 6 and placed["complete"] and placed["inUse"] == 0, f"the placements {placed}")
    check(boards[0]["shiftX"] == tray["shiftX"] and boards[0]["shiftY"] == tray["shiftY"]
          and boards[0]["whole"] == tray["whole"] == 24, "the best placement is the first")
    check([b["whole"] for b in boards] == sorted((b["whole"] for b in boards), reverse=True), "the most cells first")
    for b in boards:
        shown = e.call("tray.preview", {"tray": {"placement": "custom", "shiftX": b["shiftX"],
                                                 "shiftY": b["shiftY"]}})
        check(shown["whole"] == b["whole"] and abs(shown["shiftX"] - b["shiftX"]) < 1e-9
              and abs(shown["shiftY"] - b["shiftY"]) < 1e-9, f"the board at its shift {b}")

    # the fit: every board tried, the document not changed
    e.fails("tray.fitPlacements", {"problem": "p999"}, "not_found")
    e.fails("tray.fitPlacementsStop", {"problem": p}, "invalid_state")
    idle = e.call("tray.fitPlacementsStatus", {"problem": p})
    check(not idle["active"] and idle["boards"] == [] and idle["total"] == 0, f"no fit yet {idle}")
    rev = e.call("document.get")["revision"]
    start = len(e.events)
    check(e.call("tray.fitPlacements", {"problem": p, "options": {}})["total"] == 6, "six boards to try")
    end = e.wait_event("tray.fitEnded", lambda q: q["problem"] == p, start=start)
    check(end["total"] == 6 and end["done"] == 6 and not end["stopped"] and end["failure"] is None
          and end["complete"] and all(b["counted"] for b in end["boards"]), f"the fit's end {end}")
    check([(b["shiftX"], b["shiftY"], b["whole"]) for b in end["boards"]]
          == [(b["shiftX"], b["shiftY"], b["whole"]) for b in boards], "the fit's boards are the list's")
    check(end["boards"][0]["assemblies"] == 0 and any(b["assemblies"] > 0 for b in end["boards"]),
          f"other placements take the pieces {end['boards']}")
    # its end is a revision of its own, of the problem alone
    ev = changed_event(e, rev + 1)
    check(ev["what"] == ["problems"] and ev["problems"] == [p], f"the end's event {ev}")
    after = e.call("document.get")
    check(after["tray"] == tray and not after["solving"], "the document is as it was")
    status = e.call("tray.fitPlacementsStatus", {"problem": p})
    check(not status["active"] and status["boards"] == end["boards"] and status["done"] == 6, "the status after")

    # a board that takes the pieces, used: the solve finds its count
    k = next(i for i, b in enumerate(end["boards"]) if b["assemblies"] > 0)
    e.call("tray.set", {"tray": {"placement": "custom", "shiftX": boards[k]["shiftX"],
                                 "shiftY": boards[k]["shiftY"]}})
    check(e.call("tray.placements")["inUse"] == k, "the board in use")
    check(e.call("tray.fitPlacementsStatus", {"problem": p})["boards"] == [], "the tray changed: the counts went")
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved at the placement")
    e.drain()
    check(e.call("problem.get", {"problem": p})["assemblies"] == end["boards"][k]["assemblies"],
          "the placement's count")

    # a long fit (twenty dominoes on 45 cells), told as it goes, the
    # document frozen meanwhile, stopped; then one ended by a new document
    snap = e.call("document.new", {"grid": "bricks", "tray": {"size": 8, "over": 2, "down": 1}})
    p = snap["problems"][0]["id"]
    domino = draw("##______________", snap["tray"])
    e.call("problem.setPieceCount", {"problem": p, "shape": domino, "min": 20, "max": 20})
    start = len(e.events)
    total = e.call("tray.fitPlacements", {"problem": p, "options": {"threads": 2}})["total"]
    check(total >= 2, "two boards or more")
    told = e.wait_event("tray.fitProgress", lambda q: q["problem"] == p and q["boards"][0]["assemblies"] > 0,
                        start=start)
    check(told["done"] == 0 and told["total"] == total and not told["boards"][0]["counted"]
          and 0 <= told["current"] <= 1, f"the progress {told}")
    check(e.call("tray.fitPlacementsStatus", {"problem": p})["active"], "active")
    e.fails("tray.set", {"tray": {"over": 3}}, "invalid_state")
    e.fails("tray.fitPlacements", {"problem": p}, "invalid_state")
    e.fails("solve.start", {"problem": p}, "invalid_state")
    e.call("tray.fitPlacementsStop", {"problem": p})
    end = e.wait_event("tray.fitEnded", lambda q: q["problem"] == p, start=start)
    check(end["stopped"] and end["done"] == 0 and end["failure"] is None
          and end["boards"][0]["assemblies"] > 0 and not end["boards"][0]["counted"], f"stopped {end}")
    e.drain()
    start = len(e.events)
    e.call("tray.fitPlacements", {"problem": p})
    e.call("document.new", {"grid": "bricks"})
    gone = e.wait_event("tray.fitEnded", lambda q: q["problem"] == p, start=start)
    check(gone["stopped"], "the fit ended with its document")


# The twelve pentominoes and a square of four: 64 cells, which fill a
# straight 8 by 8 tray in 16146 ways that take a solve minutes to list.
PENTOMINOES = (
    ((1, 0), (2, 0), (0, 1), (1, 1), (1, 2)), ((0, 0), (1, 0), (2, 0), (3, 0), (4, 0)),
    ((0, 0), (1, 0), (2, 0), (3, 0), (0, 1)), ((0, 0), (1, 0), (1, 1), (2, 1), (3, 1)),
    ((0, 0), (1, 0), (0, 1), (1, 1), (0, 2)), ((0, 0), (1, 0), (2, 0), (1, 1), (1, 2)),
    ((0, 0), (2, 0), (0, 1), (1, 1), (2, 1)), ((0, 0), (0, 1), (0, 2), (1, 2), (2, 2)),
    ((0, 0), (0, 1), (1, 1), (1, 2), (2, 2)), ((1, 0), (0, 1), (1, 1), (2, 1), (1, 2)),
    ((0, 0), (1, 0), (2, 0), (3, 0), (1, 1)), ((0, 0), (1, 0), (1, 1), (1, 2), (2, 2)),
    ((0, 0), (1, 0), (0, 1), (1, 1)))


@test
def tilted_tilts(e):
    """The other tilts of a tilted tray (decision 0056, stage H of
    docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md): when a tilted problem's
    solve ends finished the engine tries its pieces at the six other tilts,
    on every board of each. Triple Play fits at 1 down 3 over only."""
    slopes = lambda tilts: [(t["down"], t["over"]) for t in tilts]  # noqa: E731
    others_of_13 = [(0, 1), (1, 1), (1, 2), (1, 4), (1, 5), (1, 6)]

    # only a tilted puzzle has other tilts
    e.call("document.new", {"grid": "bricks"})
    plain = e.call("problem.create")["problem"]
    e.fails("tray.tiltsStart", {"problem": plain}, "unsupported")
    e.fails("solution.page", {"problem": plain, "tilt": {"down": 1, "over": 2}}, "invalid_argument")
    check(e.call("problem.get", {"problem": plain})["otherTilts"] == [], "a brick problem has none")
    idle = e.call("tray.tiltsStatus", {"problem": plain})
    check(not idle["active"] and idle["tilts"] == [] and idle["total"] == 0, f"nor a status {idle}")

    # Triple Play as its file has it: solved, and no other tilt tried yet
    snap = e.call("document.open", {"path": str(FIXTURES / "tilted" / "TriplePlay.xmpuzzle")})
    p, q = [x["id"] for x in snap["problems"]]
    waiting = snap["problems"][0]["otherTilts"]
    check(slopes(waiting) == others_of_13
          and all(t["state"] == "waiting" and t["assemblies"] == 0 and t["boards"] == 0 and t["tried"] == 0
                  and not t["atLeast"] for t in waiting), f"six tilts wait {waiting}")
    check(waiting[0]["degrees"] == 0 and abs(waiting[1]["degrees"] - 45) < 1e-9
          and abs(waiting[2]["degrees"] - 26.565) < 0.001, "each tilt's angle")
    check(e.call("problem.get", {"problem": p})["otherTilts"] == waiting, "the detail has them too")
    idle = e.call("tray.tiltsStatus", {"problem": p})
    check(not idle["active"] and not idle["stopped"] and idle["failure"] is None and idle["done"] == 0
          and idle["total"] == 6 and idle["tilts"] == waiting, f"the status before {idle}")
    e.fails("tray.tiltsStop", {"problem": p}, "invalid_state")
    e.fails("tray.tiltsStart", {"problem": "p999"}, "not_found")
    e.fails("tray.tiltsStatus", {"problem": "p999"}, "not_found")
    e.fails("tray.tiltsStop", {"problem": "p999"}, "not_found")

    # solved: its end starts the other tilts, and every one is tried to
    # its end with no assembly
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    end = e.wait_event("tray.tiltsEnded", lambda m: m["problem"] == p, start=start)
    check(end["total"] == 6 and end["done"] == 6 and not end["stopped"] and end["failure"] is None,
          f"the try's end {end}")
    check(slopes(end["tilts"]) == others_of_13
          and all(t["state"] == "finished" and t["assemblies"] == 0 and not t["atLeast"]
                  and t["tried"] == t["boards"] for t in end["tilts"]), f"no other tilt takes the pieces {end}")
    check([t["boards"] for t in end["tilts"]] == [1, 3, 4, 9, 10, 12], "every board of each tilt")
    e.drain()
    snap = e.call("document.get")
    check(not snap["solving"] and snap["dirty"], "the try is over, and the document changed")
    check(snap["problems"][0]["otherTilts"] == end["tilts"] and snap["problems"][0]["assemblies"] == 1
          and snap["problems"][1]["otherTilts"] == waiting, "the problem holds them, the other problem none")
    status = e.call("tray.tiltsStatus", {"problem": p})
    check(not status["active"] and not status["stopped"] and status["done"] == 6
          and status["tilts"] == end["tilts"], f"the status after {status}")
    # a tilt without an assembly has an empty page; the problem's own list is as it was
    page = e.call("solution.page", {"problem": p, "tilt": {"down": 1, "over": 2}})
    check(page["total"] == 0 and page["rows"] == [], f"an empty page {page}")
    check(e.call("solution.page", {"problem": p})["total"] == 1, "the solve's own assembly")
    e.fails("solution.page", {"problem": p, "tilt": {"down": 1, "over": 2}, "sortBy": "level"}, "invalid_argument")
    e.fails("solution.page", {"problem": p, "tilt": {"down": 1, "over": 2}, "sortBy": "moves"}, "invalid_argument")
    e.fails("solution.page", {"problem": p, "tilt": {"down": 2, "over": 3}}, "invalid_params")
    e.fails("solution.get", {"problem": p, "solution": "sol1", "tilt": {"down": 1, "over": 2}}, "not_found")
    # saved with the problem, and there again when the file is opened
    data = e.call("document.saveBytes")["data"]
    check(b"<otherTilts>" in base64.b64decode(data), "the file has them")
    again = e.call("document.openBytes", {"data": data})
    check(again["problems"][0]["otherTilts"] == end["tilts"], "the same from the file")
    p, q = [x["id"] for x in again["problems"]]

    # the tray set to 1 down 2 over: the results go with the solutions, and
    # the tilts are others
    e.call("tray.set", {"tray": {"over": 2, "down": 1}})
    snap = e.call("document.get")
    tray = snap["tray"]
    others_of_12 = [(0, 1), (1, 1), (1, 3), (1, 4), (1, 5), (1, 6)]
    check(slopes(snap["problems"][0]["otherTilts"]) == others_of_12
          and all(t["state"] == "waiting" for t in snap["problems"][0]["otherTilts"]), "the results went with the tilt")
    # one face up (the pieces not turned over): no assembly there, and one at 1 down 3 over
    start = len(e.events)
    e.call("solve.start", {"problem": q, "options": {"flipPieces": False}})
    check(wait_state(e, q, ("finished", "error"), start) == "finished", "solved at 1 down 2 over")
    told = e.wait_event("tray.tiltsEnded", lambda m: m["problem"] == q, start=start)
    e.drain()
    check(e.call("problem.get", {"problem": q})["assemblies"] == 0, "no assembly at 1 down 2 over")
    check(slopes(told["tilts"]) == others_of_12 and told["done"] == 6
          and [t["assemblies"] for t in told["tilts"]] == [0, 0, 1, 0, 0, 0]
          and all(t["state"] == "finished" and t["tried"] == t["boards"] for t in told["tilts"]),
          f"the pieces fit at 1 down 3 over {told}")
    # (on its board the solve lists that arrangement twice, the second the
    # first turned half around: the tilt has it once)
    at13 = {"down": 1, "over": 3}
    page = e.call("solution.page", {"problem": q, "tilt": at13})
    check(page["total"] == 1 and len(page["rows"]) == 1 and page["disassembled"] == 0, f"its page {page}")
    row = page["rows"][0]
    check(row["index"] == 0 and row["assembly"] == 0 and row["pieces"] == 3 and row["disassembly"] == "none"
          and row["moves"] is None and row["movesText"] is None, f"its row {row}")
    check(e.call("solution.page", {"problem": q, "tilt": at13, "sortBy": "pieces", "descending": True})["rows"]
          == [row], "by the pieces")
    got = e.call("solution.get", {"problem": q, "solution": row["id"], "tilt": at13})
    board = got["board"]
    check(got["row"] == row and len(got["placements"]) == 3 and all(x["placed"] for x in got["placements"]),
          f"the assembly {got['placements']}")
    check(board["over"] == 3 and board["down"] == 1 and board["placement"] == "custom"
          and board["width"] == 6 and board["allowance"] == tray["allowance"] and board["walls"] == tray["walls"]
          and abs(board["degrees"] - 18.435) < 0.001 and len(board["corners"]) == 4
          and len(board["wallPolygons"]) == 2 and board["cells"].count("w") == board["whole"] == 24,
          f"the board it lies on {board}")
    e.fails("solution.get", {"problem": q, "solution": "sol2", "tilt": at13}, "not_found")
    e.fails("solution.get", {"problem": q, "solution": row["id"], "tilt": {"down": 1, "over": 4}}, "not_found")

    # that tilt used: the tray set to it at the assembly's board, where a
    # solve finds the assembly; one step back
    rev = e.call("tray.set", {"tray": {"over": 3, "down": 1, "placement": "custom",
                                       "shiftX": board["shiftX"], "shiftY": board["shiftY"]}})["revision"]
    changed_event(e, rev)
    used = e.call("document.get")["tray"]
    check({k: used[k] for k in ("over", "down", "placement", "whole", "cells", "box")}
          == {k: board[k] for k in ("over", "down", "placement", "whole", "cells", "box")}, "the board is the tray's")
    e.call("problem.setSolverSettings", {"problem": q, "settings": {"flipPieces": False, "otherTilts": False}})
    start = len(e.events)
    e.call("solve.start", {"problem": q, "options": {"flipPieces": False}})
    check(wait_state(e, q, ("finished", "error"), start) == "finished", "solved at the tilt used")
    e.drain()
    own = e.call("solution.page", {"problem": q})
    placed = [e.call("solution.get", {"problem": q, "solution": r["id"]})["placements"] for r in own["rows"]]
    # (its placements are not the tilt's: the tray's change laid the
    # pieces' cells in the new board's box, and a placement is of a shape's
    # cells as they are)
    check(own["total"] == 2 and all(len(x) == 3 for x in placed), "the solve at the tilt used finds the assembly")
    check("board" not in e.call("solution.get", {"problem": q, "solution": own["rows"][0]["id"]}),
          "a solution of the problem's own has no board")
    # the switch was off for that solve: nothing ran
    snap = e.call("document.get")
    check(not snap["solving"] and all(t["state"] == "waiting" for t in snap["problems"][1]["otherTilts"])
          and e.call("problem.get", {"problem": q})["solverSettings"]["otherTilts"] is False,
          "with the switch off a finished solve starts nothing")
    # started by hand then: the solutions stay, the try is a revision of its own
    start = len(e.events)
    r = e.call("tray.tiltsStart", {"problem": q, "options": {"flipPieces": False}})
    check(r["total"] == 6, f"six tilts to try {r}")
    ev = changed_event(e, r["revision"])
    check("problems" in ev["what"] and ev["problems"] == [q], f"the start's event {ev}")
    hand = e.wait_event("tray.tiltsEnded", lambda m: m["problem"] == q, start=start)
    e.drain()
    check(hand["done"] == 6 and not hand["stopped"] and slopes(hand["tilts"]) == others_of_13
          and all(t["assemblies"] == 0 for t in hand["tilts"]), f"by hand {hand}")
    check(e.call("solution.page", {"problem": q})["total"] == 2, "the solutions are still there")
    # one undo step, as a take-apart's: undone the tilts wait again, redone they are back
    check(e.call("edit.history")["undo"][-1] == "Try other tilts P2", "the try's step")
    e.call("edit.undo")
    check(all(t["state"] == "waiting" for t in e.call("problem.get", {"problem": q})["otherTilts"])
          and e.call("solution.page", {"problem": q})["total"] == 2, "undone: the solutions without the tilts")
    e.call("edit.redo")
    check(e.call("problem.get", {"problem": q})["otherTilts"] == hand["tilts"], "redone")
    # all six are finished: by hand again, every one is tried again
    start = len(e.events)
    check(e.call("tray.tiltsStart", {"problem": q})["total"] == 6, "every tilt again")
    e.wait_event("tray.tiltsEnded", lambda m: m["problem"] == q, start=start)
    e.drain()
    # Reset drops them with the solutions
    e.call("solve.reset", {"problem": q})
    check(all(t["state"] == "waiting" for t in e.call("problem.get", {"problem": q})["otherTilts"]),
          "reset: the tilts wait again")

    # A long try, told as it goes, the document frozen meanwhile, stopped:
    # the pentominoes on an 8 by 8 tray at 1 down 2 over. They do not fit
    # its 45 cells; the straight tray, the first tilt tried, takes them in
    # more ways than the try lists before it is stopped.
    snap = e.call("document.new", {"grid": "bricks", "tray": {"size": 8, "over": 2, "down": 1}})
    p = snap["problems"][0]["id"]
    x, y = snap["tray"]["box"]
    whole = {(k % x, k // x) for k in range(x * y) if snap["tray"]["cells"][k] == "w"}
    for cells in PENTOMINOES:
        at = next([(ox + cx, oy + cy) for cx, cy in cells] for oy in range(y) for ox in range(x)
                  if all((ox + cx, oy + cy) in whole for cx, cy in cells))
        shape = e.call("shape.create")["shape"]
        e.call("shape.setCells", {"shape": shape, "tool": "fixed", "cells": [[ax, ay, 0] for ax, ay in at]})
        e.call("problem.setPieceCount", {"problem": p, "shape": shape, "min": 1, "max": 1})
    start = len(e.events)
    r = e.call("tray.tiltsStart", {"problem": p, "options": {"threads": 2}})
    check(r["total"] == 6, "six tilts")
    told = e.wait_event("tray.tiltsProgress",
                        lambda m: m["problem"] == p and m["tilts"][0]["state"] == "running" and m["tilts"][0]["boards"],
                        start=start)
    check(told["done"] == 0 and told["total"] == 6 and 0 <= told["current"] <= 1 and not told["stopped"]
          and told["tilts"][0]["boards"] == 1 and told["tilts"][0]["tried"] == 0
          and (told["tilts"][0]["down"], told["tilts"][0]["over"]) == (0, 1)
          and all(t["state"] == "waiting" for t in told["tilts"][1:]), f"the progress {told}")
    status = e.call("tray.tiltsStatus", {"problem": p})
    check(status["active"] and status["tilts"][0]["state"] == "running", f"active {status}")
    check(e.call("document.get")["solving"], "the document is frozen")
    e.fails("tray.set", {"tray": {"over": 3}}, "invalid_state")
    e.fails("tray.tiltsStart", {"problem": p}, "invalid_state")
    e.fails("tray.fitPlacements", {"problem": p}, "invalid_state")
    e.fails("solve.start", {"problem": p}, "invalid_state")
    e.call("tray.tiltsStop", {"problem": p})
    end = e.wait_event("tray.tiltsEnded", lambda m: m["problem"] == p, start=start)
    check(end["stopped"] and end["done"] == 0 and end["failure"] is None
          and end["tilts"][0]["state"] == "stopped" and end["tilts"][0]["tried"] == 0
          and not end["tilts"][0]["atLeast"]
          and all(t["state"] == "waiting" for t in end["tilts"][1:]), f"stopped {end}")
    e.drain()
    snap = e.call("document.get")
    check(not snap["solving"] and snap["problems"][0]["otherTilts"] == end["tilts"], "the stopped tilt is the problem's")
    status = e.call("tray.tiltsStatus", {"problem": p})
    check(not status["active"] and status["stopped"] and status["tilts"] == end["tilts"], f"the status after {status}")
    # carried on by hand (the stopped tilt and those after it), and ended by a new document
    start = len(e.events)
    check(e.call("tray.tiltsStart", {"problem": p, "options": {"threads": 2}})["total"] == 6, "all six again")
    e.call("document.new", {"grid": "bricks"})
    gone = e.wait_event("tray.tiltsEnded", lambda m: m["problem"] == p, start=start)
    check(gone["stopped"], "the try ended with its document")


def hook_box(e, side, hooks):
    """A problem whose assembler takes long to prepare: a box of side^3
    variable cells and `hooks` pieces without symmetry (a bar of 3 + i cells
    with one beside its second). The matrix is built in a moment; its
    reduce runs for seconds in a release build."""
    e.call("document.new", {"grid": "bricks"})
    box = e.call("shape.create", {"size": [side, side, side]})["shape"]
    e.call("shape.setBox", {"shape": box, "tool": "variable", "from": [0, 0, 0], "to": [side - 1] * 3})
    p = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": p, "shape": box})
    for i in range(hooks):
        hook = e.call("shape.create", {"size": [3 + i, 2, 1]})["shape"]
        e.call("shape.setBox", {"shape": hook, "tool": "fixed", "from": [0, 0, 0], "to": [2 + i, 0, 0]})
        e.call("shape.setBox", {"shape": hook, "tool": "fixed", "from": [1, 1, 0], "to": [1, 1, 0]})
        e.call("problem.setPieceCount", {"problem": p, "shape": hook, "min": 1, "max": 1})
    return p


@test
def assembly_explorer_prepared_beside_the_calls(e):
    """Cleanup item 18.1: explore.openAssembly answers at once and the matrix
    is built on a thread of the explorer's own. While a big one is prepared
    the engine answers (it held every call until the build's end), tells
    how far the build is, and explore.close ends it."""
    p = hook_box(e, 20, 4)
    start = len(e.events)
    ax = e.call("explore.openAssembly", {"problem": p})
    check(set(ax) == {"handle", "pieces"} and ax["pieces"] == 4, f"the reply {ax}")
    mine = lambda q: q["handle"] == ax["handle"]  # noqa: E731
    # answered while the explorer is being prepared: no explore.ready yet
    check(e.call("engine.info")["methods"], "engine.info")
    check(e.call("problem.get", {"problem": p})["pieces"] == 4, "problem.get")
    e.fails("explore.step", {"handle": ax["handle"]}, "invalid_state")
    e.fails("explore.placements", {"handle": ax["handle"], "piece": 0}, "invalid_state")
    told = e.wait_event("explore.preparing", mine, start=start)
    check(told["progress"]["placements"] > 0, f"explore.preparing {told}")
    # a solve of the same problem starts and pauses meanwhile: the build
    # reads a copy, not the problem
    e.call("solve.start", {"problem": p, "options": {"disassemble": False, "threads": 1}})
    e.call("solve.pause", {"problem": p})
    check(wait_state(e, p, ("paused",), start) == "paused", "the solve pauses beside the build")
    e.call("solve.abort", {"problem": p})
    check(not [m for m in e.events[start:] if m["method"] == "explore.ready"], "no explore.ready yet")
    e.call("explore.close", {"handle": ax["handle"]})
    e.fails("explore.close", {"handle": ax["handle"]}, "not_found")
    e.fails("explore.step", {"handle": ax["handle"]}, "not_found")
    # a closed explorer is not told ready
    e.drain(0.3)
    check(not [m for m in e.events[start:] if m["method"] == "explore.ready"], "explore.ready after close")

    # a matrix that cannot be made: the reply gives a handle, explore.ready
    # says why there is no explorer, and the handle is closed
    e.call("document.new", {"grid": "bricks"})
    box = e.call("shape.create", {"size": [2, 2, 2]})["shape"]
    e.call("shape.setBox", {"shape": box, "tool": "fixed", "from": [0, 0, 0], "to": [1, 1, 1]})
    bar = e.call("shape.create", {"size": [3, 1, 1]})["shape"]
    e.call("shape.setBox", {"shape": bar, "tool": "fixed", "from": [0, 0, 0], "to": [2, 0, 0]})
    cube = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setBox", {"shape": cube, "tool": "fixed", "from": [0, 0, 0], "to": [0, 0, 0]})
    q = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": q, "shape": box})
    e.call("problem.setPieceCount", {"problem": q, "shape": bar, "min": 1, "max": 1})
    e.call("problem.setPieceCount", {"problem": q, "shape": cube, "min": 5, "max": 5})
    bad = e.call("explore.openAssembly", {"problem": q})
    ended = e.wait_event("explore.ready", lambda r: r["handle"] == bad["handle"])
    check(not ended["ready"] and ended["message"] == "A piece cannot be placed in the target shape",
          f"explore.ready {ended}")
    e.fails("explore.step", {"handle": bad["handle"]}, "not_found")


@test
def unsupported_and_failures(e):
    # what a stacking puzzle cannot do or does not have
    with tempfile.TemporaryDirectory() as tmp:
        e.call("settings.set", {"panexFolder": tmp})
        snap = e.call("document.open", {"path": str(FIXTURES / "test_stacking_hanoi.xmpuzzle")})
        p = snap["problems"][0]["id"]
        e.fails("solve.prepare", {"problem": p}, "unsupported")
        e.fails("solve.start", {"problem": p}, "invalid_argument")  # Find Solutions is off
        e.fails("solve.start", {"problem": p, "options": {"disassemble": True,
                                                           "stacking": {"solver": "panex"}}},
                "unsupported")  # no Panex columns
        e.fails("solve.start", {"problem": p, "options": {"stacking": {"depth": 1}}}, "invalid_params")
        e.fails("explore.openAssembly", {"problem": p}, "unsupported")
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {"disassemble": True,
                                                          "stacking": {"highMemory": True,
                                                                       "autosave": False}}})
        check(wait_state(e, p, ("finished", "error"), start) == "finished", "Hanoi solved")
        check(e.call("solution.page", {"problem": p})["rows"][0]["moves"] == 7, "7 transfers")
        e.fails("solution.analyse", {"problem": p, "which": "all"}, "unsupported")
        e.fails("solve.abort", {"problem": p}, "invalid_state")
        snap = e.call("document.open", {"path": str(FIXTURES / "stacking" / "stack_invalid.xmpuzzle")})
        e.fails("solve.start", {"problem": snap["problems"][0]["id"], "options": {"disassemble": True}},
                "invalid_argument")
    # spheres have no take-apart
    snap = e.call("document.open", {"path": str(FIXTURES / "BallRoom_solved.xmpuzzle")})
    p = snap["problems"][0]["id"]
    sol = e.call("solution.page", {"problem": p})["rows"][0]["id"]
    e.fails("solution.analyse", {"problem": p, "which": "all"}, "unsupported")
    e.fails("explore.openMovements", {"problem": p, "solution": sol}, "unsupported")
    # a solution that cannot have a disassembly still shows assembled
    pb = e.call("playback.open", {"problem": p, "solution": sol})
    check(pb["steps"] == 0 and pb["movesText"] is None, f"a single pose {pb}")
    e.call("playback.close", {"handle": pb["handle"]})
    e.fails("solve.start", {"problem": p, "options": {"threads": 999}}, "invalid_params")
    e.fails("solve.start", {"problem": p, "options": {"sortBy": "color"}}, "invalid_params")
    e.fails("solve.start", {"problem": p, "options": 5}, "invalid_params")
    e.fails("solve.status", {"problem": "p999"}, "not_found")
    # a problem whose pieces cannot fill the result: the run ends in error
    e.call("document.new", {"grid": "bricks"})
    big = e.call("shape.create", {"size": [2, 2, 2]})["shape"]
    e.call("shape.setBox", {"shape": big, "tool": "fixed", "from": [0, 0, 0], "to": [1, 1, 1]})
    small = e.call("shape.create", {"size": [1, 1, 1]})["shape"]
    e.call("shape.setCells", {"shape": small, "tool": "fixed", "cells": [[0, 0, 0]]})
    q = e.call("problem.create")["problem"]
    e.call("problem.setResult", {"problem": q, "shape": big})
    e.call("problem.setPieceCount", {"problem": q, "shape": small, "min": 3, "max": 3})
    start = len(e.events)
    e.call("solve.start", {"problem": q})
    check(wait_state(e, q, ("error", "finished"), start) == "error", "an error")
    err = e.wait_event("solve.error", lambda x: x["problem"] == q, start=start)
    check(err["failure"]["assembler"] == "tooFewUnits", f"the failure {err['failure']}")
    status = e.call("solve.status", {"problem": q})
    check(status["state"] == "error" and status["failure"]["message"], "status after an error")


@test
def keep_assemblies(e):
    """keepAssemblies: the assemblies that do not come apart are saved
    too, without a disassembly, after every solution."""
    snap = e.call("document.open", {"path": str(FIXTURES / "DemoPieceGenerator.xmpuzzle")})
    p = snap["problems"][0]["id"]
    for order in ("moves", "unsorted"):
        start = len(e.events)
        e.call("solve.start", {"problem": p, "options": {
            "disassemble": True, "keepAssemblies": True, "keepAtMost": 0, "sortBy": order}})
        check(wait_state(e, p, ("finished", "error"), start) == "finished", f"solved {order}")
        detail = e.call("problem.get", {"problem": p})
        check(detail["saved"] == detail["assemblies"] == detail["solutions"] + 1, f"kept {detail}")
        page = e.call("solution.page", {"problem": p, "limit": detail["saved"]})
        check(page["disassembled"] == detail["solutions"], f"disassembled {page['disassembled']}")
        das = [r["disassembly"] for r in page["rows"]]
        check(das.index("none") == len(das) - 1, f"the kept assembly is last ({order})")


@test
def derived_take_apart(e):
    """The grids whose movement checks come from their cells (decision
    0025): solved with a take-apart, analysed, played back and explored
    as cubes are. Spheres alone have none."""
    info = e.call("engine.info")
    can = {g["grid"] for g in info["grids"] if g["disassemble"]}
    check(can == {"bricks", "prisms", "rhombic", "tetraOcta", "hexagonal", "cairo"},
          f"the grids taken apart {sorted(can)}")
    # the original's file: solved by it, so assemblies only
    snap = e.call("document.open", {"path": str(FIXTURES / "DiagonalCube.xmpuzzle")})
    p = snap["problems"][0]["id"]
    detail = e.call("problem.get", {"problem": p})
    check(detail["assemblies"] == 2 and detail["solutions"] == 0, f"as the original left it {detail}")
    start = len(e.events)
    r = e.call("solution.analyse", {"problem": p, "which": "missing"})
    check(r["total"] == 2, f"to analyse {r}")
    end = e.wait_event("solution.analyseEnded", lambda q: q["problem"] == p, start=start)
    check(end["done"] == 2 and end["separated"] == 1 and end["failure"] is None, f"analysed {end}")
    e.wait_event("document.changed", lambda q: p in q["problems"], start=start, timeout=10)
    # solved afresh: the one assembly that comes apart
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    detail = e.call("problem.get", {"problem": p})
    check(detail["assemblies"] == 2 and detail["solutions"] == 1, f"solved {detail}")
    row = e.call("solution.page", {"problem": p})["rows"][0]
    check(row["disassembly"] == "tree" and row["moves"] > 0, f"a solution with its moves {row}")
    pb = e.call("playback.open", {"problem": p, "solution": row["id"]})
    check(pb["steps"] > 0 and pb["movesText"], f"playback {pb['steps']} {pb['movesText']}")
    poses = e.call("playback.poses", {"handle": pb["handle"], "samplesPerStep": 2})
    f = e.frame(poses["frame"])
    n = len(pb["pieces"])
    check(poses["samples"] == pb["steps"] * 2 + 1 and poses["pieces"] == n, "pose counts")
    first, last = f.array("translation")[:n * 3], f.array("translation")[-n * 3:]
    check(any(abs(a - b) > 1e-3 for a, b in zip(first, last)), "the pieces have moved")
    e.call("playback.close", {"handle": pb["handle"]})
    mx = e.call("explore.openMovements", {"problem": p, "solution": row["id"]})
    check(len(mx["vectors"]) == 13 and len(mx["directions"]) == 26, f"the rhombic directions {mx['vectors']}")
    check(e.call("explore.analyse", {"handle": mx["handle"], "node": mx["root"]["node"]})["nodes"],
          "moves from the start")
    e.call("explore.close", {"handle": mx["handle"]})


@test
def change_reports(e):
    """document.changed's `what` (cleanup item 15.3): a shape deleted out of
    a solved problem takes solutions along and says so; a piece group is
    part of the definition and leaves the solutions be."""
    p, box, d = domino_box(e, 2, 2, 2)
    spare = e.call("shape.create", {"size": [1, 1, 1]})["shape"]

    def what(r):
        return changed_event(e, r["revision"])["what"]

    check(what(e.call("problem.setGroup", {"problem": p, "shape": d, "group": 1})) == ["problems"],
          "setGroup tells of the problem alone")
    check(what(e.call("problem.setGroupCount", {"problem": p, "shape": d, "group": 2, "count": 1}))
          == ["problems"], "setGroupCount tells of the problem alone")
    check(what(e.call("problem.deleteGroup", {"problem": p, "group": 1})) == ["problems"],
          "deleteGroup tells of the problem alone")
    e.call("problem.deleteGroup", {"problem": p, "group": 2})
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": False, "keepAtMost": 0}})
    check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
    e.drain()
    saved = e.call("problem.get", {"problem": p})["saved"]
    check(saved > 0, "solutions to lose")
    # a shape no problem uses: the lists only
    told = what(e.call("shape.delete", {"shape": spare}))
    check("shapes" in told and "solutions" not in told, f"a spare shape deleted: {told}")
    check(e.call("problem.get", {"problem": p})["saved"] == saved, "the solutions stay")
    # the piece the solutions place: they go, and the event says so
    told = what(e.call("shape.delete", {"shape": d}))
    check("shapes" in told and "solutions" in told, f"a placed shape deleted: {told}")
    check(e.call("problem.get", {"problem": p})["saved"] == 0, "its solutions went")
    # undone, the step tells what it told
    told = what(e.call("edit.undo"))
    check("shapes" in told and "solutions" in told, f"the undo of it: {told}")
    check(e.call("problem.get", {"problem": p})["saved"] == saved, "the solutions are back")
    # What the change audit found (cleanup item 19.2). A command that
    # changes nothing leaves the solutions, the revision and the history as
    # they were: the color rules as they are took the solutions away.
    steps = e.call("edit.history")["undo"]
    revision = e.call("document.get")["revision"]
    r = e.call("problem.setColorRules", {"problem": p, "preset": "eachOnItself"})
    check(r["revision"] == revision, f"the rules as they were: a revision {r}")
    r = e.call("solution.delete", {"problem": p, "which": "before",
                                   "solution": e.call("solution.page", {"problem": p})["rows"][0]["id"]})
    check(r["revision"] == revision, f"nothing before the first: a revision {r}")
    check(e.call("edit.history")["undo"] == steps, "no step for either")
    check(e.call("problem.get", {"problem": p})["saved"] == saved, "the solutions stay")
    # the assemblies as new pieces of the solved problem itself: its
    # solutions change, and the event says so
    version = e.call("solution.page", {"problem": p})["solutionsVersion"]
    told = what(e.call("solution.toShapes", {"problem": p, "addTo": "problem", "target": p}))
    check(e.call("solution.page", {"problem": p})["solutionsVersion"] != version,
          "the list of solutions changed")
    check("shapes" in told and "problems" in told and "solutions" in told,
          f"assemblies added to a solved problem: {told}")


@test
def solve_and_take_apart_are_undo_steps(e):
    """Decision 0011 as amended on 2026-11-24 (cleanup item 15.5): a run and
    a take-apart each record an undo step, named after the problem, so
    undo takes their results out before the edits made before them."""
    p, box, d = domino_box(e, 2, 2, 2)
    e.call("problem.setSolverSettings", {"problem": p, "settings": {"disassemble": False}})
    before = e.call("edit.history")["undo"]
    check(before[-1] == "Solver options", f"the option's step {before}")
    assemble = {"disassemble": False, "keepAtMost": 0}

    def solve():
        start = len(e.events)
        r = e.call("solve.start", {"problem": p, "options": assemble})
        changed_event(e, r["revision"])
        check(wait_state(e, p, ("finished", "error"), start) == "finished", "solved")
        e.drain()

    solve()
    h = e.call("edit.history")
    check(h["undo"] == before + ["Solve P1"] and h["redo"] == [], f"the run's step {h}")
    saved = e.call("problem.get", {"problem": p})["saved"]
    check(saved > 0, "solutions")
    # the same problem solved again with that step on top: no second step
    solve()
    check(e.call("edit.history")["undo"] == before + ["Solve P1"], "one step for the runs")

    # the take-apart, a step of its own
    start = len(e.events)
    total = e.call("solution.analyse", {"problem": p, "which": "all"})["total"]
    check(total == saved, f"every solution taken apart ({total})")
    # (an undo while it works is refused: the unit tests' check; here the
    # take-apart of so small a box may be over before the request arrives)
    end = e.wait_event("solution.analyseEnded", lambda q: q["problem"] == p, start=start, timeout=120)
    check(end["separated"] == saved, f"all come apart {end}")
    e.wait_event("document.changed", lambda q: p in q["problems"] and "solutions" in q["what"],
                 start=start, timeout=10)
    check(e.call("edit.history")["undo"] == before + ["Solve P1", "Take apart P1"], "its step")
    rows = e.call("solution.page", {"problem": p})["rows"]
    check(all(r["disassembly"] != "none" for r in rows), f"taken apart {rows[0]}")

    # undone last first: the disassemblies, then the solutions, then the option
    ev = changed_event(e, e.call("edit.undo")["revision"])
    check("solutions" in ev["what"], f"the undo's event {ev}")
    rows = e.call("solution.page", {"problem": p})["rows"]
    check(len(rows) == saved and all(r["disassembly"] == "none" for r in rows), "the disassemblies gone")
    e.call("edit.undo")
    detail = e.call("problem.get", {"problem": p})
    check(detail["saved"] == 0 and detail["state"] == "unsolved"
          and detail["solverSettings"] == {"disassemble": False}, f"the solutions gone {detail}")
    h = e.call("edit.history")
    check(h["undo"] == before and h["redo"] == ["Solve P1", "Take apart P1"], f"to redo {h}")
    e.call("edit.redo")
    check(e.call("problem.get", {"problem": p})["saved"] == saved, "redone: the solutions are back")
    e.call("edit.redo")
    rows = e.call("solution.page", {"problem": p})["rows"]
    check(all(r["disassembly"] != "none" for r in rows), "redone: the disassemblies are back")
    # undone and then edited: the results are gone for good, as asked
    e.call("edit.undo")
    e.call("edit.undo")
    e.call("problem.rename", {"problem": p, "name": "edited"})
    check(e.call("edit.history")["redo"] == [], "nothing to redo after an edit")
    check(e.call("problem.get", {"problem": p})["saved"] == 0, "no solutions")


# ---- merging puzzle files (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md) -------------------------

MERGE = ROOT / "tests" / "data" / "merge"


def merge_item(plan, subject, section=None):
    """The one item of a merge list with this subject (and section)."""
    found = [i for i in plan["items"] if i["subject"] == subject and section in (None, i["section"])]
    check(len(found) == 1, f"one item {subject} {section}: {found}")
    return found[0]


@test
def merge_files(e):
    """Stage 6 of the merge plan: the other file read into a side document,
    the list, the dry run, the merge as one undo step, the refusals, and the
    side document dropped with the document."""
    e.fails("merge.plan", {}, "invalid_state")  # no other file yet
    e.fails("merge.shapeMesh", {"shape": "s1"}, "invalid_state")
    snap = e.call("document.open", {"path": str(MERGE / "cube_a.xmpuzzle")})
    e.fails("merge.open", {"path": str(MERGE / "missing.xmpuzzle")}, "io_error")
    e.fails("merge.open", {}, "invalid_argument")
    e.fails("merge.open", {"path": str(MERGE / "cube_b.xmpuzzle"), "name": "Bob.xmpuzzle"}, "invalid_argument")
    e.fails("merge.open", {"data": "@@@", "name": "Bob.xmpuzzle"}, "invalid_argument")
    e.fails("merge.open", {"data": base64.b64encode(b"not a puzzle").decode(), "name": "x"}, "parse_error")
    opened = e.call("merge.open", {"path": str(MERGE / "cube_b.xmpuzzle")})
    check(opened == {"name": "cube_b.xmpuzzle", "grid": "bricks", "shapes": 8, "problems": 3, "solutions": 1},
          f"opened {opened}")
    e.fails("merge.preview", {"choices": []}, "invalid_state")  # no list yet
    e.fails("merge.apply", {"choices": []}, "invalid_state")

    plan = e.call("merge.plan")
    check(plan["revision"] == snap["revision"] and plan["otherName"] == "cube_b.xmpuzzle"
          and "refusal" not in plan and [i["key"] for i in plan["items"]] == list(range(len(plan["items"]))),
          f"the list {plan['revision']} {plan['otherName']}")
    cage = merge_item(plan, "Shape “Cage”")
    check(cage["status"] == "different" and cage["choices"] == ["keepA", "takeB", "keepBoth"]
          and cage["choice"] == "keepA" and cage["a"] == snap["shapes"][1]["id"]
          and cage["detail"] == "renamed: “Cage” here, “Box” there", f"Cage {cage}")
    solutions = merge_item(plan, "Problem “Pelikan 2”", "solutions")
    check(solutions["status"] == "onlyB" and solutions["solutions"]["onlyB"] == 1
          and plan["items"][solutions["parent"]]["section"] == "problems", f"solutions {solutions}")
    added = merge_item(plan, "Problem “Pelikan grouped”")
    check(added["status"] == "onlyB" and "a" not in added and added["b"].startswith("p"), f"added {added}")

    # B's shape drawn: renamed only, so drawn as A's is
    there = e.call("merge.shapeMesh", {"shape": cage["b"]})
    here = e.call("shape.mesh", {"shape": cage["a"]})
    check(there["triangles"] > 0 and e.frame(there["frame"]).data == e.frame(here["frame"]).data,
          "B's shape drawn as A's")
    e.call("merge.shapeMesh", {"shape": cage["b"], "style": "flat", "transformation": 1})
    e.fails("merge.shapeMesh", {"shape": "s999"}, "not_found")

    # the dry run: the defaults, a choice, refusals
    preview = e.call("merge.preview", {"choices": []})
    check(preview["summary"] == "Adds 1 problem, 1 solution; leaves 1 difference as it is."
          and preview["added"]["problems"] == 1 and preview["added"]["solutions"] == 1
          and preview["differencesLeft"] == 1 and preview["replaces"] == [], f"preview {preview}")
    check(preview["choices"] == [{"item": cage["key"], "choice": "keepA"},
                                 {"item": solutions["key"], "choice": "add"},
                                 {"item": added["key"], "choice": "add"}], f"the resolved choices {preview['choices']}")
    taken = e.call("merge.preview", {"choices": [{"item": cage["key"], "choice": "takeB"}]})
    check(taken["replaced"]["shapes"] == 1 and "replaces 1 shape" in taken["summary"], f"takeB {taken}")
    e.fails("merge.preview", {"choices": [{"item": 9999, "choice": "add"}]}, "invalid_argument")
    e.fails("merge.preview", {"choices": [{"item": cage["key"], "choice": "union"}]}, "invalid_argument")
    e.fails("merge.preview", {"choices": [{"item": 0, "choice": "keepA"}]}, "invalid_argument")  # nothing to choose
    e.fails("merge.preview", {"choices": [{"item": cage["key"], "choice": "keepA"},
                                          {"item": cage["key"], "choice": "takeB"}]}, "invalid_params")
    e.fails("merge.preview", {"choices": [{"item": cage["key"], "choice": "maybe"}]}, "invalid_params")
    e.fails("merge.preview", {"choices": {}}, "invalid_params")

    # a list of an earlier revision is refused, and nothing changes
    e.call("document.setNotes", {"text": "edited"})
    e.call("edit.undo")
    stale = e.fails("merge.apply", {"choices": []}, "invalid_state")
    check("changed since the list was made" in str(stale), f"stale {stale}")
    check(e.call("edit.history")["undo"] == [], "nothing merged")

    # the merge, with the preview's choices sent back as they are
    plan = e.call("merge.plan")
    preview = e.call("merge.preview", {"choices": []})
    start = len(e.events)
    done = e.call("merge.apply", {"choices": preview["choices"]})
    check(done["changed"] and done["revision"] > plan["revision"] and done["summary"] == preview["summary"]
          and done["added"] == preview["added"] and done["notMerged"] == 0 and done["games"] == [],
          f"merged {done}")
    after = e.call("document.get")
    by_name = {p["name"]: p for p in after["problems"]}
    check(done["problems"] == [by_name["Pelikan grouped"]["id"]] and done["shapes"] == []
          and len(done["solutions"]) == 1 and done["solutions"][0]["problem"] == by_name["Pelikan 2"]["id"]
          and len(done["solutions"][0]["solutions"]) == 1, f"what came {done}")
    check(by_name["Pelikan 2"]["saved"] == 1 and after["shapes"][1]["name"] == "Cage", "B's solution, A's shape")
    rows = e.call("solution.page", {"problem": by_name["Pelikan 2"]["id"]})["rows"]
    check([r["id"] for r in rows] == done["solutions"][0]["solutions"], f"the ids {rows}")
    ev = e.wait_event("document.changed", lambda q: q["revision"] == done["revision"], start=start, timeout=10)
    check("problems" in ev["what"] and "solutions" in ev["what"], f"its event {ev}")
    check(e.call("edit.history")["undo"] == ["Merge “cube_b.xmpuzzle”"], "one undo step")
    # the list of what changed since the save: the solution merged, not found,
    # under the file's line
    listed = e.call("document.changes")["entries"]
    check(listed[0]["kind"] == "merge" and listed[0]["severity"] == "lost"
          and listed[0]["subject"] == "Merged from “cube_b.xmpuzzle”" and listed[0]["text"] == "1 solution",
          f"the merge's line {listed}")
    check(any(x["kind"] == "solutions" and x.get("problem") == by_name["Pelikan 2"]["id"]
              and x["text"] == "1 solution merged from cube_b.xmpuzzle" for x in listed), f"merged {listed}")
    check(not any("found" in x["text"] for x in listed), f"none found {listed}")

    # undone: as it was; redone: merged
    e.call("edit.undo")
    back = e.call("document.get")
    check(len(back["problems"]) == 2 and back["problems"][1]["saved"] == 0, f"undone {back['problems']}")
    check(not any(x["kind"] == "merge" for x in e.call("document.changes")["entries"]), "no merge listed")
    e.call("edit.redo")
    check(len(e.call("document.get")["problems"]) == 3, "redone")
    check(e.call("document.changes")["entries"][0]["kind"] == "merge", "the merge listed again")

    # made again: nothing left to take, no step, no revision
    plan = e.call("merge.plan")
    again = e.call("merge.apply", {"choices": []})
    check(not again["changed"] and again["revision"] == plan["revision"] and again["added"]["problems"] == 0,
          f"again {again}")
    check(e.call("edit.history")["undo"] == ["Merge “cube_b.xmpuzzle”"], "no second step")

    # what each file holds that this version does not read: kept or left
    # out by file, no item about it
    check(plan["unrecognized"] == {"a": {"pieces": 0, "text": ""}, "b": {"pieces": 0, "text": ""}},
          f"none {plan['unrecognized']}")
    e.call("merge.preview", {"choices": [], "keepUnrecognized": {"a": False, "b": True}})
    e.fails("merge.preview", {"choices": [], "keepUnrecognized": {"a": 1}}, "invalid_params")
    e.call("document.open", {"path": str(MERGE / "unknown_a.xmpuzzle")})
    e.call("merge.open", {"path": str(MERGE / "unknown_b.xmpuzzle")})
    unknown = e.call("merge.plan")
    check(unknown["unrecognized"]["a"]["pieces"] == 4 and unknown["unrecognized"]["b"]["pieces"] == 6,
          f"pieces {unknown['unrecognized']}")
    check(all(item["section"] != "other" for item in unknown["items"]), "no item about it")
    kept = e.call("merge.apply", {"choices": [], "keepUnrecognized": {"b": True}})
    check(kept["changed"], f"kept {kept}")
    check(e.call("merge.plan")["unrecognized"]["a"]["pieces"] == 8, "B's came in")

    # closed: no list, no shapes
    check(e.call("merge.close") == {}, "closed")
    e.fails("merge.plan", {}, "invalid_state")
    e.fails("merge.shapeMesh", {"shape": cage["b"]}, "invalid_state")
    e.call("merge.close")  # nothing open: nothing to do

    # from bytes, under the name given
    data = base64.b64encode((MERGE / "cube_b.xmpuzzle").read_bytes()).decode()
    check(e.call("merge.open", {"data": data, "name": "Bob.xmpuzzle"})["name"] == "Bob.xmpuzzle", "named")
    check(e.call("merge.plan")["otherName"] == "Bob.xmpuzzle", "the list's words name it")
    # a new document drops the side one and its list
    e.call("document.new", {"grid": "bricks"})
    gone = e.fails("merge.plan", {}, "invalid_state")
    check("open a file to merge first" in str(gone), f"dropped {gone}")
    e.fails("merge.preview", {"choices": []}, "invalid_state")
    e.fails("merge.apply", {"choices": []}, "invalid_state")

    # another grid: a list with a refusal and no items
    e.call("document.open", {"path": str(MERGE / "cube_a.xmpuzzle")})
    check(e.call("merge.open", {"path": str(MERGE / "slide_b.xmpuzzle")})["grid"] == "sliding", "B's grid")
    refused = e.call("merge.plan")
    check(refused["items"] == [] and "only puzzles on the same grid can be merged" in refused["refusal"],
          f"refused {refused}")
    e.fails("merge.preview", {"choices": []}, "invalid_state")
    e.fails("merge.apply", {"choices": []}, "invalid_state")
    check(e.call("edit.history")["undo"] == [], "nothing merged")


@test
def merge_games(e):
    """A game B played on a problem both have comes with the merge: the
    reply names the problem, the engine holds the game, and undo takes it
    back."""
    e.call("document.open", {"path": str(MERGE / "slide_a.xmpuzzle")})
    e.call("merge.open", {"path": str(MERGE / "slide_b.xmpuzzle")})
    plan = e.call("merge.plan")
    game = merge_item(plan, "Problem “Board 2”", "games")
    check(game["status"] == "onlyB" and game["choice"] == "add", f"the game {game}")
    before = e.call("document.playStates")["play"]
    done = e.call("merge.apply", {"choices": []})
    check(done["games"] == [game["a"]] and done["added"]["games"] == 1, f"merged {done}")
    games = {g["problem"]: g for g in e.call("document.playStates")["play"]}
    check(game["a"] in games and games[game["a"]]["moves"] == 3 and len(games) == len(before) + 1,
          f"the engine holds it {games}")
    e.call("edit.undo")
    check(e.call("document.playStates")["play"] == before, "undone: the games as they were")


@test
def merge_refused_while_solving(e):
    """Decision 0011: a solve writes its problem, so no list is made and no
    merge applied while one runs; the dry run and B's shapes go on."""
    p, box, d = domino_box(e, 2, 4, 6)
    e.call("merge.open", {"path": str(MERGE / "cube_a.xmpuzzle")})
    plan = e.call("merge.plan")
    start = len(e.events)
    e.call("solve.start", {"problem": p, "options": {"disassemble": True, "keepAtMost": 5, "threads": 1}})
    state = wait_state(e, p, ("assembling", "finished"), start)
    check(state == "assembling", f"the run is long enough to be seen assembling ({state})")
    e.fails("merge.plan", {}, "invalid_state")
    # (the list was made before the run: stale or solving, it is refused)
    e.fails("merge.apply", {"choices": []}, "invalid_state")
    e.call("merge.preview", {"choices": []})
    shape = next(i["b"] for i in plan["items"] if i["section"] == "shapes" and "b" in i)
    e.call("merge.shapeMesh", {"shape": shape})
    stop = len(e.events)
    e.call("solve.abort", {"problem": p})
    wait_state(e, p, ("idle",), stop, timeout=30)


@test
def merge_audit_b_open_checks_the_name_a_path_gives(e):
    """Audit B of the merge plan (stage 6's merge.open): the other file's
    name goes into the list's words, the undo step's label ("Merge
    “<name>”") and the list of changes since the save, so merge.open
    checks it (checkFileName: no control characters, not too long) when
    it comes with `data`. The name a `path` gives must be checked the
    same: a file name may hold a newline on macOS and Linux."""
    e.call("document.open", {"path": str(MERGE / "cube_a.xmpuzzle")})
    with tempfile.TemporaryDirectory() as tmp:
        odd = pathlib.Path(tmp) / "Bob\nEve.xmpuzzle"
        shutil.copyfile(MERGE / "cube_b.xmpuzzle", odd)
        e.fails("merge.open", {"data": base64.b64encode(odd.read_bytes()).decode(),
                               "name": odd.name}, "invalid_argument")
        e.fails("merge.open", {"path": str(odd)}, "invalid_argument")


def raw_reply(proc, rid):
    """Reads a raw engine's stdout up to the reply to request `rid`; the
    events on the way (none of these calls answers with a frame)."""
    events = []
    while True:
        line = proc.stdout.readline()
        check(line, "the engine closed its output")
        m = json.loads(line)
        if m.get("id") == rid:
            check("result" in m, f"request {rid} failed: {m}")
            return m["result"], events
        events.append(m)


@test
def engine_ends_when_its_reader_is_gone(e):
    """Cleanup item 15.1: the app gone without a word (a crash, a force
    quit) closes the engine's pipes. The engine's next write then fails
    where it used to raise SIGPIPE and end the process at once; it ends its
    run loop, and the document pauses and saves the solves: a Panex search
    under way leaves its state.bin."""
    with tempfile.TemporaryDirectory() as tmp:
        work = pathlib.Path(tmp) / "panex"
        puzzle = pathlib.Path(tmp) / "swap6.xmpuzzle"
        puzzle.write_text(panex_swap(6))
        # an engine read by this thread alone: its output can be closed
        # with nobody waiting on it
        proc = subprocess.Popen([e.proc.args[0]], cwd=ROOT, stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                env={**os.environ, "SHAPELOGIC_SLIDE_DIR": str(pathlib.Path(tmp) / "sliding"),
                                     "SHAPELOGIC_PANEX_DIR": str(work)})
        try:
            def call(rid, method, params):
                proc.stdin.write((json.dumps({"jsonrpc": "2.0", "id": rid, "method": method,
                                              "params": params}) + "\n").encode())
                proc.stdin.flush()
                return raw_reply(proc, rid)

            call(1, "settings.set", {"panexFolder": str(work)})
            snap, _ = call(2, "document.open", {"path": str(puzzle)})
            p = snap["problems"][0]["id"]
            # one thread: the search runs far longer than this test
            _, events = call(3, "solve.start", {"problem": p, "options": {"disassemble": True, "threads": 1}})
            # until the search is under way (its progress counts)
            deadline = time.monotonic() + 120
            searching = False
            while not searching:
                check(time.monotonic() < deadline, "the search did not begin")
                for m in events:
                    searching = searching or (m.get("method") == "solve.progress"
                                              and m["params"]["progress"]["searched"] > 0)
                if not searching:
                    line = proc.stdout.readline()
                    check(line, "the engine closed its output")
                    events = [json.loads(line)]
            check(not list(work.glob("*/state.bin")), "nothing saved while the search runs")
            # the reader goes: both pipes it read
            closed = time.time()
            proc.stdout.close()
            proc.stderr.close()
            # the engine meets it at its next progress event (four a
            # second) and ends by itself; its input closes after
            time.sleep(1.0)
            proc.stdin.close()
            try:
                status = proc.wait(timeout=120)
            except subprocess.TimeoutExpired:
                raise ContractError("the engine did not end after its reader went") from None
            check(status == 0, f"ended with status {status} (a signal's is negative)")
            states = list(work.glob("*/state.bin"))
            check(len(states) == 1 and states[0].stat().st_mtime >= closed - 2,
                  f"the search paused and saved as the engine ended: {states}")
        finally:
            if proc.poll() is None:
                proc.kill()


@test
def sliding_stop_told_and_its_move_dropped(e):
    """SLIDE-PAUSE-KEEP-WORK-PLAN D.7: a sliding pause's stop tells what it
    writes (slideStop: the move under way, the flush's bytes and the
    save's), and solve.pause with dropMove, sent while that stop writes,
    saves the search at its last whole move (no partial.bin); then the end
    of the engine's input pauses a solve under way and tells its stop, its
    last solve.state 'paused', before the engine ends with status 0. The
    engine's test switch slows each pause's flush (2 s, unless a drop or an
    abort ends it)."""
    with tempfile.TemporaryDirectory() as tmp:
        f = Engine(e.proc.args[0], e.api, env={"SHAPELOGIC_TEST_SLIDE_FLUSH_MS": "2000"})
        try:
            f.call("settings.set", {"slideFolder": tmp})
            snap = f.call("document.open",
                          {"path": str(FIXTURES / "sliding" / "slide_swapped_fifteen.xmpuzzle")})
            p = snap["problems"][0]["id"]
            options = {"disassemble": True, "threads": 1}

            def flushing(x):
                stop = x["progress"]["slideStop"]
                return x["problem"] == p and stop is not None and stop["flushing"]

            def expanding(x):
                m = x["progress"]["slideMove"]
                return (x["problem"] == p and x["progress"]["searchDepth"] >= 12
                        and m is not None and m["cut"] and not m["made"] and m["part"] >= 1
                        and 0 < m["total"] and m["done"] * 2 <= m["total"])

            # paused early in the expansion of a move 13 or later until the
            # pause cuts that expansion short (the expansion may end before
            # the pause reaches it, with nothing to keep: then carried on and
            # paused again)
            ended = ["paused", "finished", "error"]
            start = len(f.events)
            f.call("solve.start", {"problem": p, "options": options})
            stop = None
            for _ in range(20):
                f.wait_event("solve.progress", expanding, start=start, timeout=300)
                start = len(f.events)
                f.call("solve.pause", {"problem": p})
                method, params = f.wait_first(
                    [("solve.progress", flushing),
                     ("solve.state", lambda x: x["problem"] == p and x["state"] in ended)],
                    start=start, timeout=300)
                if method == "solve.progress":
                    stop = params["progress"]["slideStop"]
                    break
                check(params["state"] == "paused", f"the solve paused {params}")
                start = len(f.events)
                f.call("solve.continue", {"problem": p})
            check(stop is not None, "no pause cut a move short in 20 tries")
            check(stop["move"] is not None and stop["move"] >= 1, f"the move told {stop}")
            check(stop["flushTotalBytes"] > 0 and stop["flushDoneBytes"] <= stop["flushTotalBytes"],
                  f"the flush told {stop}")
            check(stop["saving"] is False and stop["dropped"] is False, f"the stop {stop}")

            # dropped: the flush ends, and nothing of the move is kept
            f.call("solve.pause", {"problem": p, "dropMove": True})
            check(wait_state(f, p, ended, start) == "paused", "the solve paused")
            folder = f.call("solve.searchFolders", {"problem": p})["folders"]
            check(len(folder) == 1, f"one saved search {folder}")
            folder = pathlib.Path(folder[0])
            check((folder / "state.bin").exists() and not (folder / "partial.bin").exists(),
                  f"saved at its last whole move: {sorted(x.name for x in folder.iterdir())}")
            check(f.call("sliding.halfBuilt", {"folder": str(folder)})["halfBuilt"] is None,
                  "no half-built move told")
            f.fails("solve.pause", {"problem": p, "dropMove": True}, "invalid_state")

            # the end of input: the solve carried on is paused and told
            start = len(f.events)
            f.call("solve.continue", {"problem": p})
            f.wait_event("solve.progress",
                         lambda x: x["problem"] == p and x["progress"]["stage"] == "search"
                         and x["progress"]["searched"] > 0, start=start, timeout=300)
            start = len(f.events)
            status = f.end_input(timeout=120)
            check(status == 0, f"ended with status {status}")
            states = [m["params"]["state"] for m in f.events[start:]
                      if m["method"] == "solve.state" and m["params"]["problem"] == p]
            check(states and states[-1] == "paused", f"its last state told {states}")
            check((folder / "state.bin").exists(), "the search saved as the engine ended")
        finally:
            if f.proc.poll() is None:
                f.proc.kill()
            f.folders.cleanup()


@test
def shutdown(e):
    e.call("engine.shutdown")
    try:
        e.proc.wait(timeout=60)
    except Exception as x:  # noqa: BLE001
        raise ContractError("the engine did not end after engine.shutdown") from x
    check(e.proc.returncode == 0, f"status {e.proc.returncode}")


# ---- the runner --------------------------------------------------------------------------------

def run_one(t, engine, api):
    """Runs one test on an engine of its own: (passed, its report, the methods it called)."""
    e = Engine(engine, api)
    t0 = time.monotonic()
    try:
        t(e)
        if e.proc.poll() is None:
            e.drain(0.1)
        e.close()
        return True, f"PASS {t.__name__} ({time.monotonic() - t0:.1f} s)", e.called
    except Exception:  # noqa: BLE001
        report = f"FAIL {t.__name__}\n{traceback.format_exc()}"
        if e.stderr:
            report += "engine stderr:\n" + "".join(e.stderr[-30:])
        if e.proc.poll() is None:
            e.proc.kill()
        return False, report, e.called


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--engine", required=True)
    # each test has an engine of its own, so they run side by side
    ap.add_argument("--jobs", "-j", type=int, default=os.cpu_count() or 1)
    ap.add_argument("names", nargs="*")
    args = ap.parse_args()
    api = Api()
    problems = api.self_check()
    if problems:
        print("the schema has problems:\n" + "\n".join(problems))
        return 1
    failed = 0
    called = set()
    selected = [t for t in TESTS if not args.names or t.__name__ in args.names]
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        runs = [pool.submit(run_one, t, args.engine, api) for t in selected]
        # reported in the file's order, each as it ends
        for run in runs:
            passed, report, methods = run.result()
            print(report, flush=True)
            failed += 0 if passed else 1
            called |= methods
    if not args.names:
        # every method of the schema has been called with success at least once
        uncalled = sorted(set(api.methods) - called)
        if uncalled:
            failed += 1
            print(f"FAIL coverage: methods never called with success: {uncalled}")
        else:
            print(f"PASS coverage: {len(called)} methods called")
    print(f"{failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
