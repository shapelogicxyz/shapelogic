// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// shapelogic_cli's command line: burrTxt's options (src/burrTxt.cpp), burrTxt2's
/// solve-and-save mode under --save (src/burrTxt2.cpp), and the A/B
/// switches for benchmarks.

#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solver_type.h"
#include "shapelogic/solve/stack_search.h"

#include <optional>

namespace sl::cli {

/// What -a asks for (burrTxt's W_SOLUTION_PIECES, W_SOLUTION_ASSM, W_COMMENT).
enum class Ask { None, SolutionPieces, SolutionAssemblies, Comment };

/// The puzzle types burrTxt's help knows (-h TYPE).
enum class HelpKind { Any, Brick, Sliding, Stacking };

/// The solutions --save keeps when --limit is not given (burrTxt2's).
inline constexpr unsigned int kDefaultSolutionLimit = 10;

/// Everything the command line says.
struct Options {
  // burrTxt
  bool json = false;              ///< --json (implies -d -q -r)
  bool disassemble = false;       ///< -d
  bool rotations = false;         ///< -R (implies -d)
  bool quiet = false;             ///< -q (turns -p and -s off)
  bool newline = true;            ///< not -n
  bool reduce = false;            ///< -r
  bool strictColors = false;      ///< -C
  bool printDisassembly = false;  ///< -p
  bool printAssembly = false;     ///< -s
  bool assemble = true;           ///< not -x
  bool allProblems = false;       ///< -o all
  bool progress = false;          ///< --progress
  Ask ask = Ask::None;            ///< -a s0 / s1 / c
  unsigned int problem = 0;       ///< -o n
  unsigned int threads = 0;       ///< -t n (0: all)
  const char* solverName = nullptr;  ///< --solver, checked once the puzzle type is known
  SolverType solver = SolverType::Classic;

  // burrTxt's sliding options
  bool nestedSlides = false;   ///< --nested-slides
  bool partialNested = false;  ///< --partial-nested (implies --nested-slides)
  bool verticalMoves = false;  ///< --vertical-moves: sliding pieces may move up and down
  bool anyOrientation = false;        ///< --any-orientation: unplaced pieces may turn
  bool mirroredOrientations = false;  ///< --mirrored-orientations (implies --any-orientation)
  bool highMemory = false;     ///< --high-memory
  bool optimizedPaths = false;  ///< --optimized-paths: stops held to the grid the board fits

  /// --flip on|off: a Tilted Square puzzle's pieces may be turned over, or
  /// keep one face up (decision 0045); unset, each problem's stored
  /// setting (sl::storedFlipPieces), as the GUI's Solver does
  std::optional<bool> flip;

  // burrTxt's stacking options (--high-memory and --restart too)
  bool panexSolver = false;          ///< --solver of a stacking puzzle: the Panex Solver
  const char* panexDir = nullptr;    ///< --panex-dir DIR
  double panexDiskGB = 0;            ///< --panex-disk GB (0: SHAPELOGIC_PANEX_DISK_GB or half the free space)

  // burrTxt2's mode
  const char* saveTo = nullptr;       ///< --save FILE
  /// --restart: burrTxt2's -R; on a stacking puzzle (with --save or not)
  /// burrTxt's: a saved Panex search is thrown away, not carried on
  bool restart = false;
  bool countOnly = false;             ///< --count-only (burrTxt2 -c)
  bool keepMirrors = false;           ///< --keep-mirrors (burrTxt2 -m)
  bool keepRotations = false;         ///< --keep-rotations (burrTxt2 -r)
  bool dropDisassemblies = false;     ///< --drop-disassemblies (burrTxt2 -p)
  /// --limit n (0: all); empty when not given, which is kDefaultSolutionLimit
  std::optional<unsigned int> solutionLimit;

  // --merge's mode (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md)
  const char* mergeFrom = nullptr;  ///< --merge B: the other puzzle, merged into the file
  /// --out C: where the merged puzzle goes, or with --swaps the file
  /// without the swaps (none: the dry run)
  const char* outFile = nullptr;
  /// --prefer b: every part both have but differently taken from B; a or
  /// not given: A's kept (the default choices)
  bool preferB = false;
  /// --solutions union|a|b: what becomes of the solutions of a problem both
  /// have (app::MergeChoice Union, KeepA, TakeB); not given: union
  const char* mergeSolutions = nullptr;
  /// --keep-unrecognized a|b|both|none: whose unrecognized data the merged
  /// puzzle keeps (app::MergeChoices::keepUnrecognizedA, B); default a
  bool keepUnrecognizedA = true;
  bool keepUnrecognizedB = false;
  /// --show-unrecognized: the report shows each file's unrecognized data
  bool showUnrecognized = false;

  // --swaps's mode (docs/PLAN_FINISHED/SWAP-DEDUPLICATION-PLAN.md, stage 3)
  /// --swaps 2|3: the most pieces two similar saved solutions differ in
  /// (app::findSwaps' limit); 0: not given
  unsigned int swapsLimit = 0;
  /// --problem n: the problem --swaps compares the saved solutions of (from
  /// 0), in `problem`
  bool problemGiven = false;

  // A/B switches
  bool noSimd = false;
  bool levelThreads = true;
  bool takeApartPool = true;  ///< --no-take-apart-pool
  bool fastAnalysis = true;
  bool fastRotations = true;
  bool rotationAnchor = true;
  bool derivedChecks = false;  ///< --derived-checks
  unsigned int vectorMemoryMb = 256;
  bool rowRotationCheck = true;  ///< --no-row-check
  bool holeColumns = false;      ///< --hole-columns
  unsigned int splitTasks = 0;  ///< --split-tasks n (0: the assembler's choice)
  unsigned int splitDepth = 0;  ///< --split-depth n (0: the assembler's choice)
  bool originalDrawings = false;  ///< --original-drawings
  // the slide search's (the original's SHAPELOGIC_SLIDE_* switches)
  bool slideLegacy = false;  ///< --slide-legacy: the search over text keys
  bool slideApart = false;   ///< --slide-apart: like pieces told apart
  /// --slide-stops-apart: the stops inside a grid cell told apart
  bool slideStopsApart = false;
  /// --slide-plain-keys: with a grid, every position numbered in the keys
  bool slidePlainKeys = false;
  /// --slide-packed-keys: with nested slides on a grid, a new search keeps
  /// the keys it had before ranked keys were its default
  bool slidePackedKeys = false;
  /// --slide-packing auto|always|never: how the search's keys keep the
  /// copies of a piece (sl::sliding::SlidePacking)
  sl::sliding::SlidePacking slidePacking = sl::sliding::SlidePacking::Auto;
  /// --slide-key-bits N: the narrowest key the search tries (0: the narrowest)
  unsigned int slideKeyBits = 0;
  /// --slide-one-end: a new search goes from the start alone
  bool slideOneEnd = false;
  /// --slide-compress N: the zstd level of the search's level files (0: none)
  int slideCompress = sl::sliding::kSlideCompression;
  int slideGrid = 0;         ///< --slide-grid N: stops held to a grid of N cells (optimized paths)
  bool slideTrace = false;   ///< --slide-trace: the search's key and each level on stderr
  /// --slide-max-depth N: the search stops before it passes N moves (0: no limit)
  unsigned int slideMaxDepth = 0;
  /// --slide-window N: a search from both ends keeps its newest N levels at
  /// each end, and makes its path of two halves that join where the ends
  /// meet (0: every level kept)
  unsigned int slideWindow = 0;
  /// --slide-meeting-only: with --slide-window, the search ends where its two
  /// ends meet and makes no path
  bool slideMeetingOnly = false;
  /// --slide-window-from-saved: with --slide-window, a start whose search
  /// was saved keeping every level is carried on with the window from there
  bool slideWindowFromSaved = false;
  /// --slide-ranked: a board of grid cells keys an arrangement by its
  /// 64-bit rank among those its cells can hold
  bool slideRanked = false;
  /// --slide-relaxed: a board of grid cells is searched as its relaxed
  /// puzzle (a small piece alone in a cell counts as anywhere in it), its
  /// path replayed on the board
  bool slideRelaxed = false;
  /// --slide-parts N: each level made in N passes, each a range of the keys
  /// (1: at once; 0, the default: as many as the free disk space asks for);
  /// slidePartsAsked: given at all
  unsigned int slideParts = 0;
  bool slidePartsAsked = false;
  /// --slide-wall-extra N: with --slide-window-from-saved, where a saved
  /// search is carried on as the relaxed puzzle's: the levels each end
  /// takes past those its first level can come back to (1: the guard)
  unsigned int slideWallExtra = 1;
  /// --slide-keep-saved: with --slide-window N or --slide-efficiency, a
  /// saved search that keeps every level which a search with the window is
  /// made from (--slide-window-from-saved) is kept: without it that search
  /// deletes it once it no longer needs it
  bool slideKeepSaved = false;
  /// --slide-free-disk: with --slide-window-from-saved, Free Disk and
  /// Continue (SlideSettings::freeDisk): where the disk has no room for the
  /// switch beside the saved search that keeps every level, what the switch
  /// never reads of it is deleted first, then the switch is made
  bool slideFreeDisk = false;
  /// --slide-relaxed-from-window: with --slide-window-from-saved and the
  /// relaxed puzzle (--slide-relaxed or --slide-efficiency), the later
  /// relaxed switch (SlideSettings::relaxedFromWindow): a saved search of
  /// the board with the window is carried on as the relaxed puzzle's, on a
  /// board of 1 or 2 empty cells
  bool slideRelaxedFromWindow = false;
  /// --slide-drop-half-built: a saved search carried on drops the work a
  /// pause kept of the move it cut short and makes that move again from
  /// its start (SlideSettings::dropHalfBuilt)
  bool slideDropHalfBuilt = false;
  /// --slide-carry-check: with --slide-window N or --slide-efficiency, what
  /// --slide-window-from-saved would make of each start's saved search
  /// that keeps every level, told and nothing more: nothing searched or
  /// written (implies -d)
  bool slideCarryCheck = false;
  /// --slide-efficiency: Efficiency mode (SlidingOptions::efficiency): with
  /// --nested-slides on a grid, a window of 3 levels, ranked keys, the
  /// relaxed puzzle and levels made in parts as the disk needs
  bool slideEfficiency = false;
  /// --slide-memory-mb N: the memory the search's arrangements may fill
  /// before its levels go to the disk (0: the default budget)
  unsigned int slideMemoryMb = 0;
  /// Where a sliding search may write and how much (decision 0050), each
  /// unset at its default: --slide-disk-gb (the disk budget, in place of
  /// SHAPELOGIC_SLIDE_DISK_GB; below 0: not given), --slide-disk-percent,
  /// --slide-min-free-gb; the offload folder --slide-offload-dir (empty:
  /// none) and its limits --slide-offload-max-gb, --slide-offload-max-percent,
  /// --slide-offload-min-free-gb; --slide-offload-when-full (a window's
  /// levels moved there when the disk is full, decision 0054); and the A/B
  /// switches --slide-offload-mbps (the moves held to that many MB/s),
  /// --slide-offload-read-mbps and --slide-offload-latency-ms (the reads
  /// there paced as over a network) and --slide-offload-same-disk.
  double slideDiskGB = -1;
  double slideDiskPercent = 0;
  double slideMinFreeGB = 0;
  std::string slideOffloadDir;
  double slideOffloadMaxGB = 0;
  double slideOffloadMaxPercent = 0;
  double slideOffloadMinFreeGB = 0;
  double slideOffloadMbps = 0;
  double slideOffloadReadMbps = 0;
  unsigned int slideOffloadLatencyMs = 0;
  bool slideOffloadWhenFull = false;
  bool slideOffloadSameDisk = false;
  /// --slide-files: every level of a sliding search in a file from the
  /// first (SlideSearch::memoryLevelBytes 1), for tests on small boards.
  bool slideFiles = false;

  /// Whether any of the switches of where a sliding search writes is given.
  [[nodiscard]] bool slideStorageAsked() const {
    return slideDiskGB >= 0 || slideDiskPercent > 0 || slideMinFreeGB > 0 ||
           !slideOffloadDir.empty() || slideOffloadMaxGB > 0 || slideOffloadMaxPercent > 0 ||
           slideOffloadMinFreeGB > 0 || slideOffloadMbps > 0 || slideOffloadReadMbps > 0 ||
           slideOffloadLatencyMs > 0 || slideOffloadWhenFull || slideOffloadSameDisk;
  }
  // the Panex search's (SHAPELOGIC_NO_TOWER_RULE, SHAPELOGIC_PANEX_LOG)
  bool noTowerRule = false;  ///< --no-tower-rule: the classic tower searched too
  bool panexLog = false;     ///< --panex-log: each level of a Panex search on stderr

  const char* file = nullptr;
};

/// Reads the command line into `o`. Returns the exit code when the program
/// ends here (help, version, a mistake, reported), or nothing to go on.
[[nodiscard]] std::optional<int> parseArgs(int argc, char** argv, Options& o);

/// burrTxt's help text, with that puzzle type's options (-h TYPE).
void usage(HelpKind kind = HelpKind::Any);

}  // namespace sl::cli
