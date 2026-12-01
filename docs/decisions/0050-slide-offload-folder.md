# 0050: An offload folder for a sliding search's old levels

**Status:** accepted; `core/shapelogic/solve/sliding_search.h`
(`SlideOffload`, `kOffloadKeepNewest`, `SlideSettings::offload`,
`diskPercent`, `diskMinFree`; `SlideSearch::offloadedFiles`,
`offloadedBytes`, `offloadWaitMs`, `offloadStoppedWhy`),
`core/shapelogic/solve/slide_offload.{h,cpp}` (`offloadCopy`,
`OffloadMover`, `isOffloadName`), `core/shapelogic/solve/slide_level_search.h`
(`offloadSetup`, `offloadable`, `offloadQueue`, `offloadRoom`,
`offloadCommit`, `offloadUnlink`, `offloadWait`, `offloadFinish`; `resume`'s
`openSet`, `restoreVisited`, `saveState`, `stepBack`, `traceSide`,
`setDiskBudget`, `reserve`), `core/shapelogic/solve/slide_levels.h`
(`KeySet::openLater`, `relocate`), `core/shapelogic/solve/slide_store.h` and
`slide_saved.cpp` (`SetStore::away`, `offloadUsed`, `offloadReadFailed`;
`SavedSide::storedAt`, `SavedSearch::offloadDirs`, `BTSLSV05`,
`storedPath`, `offloadFoldersOf`, `removeSearchFolder`), `slide_phase.h`
(`SlidePhase::Offload`), `core/shapelogic/base/system.{h,cpp}`
(`diskCapacityBytes`, `sameDisk`), `engine/` (the settings
`slideDiskPercent`, `slideMinFreeGB`, `slideOffloadFolder`,
`slideOffloadDiskGB`, `slideOffloadDiskPercent`, `slideOffloadMinFreeGB`;
`slidePhase` `offloading`), `cli/` (`--slide-disk-gb`,
`--slide-disk-percent`, `--slide-min-free-gb`, `--slide-offload-dir`,
`--slide-offload-max-gb`, `--slide-offload-max-percent`,
`--slide-offload-min-free-gb`, `--slide-offload-mbps`,
`--slide-offload-same-disk`, `--slide-files`), `web/src/main/offload-folder.ts`,
`web/src/main/cache-files.ts`, `web/src/main/ipc/cache.ts`,
`web/src/renderer/shell/settings.ts` and `prefs.ts`

## Context
A sliding search that keeps every level (Efficiency mode off) keeps two
kinds of files in the cache folder. What it compares new arrangements
against: its newest two levels and, with nested slides, every older level
merged into a few visited sets (`Side::visited`), read and merged at every
level. And every level once more as a file of its own (`Side::stored`),
written once by the level's merge and read only when the goal is found, to
trace the path back. Decision 0049 measured "1 to 8 Heart" Board 1 at 180
moves: a folder of 191 GB at its most, of which the visited sets were 2.3
bytes an arrangement (about 55 GB) and the levels kept for tracing back
3.87 bytes an arrangement (about 92 GB); the rest is the level being made.
So about half of what such a search holds, and nearly all of what grows
without end, is never read while it runs.

The user wanted a second location, a NAS over Ethernet in practice
(1 GbE about 110 MB/s, maybe 2.5 GbE about 280 MB/s, with latency), with the
old level data moved there as the search runs, limits for both locations
(a size, a share of the disk, or the free space left), and the search to
wait for the moves rather than fail when they fall behind.

What a search reads, and when:

| Files | Written | Read while it runs | Read at the end |
|---|---|---|---|
| newest two levels | each level | every level, whole | the trace |
| visited sets (nested slides) | merged every level | every level: the one-way moves looked up, and merged | no |
| a window's levels (Efficiency mode) | each level | every level | no (the halves are searches of their own) |
| a level's runs and merge stages | each level | once, then deleted | no |
| levels kept for tracing back | once | no (only `restoreVisited` reads each one's first key when a saved search is carried on) | the trace: each level's index and a few blocks, a whole scan where a step is one-way only |
| thinned levels (no nested slides) | once | no | the trace, across the gaps |

Only the last two can go to a slow disk. Anything in the first four rows on
a NAS would put every level's lookups and merges behind the network: the
visited sets are about 0.25 to 0.4 times what a level's moves reach, read
in pieces from many threads at GB/s locally.

The rate the kept levels are written at does not grow with depth: a level
takes about 0.65 microseconds an arrangement on ten cores and 3.87 bytes an
arrangement on the disk (0049), so they come at about 6 MB/s however deep
the search is (3.87 / 0.65 = 5.95). Board 1's full search at 90 moves an end
wrote a 6.44 GB level every 1,051 to 1,085 s (6.0 MB/s); to 180 moves the
92 GB of kept levels over 17,357 s are 5.3 MB/s on average. A 1 GbE NAS at
110 MB/s copies such a level in about 60 s of the 1,000 s the next levels
take: 5 to 6% of the link, about eighteen times the room needed; 2.5 GbE
about 45 times. A computer twice as fast writes twice the rate, still
nine times inside 1 GbE.

## Decision
**An offload folder for the levels kept for tracing back** (`SlideOffload`;
the app's Settings ▸ General ▸ Offload folder, the engine's
`slideOffloadFolder`, the CLI's `--slide-offload-dir`). A search that keeps
every level moves such a level there once it is `kOffloadKeepNewest` (4)
levels old and in no visited set (with nested slides it is merged into one
the level after it ages out; one that is still a visited set of its own is
read, and stays). Nothing else moves: not the newest levels, not the
visited sets, not a window's levels, so Efficiency mode moves nothing (it
keeps no old levels), nor the halves' small searches beyond theirs.

- **The copy.** A thread of the search's own (`OffloadMover`) copies each
  file to `<offload>/<the search's folder name>/<file>.partial`, syncs it,
  checks its size and its last 8 bytes (the level file's signature) against
  the file's, and renames it into place. The copies wait on the network,
  not on the cores: the level search's ThreadPool lends only free cores,
  which the level keeps busy, so the copies are no work for it (the same
  reason the take-apart pool and the session have threads of their own).
  The thread never touches the search's sets, only paths; between two
  levels the search takes the copies done (`offloadCommit`): the set is read
  in the copy from then on (`KeySet::relocate`), and the file it was in is
  deleted at once, or, when the last save names it (pin, decision 0040),
  after the next save, which names the copy. So every file a saved state
  names is whole at every moment, on either disk.
- **Where each level is.** The state names each kept level where it is
  (`SavedSide::storedAt`, `SavedSearch::offloadDirs`: the search's folders in
  offload folders, absolute, each named as its own folder). Such a state is
  `BTSLSV05`: the fields of `BTSLSV01` or `BTSLSV02` (the flags say which),
  then the folders and where each level is. A search that moved nothing is
  saved as ever, so without an offload folder nothing changes: the same
  files, states, names (the offload settings name no search) and text. A
  change of the offload folder moves nothing: the levels there stay named
  where they are, and a carry-on reads them there, with or without the
  setting.
- **Carrying on.** The levels in the offload folder are found (their size
  read), not read (`KeySet::openLater`): the trace reads them, nothing else.
  `restoreVisited` passes over them (they were in a visited set when they
  went). A level there that cannot be found (a share not connected) keeps
  the saved search as it is and searches nothing (decision 0041: Disk,
  `savedUnread`; the solve pauses, its note names the level and the folder
  and says to connect it); Continue tries again. Files there that the state
  does not name and that the search writes there (`isOffloadName`: a copy
  made after the last save, a `.partial` cut short) go; nothing else there
  is touched.
- **Back-pressure.** Between two levels, when the search's own disk is
  short of room for the next level (over its budget, or less free than the
  reserve, what memory holds and the next level's need), and copies are
  under way, the search waits for them (`offloadWait`: committed, saved
  where the files they free are named by the last save, checked again),
  told as the phase `offloading` (bytes moved of those to go), the time in
  `offloadWaitMs` and the log. It stops for the disk (Disk, saved, as ever)
  only when nothing more can move. It never moves a level that is still read.
- **Limits.** The offload folder's: at most `maxBytes`, at most
  `maxPercent` of its disk's size, and leave `minFree` free (each 0 for
  none; with neither of the first two the files may fill the disk but
  `minFree`, or 2 GB or a twentieth of what was free at the start). Once
  full, the older levels stay in the search's folder (and, without nested
  slides, are thinned there as before). The free space there is read by the
  mover after each copy, never on the search's thread: a share that hangs
  holds up the mover alone. The search's own folder: besides `diskBudget`,
  `diskPercent` (the smaller counts, held to the free space as a budget is)
  and `diskMinFree` (it stops before the free space would fall below it).
  The app holds each disk one way at a time (Size, Share, Free space;
  `prefs.ts`'s `diskLimitChange` sends the others as 0); held by the free
  space, the cache folder's size is asked as "as much as the disk has"
  (1,000,000 GB, held to the free space).
- **The folder.** The core never makes the offload folder, only the
  search's folder in it: a folder that is not there, or one on the disk of
  the search's folder (`sameDisk`: the same device), moves nothing, said
  once in the log (`offloadStoppedWhy`). A network share's mount point left
  behind when the share is gone is an empty folder of the computer's own
  disk, which the device tells apart from the share. The CLI's
  `--slide-offload-same-disk` lifts that for tests and benchmarks.
- **The trace.** The path is traced back reading the levels there: each
  level's index (about 5% of its file) and the chunks of the few keys
  looked up, a whole scan only where a step was reached by one-way moves
  alone; told in the log first. A level that cannot be read there ends the
  search as Disk with its own message (`offloadReadFailed`), the search
  saved as a failed write leaves it; Continue meets again and traces again.
- **Deleting.** A saved search goes with its folders in offload folders
  (`removeSearchFolder`: discardSaved, a search not carried on, the halves'
  folders, the end of a search, an abort), a folder only of the search's
  own name (a damaged state cannot name another). The app's cache manager
  lists a search's folders in the offload folder in use and in those used
  before (`offload-folder.ts` remembers them) with its item, says when a
  copy there was cut short, and deletes them together; one whose search is
  gone is an item of its own.

The core takes the offload folder and the limits as options (no
environment variable); the CLI has switches for them, and A/B switches for
benchmarks: `--slide-offload-mbps` (the copies held to a rate, a network on
a fast disk) and `--slide-files` (every level in a file from the first).

## Measurements
Release build (a scratch build of this work), MacBook Air M4, ten threads,
Board 1 of "1 to 8 Heart" from its start, nested slides, optimized paths,
full search (no Efficiency mode), `--slide-memory-mb 128` so that the levels
go to the disk early, `--slide-max-depth 130`, each search in a scratch
folder of its own, the offload folder a scratch folder on the same SSD
(`--slide-offload-same-disk`). The machine was not quiet (other sessions'
work beside it; load about 14 on ten cores), so the times differ by a few
percent from run to run.

| Run | Time to 130 | Search's folder at 130 | Offload folder |
|---|---|---|---|
| no offload folder | 578.5 s | 7.63 GB (saved: 6.2 GB) | |
| offload folder, copies as fast as they go | 568.8 s | 5.29 GB (saved: 4.0 GB) | 2.34 GB, 123 levels |
| offload folder, copies held to 110 MB/s (1 GbE) | 561.1 s | 5.29 GB (saved: 4.0 GB) | 2.34 GB, 123 levels, no wait |

- The levels are the same in every run, level for level. The last levels
  were 297 MB each, made every 39 to 44 s: 7 MB/s written into kept levels,
  as the Context's rate says (4.8 bytes an arrangement in 128-bit keys at
  this depth, 0.65 microseconds an arrangement). At 110 MB/s a level's copy
  took under 3 s of its 40; the search never waited.
- With a disk budget of 5 GB (`--slide-disk-gb 5`): without an offload
  folder the search stopped for the disk (Disk, saved) at 125 moves (63 +
  62); with one, the copies held to 5 MB/s, it went on to 130 without a
  wait (the busy machine made its levels at about that rate), and held to
  2 MB/s, its moves 5 levels behind at the end, it waited once between two
  levels (0.9 s, 916 MB to go, told in the log) and went on to 130, its
  folder at 4.87 GB of the 5.
- At 130 moves the kept levels are 31% of the search's folder (the visited
  sets and the newest levels the rest); the share grows with depth (about
  half at 180 moves, from 0049's numbers), since every level is kept once
  more while the visited sets hold each arrangement in about 2.3 bytes.
- The scratch folder took writes at 2.3 GB/s (4 GB written and synced in
  1.8 s), twenty times a 1 GbE NAS: the copies' cost on the search's own
  disk is a sequential read of 7 MB/s.

Not measured: a real NAS. An NFS share mounted for this work
(`tmp/nfs_storage`, 7.2 TB) could not be listed or written from this
session (`Operation not permitted` on a folder that allows everyone,
unsandboxed too: macOS's privacy setting for network volumes, which the
terminal or the app must be given). So the network's own speed, its
latency for the many small reads of the trace, and its rename and sync
behavior are still to be measured; the commands are in the report of this
work and below.

On a real NAS (`$NAS` a folder on it, the share mounted, the program given
access to network volumes in System Settings ▸ Privacy & Security):

```sh
# its throughput: 4 GB written and synced, then read back (unmount and mount between, or use another file, for a cold read)
dd if=/dev/zero of="$NAS/sl-test.bin" bs=8m count=512 && sync
dd if="$NAS/sl-test.bin" of=/dev/null bs=8m; rm "$NAS/sl-test.bin"
# the search to 140 moves without and with it (about 20 minutes each), then carried on to 146 with the levels there
B=build/release/cli/shapelogic_cli; P="tmp/Abe.1 to 8 Heart.xmpuzzle"
SHAPELOGIC_SLIDE_DIR=/tmp/sl-a $B -d -q --json -o 0 --nested-slides --optimized-paths --slide-trace --slide-memory-mb 128 --slide-max-depth 140 "$P" 2> a.log
SHAPELOGIC_SLIDE_DIR=/tmp/sl-b $B -d -q --json -o 0 --nested-slides --optimized-paths --slide-trace --slide-memory-mb 128 --slide-max-depth 140 --slide-offload-dir "$NAS" "$P" 2> b.log
SHAPELOGIC_SLIDE_DIR=/tmp/sl-b $B -d -q --json -o 0 --nested-slides --optimized-paths --slide-trace --slide-memory-mb 128 --slide-max-depth 146 "$P" 2> c.log
# the trace back through levels there: 6 Heart's first problem with every level in a file
SHAPELOGIC_SLIDE_DIR=/tmp/sl-c $B -d -q --json -o 0 --nested-slides --optimized-paths --slide-trace --slide-files --slide-offload-dir "$NAS" "tmp/Abe.1 to 6 Heart.xmpuzzle" 2> d.log
grep -E "Offload folder:|Waited|traced back through" b.log c.log d.log
```

## Consequences
- A long search that keeps every level holds about half the disk in the
  cache folder it did, the rest on the other disk; it goes on until the
  cache folder's disk is full of what it compares against and the level
  being made, or the other disk is full.
- A paused search with levels in the offload folder needs that folder to
  carry on; while it is not there the search waits, kept. Going back a
  version loses such a paused search (`BTSLSV05` is new); a search that
  moved nothing is readable by every version as before.
- The trace at the end reads over the network: minutes for a deep search
  over 1 GbE.
- Efficiency mode, the user's way for the deepest searches, moves nothing:
  its window is read at every level.
- Tests: `test_slide_offload.cpp` (`[offload]`: the copy and the mover; the
  state; the same path and levels with and without, nested from both ends
  and Klotski from the start alone, a window moving nothing; paused with
  levels moved, carried on with and without the folder set, stopped twice;
  the folder unplugged, kept, carried on once back; a folder on the same
  disk, not there, full; leftovers; the wait when the disk is short), the
  names test, the CLI's switches, the engine's settings (contract and
  api tables), the app's offload folder, cache manager and prefs (unit) and
  Settings (e2e).
