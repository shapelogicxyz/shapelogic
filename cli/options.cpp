// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ported from the argument handling and usage() of src/burrTxt.cpp, with
// burrTxt2's options (src/burrTxt2.cpp) as long options for --save.
#include "options.h"

#include "shapelogic/base/system.h"
#include "shapelogic/base/version.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace sl::cli {

namespace {

constexpr int kExitOk = 0;
constexpr int kExitNoFile = 1;  // burrTxt: no file given
constexpr int kExitUsage = 2;

// Lower case, letters and digits only, so "Sliding Puzzle Solver" and
// "sliding-puzzle-solver" both match (burrTxt's squash).
std::string squash(std::string_view s) {
  std::string out;
  for (char c : s) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out += c;
    }
  }
  return out;
}

// A non-negative number; false when `s` is not one.
bool parseCount(const char* s, unsigned int* out) {
  char* end = nullptr;
  const long v = std::strtol(s, &end, 10);
  if (end == s || *end != 0 || v < 0) {
    return false;
  }
  *out = static_cast<unsigned int>(v);
  return true;
}

// A number from `least` to `most` (a whole text of it); false when `s` is
// not one.
bool parseNumber(const char* s, double least, double most, double* out) {
  char* end = nullptr;
  const double v = std::strtod(s, &end);
  // (NaN fails both comparisons)
  if (end == s || *end != 0 || !(v >= least && v <= most)) {
    return false;
  }
  *out = v;
  return true;
}

}  // namespace

void usage(HelpKind kind) {
  std::fputs(
      "shapelogic_cli [options] file [options]\n\n"
      "  file: puzzle file with the puzzle definition to solve\n"
      "  The file's puzzle type (brick, sliding or stacking) decides which solvers\n"
      "  and options apply. Brick covers every assembly and take-apart grid.\n\n"
      "  -h [TYPE], --help [TYPE]\n"
      "          show this help; with TYPE brick, sliding or stacking, also show\n"
      "          that type's options and solvers\n"
      "  --json  machine-readable result for batch tools (implies -d -q -r;\n"
      "          prints one JSON object with the highest disassembly level.\n"
      "          Fields: assemblies, solutions, dotlevel, level, totalmoves,\n"
      "          solvetime (seconds); with -R also moves (linear) and rotations)\n"
      "  --progress\n"
      "          print to stderr, once a second, how far the solve is\n"
      "  Short options may be combined (e.g. -dR, -rq).\n"
      "  -d      solve: take apart (brick), find the slide path (sliding) or the rod\n"
      "          transfers (stacking); only print what solves\n"
      "  -p      print the moves of each solution\n"
      "  -s      print the assembly\n"
      "  -q      be quiet and only print statistics\n"
      "  -n      don't print a newline at the end of the line\n"
      "  -o n    select the problem to solve\n"
      "  -o all  solves all problems in file\n"
      "  -x      only redisassemble the given solutions\n"
      "  --solver TYPE\n"
      "          solver to use; the choices depend on the puzzle type (see -h TYPE).\n"
      "          Quotes are needed if TYPE has spaces; case and spaces are ignored.\n"
      "  -a      ask for information about the current puzzle, the next letters must be:\n"
      "     s0   print solutions with the only the used pieces\n"
      "     s1   print solutions including the assemblies\n"
      "     c    print comment\n"
      "  --save FILE\n"
      "          solve as the GUI does and write the solved puzzle to FILE (burrTxt2):\n"
      "          a paused solve in the file carries on, the solutions are kept\n"
      "          sorted by moves; takes -d, -R, -C, -t, -o, --solver, --progress, -q\n"
      "          and these:\n"
      "    --restart             drop what the file found before and start over\n"
      "    --limit n             keep the n best solutions (default 10; 0 keeps all)\n"
      "    --count-only          count the solutions, keep none\n"
      "    --keep-mirrors        keep mirrored solutions\n"
      "    --keep-rotations      keep rotated solutions\n"
      "    --drop-disassemblies  keep only the levels of each take-apart, not its moves\n"
      "  --merge B.xmpuzzle [--out C.xmpuzzle] [--prefer a|b] [--solutions union|a|b]\n"
      "          [--keep-unrecognized a|b|both|none] [--show-unrecognized]\n"
      "          list what differs between the file (A) and B, and what a merge of B\n"
      "          into A does with each difference (with --json as JSON); with --out,\n"
      "          merge and write the result to C (never A or B). By default the parts\n"
      "          only B has are added, the solutions of a problem both have united,\n"
      "          and A's version kept of every part both have but differently:\n"
      "    --prefer b            take B's version of those instead (a: A's, the default)\n"
      "    --solutions union|a|b the solutions of a problem both have: both (the\n"
      "                          default), A's only, or B's in place of A's\n"
      "                          where B has some\n"
      "    --keep-unrecognized a|b|both|none\n"
      "                          whose unrecognized data the merged puzzle keeps:\n"
      "                          what a file holds that this version can't read or\n"
      "                          use (from BurrTools or a newer ShapeLogic), saved\n"
      "                          back unchanged; default a (A's kept, B's left out)\n"
      "    --show-unrecognized   print each file's unrecognized data, with the tags\n"
      "                          it sits in\n"
      "  --swaps 2|3 [--problem n] [--out C.xmpuzzle]\n"
      "          list the saved solutions of problem n (from 0; default 0) that are\n"
      "          another saved solution with one piece moved or 2 similar pieces\n"
      "          swapped (with 3, or 3 similar pieces rearranged), as it is or turned\n"
      "          as the solve drops copies: each group with the solution that stays\n"
      "          first, and why each other one goes (with --json as JSON); with\n"
      "          --out, write the file without them to C (never the file itself).\n"
      "          Solutions are numbered from 1 in the saved order; the problem's\n"
      "          counts stay as the solve found them. Brick puzzles only.\n"
      "  --version\n"
      "          print the version\n",
      stdout);

  if (kind == HelpKind::Any) {
    std::fputs(
        "\n  For the options and solvers of one puzzle type:\n"
        "    shapelogic_cli -h brick      shapelogic_cli -h sliding      shapelogic_cli -h stacking\n",
        stdout);
    return;
  }

  if (kind == HelpKind::Brick) {
    std::fputs(
        "\nbrick puzzles:\n"
        "  -r      reduce the placements before starting to solve the puzzle\n"
        "  -R      also try 90 degree piece rotations during disassembly (implies -d)\n"
        "  -C      strict color restrictions: a voxel fits only a result voxel of the same color\n"
        "          (a colored voxel does not also fit a neutral one, and a neutral voxel\n"
        "          fits only a neutral result voxel)\n"
        "  -t n    set number of worker threads for the assembler; with -d the\n"
        "          take-apart shares them (0 = auto)\n"
        "  --solver TYPE   (default: Complete (ShapeLogic))\n"
        "            \"Complete (ShapeLogic)\"  complete take-apart (also: classic)\n"
        "            \"Fast (Crowell)\"         90° take-apart heuristics (also: crowell)\n"
        "  --flip on|off\n"
        "          a Tilted Square puzzle (a brick puzzle with a tray): on, the pieces\n"
        "          may be turned over; off, each keeps one face up and only turns in\n"
        "          the tray. Without it, each problem's own setting (the GUI's Pieces\n"
        "          may be turned over; on when the file has none)\n"
        "\n  Switches for benchmarks and comparisons (the answers stay the same):\n"
        "  --no-simd            the plain search and scalar loops only\n"
        "  --no-row-check       check each assembly against its rotations as built, not\n"
        "                       on the rows of the matrix\n"
        "  --hole-columns       assembler 1: variable voxels stay columns that may be\n"
        "                       left empty even when the pieces leave no hole (as the\n"
        "                       versions up to 2.0 built them; reduce then takes far\n"
        "                       longer on a large variable result)\n"
        "  --no-level-threads   take apart on one thread per assembly\n"
        "  --no-take-apart-pool take the assemblies apart one after another, on the\n"
        "                       thread that found them\n"
        "  --no-fast-analysis, --no-fast-rotations, --no-rotation-anchor\n"
        "                       the take-apart's slower reference paths\n"
        "  --derived-checks     on cubes and triangular prisms, take apart with the\n"
        "                       movement checks derived from the cells, as the other\n"
        "                       grids do, not with the original's tables\n"
        "  --vector-memory MB   the most memory assembler 1's vector search may take\n"
        "                       (default 256; 0 turns it off)\n"
        "  --split-tasks N, --split-depth N\n"
        "                       split a search on several threads into at least N tasks,\n"
        "                       at most N pieces deep (0: the assembler's choice)\n"
        "  --original-drawings  draw the take-apart's parts as burrTxt did (-p), with\n"
        "                       the wrong shapes below the first separation\n",
        stdout);
    return;
  }

  if (kind == HelpKind::Sliding) {
    std::fputs(
        "\nsliding puzzles:\n"
        "  -r      reduce the placements before finding the start layouts\n"
        "  -t n    set number of worker threads for finding start layouts and for the\n"
        "          Sliding Puzzle Solver (0 = auto)\n"
        "  --nested-slides\n"
        "          a piece may carry the pieces nested inside its outline, such as a\n"
        "          piece in another piece's pocket. Pieces that only touch never move\n"
        "          together.\n"
        "  --partial-nested\n"
        "          with --nested-slides, a piece also carries the pieces partly nested\n"
        "          in its outline: some of their cells inside it, the rest sticking out.\n"
        "          Implies --nested-slides.\n"
        "  --vertical-moves\n"
        "          on a tray more than one layer deep, a piece may also move up and\n"
        "          down; without it every piece stays in its layer\n"
        "  --any-orientation\n"
        "          a piece with neither a start nor a goal on the board may be placed in\n"
        "          any quarter turn in its layers; without it every piece is placed as\n"
        "          drawn. A piece never turns as it slides.\n"
        "  --mirrored-orientations\n"
        "          with --any-orientation, those pieces may also be mirrored (turned\n"
        "          over). Implies --any-orientation.\n"
        "  --high-memory\n"
        "          let the search keep up to half of this computer's memory in\n"
        "          arrangements before it writes to disk, instead of about 2 GB\n"
        "  --optimized-paths\n"
        "          when the board divides into a grid of cells that the blocks fill\n"
        "          (a 3x3 board of 6x6 blocks, say), pieces stop only on that grid:\n"
        "          blocks on its lines, smaller pieces where they fit in a block's hole\n"
        "          or start or end. A much smaller search that limits the search\n"
        "          space: its path may have more moves than the fewest, and no\n"
        "          solution then proves nothing\n"
        "  --solver TYPE   \"Sliding Puzzle Solver\" (also: sliding), the only one: it\n"
        "          finds the fewest moves or proves there is no solution, on every core\n"
        "          (-t n to limit); what outgrows its memory goes to disk, so free disk\n"
        "          space limits it\n"
        "  The Sliding Puzzle Solver writes to $SHAPELOGIC_SLIDE_DIR, or the user's cache\n"
        "  folder, and deletes its files when done. SHAPELOGIC_SLIDE_DISK_GB limits the\n"
        "  disk it may take (default: half the free space, at most 200 GB; a larger value\n"
        "  is held to the free space but 2 GB or a twentieth of it). It also stops while\n"
        "  100 MB and room to save itself are left on the disk. A search that stops on\n"
        "  disk is saved and the run ends there: run the same command again to carry it\n"
        "  on. Ctrl-C stops a search at the end of the move under way, saved with nothing\n"
        "  to search again; a second Ctrl-C stops it at once, saved at its last whole\n"
        "  move with the work of the move under way so far, which it goes on with; a\n"
        "  third quits. With no search under way, Ctrl-C ends the search for start\n"
        "  layouts there, and a second quits. Saved searches unused for 30 days are\n"
        "  deleted.\n"
        "  --restart       throw away the saved searches and start over (no --save needed)\n"
        "  --slide-drop-half-built\n"
        "          carrying a saved search on: the work a second Ctrl-C kept of the\n"
        "          move it cut short (its half-built move) is deleted first, and that\n"
        "          move is made again from its start. Made again, it may be made in\n"
        "          more parts (--slide-parts) and fit where going on from that work\n"
        "          does not: a search that stops for the disk before such a move says\n"
        "          when this makes the room.\n"
        "  --slide-efficiency\n"
        "          Efficiency mode (the Solver's), for a puzzle with many pieces and\n"
        "          many moves: with --nested-slides and --optimized-paths, a search\n"
        "          from both ends keeps a window of 3 levels (--slide-window 3), keys\n"
        "          a board of grid cells by its rank (--slide-ranked), searches its\n"
        "          relaxed puzzle (--slide-relaxed), its levels in as many parts as\n"
        "          the disk needs, as every search's; a --slide-window or\n"
        "          --slide-parts given as well is kept. Far less disk and memory: a\n"
        "          solution of the relaxed puzzle may have a few more moves than the\n"
        "          fewest (the line \"relaxed:\" says how many at most). Without\n"
        "          nested slides or a grid it plays no part. Its saved search is its\n"
        "          own; with --slide-window-from-saved a search saved without it is\n"
        "          carried on in the mode (as the relaxed puzzle's search where the\n"
        "          board has one: see there).\n"
        "  --slide-max-depth N\n"
        "          stop the search before it goes past N moves (both ends together;\n"
        "          0 = no limit), so that test runs end at the same depth. It is saved\n"
        "          as a search that stops on disk is: run the same command with a\n"
        "          larger N, or without it, to carry it on.\n"
        "  --slide-window N\n"
        "          a search from both ends keeps only its newest N levels at each end\n"
        "          (2 or more; 3 sees every repeat measured so far; 0 = off, every\n"
        "          level kept; 2 with --nested-slides only with --slide-max-depth: it\n"
        "          looks no repeat up, and a start with no solution may never end):\n"
        "          far less disk, and no levels to trace a path back\n"
        "          through. Where the two ends meet, the path is made of two halves,\n"
        "          from the start to the arrangement they met at and from it to the\n"
        "          goal, each a far smaller search of its own that keeps every\n"
        "          level, without --slide-ranked or --slide-relaxed; the answer is\n"
        "          the same number of moves (with --slide-relaxed see there). A\n"
        "          search from the start alone ignores it.\n"
        "          Its saved search is its own: the same command carries it on, in\n"
        "          the half it stopped in when the ends had met. With 4 or more the\n"
        "          oldest level is the window's edge: a repeat found there means\n"
        "          older ones may go unseen (the moves found are still right, but a\n"
        "          start with no solution might not end), and the line \"edge:\"\n"
        "          says so (with --json \"windowEdge\", the count, 0 or more).\n"
        "  --slide-window-from-saved\n"
        "          with --slide-window N or --slide-efficiency: a search saved\n"
        "          without the option (from both\n"
        "          ends, with --nested-slides) is carried on with the window from the\n"
        "          depth it reached: its newest N levels at each end become the\n"
        "          window's (links to its files, no disk taken, where the volume has\n"
        "          them; else copies). The saved search is left as it is through the\n"
        "          switch, and the search made from it deletes it, with its levels\n"
        "          in an offload folder, once it no longer needs it: at its first\n"
        "          save after each of its ends has made a level since (of the\n"
        "          relaxed puzzle's search its first level, looked up in the levels\n"
        "          taken along), or, where its two ends meet before that, once the\n"
        "          path through their meeting is joined; the line \"freed:\" says\n"
        "          so (--slide-keep-saved keeps it). Only a folder that still holds\n"
        "          that saved search as it was is deleted; anything else is kept,\n"
        "          and the tool says why. Once carried on, the window's own\n"
        "          saved search is what the same command carries on. Without a saved\n"
        "          search, or with one that cannot be carried on so, nothing is\n"
        "          searched and the tool says why. With --slide-ranked, a search saved\n"
        "          without it is taken too: its levels are written again in ranked\n"
        "          keys (that takes the disk they take, and a while). With\n"
        "          --slide-relaxed (or --slide-efficiency), on a board that has the\n"
        "          relaxed puzzle, a search saved without --slide-ranked or\n"
        "          --slide-relaxed is carried on as the relaxed puzzle's search: the\n"
        "          newest levels of each end are written again in the relaxed\n"
        "          puzzle's keys (the window's, and below them a few more that the\n"
        "          first level made after is looked up in: --slide-wall-extra), and\n"
        "          the search goes on from there under the relaxed search's own name.\n"
        "          That needs room for those levels as they are and twice the\n"
        "          largest; without it nothing is written. A search saved in ranked\n"
        "          keys (the default with --nested-slides on such a board) is carried\n"
        "          on so in one pass: each level read once in order, no sorting, and\n"
        "          room for the levels as they are. Where the two ends meet,\n"
        "          their moves are no more than the board's fewest and no fewer than\n"
        "          the relaxed puzzle's: the lines \"met:\" and \"relaxed:\" say the\n"
        "          board's fewest are at least that many, and how many more the\n"
        "          solution has.\n"
        "  --slide-keep-saved\n"
        "          with --slide-window N or --slide-efficiency: the saved search a\n"
        "          search with the window is made from (--slide-window-from-saved)\n"
        "          is kept, in this run and after it, for comparisons: nothing is\n"
        "          deleted. The search itself is the same either way.\n"
        "  --slide-free-disk\n"
        "          with --slide-window-from-saved (Free Disk and Continue): where the\n"
        "          disk has no room for the switch beside the saved search that keeps\n"
        "          every level, but has once what the switch never reads of it is\n"
        "          gone, its state is written again naming only the levels the switch\n"
        "          takes (\"cut\"), the rest of its files (its visited sets, its older\n"
        "          levels, in an offload folder too) are deleted, then the switch is\n"
        "          made; the line \"cut:\" says so. There is no way back to the saved\n"
        "          search as it was, and only the switch carries a cut one on (a run\n"
        "          stopped or killed after the cut is carried on by the same command).\n"
        "          With room beside it, nothing is deleted; with too little room even\n"
        "          so, nothing is deleted and the tool says why. Where the first level\n"
        "          made as the relaxed puzzle's finds an arrangement in its guard\n"
        "          (--slide-wall-extra), a cut search, which has no older levels to\n"
        "          take along, is carried on as the board's own search with the window\n"
        "          instead (the line \"board window:\" says why). Not with\n"
        "          --slide-keep-saved. A search that keeps every level and stops\n"
        "          for the disk says what this would do, with the switches to give\n"
        "          (a window of 3 with --optimized-paths, of 4 for a full search,\n"
        "          whose oldest level is watched: see --slide-window; with --json\n"
        "          \"freeDisk\", and \"freeDiskRelaxed\" as the relaxed puzzle); so\n"
        "          does --slide-carry-check.\n"
        "  --slide-relaxed-from-window\n"
        "          with --slide-window-from-saved and --slide-relaxed (or\n"
        "          --slide-efficiency), on a board that has the relaxed puzzle: a\n"
        "          search saved with the window and without --slide-relaxed (which\n"
        "          the same options without this carry on as it is) is carried on as\n"
        "          the relaxed puzzle's search, before a search saved keeping every\n"
        "          level: each end's window levels are written again in the relaxed\n"
        "          puzzle's keys (in one pass from ranked keys), and the first level\n"
        "          made at each end is looked up in them alone. Only on a board with\n"
        "          1 or 2 cells no block fills, where no first level has been found\n"
        "          to come back further; with more, or a search whose ends have met,\n"
        "          nothing is written and the tool says why. The moves where the ends\n"
        "          meet are as with --slide-window-from-saved's relaxed switch; the\n"
        "          saved search is deleted the same way (--slide-keep-saved keeps it).\n"
        "  --slide-wall-extra N\n"
        "          with --slide-window-from-saved, where a saved search is carried on\n"
        "          as the relaxed puzzle's: each end takes its window's levels and,\n"
        "          below them, the levels the first one made after can come back to\n"
        "          (as many as the board has cells with no block), and N more (0 to\n"
        "          16; 1, the default: one level as a guard, in which nothing may be\n"
        "          found). An arrangement of an end's first level found in the guard\n"
        "          and in no newer level ends the search before that level is kept:\n"
        "          the carried-on search is deleted, the saved search is left as it\n"
        "          is, and the tool says to carry it on with N one higher.\n"
        "  --slide-carry-check\n"
        "          with --slide-window N or --slide-efficiency, in place of\n"
        "          --slide-window-from-saved: what that would make of each start's\n"
        "          search saved keeping every level, and nothing more (implies -d):\n"
        "          the folder found, how deep each end is, what it would be carried\n"
        "          on as (the relaxed puzzle's search, ranked keys, or links to its\n"
        "          files), the levels it would take with their bytes, and the room\n"
        "          writing them again needs against the disk the search may use.\n"
        "          Nothing is searched or written, not even the lock of the\n"
        "          problem's searches; with --json one object, \"carryCheck\".\n"
        "  --slide-ranked\n"
        "          with --optimized-paths, on a board of grid cells (blocks that fill\n"
        "          whole cells, small pieces that sit inside one cell each): an\n"
        "          arrangement is kept as its number among those the board's cells\n"
        "          can hold, in 64 bits, not a code for each piece (63 bits for \"1 to\n"
        "          8 Heart\" against 100): half the memory and smaller level files\n"
        "          for the same search. Any other board runs as without it, and\n"
        "          --slide-trace says why. With --nested-slides a search from the\n"
        "          start and the goal on such a board is keyed so without it (the\n"
        "          default; --slide-packed-keys keeps the keys of before), under\n"
        "          the same name: either carries the other's saved search on. A\n"
        "          search saved in the keys of before is carried on in them. What\n"
        "          the option still changes: on any other board, or from the\n"
        "          start alone, its search is saved under a name of its own.\n"
        "  --slide-relaxed\n"
        "          with --optimized-paths and --nested-slides, on such a board whose\n"
        "          every piece has a goal: the relaxed puzzle is searched. A small\n"
        "          piece alone in a cell (no block there) counts as anywhere in that\n"
        "          cell, whichever of its stops it reached or was left at: about a\n"
        "          third fewer arrangements a level, in ranked 64-bit keys (61 bits\n"
        "          for \"1 to 8 Heart\"). The moves found are the relaxed puzzle's:\n"
        "          never more than the board's, and fewer where a path must move a\n"
        "          small piece between two stops of an empty cell. Its path is then\n"
        "          replayed on the board, a move added wherever a small piece must\n"
        "          go to another stop first. With --slide-window the two halves are\n"
        "          searched on the board itself, through the arrangement the ends\n"
        "          met at; where that path has more moves than the relaxed puzzle's,\n"
        "          the relaxed path is replayed as well and the shorter one kept.\n"
        "          The solution printed is the board's, and the line \"relaxed:\"\n"
        "          before it says how many moves more it has than the relaxed\n"
        "          puzzle's (none: it has the fewest moves; else at most that many\n"
        "          more than the fewest). Any other board or search runs as without it,\n"
        "          and --slide-trace says why. Its saved search is its own.\n"
        "  --slide-parts N\n"
        "          make each level of the search in N passes (1 to 64; 1 makes it at\n"
        "          once): each pass works out the level's moves again and keeps the\n"
        "          arrangements in its range of the keys, so the disk a level takes\n"
        "          while it is made (several times the level, at once) is the level\n"
        "          and about an Nth of the rest. The same levels and the same\n"
        "          solution, in more time: about N times a level's moves. 0, the\n"
        "          default, leaves it to the disk: a level is made at once while the\n"
        "          disk has room for that, else in the fewest passes that fit (at\n"
        "          most 8), and the search stops for the disk only when 8 do not fit\n"
        "          (--progress tells such a level). A saved search is carried on\n"
        "          with any N. --slide-trace tells the passes of each level\n"
        "          (\"parts N\"), why the disk asked for them, and what its making\n"
        "          took of the disk.\n"
        "  --slide-disk-gb N\n"
        "          the disk the search may take in its folder, in GB (in place of\n"
        "          SHAPELOGIC_SLIDE_DISK_GB; 0: half the free space, at most 200 GB)\n"
        "  --slide-disk-percent P\n"
        "          at most P percent of the size of that disk (with --slide-disk-gb\n"
        "          too, the smaller counts)\n"
        "  --slide-min-free-gb N\n"
        "          stop (saved) before the free space there falls below N GB\n"
        "  --slide-offload-dir DIR\n"
        "          a folder on another disk (a NAS, say) that a search keeping\n"
        "          every level moves its old levels to: those it keeps only to\n"
        "          trace the path back, once 4 levels old, copied there as the\n"
        "          search goes on (checked, then their first copy deleted), so its\n"
        "          own disk keeps room for the levels it works on. The search waits\n"
        "          between two levels when its own disk is short and moves are\n"
        "          under way. What it compares against stays on its own disk; a\n"
        "          window of levels (--slide-window, --slide-efficiency) moves\n"
        "          nothing unless --slide-offload-when-full. The saved search names\n"
        "          each level where it is: run the\n"
        "          same command, with or without the option, to carry it on (with\n"
        "          the folder not there, it is kept and nothing is searched). The\n"
        "          path is traced back reading the levels there. A folder on the\n"
        "          search's own disk, or one that is not there, moves nothing.\n"
        "  --slide-offload-max-gb N, --slide-offload-max-percent P,\n"
        "  --slide-offload-min-free-gb N\n"
        "          the most the moved levels may take there, in GB or in percent\n"
        "          of that disk, and the space to leave free there (default: all\n"
        "          but 2 GB or a twentieth of its free space); once full, the rest\n"
        "          stay on the search's own disk\n"
        "  --slide-offload-when-full\n"
        "          with --slide-offload-dir, a window of levels (--slide-efficiency,\n"
        "          --slide-window) whose own disk has no room for its next level\n"
        "          moves the window's older levels there instead of stopping: only\n"
        "          as many as the room lacks, each end's newest level never, read\n"
        "          there in order from then on, so each level takes longer (about\n"
        "          1.5 to 2 times over a 1 Gb network share, little more over a\n"
        "          fast one). Without it such a search stops, saved, and says so\n"
        "\n  Switches for benchmarks and comparisons (the answers stay the same):\n"
        "  --slide-legacy   the original search over text keys\n"
        "  --slide-apart    like pieces told apart instead of searched as one\n"
        "  --slide-stops-apart  with --optimized-paths and --nested-slides: the stops\n"
        "                   inside a grid cell told apart instead of searched as one\n"
        "  --slide-plain-keys  with --optimized-paths: every position of a piece\n"
        "                   numbered in the search's keys, not only its stops\n"
        "  --slide-packed-keys  with --optimized-paths and --nested-slides: a new\n"
        "                   search keeps a code for each piece in its keys, as before\n"
        "                   ranked keys were the default from both ends on a board of\n"
        "                   grid cells (--slide-ranked); it carries on no search\n"
        "                   saved in ranked keys. No part with --slide-efficiency\n"
        "  --slide-packing auto|always|never  how the search's keys keep the copies\n"
        "                   of a piece: as one number where a code for each does not\n"
        "                   fit 128 bits (auto), wherever there are copies, or never\n"
        "  --slide-key-bits N  the narrowest key the search tries: 64, 128, 192, 256\n"
        "                   or 512 bits\n"
        "  --slide-one-end  a new search goes from the start alone, not from the\n"
        "                   start and the goal\n"
        "  --slide-memory-mb N  the memory the search's arrangements may fill before\n"
        "                   its levels go to the disk, in MB (default: about 2 GB, or\n"
        "                   half the computer's memory with --high-memory)\n"
        "  --slide-meeting-only  with --slide-window: the search ends where its two\n"
        "                   ends meet and tells the number of moves; the path's two\n"
        "                   halves are not searched, so no path is made (with\n"
        "                   --slide-relaxed the moves are the relaxed puzzle's: the\n"
        "                   board takes no fewer, and may take more; carried on from\n"
        "                   a saved search, --slide-window-from-saved, the board takes\n"
        "                   no fewer)\n"
        "  --slide-compress N  the zstd level the search's level files are compressed\n"
        "                   with, 1 to 19 (9 unless told); 0 writes them as they are\n"
        "  --slide-offload-mbps N  the moves to --slide-offload-dir held to N MB/s, as\n"
        "                   over a slow network (0: as fast as they go)\n"
        "  --slide-offload-read-mbps N  the reads of the levels in --slide-offload-dir\n"
        "                   held to N MB/s in all, as over a slow network (0: as fast\n"
        "                   as they go)\n"
        "  --slide-offload-latency-ms N  each of those reads waiting N ms more, as a\n"
        "                   network's round trip\n"
        "  --slide-offload-same-disk  use a --slide-offload-dir on the search's own\n"
        "                   disk too (it frees nothing there)\n"
        "  --slide-files    every level of the search in a file from the first, however\n"
        "                   small (as a long search's are)\n"
        "  --slide-trace    the search's key, each of its levels and its log lines on\n"
        "                   stderr\n"
        "  --slide-grid N   --optimized-paths on a grid of N cells, whether or not the\n"
        "                   board fits it (its answers are those of a restricted search)\n",
        stdout);
    return;
  }

  std::fputs(
      "\nstacking puzzles:\n"
      "  The start and goal stacks come from the file. A move is one disc going\n"
      "  from the top of one rod to the top of another. With Panex columns a\n"
      "  disc of size n sits at most n places below the top of its rod.\n"
      "  --high-memory\n"
      "          let the search hold up to half of this computer's memory in\n"
      "          stackings, instead of stopping at about 2 GB\n"
      "  --solver TYPE   (default: Stacking Solver)\n"
      "            \"Stacking Solver\"  fewest rod transfers (also: stacking)\n"
      "            \"Panex Solver\"     fewest rod transfers for Panex columns, built for\n"
      "                                large towers: searches from both ends, holds only the\n"
      "                                newest levels and uses every core (-t n to limit)\n"
      "                                (also: panex)\n"
      "  Panex Solver searches are saved when stopped (Ctrl-C), when they run out\n"
      "  of memory, and as they run (first after a minute, then less often as a\n"
      "  save takes longer); the same command carries a saved search on.\n"
      "  --restart       discard a saved search and start over\n"
      "  --panex-dir DIR keep saved searches in DIR (default: $SHAPELOGIC_PANEX_DIR, or\n"
      "                  the user's cache folder)\n"
      "  --panex-disk GB disk saved levels may take (default: $SHAPELOGIC_PANEX_DISK_GB,\n"
      "                  or half the free space, at most 200); less disk makes tracing\n"
      "                  the path back slower\n"
      "  With --save, -d searches the transfers as the GUI's Solve did (burrTxt2 had\n"
      "  no stacking solver); a saved search carries on unless --restart.\n"
      "\n  Switches for benchmarks and comparisons (the answers stay the same):\n"
      "  --no-tower-rule  search the classic tower too, instead of its recursion\n"
      "  --panex-log      each level of a Panex search on stderr\n",
      stdout);
}

std::optional<int> parseArgs(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; i++) {
    const std::string_view a = argv[i];
    const bool hasValue = i + 1 < argc;

    if (a == "--progress") {
      o.progress = true;
    } else if (a == "--json") {
      o.json = true;
      o.disassemble = true;
      o.quiet = true;
      o.reduce = true;
    } else if (a == "-h" || a == "--help") {
      HelpKind k = HelpKind::Any;
      if (hasValue) {
        const std::string t = squash(argv[i + 1]);
        if (t == "brick") {
          k = HelpKind::Brick;
        } else if (t == "sliding" || t == "slider") {
          k = HelpKind::Sliding;
        } else if (t == "stacking") {
          k = HelpKind::Stacking;
        }
      }
      usage(k);
      return kExitOk;
    } else if (a == "--version") {
      const std::string_view version = versionString();
      std::printf("shapelogic_cli %.*s\n", static_cast<int>(version.size()), version.data());
      return kExitOk;
    } else if (a == "--solver") {
      if (!hasValue) {
        usage();
        return kExitUsage;
      }
      o.solverName = argv[++i];
    } else if (a == "-t") {
      if (!hasValue) {
        std::fputs("-t requires a numeric argument\n", stdout);
        return kExitUsage;
      }
      if (!parseCount(argv[i + 1], &o.threads)) {
        std::fputs("-t requires a non-negative number\n", stdout);
        return kExitUsage;
      }
      i++;
    } else if (a == "-o") {
      if (!hasValue) {
        usage();
        return kExitUsage;
      }
      if (std::string_view(argv[i + 1]) == "all") {
        o.allProblems = true;
      } else if (!parseCount(argv[i + 1], &o.problem)) {
        std::fprintf(stderr, "shapelogic_cli: -o takes a problem number (from 0) or all, not '%s'\n",
                     argv[i + 1]);
        return kExitUsage;
      }
      i++;
    } else if (a == "-a") {
      if (!hasValue) {
        usage();
        return kExitUsage;
      }
      const std::string_view what = argv[i + 1];
      if (what == "s0") {
        o.ask = Ask::SolutionPieces;
      } else if (what == "s1") {
        o.ask = Ask::SolutionAssemblies;
      } else if (what == "c") {
        o.ask = Ask::Comment;
      } else {
        usage();
        return kExitUsage;
      }
      i++;
    } else if (a == "--save") {
      if (!hasValue) {
        std::fputs("shapelogic_cli: --save requires the file to write\n", stderr);
        return kExitUsage;
      }
      o.saveTo = argv[++i];
    } else if (a == "--merge" || a == "--out") {
      if (!hasValue) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a puzzle file\n", argv[i]);
        return kExitUsage;
      }
      (a == "--merge" ? o.mergeFrom : o.outFile) = argv[++i];
    } else if (a == "--swaps") {
      const std::string_view v = hasValue ? argv[i + 1] : "";
      if (v != "2" && v != "3") {
        std::fputs("shapelogic_cli: --swaps takes 2 or 3\n", stderr);
        return kExitUsage;
      }
      o.swapsLimit = v == "2" ? 2 : 3;
      i++;
    } else if (a == "--problem") {
      if (!hasValue || !parseCount(argv[i + 1], &o.problem)) {
        std::fputs("shapelogic_cli: --problem takes a problem number (from 0)\n", stderr);
        return kExitUsage;
      }
      o.problemGiven = true;
      i++;
    } else if (a == "--prefer") {
      const std::string_view v = hasValue ? argv[i + 1] : "";
      if (v != "a" && v != "b") {
        std::fputs("shapelogic_cli: --prefer takes a or b\n", stderr);
        return kExitUsage;
      }
      o.preferB = v == "b";
      i++;
    } else if (a == "--solutions") {
      const std::string_view v = hasValue ? argv[i + 1] : "";
      if (v != "union" && v != "a" && v != "b") {
        std::fputs("shapelogic_cli: --solutions takes union, a or b\n", stderr);
        return kExitUsage;
      }
      o.mergeSolutions = argv[++i];
    } else if (a == "--keep-unrecognized") {
      const std::string_view v = hasValue ? argv[i + 1] : "";
      if (v != "a" && v != "b" && v != "both" && v != "none") {
        std::fputs("shapelogic_cli: --keep-unrecognized takes a, b, both or none\n", stderr);
        return kExitUsage;
      }
      o.keepUnrecognizedA = v == "a" || v == "both";
      o.keepUnrecognizedB = v == "b" || v == "both";
      i++;
    } else if (a == "--show-unrecognized") {
      o.showUnrecognized = true;
    } else if (a == "--restart") {
      o.restart = true;
    } else if (a == "--count-only") {
      o.countOnly = true;
    } else if (a == "--keep-mirrors") {
      o.keepMirrors = true;
    } else if (a == "--keep-rotations") {
      o.keepRotations = true;
    } else if (a == "--drop-disassemblies") {
      o.dropDisassemblies = true;
    } else if (a == "--limit" || a == "--vector-memory" || a == "--split-tasks" ||
               a == "--split-depth") {
      unsigned int limit = 0;
      unsigned int* const value = a == "--limit"           ? &limit
                                  : a == "--vector-memory" ? &o.vectorMemoryMb
                                  : a == "--split-tasks"   ? &o.splitTasks
                                                           : &o.splitDepth;
      if (!hasValue || !parseCount(argv[i + 1], value)) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a non-negative number\n", argv[i]);
        return kExitUsage;
      }
      if (a == "--limit") {
        o.solutionLimit = limit;
      }
      i++;
    } else if (a == "--no-simd") {
      o.noSimd = true;
    } else if (a == "--no-row-check") {
      o.rowRotationCheck = false;
    } else if (a == "--hole-columns") {
      o.holeColumns = true;
    } else if (a == "--no-level-threads") {
      o.levelThreads = false;
    } else if (a == "--no-take-apart-pool") {
      o.takeApartPool = false;
    } else if (a == "--no-fast-analysis") {
      o.fastAnalysis = false;
    } else if (a == "--no-fast-rotations") {
      o.fastRotations = false;
    } else if (a == "--no-rotation-anchor") {
      o.rotationAnchor = false;
    } else if (a == "--derived-checks") {
      o.derivedChecks = true;
    } else if (a == "--original-drawings") {
      o.originalDrawings = true;
    } else if (a == "--nested-slides") {
      o.nestedSlides = true;
    } else if (a == "--partial-nested") {
      o.nestedSlides = true;
      o.partialNested = true;
    } else if (a == "--vertical-moves") {
      o.verticalMoves = true;
    } else if (a == "--any-orientation") {
      o.anyOrientation = true;
    } else if (a == "--mirrored-orientations") {
      o.anyOrientation = true;
      o.mirroredOrientations = true;
    } else if (a == "--high-memory") {
      o.highMemory = true;
    } else if (a == "--optimized-paths") {
      o.optimizedPaths = true;
    } else if (a == "--slide-legacy") {
      o.slideLegacy = true;
    } else if (a == "--slide-apart") {
      o.slideApart = true;
    } else if (a == "--slide-stops-apart") {
      o.slideStopsApart = true;
    } else if (a == "--slide-plain-keys") {
      o.slidePlainKeys = true;
    } else if (a == "--slide-packed-keys") {
      o.slidePackedKeys = true;
    } else if (a == "--flip") {
      const std::string_view how = hasValue ? std::string_view(argv[i + 1]) : std::string_view();
      if (how == "on") {
        o.flip = true;
      } else if (how == "off") {
        o.flip = false;
      } else {
        std::fprintf(stderr, "shapelogic_cli: %s requires on or off\n", argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-packing") {
      const std::string_view how = hasValue ? std::string_view(argv[i + 1]) : std::string_view();
      if (how == "auto") {
        o.slidePacking = sl::sliding::SlidePacking::Auto;
      } else if (how == "always") {
        o.slidePacking = sl::sliding::SlidePacking::Always;
      } else if (how == "never") {
        o.slidePacking = sl::sliding::SlidePacking::Never;
      } else {
        std::fprintf(stderr, "shapelogic_cli: %s requires auto, always or never\n", argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-key-bits") {
      unsigned int bits = 0;
      if (!hasValue || !parseCount(argv[i + 1], &bits) ||
          (bits != 64 && bits != 128 && bits != 192 && bits != 256 && bits != 512)) {
        std::fprintf(stderr, "shapelogic_cli: %s requires 64, 128, 192, 256 or 512\n", argv[i]);
        return kExitUsage;
      }
      o.slideKeyBits = bits;
      i++;
    } else if (a == "--slide-one-end") {
      o.slideOneEnd = true;
    } else if (a == "--slide-meeting-only") {
      o.slideMeetingOnly = true;
    } else if (a == "--slide-window-from-saved") {
      o.slideWindowFromSaved = true;
    } else if (a == "--slide-keep-saved") {
      o.slideKeepSaved = true;
    } else if (a == "--slide-free-disk") {
      o.slideFreeDisk = true;
    } else if (a == "--slide-relaxed-from-window") {
      o.slideRelaxedFromWindow = true;
    } else if (a == "--slide-drop-half-built") {
      o.slideDropHalfBuilt = true;
    } else if (a == "--slide-carry-check") {
      o.slideCarryCheck = true;
      o.disassemble = true;
    } else if (a == "--slide-ranked") {
      o.slideRanked = true;
    } else if (a == "--slide-relaxed") {
      o.slideRelaxed = true;
    } else if (a == "--slide-efficiency") {
      o.slideEfficiency = true;
    } else if (a == "--slide-compress") {
      unsigned int level = 0;
      if (!hasValue || !parseCount(argv[i + 1], &level) || level > 19) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number from 0 to 19\n", argv[i]);
        return kExitUsage;
      }
      o.slideCompress = static_cast<int>(level);
      i++;
    } else if (a == "--slide-grid") {
      unsigned int size = 0;
      if (!hasValue || !parseCount(argv[i + 1], &size) || size < 2 || size > 1024) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number from 2 to 1024\n", argv[i]);
        return kExitUsage;
      }
      o.slideGrid = static_cast<int>(size);
      i++;
    } else if (a == "--slide-trace") {
      o.slideTrace = true;
    } else if (a == "--slide-parts") {
      o.slidePartsAsked = true;
      if (!hasValue || !parseCount(argv[i + 1], &o.slideParts) ||
          o.slideParts > sl::sliding::kSlideMaxParts) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number from 0 to %u\n", argv[i],
                     sl::sliding::kSlideMaxParts);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-wall-extra") {
      if (!hasValue || !parseCount(argv[i + 1], &o.slideWallExtra) ||
          o.slideWallExtra > sl::sliding::kSlideMaxWallExtra) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number from 0 to %u\n", argv[i],
                     sl::sliding::kSlideMaxWallExtra);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-memory-mb") {
      if (!hasValue || !parseCount(argv[i + 1], &o.slideMemoryMb) || o.slideMemoryMb == 0 ||
          o.slideMemoryMb > 1000000) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number of MB from 1 to 1000000\n",
                     argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-disk-gb" || a == "--slide-min-free-gb" ||
               a == "--slide-offload-max-gb" || a == "--slide-offload-min-free-gb") {
      double* into = a == "--slide-disk-gb"            ? &o.slideDiskGB
                     : a == "--slide-min-free-gb"      ? &o.slideMinFreeGB
                     : a == "--slide-offload-max-gb"   ? &o.slideOffloadMaxGB
                                                       : &o.slideOffloadMinFreeGB;
      if (!hasValue || !parseNumber(argv[i + 1], 0, kMaxDiskBudgetGB, into)) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number of GB from 0 to 1000000\n",
                     argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-disk-percent" || a == "--slide-offload-max-percent") {
      double* into = a == "--slide-disk-percent" ? &o.slideDiskPercent : &o.slideOffloadMaxPercent;
      if (!hasValue || !parseNumber(argv[i + 1], 0, 100, into)) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a percent from 0 to 100\n", argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-offload-mbps" || a == "--slide-offload-read-mbps") {
      double* into = a == "--slide-offload-mbps" ? &o.slideOffloadMbps : &o.slideOffloadReadMbps;
      if (!hasValue || !parseNumber(argv[i + 1], 0, 1000000, into)) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number of MB/s from 0 to 1000000\n",
                     argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-offload-dir") {
      if (!hasValue || std::string_view(argv[i + 1]).empty()) {
        std::fputs("shapelogic_cli: --slide-offload-dir requires a folder\n", stderr);
        return kExitUsage;
      }
      o.slideOffloadDir = argv[++i];
    } else if (a == "--slide-offload-latency-ms") {
      if (!hasValue || !parseCount(argv[i + 1], &o.slideOffloadLatencyMs) ||
          o.slideOffloadLatencyMs > 10000) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a number of ms from 0 to 10000\n",
                     argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-offload-when-full") {
      o.slideOffloadWhenFull = true;
    } else if (a == "--slide-offload-same-disk") {
      o.slideOffloadSameDisk = true;
    } else if (a == "--slide-files") {
      o.slideFiles = true;
    } else if (a == "--slide-max-depth") {
      if (!hasValue || !parseCount(argv[i + 1], &o.slideMaxDepth)) {
        std::fprintf(stderr, "shapelogic_cli: %s requires a non-negative number\n", argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--slide-window") {
      if (!hasValue || !parseCount(argv[i + 1], &o.slideWindow) || o.slideWindow == 1 ||
          o.slideWindow > 1000) {
        std::fprintf(stderr, "shapelogic_cli: %s requires 0 or a number from 2 to 1000\n",
                     argv[i]);
        return kExitUsage;
      }
      i++;
    } else if (a == "--panex-dir") {
      if (!hasValue) {
        std::fputs("shapelogic_cli: --panex-dir requires a folder\n", stderr);
        return kExitUsage;
      }
      o.panexDir = argv[++i];
    } else if (a == "--panex-disk") {
      if (!hasValue) {
        std::fputs("shapelogic_cli: --panex-disk requires a number of GB\n", stderr);
        return kExitUsage;
      }
      // burrTxt read it with atof; a value that is no budget is refused
      o.panexDiskGB = std::strtod(argv[++i], nullptr);
      if (!gbToBytes(o.panexDiskGB)) {
        std::fputs("shapelogic_cli: --panex-disk requires a number of GB from 0 to 1000000\n",
                   stderr);
        return kExitUsage;
      }
    } else if (a == "--no-tower-rule") {
      o.noTowerRule = true;
    } else if (a == "--panex-log") {
      o.panexLog = true;
    } else if (a.size() > 1 && a[0] == '-' && a[1] == '-') {
      std::fprintf(stderr, "shapelogic_cli: unknown option %s\n", argv[i]);
      return kExitUsage;
    } else if (a.size() > 1 && a[0] == '-') {
      for (const char c : a.substr(1)) {
        switch (c) {
          case 'd':
            o.disassemble = true;
            break;
          case 'p':
            o.printDisassembly = true;
            break;
          case 's':
            o.printAssembly = true;
            break;
          case 'r':
            o.reduce = true;
            break;
          case 'R':
            o.rotations = true;
            o.disassemble = true;
            break;
          case 'C':
            o.strictColors = true;
            break;
          case 'n':
            o.newline = false;
            break;
          case 'x':
            o.assemble = false;
            break;
          case 'q':
            o.quiet = true;
            o.printDisassembly = false;
            o.printAssembly = false;
            break;
          case 'o':
          case 'a':
            std::fprintf(stderr, "shapelogic_cli: -%c cannot be clustered; give it as its own argument\n", c);
            return kExitUsage;
          default:
            std::fprintf(stderr, "shapelogic_cli: unknown option -%c\n", c);
            usage();
            return kExitUsage;
        }
      }
    } else if (o.file == nullptr) {
      o.file = argv[i];
    } else {
      std::fputs("shapelogic_cli: more than one file given\n", stderr);
      return kExitUsage;
    }
  }

  if (o.file == nullptr) {
    usage();
    return kExitNoFile;
  }

  if (o.swapsLimit != 0) {
    // its own options and --json, nothing of a solve or a merge
    for (int i = 1; i < argc; i++) {
      const std::string_view a = argv[i];
      if (a == "--swaps" || a == "--problem" || a == "--out") {
        i++;
      } else if (a.size() > 1 && a[0] == '-' && a != "--json") {
        std::fprintf(stderr,
                     "shapelogic_cli: --swaps takes only --problem, --out and --json, not %s\n",
                     argv[i]);
        return kExitUsage;
      }
    }
    return std::nullopt;
  }
  if (o.problemGiven) {
    std::fputs("shapelogic_cli: --problem goes with --swaps (a solve's problem is -o n)\n", stderr);
    return kExitUsage;
  }
  if (o.mergeFrom == nullptr) {
    for (int i = 1; i < argc; i++) {
      const std::string_view a = argv[i];
      if (a == "--out") {
        std::fputs("shapelogic_cli: --out goes with --merge or --swaps\n", stderr);
        return kExitUsage;
      }
      if (a == "--prefer" || a == "--solutions" || a == "--keep-unrecognized" ||
          a == "--show-unrecognized") {
        std::fprintf(stderr, "shapelogic_cli: %s goes with --merge\n", argv[i]);
        return kExitUsage;
      }
    }
  } else {
    // the merge's own options and --json, nothing of a solve
    for (int i = 1; i < argc; i++) {
      const std::string_view a = argv[i];
      if (a == "--merge" || a == "--out" || a == "--prefer" || a == "--solutions" ||
          a == "--keep-unrecognized") {
        i++;
      } else if (a.size() > 1 && a[0] == '-' && a != "--json" && a != "--show-unrecognized") {
        std::fprintf(stderr,
                     "shapelogic_cli: --merge takes only --out, --prefer, --solutions, "
                     "--keep-unrecognized, --show-unrecognized and --json, not %s\n",
                     argv[i]);
        return kExitUsage;
      }
    }
    return std::nullopt;
  }

  if (o.json && (o.ask != Ask::None || !o.assemble || o.allProblems || o.printDisassembly ||
                 o.printAssembly)) {
    std::fputs("shapelogic_cli: --json cannot be combined with -a, -x, -o all, -p, or -s\n", stderr);
    return kExitUsage;
  }
  if (o.saveTo != nullptr && (o.json || o.ask != Ask::None || !o.assemble ||
                              o.printDisassembly || o.printAssembly)) {
    std::fputs("shapelogic_cli: --save cannot be combined with --json, -a, -x, -p, or -s\n", stderr);
    return kExitUsage;
  }
  // --restart of a stacking puzzle goes without --save too: checked once
  // the puzzle's type is known
  if (o.saveTo == nullptr && (o.countOnly || o.keepMirrors || o.keepRotations ||
                              o.dropDisassemblies || o.solutionLimit.has_value())) {
    std::fputs(
        "shapelogic_cli: --restart, --limit, --count-only, --keep-mirrors, --keep-rotations and\n"
        "    --drop-disassemblies go with --save\n",
        stderr);
    return kExitUsage;
  }
  return std::nullopt;
}

}  // namespace sl::cli
