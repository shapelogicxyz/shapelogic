// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from src/lib/sliding.cpp: the slide search (legacySearch over text
// keys; the level search over the key sets of slidelevels.h is in
// slide_level_search.h, the board rules in slide_board.h, the position
// tables in slide_space.h, the sets and saved searches in slide_store.h),
// findSlidePath, slideRoute, applySlideRoutes and finalPlacementKey. The
// level search's streamed levels, its search from both ends, its thinned
// levels and its saved searches are new (see LevelSearch), and so are the
// path of a search with a window of levels, made of two halves (joinHalves),
// and the relaxed puzzle's path replayed on the board (replayPath).
#include "shapelogic/solve/sliding_search.h"

#include "shapelogic/base/int_cast.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/solve/disasm_to_moves.h"
#include "shapelogic/solve/slide_cells.h"
#include "shapelogic/solve/slide_level_search.h"
#include "shapelogic/solve/slide_replay.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <type_traits>

namespace sl::sliding {

using namespace detail;

namespace {

// The original slide search: an arrangement is a text key, and each move
// works out the free cells afresh. Kept for trays the position tables
// cannot pack into the widest key (eachKey), and for A/B runs
// (SlideSearch::legacy). It tells the copies of a piece apart.
void legacySearch(const Voxel& tray, const std::vector<Cell3List>& cells,
                  const std::vector<Cell3List>& outlines, bool nested, const SlideState& initial,
                  const GoalCheck& goals, const StopGrid& stops, SlideSearch& search,
                  std::vector<SlideState>& path) {
  const auto n = static_cast<unsigned int>(initial.places.size());

  std::queue<SlideState> q;
  // parent[key] = {the key it came from, the piece moved}; n for the root
  std::map<std::string, std::pair<std::string, unsigned int>> parent;

  const std::string startKey = stateKey(initial);

  // Each arrangement held costs a map node with two copies of its key, plus
  // its share of the queue; measured at about 115 + 2 bytes per key
  // character, so this leaves some room.
  const std::uint64_t stateBytes = 128 + 3 * std::uint64_t{startKey.size()};
  // a shared budget is read again as the search goes (another search
  // starting shrinks it)
  const bool shared = search.maxMemoryStates == 0 && search.memoryShare != nullptr;
  std::uint64_t memoryLimit =
      search.maxMemoryStates != 0
          ? search.maxMemoryStates
          : memoryStates(stateBytes, search.highMemory, search.memoryBytes, search.memoryShare);
  search.memoryStates = memoryLimit;
  q.push(initial);
  parent[startKey] = {"", n};

  std::uint64_t visited = 0;
  // what the progress has been told of visited
  std::uint64_t told = 0;
  std::string goalKey;
  bool found = false;

  while (!q.empty()) {
    if (parent.size() >= memoryLimit) {
      search.outcome = SlideOutcome::Memory;
      break;
    }
    if ((visited & 1023) == 0) {
      if (search.progress != nullptr) {
        search.progress->fetch_add(visited - told, std::memory_order_relaxed);
        told = visited;
      }
      if (search.stop.stopRequested()) {
        search.outcome = SlideOutcome::Stopped;
        break;
      }
      if (shared) {
        memoryLimit = memoryStates(stateBytes, false, 0, search.memoryShare);
        search.memoryStates = memoryLimit;
      }
    }
    const SlideState cur = q.front();
    q.pop();
    visited++;
    putSample(search.sample, cur);

    // One move is one piece going anywhere it can reach while the others
    // stay put, round corners included, so the search finds the fewest
    // moves. Counting single-cell steps or straight runs instead leaves
    // equally short paths that alternate pieces, or stop a piece at a
    // corner and come back to it after another piece has moved. With
    // nested slides a piece may also carry what is nested inside it.
    const std::string curKey = stateKey(cur);
    for (unsigned int pi = 0; pi < n && !found; pi++) {
      std::vector<std::vector<unsigned int>> moverSets{{pi}};
      if (nested) {
        // Partial nesting adds a larger group; it does not replace the
        // wholly nested one, or moves that leave a partly nested piece
        // behind would be lost.
        std::vector<unsigned int> group = nestedGroup(cells, outlines, cur, pi, false);
        const std::size_t whole = group.size();
        if (whole > 1) {
          moverSets.push_back(std::move(group));
        }
        if (search.partialNested) {
          std::vector<unsigned int> wider = nestedGroup(cells, outlines, cur, pi, true);
          if (wider.size() > whole) {
            moverSets.push_back(std::move(wider));
          }
        }
      }
      for (const std::vector<unsigned int>& movers : moverSets) {
        for (const SlideShift& shift :
             reachableShifts(tray, cells, cur, movers, search.verticalMoves)) {
          SlideState next = cur;
          bool rests = true;
          for (const unsigned int m : movers) {
            next.places[m].x += shift[0];
            next.places[m].y += shift[1];
            next.places[m].z += shift[2];
            rests = rests && stops.allows(m, next.places[m].x, next.places[m].y);
          }
          if (!rests) {
            continue;
          }
          std::string key = stateKey(next);
          if (parent.count(key) != 0) {
            continue;
          }
          parent[key] = {curKey, pi};
          if (goals.all(next)) {
            goalKey = key;
            found = true;
            q = {};
            break;
          }
          q.push(next);
        }
        if (found) {
          break;
        }
      }
    }
  }

  search.visited = visited;
  if (search.progress != nullptr) {
    search.progress->fetch_add(visited - told, std::memory_order_relaxed);
  }
  if (!found) {
    return;
  }

  // The path back from the goal. States keep each piece's placement so the
  // player can put them straight onto the board.
  std::string k = goalKey;
  for (;;) {
    SlideState st;
    st.places.resize(n);
    std::istringstream is(k);
    for (unsigned int i = 0; i < n; i++) {
      char colon = 0;
      char comma = 0;
      char bar = 0;
      int t = 0;
      int x = 0;
      int y = 0;
      int z = 0;
      if (i != 0) {
        is >> bar;
      }
      is >> t >> colon >> x >> comma >> y >> comma >> z;
      st.places[i].trans = static_cast<unsigned char>(t);
      st.places[i].x = x;
      st.places[i].y = y;
      st.places[i].z = z;
    }
    path.push_back(st);
    auto it = parent.find(k);
    if (it == parent.end() || it->second.second == n) {
      break;
    }
    k = it->second.first;
  }
  std::reverse(path.begin(), path.end());
}

// One table search findSlidePath tries: the tables' form but for packing
// and ranked keys (eachKey, slide_level_search.h, chooses them with the
// key), and whether only a saved search is carried on.
struct SlideAttempt {
  bool loose = false;
  bool plainKeys = false;
  bool savedOnly = false;
  bool bothEnds = false;

  [[nodiscard]] TableForm form(bool pack, bool ranked, bool relaxed) const {
    return TableForm{loose, plainKeys, pack, bothEnds, ranked, relaxed};
  }
};

// The table searches findSlidePath tries for one start, in order, until one
// searches (cleanup item 11.7). savedFromStartAlone probes the same list,
// so the advice Continue gives (sliding.resumeAdvice) follows any change of
// order. `resumeSaved`: a grid, `resume`, and saved searches of the problem
// in the work folder.
std::vector<SlideAttempt> slideAttempts(const SlideSearch& search, bool nested, bool resumeSaved) {
  std::vector<SlideAttempt> out;
  const bool grid = search.grid > 1;
  // Loose stops only with nested slides: one-way moves, which the loose
  // arrangements make more of, are looked for in the levels kept, and only
  // nested slides keep them.
  const bool wantLoose = nested && grid && !search.gridStopsApart;
  // A search saved for this start is carried on as it was begun: with
  // loose stops or with them apart, and with the keys it has (those saved
  // by an earlier build have a code for every position). Only a grid
  // gives the tables more than one form. (A search from both ends is one
  // with the stops apart.)
  if (resumeSaved) {
    for (const bool loose : {true, false}) {
      for (const bool plainKeys : {false, true}) {
        if ((wantLoose || !loose) && (plainKeys || !search.plainKeys)) {
          out.push_back({.loose = loose, .plainKeys = plainKeys, .savedOnly = true});
        }
      }
    }
  }
  // From both ends where the search can: the two ends hold the same
  // arrangements, so the stops are apart, and what that costs (up to
  // about three times the arrangements a level) is little beside the
  // levels the meeting saves.
  if (wantLoose && !search.oneEnd) {
    out.push_back({.plainKeys = search.plainKeys, .bothEnds = true});
  }
  // Loose stops in either key before stops apart: they may take a bit
  // more a piece than the narrow key has.
  if (wantLoose) {
    out.push_back({.loose = true, .plainKeys = search.plainKeys});
  }
  out.push_back({.plainKeys = search.plainKeys});
  return out;
}

// What a search of a problem from a start works on. Filled in place and
// never moved: the goals look at the pieces through `pieces`.
struct SlideSetup {
  SlideSetup() = default;
  SlideSetup(const SlideSetup&) = delete;
  SlideSetup& operator=(const SlideSetup&) = delete;

  // The pieces as placed at the start; owned here, seen through `pieces`.
  std::vector<std::unique_ptr<Voxel>> owned;
  std::vector<const Voxel*> pieces;
  SlideState initial;
  std::optional<GoalCheck> goals;
  std::vector<Cell3List> cells;
  std::vector<Cell3List> outlines;
  StopGrid stops;

  // The pieces, the start and the goals; false when the start does not
  // place every piece.
  bool place(const Puzzle& puzzle, const Problem& problem, const Assembly& start) {
    const unsigned int n = start.placementCount();
    if (n == 0) {
      return false;
    }
    owned.resize(n);
    pieces.assign(n, nullptr);
    initial.places.resize(n);
    unsigned int pc = 0;
    for (unsigned int part = 0; part < problem.getNumberOfParts(); part++) {
      for (unsigned int j = 0; j < problem.getPartMaximum(part); j++) {
        if (pc >= n || !start.isPlaced(pc)) {
          return false;
        }
        owned[pc] = problem.partShape(puzzle, part).clone();
        if (!owned[pc]->transform(start.getTransformation(pc))) {
          return false;
        }
        pieces[pc] = owned[pc].get();
        initial.places[pc].x = start.getX(pc);
        initial.places[pc].y = start.getY(pc);
        initial.places[pc].trans = start.getTransformation(pc);
        initial.places[pc].z = start.getZ(pc);
        pc++;
      }
    }
    goals.emplace(puzzle, problem, pieces);
    return true;
  }

  // The pieces' cells and outlines and the grid's stops (SlideSearch::grid;
  // none below 2), after place.
  void shapes(const Voxel& tray, bool nested, int gridSize) {
    // the grid's holes are the outlines' too
    const bool grid = gridSize > 1;
    const std::size_t n = pieces.size();
    cells.resize(n);
    outlines.resize(n);
    for (std::size_t i = 0; i < n; i++) {
      cells[i] = cellsOf(*pieces[i]);
      if (nested || grid) {
        outlines[i] = outlineOf(*pieces[i]);
      }
    }
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
    stops = grid ? stopGridFor(gridSize, cells, outlines, knownPlaces(tray, cells, initial, *goals))
                 : stopGridFor(0, cells, outlines, {});
  }
};

// The table searches of one board, in the order slideAttempts gives, until
// one searches: false when none does (the tables fit no key).
bool searchTables(const SlideBoard& board, SlideSearch& search, std::vector<SlideState>& path) {
  // a grid, `resume`, and saved searches of the problem in the work folder
  const bool resumeSaved = board.naming.grid > 1 && search.resume &&
                           !savedFolders(board.puzzle, board.problem, search.workDir).empty();
  for (const SlideAttempt& a : slideAttempts(search, board.naming.nested, resumeSaved)) {
    const Tabled done =
        eachKey(search, a.loose, search.ranked, triesRelaxed(search),
                [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool relaxed) {
                  return tableSearch<Key>(board, a.form(pack, ranked, relaxed), a.savedOnly,
                                          search, path);
                });
    if (done == Tabled::Searched) {
      return true;
    }
  }
  return false;
}

// What the search the attempts would begin for a board is saved as, with
// nothing saved to carry on (searchName).
SlideSearchName nameOf(const SlideBoard& board, const SlideSearch& search) {
  SlideSearchName out;
  for (const SlideAttempt& a : slideAttempts(search, board.naming.nested, false)) {
    const Tabled done =
        eachKey(search, a.loose, search.ranked, triesRelaxed(search),
                [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool relaxed) {
                  NamedSpace<Key> named;
                  if (const std::optional<Tabled> no =
                          nameSpace(board, a.form(pack, ranked, relaxed), named)) {
                    return *no;
                  }
                  out.folder = folderName(named.name);
                  out.keyWidth = static_cast<unsigned int>(8 * sizeof(Key));
                  out.packedKeys = named.space.packed;
                  out.rankedKeys = named.space.ranked;
                  out.relaxed = named.space.relaxed;
                  out.looseStops = named.space.loose;
                  return Tabled::Searched;
                });
    if (done == Tabled::Searched) {
      break;
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// The path of a search with a window of levels (SlideSettings::window).
//
// Such a search keeps no levels to trace a path back through: it ends with
// the arrangement x its two ends met at, a moves from the start and b from
// the goal (SlideOutcome::Met). The path is made of two halves, each a
// search of its own: from the start to x (a moves), and from x to the goal
// (b moves). A half is about half as deep as the whole, so its levels are
// far smaller: it is searched as a search without Efficiency mode's
// settings is (HalfMode::Full: the board's own puzzle, keys as they come,
// every level kept), with its path. Should even that outgrow the disk or
// the memory it may fill, the half is searched with a window of levels in
// its turn, and split again (HalfMode::Windowed).
//
//  - Both halves have the whole's pieces, stops and options, so their moves
//    are the whole's. x is a moves from the start and b from the goal and
//    no nearer (the two add up to the fewest moves, and neither half can be
//    shorter than its end's depth without the whole being), so the halves
//    come to a and b moves.
//  - Where the whole was the relaxed puzzle's (SlideMeeting::relaxed), a and
//    b are that puzzle's, and x is a relaxed arrangement, told with each
//    small piece alone in a cell at the first of its stops there. The halves
//    searched on the board are the fewest moves of the board from the start
//    to that very arrangement and from it to the goal: no fewer than a and b
//    (each move of the board is one of the relaxed puzzle), maybe more, and
//    the path they make is the shortest through x, not always the board's
//    shortest. Where it has more than a + b moves the relaxed puzzle's own
//    halves are searched as well (HalfMode::Relaxed), their path replayed
//    on the board (replayRelaxed), and the shorter of the two paths is the
//    one given. The relaxed puzzle's a + b is never more than the board's
//    fewest moves, so a path of a + b moves has the fewest, and one of more
//    has at most that many more (SlideSearch::relaxedMoves, addedMoves).
//  - The first half's goal is x as the search keeps it: the pieces the
//    search does not tell apart may take one another's places there
//    (SlideMeeting::alike, GoalCheck::endingAt).
//  - A path tells the copies of a piece apart (chainToPath follows each one,
//    decision 0037). The second half begins with them where the meeting
//    names them, which need not be where the first half left them: its
//    states are told again, every copy as the first half left it.
//  - Saved: the meeting is the state of the search's own folder
//    (LevelSearch::saveMeeting), and the paths made join it there as they
//    are made (the first half on the board; of a relaxed meeting the path on
//    the board, then the relaxed puzzle's first half). Each half's search is
//    saved in a folder of its own, as
//    any search is. So a search stopped in a half is carried on in that
//    half; the folders go when the path is whole. A half that outgrew its
//    room with every level kept and went on with a window of levels is
//    marked so in the meeting's folder (halfMark), for a search carried on
//    to search it so at once. A meeting that could not be written leaves
//    the search's folder as its last save while it ran has it
//    (SlideMeeting::lastSave): a search carried on meets again.

// How many times over a search may be split: a half searched with a window
// of levels in its turn, and its halves again. Every split leaves each half
// fewer moves than the whole, so this is more than any search comes to.
constexpr unsigned int kMaxSplits = 12;

bool searchSplit(const SlideBoard& board, SlideSearch& search, unsigned int splits,
                 std::vector<SlideState>& path);

// How the search of a half of a split search is set (halfSearch).
enum class HalfMode : std::uint8_t {
  // The board's own puzzle as a search without Efficiency mode's settings
  // runs it: every level kept, no ranked keys, not the relaxed puzzle, each
  // level made at once where the whole's were made as the disk needs.
  Full,
  // A Full half that outgrew the disk or the memory it may fill: the board's
  // own puzzle still, with the whole's window, ranked keys and parts, which
  // make it fit and leave its moves as they are (not the relaxed puzzle,
  // whose moves are others), and split again.
  Windowed,
  // A half of a relaxed meeting searched in the relaxed puzzle: the whole's
  // settings, every level kept.
  Relaxed,
};

// The settings of the search of one half of `whole`'s (HalfMode); from both
// ends from its first level, as the whole went (half as deep at each end,
// so far smaller levels); as deep as it takes (the whole's depth limit is
// the whole's); the depth the whole tells stays the whole's; its levels
// traced as the half's.
SlideSearch halfSearch(const SlideSearch& whole, HalfMode mode, const std::string& which) {
  SlideSearch half = whole;
  half.window = mode == HalfMode::Windowed ? whole.window : 0;
  if (mode != HalfMode::Relaxed) {
    half.relaxed = false;
  }
  if (mode == HalfMode::Full) {
    half.ranked = false;
    // (a number asked for is kept: the levels are the same in any)
    if (half.parts == 0) {
      half.parts = 1;
    }
  }
  half.meetingOnly = false;
  // (a half has its own start or goal: no saved search of the whole's is its)
  half.windowFromSaved = false;
  half.meetFrom = kNestedMeetFrom;
  half.maxDepth = 0;
  half.onDepth = nullptr;
  half.depthProgress = nullptr;
  // the whole's halves are told, not a half's
  half.halves = nullptr;
  if (whole.onLevel) {
    half.onLevel = [trace = whole.onLevel, prefix = which + ": "](const std::string& line) {
      trace(prefix + line);
    };
  }
  half.outcome = SlideOutcome::NoPath;
  half.visited = 0;
  half.relaxedSearch = false;
  half.relaxedMoves = 0;
  half.addedMoves = 0;
  half.depth = 0;
  half.diskBytes = 0;
  half.resumed = false;
  half.saved = false;
  half.savedUnread = false;
  half.diskHeldToFree = false;
  half.diskStop.reset();
  half.meeting.reset();
  half.convertedFrom.clear();
  half.fromSavedRefused = false;
  half.error.clear();
  return half;
}

// A line for the application's log (SlideSearch::onLog).
void tellLog(const SlideSearch& search, LogLevel level, const std::string& text) {
  if (search.onLog) {
    search.onLog(level, text);
  }
}

// One half of a search that was split where its two ends met (joinHalves):
// a path of the fewest moves from `initial` to `goals` (`moves` of them, or
// of a relaxed meeting searched on the board at least so many), with the
// pieces, stops and options of `whole`, into `out`. `which` names the half
// for the log and the trace. False when it was not made: `search` then has
// the outcome of the half's search (stopped, out of disk or of memory) and
// what it tells of it.
//
// `relaxed` (HalfMode::Relaxed): searched in the relaxed puzzle, every level
// kept, and nothing more; what such a search saved goes when it outgrew its
// room (the path on the board is kept then: joinHalves). Else on the board
// (HalfMode::Full); when that outgrows the disk or the memory it may fill
// and `splits` is not used up, with a window of levels (HalfMode::Windowed),
// split in its turn (searchSplit, which comes back here for its halves: at
// most kMaxSplits deep). `mark` (halfMark; empty for none) is then written,
// before what the search with every level kept saved is deleted: the search
// with a window has saved nothing yet, and a run that ends there without a
// save (the program killed) would otherwise leave the next one to search
// the half with every level kept all over again, up to the same end.
bool searchHalf(const SlideBoard& whole, const SlideState& initial, const GoalCheck& goals,
                unsigned int moves, const std::string& which, const std::filesystem::path& mark,
                SlideSearch& search, unsigned int splits, bool relaxed,
                std::vector<SlideState>& out) {
  out.clear();
  // (a half of the board's own puzzle at a relaxed meeting may need moves
  // where the relaxed puzzle's has none: its arrangement is the board's)
  if (goals.all(initial) || (moves == 0 && relaxed)) {
    out.push_back(initial);
    return true;
  }
  // the half's name: the whole's options but those its mode sets, its own
  // start and goal, and that it is a half (SlideBoard::part)
  const auto namingOf = [&](const SlideSearch& half) {
    SlideNaming naming = whole.naming;
    const SlideNaming own = slideNaming(half, half.grid);
    naming.window = own.window;
    naming.ranked = own.ranked;
    naming.relaxed = own.relaxed;
    return naming;
  };
  const auto boardOf = [&](const SlideNaming& naming) {
    return SlideBoard{whole.puzzle,   whole.problem, whole.tray, whole.cells, whole.outlines,
                      naming,         initial,       goals,      whole.stops, true};
  };
  const auto saved = [&](const SlideSearch& half) {
    if (half.workDir.empty()) {
      return std::filesystem::path();
    }
    const SlideNaming naming = namingOf(half);
    const std::string folder = nameOf(boardOf(naming), half).folder;
    return folder.empty() ? std::filesystem::path() : std::filesystem::path(half.workDir) / folder;
  };
  const auto run = [&](HalfMode mode) {
    SlideSearch half = halfSearch(search, mode, which);
    if (search.halves != nullptr) {
      half.onDepth = [told = search.halves](std::uint64_t depth) {
        told->depth.store(depth, std::memory_order_relaxed);
      };
    }
    const bool windowed = mode == HalfMode::Windowed;
    if (search.onHalf) {
      search.onHalf(half, windowed);
    }
    const SlideNaming naming = namingOf(half);
    const bool searched = searchSplit(boardOf(naming), half, windowed ? splits - 1 : 0, out);
    // the whole's tables fit a key, and these are the same tables
    SL_ASSERT(searched);
    search.visited += half.visited;
    search.diskBytes = std::max(search.diskBytes, half.diskBytes);
    return half;
  };

  // A half that went on with a window of levels in an earlier run is
  // carried on so: its search with every level kept had outgrown its room.
  // Its saved search says so, or the mark, where that run saved none.
  bool windowed = false;
  if (!relaxed && splits > 0 && search.resume) {
    std::error_code ec;
    const std::filesystem::path place = saved(halfSearch(search, HalfMode::Windowed, which));
    windowed = (!place.empty() && std::filesystem::is_directory(place, ec)) ||
               (!mark.empty() && std::filesystem::exists(mark, ec));
  }
  SlideSearch half =
      run(relaxed ? HalfMode::Relaxed : windowed ? HalfMode::Windowed : HalfMode::Full);
  const bool outgrown = (half.outcome == SlideOutcome::Disk && !half.savedUnread) ||
                        half.outcome == SlideOutcome::Memory;
  if (out.empty() && !relaxed && !windowed && splits > 0 && outgrown) {
    tellLog(search, LogLevel::Info,
            "The search of the path's " + which + " ran out of the " +
                (half.outcome == SlideOutcome::Disk ? "disk" : "memory") +
                " it may fill with every level kept: it is searched again with a window of "
                "levels, and its path made of two halves in its turn.");
    // marked first (a mark that cannot be written costs only that a run
    // carried on tries every level kept again); then what it saved as it
    // stopped goes, of no use to the search that follows
    if (!mark.empty()) {
      const std::ofstream marked(mark, std::ios::binary);
    }
    if (const std::filesystem::path place = saved(half); !place.empty()) {
      removeSearchFolder(place);
    }
    half = run(HalfMode::Windowed);
  } else if (out.empty() && relaxed && outgrown) {
    // not searched again: what it saved is of no use
    if (const std::filesystem::path place = saved(half); !place.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(place, ec);
    }
  }
  if (out.empty()) {
    // the arrangement the ends met at is reached from both of them
    SL_ASSERT(half.outcome != SlideOutcome::NoPath && half.outcome != SlideOutcome::Found);
    search.outcome = half.outcome;
    search.error = half.error;
    search.saved = half.saved;
    search.savedUnread = half.savedUnread;
    search.diskHeldToFree = half.diskHeldToFree;
    search.diskStop = half.diskStop;
    search.memoryStates = half.memoryStates;
    return false;
  }
  // (as many moves as the meeting says: joinHalves checks)
  return true;
}

// For each piece of the arrangement `at`, the piece that `left` has at its
// place: itself, or one of the pieces kept as one with it (`alike`,
// SlideMeeting::alike). Nothing when `left` is not `at` give or take which
// copy of a piece sits where.
std::optional<std::vector<std::size_t>> sameBut(const SlideState& at, const SlideState& left,
                                                const std::vector<unsigned int>& alike) {
  const std::size_t n = at.places.size();
  if (left.places.size() != n || alike.size() != n) {
    return std::nullopt;
  }
  std::vector<std::size_t> as(n, n);
  for (std::size_t i = 0; i < n; i++) {
    const Place& from = at.places[i];
    for (std::size_t j = 0; j < n; j++) {
      const Place& to = left.places[j];
      if (alike[j] == alike[i] && to.x == from.x && to.y == from.y && to.z == from.z) {
        as[i] = j;
        break;
      }
    }
    if (as[i] == n) {
      return std::nullopt;
    }
  }
  return as;
}

// The path of a search of the relaxed puzzle (SlideSearch::relaxedSearch),
// `path`, made by the search of `board`, replayed on the board as a path of
// the board's own moves (replayRelaxed, in the narrowest key the board's
// arrangements fit with every stop told apart), with the moves it added.
RelaxedReplay replayed(const SlideBoard& board, const SlideSearch& search,
                       const std::vector<SlideState>& path) {
  // the relaxed puzzle's tables, which tell a relaxed arrangement (the
  // search's own: it was searched in them)
  NamedSpace<std::uint64_t> relaxed;
  const bool made =
      !nameSpace(board, TableForm{.plainKeys = search.plainKeys, .ranked = true, .relaxed = true},
                 relaxed)
           .has_value();
  SL_ASSERT(made && relaxed.space.relaxed);
  RelaxedReplay replay;
  const Tabled done =
      eachKey(search, false, true, false,
              [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool) {
                return replayRelaxed<Key>(
                    board, TableForm{.plainKeys = search.plainKeys, .pack = pack, .ranked = ranked},
                    relaxed.space, path, replay);
              });
  // (the relaxed puzzle's tables fit a key, and these are the same tables
  // with every stop told apart: a ranked key, or one with a code a piece)
  SL_ASSERT(done == Tabled::Searched);
  return replay;
}

// The path of a search of the relaxed puzzle that kept its levels, replayed
// on the board (above), with the relaxed moves and those the replay added
// in `search`.
void replayPath(const SlideBoard& board, SlideSearch& search, std::vector<SlideState>& path) {
  RelaxedReplay replay = replayed(board, search, path);
  search.relaxedMoves = static_cast<unsigned int>(path.size() - 1);
  search.addedMoves = replay.added;
  path = std::move(replay.path);
  tellLog(search, LogLevel::Info,
          "The relaxed puzzle's path of " + std::to_string(search.relaxedMoves) +
              " moves is replayed on the board: " +
              (search.addedMoves == 0
                   ? std::string("no move added, so it is a path with the fewest moves.")
                   : std::to_string(search.addedMoves) +
                         (search.addedMoves == 1 ? " move" : " moves") +
                         " added, where a small piece left at one stop of a cell is needed at "
                         "another: " +
                         std::to_string(path.size() - 1) + " moves, at most " +
                         std::to_string(search.addedMoves) + " more than the fewest."));
}

// The path of a search whose two ends met at `met` (a copy of
// search.meeting), made of its two halves and joined where they met;
// `board` is what the search worked on. Empty when a half was not searched
// to its end: search.outcome then says why, as it does of any search. Of a
// relaxed meeting, the shorter of the path the halves searched on the board
// make and, where that has more moves than the relaxed puzzle's, the
// relaxed puzzle's halves replayed on the board, with the relaxed moves and
// how many more the path has in `search` (see above).
void joinHalves(const SlideBoard& board, SlideSearch& search, const SlideMeeting& met,
                unsigned int splits, std::vector<SlideState>& path) {
  path.clear();
  const std::size_t n = board.initial.places.size();
  SL_ASSERT(met.alike.size() == n);
  const bool relaxed = met.relaxed;
  const unsigned int fewest = met.fromStart + met.fromGoal;

  // the arrangement the ends met at, and where each piece may end to make
  // it: its own place there and those of the pieces kept as one with it
  SlideState at = board.initial;
  for (std::size_t i = 0; i < n; i++) {
    const auto piece = static_cast<unsigned int>(i);
    at.places[i].x = met.board.getX(piece);
    at.places[i].y = met.board.getY(piece);
    at.places[i].z = met.board.getZ(piece);
  }
  std::vector<std::vector<Place>> ends(n);
  for (std::size_t i = 0; i < n; i++) {
    for (std::size_t j = 0; j < n; j++) {
      if (met.alike[j] == met.alike[i]) {
        ends[i].push_back(at.places[j]);
      }
    }
  }
  const GoalCheck atMeeting = board.goals.endingAt(std::move(ends));
  // which half is made, for the progress, until the path is whole or a half
  // is cut short
  struct Told {
    SlideHalfProgress* halves;
    explicit Told(SlideHalfProgress* h) : halves(h) {}
    Told(const Told&) = delete;
    Told& operator=(const Told&) = delete;
    ~Told() {
      if (halves != nullptr) {
        halves->end();
      }
    }
  };
  const Told halvesTold(search.halves);
  const auto begin = [&](unsigned int which, unsigned int moves) {
    if (search.halves != nullptr) {
      search.halves->begin(which, moves);
    }
  };
  // a half without a move leaves the other the whole search: a window of
  // levels would only meet where this one did
  const unsigned int deeper = met.fromStart == 0 || met.fromGoal == 0 ? 0 : splits;
  const std::string a = std::to_string(met.fromStart);
  const std::string b = std::to_string(met.fromGoal);
  tellLog(search, LogLevel::Info,
          relaxed ? "The path is made of two halves searched on the board itself, not in the "
                    "relaxed puzzle: from the start to the arrangement the two ends met at (" +
                        a + " moves in the relaxed puzzle, as many or more on the board), and "
                        "from it to the goal (" +
                        b + " in the relaxed puzzle)."
                  : "The path is made of two halves: " + a +
                        " moves from the start to the arrangement the two ends met at, and " + b +
                        " moves from it to the goal.");

  // The search's own folder: with the meeting, or, where that could not be
  // written, with the search as it was last saved while it ran.
  const std::string& folder = met.saved.empty() ? met.lastSave : met.saved;
  // The marks that a half went on with a window of levels (searchHalf), in
  // the meeting's folder: they go with it.
  const auto halfMark = [&](const char* name) {
    return met.saved.empty() ? std::filesystem::path()
                             : std::filesystem::path(met.saved) / (name + std::string(kHalfMark));
  };

  // A half was not searched to its end: its search is saved in a folder of
  // its own where it could be, and the meeting (or the search's last save)
  // stays in this search's. An abort throws the search away, the meeting
  // with it.
  const auto cut = [&]() {
    if (folder.empty()) {
      return;
    }
    if (search.outcome == SlideOutcome::Stopped && search.stop.kind() == StopKind::Abort) {
      removeSearchFolder(folder);
    } else {
      search.saved = true;
    }
  };

  // A half has as many moves as its end of the search was deep: no nearer
  // (see above), and no farther (the meeting is in that level); searched on
  // the board at a relaxed meeting (`onBoard`), no fewer. So it is of a
  // meeting this run found, always; one read back from a saved search is
  // taken up only as what that search must have written, but resume can
  // check its depths only so far without a search, and a damaged file may
  // still name wrong ones. That saved search is then not carried on: it is
  // kept as it is, as one that cannot be read is (decision 0041).
  const auto asMet = [&](const std::vector<SlideState>& half, bool firstHalf, bool onBoard) {
    const std::size_t moves = firstHalf ? met.fromStart : met.fromGoal;
    if (half.size() == moves + 1 || (relaxed && onBoard && half.size() > moves + 1)) {
      return true;
    }
    SL_ASSERT(search.resumed && !folder.empty());
    search.outcome = SlideOutcome::Disk;
    search.savedUnread = true;
    search.saved = false;
    search.error = "The saved search in " + folder + " could not be carried on: its two ends met " +
                   std::to_string(moves) + " moves from the " + (firstHalf ? "start" : "goal") +
                   ", as its state says, and the " + (firstHalf ? "first" : "second") +
                   " half of the path has " + std::to_string(half.size() - 1) +
                   ". It is kept as it is.";
    tellLog(search, LogLevel::Error, search.error);
    return false;
  };

  // A path read back from the meeting's state is taken only as what it must
  // be: as many states of as many pieces, from `from` to `to` (which copy of
  // a piece sits where aside, at the meeting), of `moves` moves, or of at
  // least so many (`atLeast`: searched on the board at a relaxed meeting).
  const std::vector<unsigned int> each = [&] {
    std::vector<unsigned int> own(n);
    for (std::size_t i = 0; i < n; i++) {
      own[i] = static_cast<unsigned int>(i);
    }
    return own;
  }();
  const auto made = [&](const std::vector<SlideState>& half, const SlideState& from,
                        const std::optional<SlideState>& to, std::size_t moves, bool atLeast) {
    return !half.empty() && (atLeast ? half.size() >= moves + 1 : half.size() == moves + 1) &&
           std::ranges::all_of(half,
                               [&](const SlideState& st) { return st.places.size() == n; }) &&
           sameBut(from, half.front(), each).has_value() &&
           (to ? sameBut(*to, half.back(), met.alike).has_value() : board.goals.all(half.back()));
  };

  // Two halves joined at the meeting. The second begins with the copies of
  // a piece where the meeting names them (its first state is `at`); the
  // first left each at one of those places, not always the same one: every
  // state of the second is told with the copy the first left there. Nothing
  // when the first does not end at the meeting.
  const auto joined = [&](std::vector<SlideState> first, const std::vector<SlideState>& second)
      -> std::optional<std::vector<SlideState>> {
    const std::optional<std::vector<std::size_t>> as = sameBut(at, first.back(), met.alike);
    if (!as) {
      return std::nullopt;
    }
    for (std::size_t k = 1; k < second.size(); k++) {
      SlideState st = first.back();
      for (std::size_t i = 0; i < n; i++) {
        const Place& p = second[k].places[i];
        Place& told = st.places[(*as)[i]];
        told.x = p.x;
        told.y = p.y;
        told.z = p.z;
      }
      first.push_back(std::move(st));
    }
    return first;
  };

  // What of the path an earlier run made, kept in the meeting's state; what
  // this run makes joins it there, with what was visited so far, so that a
  // run carried on counts as this one.
  SavedSearch state;
  const bool kept = !met.saved.empty() && readState(met.saved, state, true) && state.met;
  const auto keep = [&](const char* what) {
    if (!kept) {
      return;
    }
    state.visited = search.visited;
    if (!writeState(met.saved, state)) {
      tellLog(search, LogLevel::Warning,
              std::string("The ") + what + " could not be saved in " + met.saved +
                  ": a search carried on after a stop makes it again.");
    }
  };

  // The path of the halves searched on the board itself.
  std::vector<SlideState> onBoard;
  if (kept && relaxed && made(state.boardPath, board.initial, std::nullopt, fewest, true)) {
    onBoard = std::move(state.boardPath);
    tellLog(search, LogLevel::Info,
            "The path searched on the board was made by an earlier run: the search goes on with "
            "the relaxed puzzle's halves.");
  } else {
    // The first half: made by an earlier run, or searched now and kept.
    std::vector<SlideState> first;
    if (kept && made(state.firstHalf, board.initial, at, met.fromStart, relaxed)) {
      first = std::move(state.firstHalf);
      tellLog(search, LogLevel::Info,
              "The first half of the path was made by an earlier run: the search goes on with "
              "the second.");
    } else {
      // (searched on the board at a relaxed meeting, its moves are not known yet)
      begin(1, relaxed ? 0 : met.fromStart);
      if (!searchHalf(board, board.initial, atMeeting, met.fromStart, "first half",
                      halfMark("first-half"), search, deeper, false, first)) {
        cut();
        return;
      }
      if (!asMet(first, true, true)) {
        return;
      }
      state.firstHalf = first;
      keep("first half of the path");
    }
    std::vector<SlideState> second;
    begin(2, relaxed ? 0 : met.fromGoal);
    if (!searchHalf(board, at, board.goals, met.fromGoal, "second half", halfMark("second-half"),
                    search, deeper, false, second)) {
      cut();
      return;
    }
    if (!asMet(second, false, true)) {
      return;
    }
    std::optional<std::vector<SlideState>> both = joined(std::move(first), second);
    // the first half ends at the arrangement the second begins with
    SL_ASSERT(both.has_value());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): asserted just above
    onBoard = std::move(*both);
  }

  if (!relaxed) {
    SL_ASSERT(onBoard.size() == std::size_t{fewest} + 1);
  } else if (onBoard.size() > std::size_t{fewest} + 1) {
    // More moves than the relaxed puzzle's: the path need not be the
    // board's shortest (the meeting may lie off every shortest path of the
    // board). The relaxed puzzle's own halves, replayed on the board, may
    // come to fewer: searched too (each with every level kept and no more;
    // one that outgrows its room leaves the path on the board as it is).
    state.boardPath = onBoard;
    keep("path searched on the board");
    tellLog(search, LogLevel::Info,
            "The path searched on the board has " + std::to_string(onBoard.size() - 1) +
                " moves, more than the relaxed puzzle's " + std::to_string(fewest) +
                ": the relaxed puzzle's halves are searched as well, and their path replayed "
                "on the board; the shorter path is kept.");
    // false when the relaxed puzzle's half was not made: cut short (the
    // search ends so) or out of room (the path on the board is kept)
    bool fits = true;
    const auto relaxedHalf = [&](bool firstHalf, std::vector<SlideState>& out) {
      const unsigned int moves = firstHalf ? met.fromStart : met.fromGoal;
      begin(firstHalf ? 1 : 2, moves);
      if (searchHalf(board, firstHalf ? board.initial : at, firstHalf ? atMeeting : board.goals,
                     moves,
                     firstHalf ? "first half in the relaxed puzzle"
                               : "second half in the relaxed puzzle",
                     {}, search, 0, true, out)) {
        return asMet(out, firstHalf, false);
      }
      if (search.outcome == SlideOutcome::Stopped || search.savedUnread) {
        cut();
        return false;
      }
      tellLog(search, LogLevel::Info,
              std::string("The search of the relaxed puzzle's ") +
                  (firstHalf ? "first" : "second") + " half ran out of the " +
                  (search.outcome == SlideOutcome::Disk ? "disk" : "memory") +
                  " it may fill: the path searched on the board is kept.");
      search.outcome = SlideOutcome::Found;
      search.error.clear();
      search.saved = false;
      search.diskHeldToFree = false;
      fits = false;
      return false;
    };
    std::vector<SlideState> first;
    if (kept && made(state.relaxedFirstHalf, board.initial, at, met.fromStart, false)) {
      first = std::move(state.relaxedFirstHalf);
    } else if (relaxedHalf(true, first)) {
      state.relaxedFirstHalf = first;
      keep("relaxed puzzle's first half of the path");
    } else if (fits) {
      return;
    }
    std::vector<SlideState> second;
    const bool madeSecond = fits && relaxedHalf(false, second);
    if (fits && !madeSecond) {
      return;
    }
    // (a relaxed puzzle's half without a move is the start as it is, which
    // need not be the meeting told with its small pieces at their first
    // stops: no path of the relaxed puzzle is joined then)
    const std::optional<std::vector<SlideState>> both =
        fits ? joined(std::move(first), second) : std::nullopt;
    if (both) {
      RelaxedReplay replay = replayed(board, search, *both);
      tellLog(search, LogLevel::Info,
              "The relaxed puzzle's path of " + std::to_string(fewest) +
                  " moves is replayed on the board: " + std::to_string(replay.path.size() - 1) +
                  " moves, against " + std::to_string(onBoard.size() - 1) +
                  " searched on the board through the arrangement the ends met at.");
      if (replay.path.size() < onBoard.size()) {
        onBoard = std::move(replay.path);
      }
    }
  }
  path = std::move(onBoard);
  if (relaxed) {
    search.relaxedMoves = fewest;
    search.addedMoves = static_cast<unsigned int>(path.size() - 1 - fewest);
  }
  search.outcome = SlideOutcome::Found;
  search.saved = false;
  search.error.clear();
  if (!folder.empty()) {
    // the path is whole: the search's folder goes, as a search's does (the
    // meeting, or the last save of a search whose meeting was not written)
    removeSearchFolder(folder);
    if (search.meeting) {
      search.meeting->saved.clear();
      search.meeting->lastSave.clear();
    }
  }
  tellLog(search, LogLevel::Info,
          "The two halves of the path are joined: " + std::to_string(path.size() - 1) +
              " moves from the start to the goal." +
              (!relaxed ? std::string()
               : search.addedMoves == 0
                   ? " As many as the relaxed puzzle's, which no path of the board has fewer "
                     "than: a path with the fewest moves."
                   : " The relaxed puzzle's goal is " + std::to_string(fewest) +
                         " moves from its start, and no path of the board has fewer: at most " +
                         std::to_string(search.addedMoves) + " more than the fewest."));
}

// The search of one board: its table searches and, where one with a window
// of levels ended with its two ends met, the path made of its two halves
// (`splits`: how many times over a half may be split in its turn). False
// when the tables fit no key and nothing was searched.
bool searchSplit(const SlideBoard& board, SlideSearch& search, unsigned int splits,
                 std::vector<SlideState>& path) {
  if (!searchTables(board, search, path)) {
    return false;
  }
  if (search.outcome == SlideOutcome::Met && search.meeting && !search.meetingOnly) {
    // (a copy: the halves' outcomes are told in `search` as they go)
    const SlideMeeting met = *search.meeting;
    joinHalves(board, search, met, splits, path);
  }
  return true;
}
}  // namespace

std::int64_t slideClockMs() {
  const std::int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now().time_since_epoch())
                              .count();
  return ms == 0 ? 1 : ms;
}

void SlidePhaseProgress::begin(SlidePhase p, std::uint64_t ofTotal) {
  done.store(0, std::memory_order_relaxed);
  total.store(ofTotal, std::memory_order_relaxed);
  since.store(slideClockMs(), std::memory_order_relaxed);
  phase.store(p, std::memory_order_release);
}

void SlidePhaseProgress::end() {
  phase.store(SlidePhase::None, std::memory_order_release);
  since.store(0, std::memory_order_relaxed);
  done.store(0, std::memory_order_relaxed);
  total.store(0, std::memory_order_relaxed);
}

void SlideHalfProgress::begin(unsigned int which, unsigned int ofMoves) {
  moves.store(ofMoves, std::memory_order_relaxed);
  depth.store(0, std::memory_order_relaxed);
  since.store(slideClockMs(), std::memory_order_relaxed);
  half.store(which, std::memory_order_release);
}

void SlideHalfProgress::end() {
  half.store(0, std::memory_order_release);
  since.store(0, std::memory_order_relaxed);
  moves.store(0, std::memory_order_relaxed);
  depth.store(0, std::memory_order_relaxed);
}

std::vector<std::string> savedFolders(const Puzzle& puzzle, const Problem& problem,
                                      const std::string& workDir) {
  std::vector<std::string> out;
  if (workDir.empty() || !problem.resultValid()) {
    return out;
  }
  const std::uint64_t key = problemKeyOf(puzzle, problem);
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(workDir, ec)) {
    if (!e.is_directory(ec) || !e.path().filename().string().starts_with("slide-")) {
      continue;
    }
    SavedSearch st;
    if (readState(e.path(), st, false) && st.problemKey == key) {
      out.push_back(e.path().string());
    }
  }
  std::ranges::sort(out);
  return out;
}

bool pausedWithNothingSaved(const Puzzle& puzzle, const Problem& problem,
                            const std::string& workDir) {
  return problem.getSolveState() == ProblemState::Solving && !problem.getPending().empty() &&
         problem.getNumAssemblies() == 0 && problem.getNumSolutions() == 0 &&
         savedFolders(puzzle, problem, workDir).empty();
}

std::string solveLockPath(const Puzzle& puzzle, const Problem& problem,
                          const std::string& workDir) {
  if (workDir.empty() || !problem.resultValid()) {
    return "";
  }
  char name[40];
  std::snprintf(name, sizeof(name), "solve-%016llx.lock",
                static_cast<unsigned long long>(problemKeyOf(puzzle, problem)));
  return (std::filesystem::path(workDir) / name).string();
}

void discardSaved(const Puzzle& puzzle, const Problem& problem, const std::string& workDir) {
  for (const std::string& dir : savedFolders(puzzle, problem, workDir)) {
    // its levels in an offload folder with it (decision 0050)
    removeSearchFolder(dir);
  }
}

namespace {

// The pieces of a path in problem order, each its part's shape turned as
// the state says, with their places: what slideRoute works on.
bool pathPieces(const Puzzle& puzzle, const Problem& problem, const State& a, unsigned int n,
                std::vector<Cell3List>& cells, SlideState& st) {
  unsigned int pc = 0;
  for (unsigned int part = 0; part < problem.getNumberOfParts() && pc < n; part++) {
    for (unsigned int j = 0; j < problem.getPartMaximum(part) && pc < n; j++, pc++) {
      std::unique_ptr<Voxel> v = problem.partShape(puzzle, part).clone();
      (void)v->transform(a.getOrient(pc));
      cells.push_back(cellsOf(*v));
      st.places.push_back(
          Place{a.getX(pc), a.getY(pc), static_cast<unsigned char>(a.getOrient(pc)), a.getZ(pc)});
    }
  }
  return pc == n;
}

}  // namespace

SlideNaming slideNaming(const SlideSettings& settings, int grid) {
  // Every setting by its name: one added to SlideSettings fails the build
  // here, until it is said below whether it names a search (a member of
  // SlideNaming, with its row in slideNameValues) or why it does not.
  const auto& [highMemory, memoryBytes, nested, partialNested, verticalMoves, workDir, diskBudget,
               diskPercent, diskMinFree, offload, compression, failWriteAt, failWriteOnce, oneEnd,
               legacy, likePiecesApart, packing, minKeyBits, gridStopsApart, plainKeys, maxDepth,
               window, meetingOnly, windowFromSaved, ranked, relaxed, parts] = settings;
  SlideNaming n;
  n.nested = nested || partialNested;
  n.partialNested = partialNested;
  n.verticalMoves = verticalMoves;
  n.grid = grid > 1 ? grid : 0;
  n.likePiecesApart = likePiecesApart;
  n.packing = packing;
  n.minKeyBits = minKeyBits;
  n.plainKeys = plainKeys;
  n.gridStopsApart = gridStopsApart;
  n.legacy = legacy;
  // a search from the start alone has no window, and the least window is
  // what a smaller one comes to
  n.window = window == 0 || oneEnd ? 0 : std::max(window, kSlideMinWindow);
  // asked for, used or not (a board without a cell model has none)
  n.ranked = ranked;
  // the same, but that a search from the start alone is never the relaxed
  // puzzle's
  n.relaxed = relaxed && !oneEnd;
  // No part of a name:
  // - highMemory, memoryBytes: how much memory the search may fill;
  // - workDir, diskBudget: where the search is saved and how much it may take there
  //   (the refusal asks the paused run's folder what is saved);
  // - diskPercent, diskMinFree, offload: how much more of the disk it may take, and
  //   where its old levels go (the state names each file where it is: decision 0050);
  // - compression: a saved search is carried on whatever it was written with;
  // - failWriteAt, failWriteOnce: the tests' failing disk;
  // - oneEnd: a saved search with a goal end is carried on with it, and one from the
  //   start alone on a grid is found under its own name (slideAttempts); but for the
  //   window and the relaxed puzzle, which it turns off;
  // - maxDepth: a search stopped at a depth is carried on with a larger one, or none;
  // - meetingOnly: the same search, to where its ends meet; what it does there (ends,
  //   or goes on with the path's halves) is no part of what was searched;
  // - windowFromSaved: where the search with a window begins (made from a saved search that
  //   keeps every level), not which search it is: it is saved under the window's name.
  // - parts: how many passes a level is made in; the levels are the same, so a saved
  //   search is carried on with any number.
  return n;
}

SlideNaming slideNaming(const SlidingOptions& options, int grid) {
  // (optimizedPaths and options.grid are in `grid`: searchGrid; Efficiency
  // mode in the settings it makes)
  SlideNaming n = slideNaming(slideSettingsFor(options, grid), grid);
  n.anyOrientation = options.anyOrientation;
  n.mirroredOrientations = options.anyOrientation && options.mirroredOrientations;
  return n;
}

std::array<SlideNameValue, kSlideNameValues> slideNameValues(const SlideNaming& naming) {
  // Every member by its name: one added to SlideNaming fails the build
  // here until it has its row.
  const auto& [nested, partialNested, verticalMoves, anyOrientation, mirroredOrientations, grid,
               likePiecesApart, packing, minKeyBits, plainKeys, gridStopsApart, legacy, window,
               ranked, relaxed] = naming;
  const auto flag = [](bool on) { return std::uint64_t{on ? 1U : 0U}; };
  return {{
      {"nested slides", flag(nested)},
      {"partially nested slides", flag(partialNested)},
      {"vertical moves", flag(verticalMoves)},
      {"any orientation for unplaced pieces", flag(anyOrientation)},
      {"mirrored orientations", flag(mirroredOrientations)},
      {"optimized paths", static_cast<std::uint64_t>(grid)},
      {"like pieces told apart", flag(likePiecesApart)},
      {"how the copies of a piece are kept in a key", static_cast<std::uint64_t>(packing)},
      {"the narrowest key", minKeyBits},
      {"a code for every position", flag(plainKeys)},
      {"the stops of a grid cell told apart", flag(gridStopsApart)},
      {"the search over text keys", flag(legacy)},
      {"the window of levels", window},
      {"ranked keys", flag(ranked)},
      {"the relaxed puzzle", flag(relaxed)},
  }};
}

std::vector<std::string_view> namesDiffer(const SlideNaming& a, const SlideNaming& b) {
  const std::array<SlideNameValue, kSlideNameValues> was = slideNameValues(a);
  const std::array<SlideNameValue, kSlideNameValues> now = slideNameValues(b);
  std::vector<std::string_view> out;
  for (std::size_t i = 0; i < was.size(); i++) {
    if (was[i].value != now[i].value) {
      out.push_back(was[i].label);
    }
  }
  return out;
}

bool efficiencyApplies(const SlidingOptions& options, int grid) {
  return options.efficiency && (options.nested || options.partialNested) &&
         (options.grid > 1 || grid > 1);
}

SlideSettings slideSettingsFor(const SlidingOptions& options, int grid) {
  SlideSettings s = options;
  if (efficiencyApplies(options, grid)) {
    if (s.window == 0) {
      s.window = kSlideEfficiencyWindow;
    }
    s.ranked = true;
    // a search made from a saved one that tells every stop apart is not
    // the relaxed puzzle's (its levels are other arrangements)
    s.relaxed = !options.windowFromSaved;
    if (s.parts == 1) {
      s.parts = 0;
    }
  }
  return s;
}

SlideSearch slideSearchFor(const SlidingOptions& options, int grid) {
  SlideSearch s;
  static_cast<SlideSettings&>(s) = slideSettingsFor(options, grid);
  s.grid = options.grid > 1 ? options.grid : grid > 1 ? grid : 0;
  return s;
}

SlideGrid slideGridFor(const Puzzle& puzzle, const Problem& problem) {
  SlideGrid none;
  if (!problem.resultValid() || !usesStartMarks(puzzle, problem)) {
    return none;
  }
  const Voxel& tray = problem.resultShape(puzzle);
  const SlideMarks& marks = problem.slideMarks();

  // the floor's bounding box: the board the grid divides
  int fx0 = asInt(tray.getX());
  int fy0 = asInt(tray.getY());
  int fx1 = -1;
  int fy1 = -1;
  for (unsigned int z = 0; z < tray.getZ(); z++) {
    for (unsigned int y = 0; y < tray.getY(); y++) {
      for (unsigned int x = 0; x < tray.getX(); x++) {
        if (tray.getState(x, y, z) != Voxel::kEmpty) {
          fx0 = std::min(fx0, asInt(x));
          fy0 = std::min(fy0, asInt(y));
          fx1 = std::max(fx1, asInt(x));
          fy1 = std::max(fy1, asInt(y));
        }
      }
    }
  }
  if (fx1 < 0) {
    return none;
  }
  const int W = fx1 - fx0 + 1;
  const int H = fy1 - fy0 + 1;

  // one entry a part, as drawn (a stamp is), with every copy's starts and
  // goals: the copies share their offsets anyway
  const unsigned int parts = problem.getNumberOfParts();
  std::vector<Cell3List> cells(parts);
  std::vector<Cell3List> outlines(parts);
  std::vector<std::vector<Place>> known(parts);
  std::vector<std::array<int, 3>> lo(parts);
  std::vector<std::array<int, 2>> extent(parts);
  bool anyStart = false;
  for (unsigned int part = 0; part < parts; part++) {
    const Voxel& piece = problem.partShape(puzzle, part);
    cells[part] = cellsOf(piece);
    outlines[part] = outlineOf(piece);
    if (cells[part].empty()) {
      return none;
    }
    std::array<int, 3> mn{cells[part][0].x, cells[part][0].y, cells[part][0].z};
    std::array<int, 2> mx{mn[0], mn[1]};
    for (const Cell3& c : cells[part]) {
      mn = {std::min(mn[0], c.x), std::min(mn[1], c.y), std::min(mn[2], c.z)};
      mx = {std::max(mx[0], c.x), std::max(mx[1], c.y)};
    }
    lo[part] = mn;
    extent[part] = {mx[0] - mn[0] + 1, mx[1] - mn[1] + 1};
    const unsigned int shapeId = problem.getShapeIdOfPart(part);
    for (const bool goal : {false, true}) {
      const auto copies = stampCopies(tray, marks, piece, shapeId, goal);
      if (!copies) {
        return none;
      }
      for (const std::vector<TrayCell>& copy : *copies) {
        if (copy.empty()) {
          continue;
        }
        std::array<int, 3> at = copy[0];
        for (const TrayCell& c : copy) {
          at = {std::min(at[0], c[0]), std::min(at[1], c[1]), std::min(at[2], c[2])};
        }
        known[part].push_back(Place{at[0] - mn[0], at[1] - mn[1], 0, at[2] - mn[2]});
        anyStart = anyStart || !goal;
      }
    }
  }
  if (!anyStart) {
    return none;
  }

  for (int size = std::min(W, H) / 2; size > 1; size--) {
    if (W % size != 0 || H % size != 0) {
      continue;
    }
    // the blocks, which measure the grid's cells, start and end on its lines
    bool blocks = false;
    bool aligned = true;
    for (unsigned int part = 0; part < parts && aligned; part++) {
      if (extent[part][0] % size != 0 || extent[part][1] % size != 0) {
        continue;
      }
      for (const Place& p : known[part]) {
        blocks = true;
        aligned = aligned && (p.x + lo[part][0] - fx0) % size == 0 &&
                  (p.y + lo[part][1] - fy0) % size == 0;
      }
    }
    if (!blocks || !aligned) {
      continue;
    }

    const StopGrid g = stopGridFor(size, cells, outlines, known);
    SlideGrid out;
    out.size = size;
    for (unsigned int part = 0; part < parts; part++) {
      std::uint64_t all = 0;
      std::uint64_t kept = 0;
      for (int z = 0; z < asInt(tray.getZ()); z++) {
        for (int y = 0; y < asInt(tray.getY()); y++) {
          for (int x = 0; x < asInt(tray.getX()); x++) {
            // a place a piece can stop on: every cell on a normal cell
            const bool stop =
                std::all_of(cells[part].begin(), cells[part].end(), [&](const Cell3& c) {
                  return isFloor(tray, x + c.x, y + c.y, z + c.z) &&
                         tray.getState(asUnsigned(x + c.x), asUnsigned(y + c.y),
                                       asUnsigned(z + c.z)) == Voxel::kFilled;
                });
            if (stop) {
              all++;
              kept += g.allows(part, x, y) ? 1 : 0;
            }
          }
        }
      }
      const std::uint64_t copies = problem.getPartMaximum(part);
      out.stops += all * copies;
      out.gridStops += kept * copies;
    }
    if (out.gridStops < out.stops) {
      return out;
    }
  }
  return none;
}

int searchGrid(const Puzzle& puzzle, const Problem& problem, const SlidingOptions& options) {
  if (options.grid > 1) {
    return options.grid;
  }
  return options.optimizedPaths ? slideGridFor(puzzle, problem).size : 0;
}

std::optional<Separation> findSlidePath(const Puzzle& puzzle, const Problem& problem,
                                        const Assembly& start, bool nested) {
  SlideSearch search;
  search.nested = nested;
  return findSlidePath(puzzle, problem, start, search);
}

std::optional<Separation> findSlidePath(const Puzzle& puzzle, const Problem& problem,
                                        const Assembly& start, SlideSearch& search) {
  const SlideNaming naming = slideNaming(search, search.grid);
  const bool nested = naming.nested;
  search.outcome = SlideOutcome::NoPath;
  search.visited = 0;
  search.keyWidth = 0;
  search.keyBits = 0;
  search.packedKeys = false;
  search.rankedKeys = false;
  search.unrankedWhy.clear();
  search.relaxedSearch = false;
  search.unrelaxedWhy.clear();
  search.relaxedMoves = 0;
  search.addedMoves = 0;
  search.meeting.reset();
  search.windowEdgeRepeats = 0;
  search.convertedFrom.clear();
  search.fromSavedRefused = false;
  if (!problem.resultValid()) {
    return std::nullopt;
  }

  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    return std::nullopt;
  }
  const unsigned int n = start.placementCount();
  const SlideState& initial = setup.initial;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;

  std::vector<unsigned int> pcs(n);
  for (unsigned int i = 0; i < n; i++) {
    pcs[i] = i;
  }

  if (goals.all(initial)) {
    search.outcome = SlideOutcome::Found;
    Separation sep(ClonePtr<Separation>(), ClonePtr<Separation>(), pcs);
    State st(n);
    for (unsigned int i = 0; i < n; i++) {
      st.set(i, initial.places[i].x, initial.places[i].y, start.getZ(i), initial.places[i].trans);
    }
    sep.addstate(std::move(st));
    return sep;
  }

  setup.shapes(tray, nested, naming.grid);
  const std::vector<Cell3List>& cells = setup.cells;
  const std::vector<Cell3List>& outlines = setup.outlines;
  const StopGrid& stops = setup.stops;

  // start to goal, in order; empty when no path was found
  std::vector<SlideState> path;
  bool searched = false;
  if (!search.legacy) {
    // The tables in the narrowest key that holds them (eachKey), in the
    // order slideAttempts gives; where a search with a window of levels
    // met, the path made of its two halves.
    const SlideBoard board{puzzle, problem, tray, cells, outlines, naming, initial, goals, stops};
    searched = searchSplit(board, search, kMaxSplits, path);
    // the relaxed puzzle's path, replayed as the board's (a path made of
    // the halves of a meeting is the board's already: joinHalves)
    if (searched && search.relaxedSearch && !path.empty() && !search.meeting) {
      replayPath(board, search, path);
    }
  }
  if (!searched) {
    if (search.onLog) {
      search.onLog(LogLevel::Info,
                   search.legacy
                       ? "The slide search runs over text keys, as asked (the original's "
                         "search): every arrangement kept in memory, the slowest search."
                       : "The slide search runs over text keys (the original's search): its "
                         "arrangements fit no key up to 512 bits. Every arrangement is kept "
                         "in memory, and it is the slowest search.");
    }
    legacySearch(tray, cells, outlines, nested, initial, goals, stops, search, path);
  }

  if (path.empty()) {
    // no path was found, or (Met) the search was asked for the meeting alone
    return std::nullopt;
  }
  search.outcome = SlideOutcome::Found;

  Separation sep(ClonePtr<Separation>(), ClonePtr<Separation>(), pcs);

  // The player puts each piece at these coordinates, so they are the
  // assembly placement, not a shift from it.
  for (std::size_t si = path.size(); si-- > 0;) {
    State st(n);
    for (unsigned int i = 0; i < n; i++) {
      st.set(i, path[si].places[i].x, path[si].places[i].y, path[si].places[i].z,
             path[si].places[i].trans);
    }
    sep.addstate(std::move(st));
  }
  return sep;
}

bool savedFromStartAlone(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                         const SlideSearch& search) {
  const SlideNaming naming = slideNaming(search, search.grid);
  const bool nested = naming.nested;
  // what findSlidePath asks before its saved pass carries on a search with
  // loose stops, and before it searches from both ends. With
  // windowFromSaved a search with a window of levels is carried on or made
  // from a saved one from both ends, and one saved from the start alone is
  // refused, never carried on (tableSearch: windowFromSaved).
  if (!nested || search.grid <= 1 || search.gridStopsApart || search.oneEnd || search.legacy ||
      (search.windowFromSaved && naming.window > 0) || !search.resume || !problem.resultValid() ||
      savedFolders(puzzle, problem, search.workDir).empty()) {
    return false;
  }
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  if (!setup.place(puzzle, problem, start) || setup.goals->all(setup.initial)) {
    return false;
  }
  setup.shapes(tray, nested, naming.grid);

  // the tables in each key, as findSlidePath tries them (slideAttempts)
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const SlideBoard board{puzzle, problem,       tray,  setup.cells, setup.outlines,
                         naming, setup.initial, goals, setup.stops};
  auto would = [&](const SlideAttempt& a) {
    return eachKey(search, a.loose, search.ranked, triesRelaxed(search),
                   [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool relaxed) {
                     return tableProbe<Key>(board, a.form(pack, ranked, relaxed), a.savedOnly,
                                            search);
                   }) == Tabled::Searched;
  };
  const std::vector<SlideAttempt> attempts = slideAttempts(search, nested, true);
  // A search saved with loose stops is one from the start alone (those
  // arrangements have no moves backwards): findSlidePath carries it on when
  // it is the first attempt that searches. The saved ones with loose stops
  // come first, so the probes stop at the first that is not one.
  bool saved = false;
  for (const SlideAttempt& a : attempts) {
    if (!a.savedOnly || !a.loose) {
      break;
    }
    if (would(a)) {
      saved = true;
      break;
    }
  }
  if (!saved) {
    return false;
  }
  // and nothing saved, it would search from both ends
  const auto both = std::ranges::find_if(attempts, &SlideAttempt::bothEnds);
  return both != attempts.end() && would(*both);
}

namespace {

// Whether findSlidePath with these options would carry a saved search of
// this start on (one of the attempts that only carry a saved search on
// finds one; with windowFromSaved, also one it would be made from).
bool savedSearchOf(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                   const SlideSearch& search) {
  const SlideNaming naming = slideNaming(search, search.grid);
  if (search.legacy || !search.resume || !problem.resultValid()) {
    return false;
  }
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  if (!setup.place(puzzle, problem, start) || setup.goals->all(setup.initial)) {
    return false;
  }
  setup.shapes(tray, naming.nested, naming.grid);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const SlideBoard board{puzzle, problem,       tray,  setup.cells, setup.outlines,
                         naming, setup.initial, goals, setup.stops};
  return std::ranges::any_of(slideAttempts(search, naming.nested, true), [&](const SlideAttempt& a) {
    return a.savedOnly &&
           eachKey(search, a.loose, search.ranked, triesRelaxed(search),
                   [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool relaxed) {
                     return tableProbe<Key>(board, a.form(pack, ranked, relaxed), true, search);
                   }) == Tabled::Searched;
  });
}

}  // namespace

SlideSavedAs pendingSavedAs(const Puzzle& puzzle, const Problem& problem,
                            const SlidingOptions& options) {
  if (problem.getPending().empty() || savedFolders(puzzle, problem, options.workDir).empty()) {
    return SlideSavedAs::None;
  }
  const int grid = searchGrid(puzzle, problem, options);
  const auto saved = [&](bool efficiency, bool fromSaved) {
    SlidingOptions o = options;
    o.efficiency = efficiency;
    o.windowFromSaved = fromSaved;
    SlideSearch search = slideSearchFor(o, grid);
    // the search's own saved search only: not one it would be made from
    search.windowFromSaved = false;
    search.resume = true;
    return std::ranges::any_of(problem.getPending(), [&](const PendingAssembly& p) {
      return savedSearchOf(puzzle, problem, p.assembly, search);
    });
  };
  SlidingOptions mode = options;
  mode.efficiency = true;
  if (efficiencyApplies(mode, grid)) {
    if (saved(true, false)) {
      return SlideSavedAs::Efficiency;
    }
    if (saved(true, true)) {
      return SlideSavedAs::Window;
    }
  }
  return saved(false, false) ? SlideSavedAs::Full : SlideSavedAs::None;
}

SlideSearchName searchName(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                           const SlideSearch& search) {
  SlideSearchName out;
  const SlideNaming naming = slideNaming(search, search.grid);
  const bool nested = naming.nested;
  if (search.legacy || !problem.resultValid()) {
    return out;
  }
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  if (!setup.place(puzzle, problem, start) || setup.goals->all(setup.initial)) {
    return out;
  }
  setup.shapes(tray, nested, naming.grid);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const SlideBoard board{puzzle, problem,       tray,  setup.cells, setup.outlines,
                         naming, setup.initial, goals, setup.stops};
  // the tables in each key, as findSlidePath tries them with nothing saved
  return nameOf(board, search);
}

bool pendingFromStartAlone(const Puzzle& puzzle, const Problem& problem,
                           const SlidingOptions& options) {
  if (problem.getPending().empty()) {
    return false;
  }
  const SlideSearch search = slideSearchFor(options, searchGrid(puzzle, problem, options));
  return std::any_of(problem.getPending().begin(), problem.getPending().end(),
                     [&](const PendingAssembly& p) {
                       return savedFromStartAlone(puzzle, problem, p.assembly, search);
                     });
}

SlideBackCheck checkSlideMovesBack(const Puzzle& puzzle, const Problem& problem,
                                   const Assembly& start, const SlideSearch& search,
                                   std::uint64_t limit) {
  using Key = std::uint64_t;
  SlideBackCheck out;
  if (!problem.resultValid()) {
    return out;
  }
  const bool nested = search.nested || search.partialNested;
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    return out;
  }
  setup.shapes(tray, nested, search.grid);
  SlideSpace<Key> space;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  if (!space.build(tray, setup.cells, setup.outlines, nested, search.partialNested,
                   setup.initial, goals, search.likePiecesApart, search.verticalMoves,
                   setup.stops, false, search.plainKeys, search.packing == SlidePacking::Always)) {
    return out;
  }
  if (!space.backMoves) {
    return out;
  }

  SlideMover<Key> mover(space);
  const auto sorted = [](std::vector<Key>& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
  };
  const auto has = [](const std::vector<Key>& v, Key k) {
    return std::binary_search(v.begin(), v.end(), k);
  };
  // an arrangement's moves, worked out once (also of one the start does
  // not lead to, which the backward side may give)
  std::map<Key, std::vector<Key>> after;
  const auto movesOf = [&](Key x) -> const std::vector<Key>& {
    const auto [it, fresh] = after.try_emplace(x);
    if (fresh) {
      std::vector<Key>& to = it->second;
      mover.moves(x, [&](Key raw, bool) {
        to.push_back(space.canon(raw));
        return false;
      });
      sorted(to);
    }
    return it->second;
  };

  std::vector<Key> reached{space.startCanon};
  std::set<Key> seen{space.startCanon};
  for (std::size_t head = 0; head < reached.size(); head++) {
    if (reached.size() > limit) {
      return out;
    }
    const Key x = reached[head];
    for (const Key y : movesOf(x)) {
      out.moves++;
      if (seen.insert(y).second) {
        reached.push_back(y);
      }
    }
  }
  out.arrangements = reached.size();

  std::map<Key, std::vector<Key>> before;
  std::vector<Key> twoWay;
  for (const Key y : reached) {
    std::vector<Key>& from = before[y];
    twoWay.clear();
    mover.movesBack(y, [&](Key raw, bool oneWay) {
      const Key x = space.canon(raw);
      from.push_back(x);
      if (oneWay) {
        out.oneWay++;
      } else {
        twoWay.push_back(x);
      }
      return false;
    });
    sorted(from);
    sorted(twoWay);
    for (const Key x : from) {
      out.extra += has(movesOf(x), y) ? 0 : 1;
    }
    for (const Key x : twoWay) {
      out.wronglyTwoWay += has(movesOf(y), x) ? 0 : 1;
    }
  }
  for (const Key x : reached) {
    for (const Key y : movesOf(x)) {
      out.missing += has(before[y], x) ? 0 : 1;
    }
  }
  out.checked = true;
  return out;
}

SlideRelaxedCheck checkSlideRelaxed(const Puzzle& puzzle, const Problem& problem,
                                    const Assembly& start, const SlideSearch& search,
                                    std::uint64_t limit) {
  using Key = std::uint64_t;
  SlideRelaxedCheck out;
  if (!problem.resultValid()) {
    out.why = "the problem has no tray";
    return out;
  }
  const bool nested = search.nested || search.partialNested;
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    out.why = "the start does not place every piece";
    return out;
  }
  setup.shapes(tray, nested, search.grid);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const auto build = [&](SlideSpace<Key>& space, bool loose, bool relax) {
    return space.build(tray, setup.cells, setup.outlines, nested, search.partialNested,
                       setup.initial, goals, search.likePiecesApart, search.verticalMoves,
                       setup.stops, loose, search.plainKeys, false, false, relax);
  };
  SlideSpace<Key> relaxed;
  if (!build(relaxed, false, true)) {
    out.why = relaxed.unrelaxedWhy.empty() ? "the tables fit no key" : relaxed.unrelaxedWhy;
    return out;
  }
  SlideSpace<Key> exact;
  if (!build(exact, false, false)) {
    out.why = "the arrangements with every stop told apart do not fit 64 bits";
    return out;
  }
  const unsigned int n = relaxed.n;
  const auto sorted = [](std::vector<Key>& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
  };
  const auto has = [](const std::vector<Key>& v, Key k) {
    return std::binary_search(v.begin(), v.end(), k);
  };

  // Every arrangement of the board (each piece at each of its stops, none
  // on another) and its moves, each end told relaxed: the relaxed puzzle
  // as the board's own moves give it. The tables with and without loose
  // stops number the stops alike (the loose positions come after them).
  std::map<Key, std::vector<Key>> truth;
  SlideMover<Key> exactMover(exact);
  std::vector<int> rows(n);
  std::vector<int> after(n);
  std::vector<std::uint64_t> occ(exact.words, 0);
  bool tooMany = false;
  const auto place = [&](const auto& self, unsigned int i) -> bool {
    if (i == n) {
      if (++out.arrangements > limit) {
        tooMany = true;
        return false;
      }
      const std::optional<Key> from = relaxed.rankOf(rows.data());
      // (the model tells every arrangement of the board)
      SL_ASSERT(from.has_value());
      std::vector<Key>& to = truth[from.value_or(0)];
      exactMover.moves(exact.canon(exact.encode(rows.data())), [&](Key raw, bool) {
        exact.positions(raw, after.data());
        const std::optional<Key> next = relaxed.rankOf(after.data());
        SL_ASSERT(next.has_value());
        if (next != from) {
          to.push_back(next.value_or(0));
        }
        return false;
      });
      return true;
    }
    const PosTable& p = exact.t[i];
    SL_ASSERT(p.real == relaxed.t[i].real);
    for (std::size_t k = 0; k < p.real; k++) {
      if (p.rest[k] == 0) {
        continue;
      }
      const std::uint64_t* m = &p.mask[k * exact.words];
      bool clear = true;
      for (std::size_t w = 0; w < exact.words && clear; w++) {
        clear = (occ[w] & m[w]) == 0;
      }
      if (!clear) {
        continue;
      }
      for (std::size_t w = 0; w < exact.words; w++) {
        occ[w] |= m[w];
      }
      rows[i] = asInt(k);
      const bool more = self(self, i + 1);
      for (std::size_t w = 0; w < exact.words; w++) {
        occ[w] &= ~m[w];
      }
      if (!more) {
        return false;
      }
    }
    return true;
  };
  place(place, 0);
  if (tooMany) {
    out.why = "the board has more arrangements than the limit";
    return out;
  }
  for (auto& [board, to] : truth) {
    sorted(to);
  }
  out.relaxed = truth.size();

  // The relaxed moves of each, forwards (with which were told one-way) and
  // backwards.
  struct Told {
    std::vector<Key> all;
    std::vector<Key> oneWay;
    std::vector<Key> twoWay;
  };
  std::map<Key, Told> fwd;
  std::map<Key, Told> back;
  SlideMover<Key> mover(relaxed);
  const auto tell = [&](std::map<Key, Told>& into, Key board, bool backwards) {
    Told& t = into[board];
    const auto emit = [&](Key raw, bool oneWay) {
      const Key next = relaxed.canon(raw);
      t.all.push_back(next);
      (oneWay ? t.oneWay : t.twoWay).push_back(next);
      return false;
    };
    if (backwards) {
      mover.movesBack(board, emit);
    } else {
      mover.moves(board, emit);
    }
    const std::size_t told = t.all.size();
    sorted(t.all);
    sorted(t.oneWay);
    sorted(t.twoWay);
    out.toldTwice += told - t.all.size();
    return told;
  };
  const std::vector<Key> none;
  const auto movesOf = [&](Key board) -> const std::vector<Key>& {
    const auto it = fwd.find(board);
    return it == fwd.end() ? none : it->second.all;
  };
  for (const auto& [board, to] : truth) {
    out.moves += tell(fwd, board, false);
    tell(back, board, true);
    const Told& t = fwd[board];
    out.oneWay += t.oneWay.size();
    out.oneWayBack += back[board].oneWay.size();
    for (const Key next : t.all) {
      out.notOfTheBoard += has(to, next) ? 0 : 1;
    }
    for (const Key next : to) {
      out.missingOfTheBoard += has(t.all, next) ? 0 : 1;
    }
  }
  for (const auto& [board, t] : fwd) {
    for (const Key next : t.all) {
      const auto before = back.find(next);
      out.backMissing += before != back.end() && has(before->second.all, board) ? 0 : 1;
    }
    // a move told two-way is undone by a move; one told one-way by none
    for (const Key next : t.twoWay) {
      out.wronglyTwoWay += has(movesOf(next), board) ? 0 : 1;
    }
    for (const Key next : t.oneWay) {
      out.needlesslyOneWay += has(movesOf(next), board) ? 1 : 0;
    }
  }
  for (const auto& [board, t] : back) {
    for (const Key before : t.all) {
      out.backExtra += has(movesOf(before), board) ? 0 : 1;
    }
    // (backwards, a move from `before` to `board`: undone by one back)
    for (const Key before : t.twoWay) {
      out.wronglyTwoWay += has(movesOf(board), before) ? 0 : 1;
    }
    for (const Key before : t.oneWay) {
      out.needlesslyOneWay += has(movesOf(board), before) ? 1 : 0;
    }
  }

  // The moves of the search with loose stops, each arrangement told relaxed.
  SlideSpace<Key> loose;
  if (build(loose, true, false)) {
    SlideMover<Key> looseMover(loose);
    std::vector<Key> to;
    for (const auto& [board, t] : fwd) {
      relaxed.positions(board, rows.data());
      to.clear();
      looseMover.moves(loose.canon(loose.encode(rows.data())), [&](Key raw, bool) {
        loose.positions(raw, after.data());
        const std::optional<Key> next = relaxed.rankOf(after.data());
        SL_ASSERT(next.has_value());
        if (next != std::optional<Key>{board}) {
          to.push_back(next.value_or(0));
        }
        return false;
      });
      sorted(to);
      out.looseCompared++;
      out.looseDiffer += to == t.all ? 0 : 1;
    }
  }

  // The relaxed puzzle's levels over the board's own moves, from each end.
  std::map<Key, std::vector<Key>> into;
  for (const auto& [board, to] : truth) {
    for (const Key next : to) {
      into[next].push_back(board);
    }
  }
  const std::optional<Key> goal = relaxed.singleGoal();
  const auto levels = [&](Key from, const std::map<Key, std::vector<Key>>& edges,
                          std::vector<std::uint64_t>& sizes, bool toGoal) {
    std::set<Key> seen{from};
    std::vector<Key> level{from};
    while (!level.empty()) {
      if (toGoal && goal && has(level, *goal)) {
        out.fewest = static_cast<unsigned int>(sizes.size());
      }
      sizes.push_back(level.size());
      std::vector<Key> next;
      for (const Key board : level) {
        const auto it = edges.find(board);
        if (it == edges.end()) {
          continue;
        }
        for (const Key to : it->second) {
          if (seen.insert(to).second) {
            next.push_back(to);
          }
        }
      }
      std::sort(next.begin(), next.end());
      level.swap(next);
    }
  };
  levels(relaxed.startCanon, truth, out.startLevels, true);
  if (goal) {
    levels(*goal, into, out.goalLevels, false);
  }
  out.checked = true;
  return out;
}

namespace {

// checkCellRanks in one key: false when the arrangements do not fit it.
template <class Key>
bool rankCheckIn(const Voxel& tray, SlideSetup& setup, const SlideSearch& search,
                 const SlideRankSet& set, SlideRankCheck& out) {
  const bool nested = search.nested || search.partialNested;
  SlideSpace<Key> space;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  if (!space.build(tray, setup.cells, setup.outlines, nested, search.partialNested,
                   setup.initial, goals, search.likePiecesApart, search.verticalMoves,
                   setup.stops, set.looseStops, search.plainKeys,
                   search.packing == SlidePacking::Always)) {
    return false;
  }
  out.keyBits = space.keyBits;
  const std::expected<CellModel, std::string> model = cellModelOf(space, tray);
  if (!model) {
    out.why = model.error();
    return true;
  }
  out.modeled = true;
  out.model = model->describe();
  out.bits = model->bits();
  out.relaxedBits = model->relaxedBits();
  out.count = model->count();
  const unsigned int n = space.n;
  std::vector<int> rows(n);
  space.positions(space.startCanon, rows.data());
  out.startRank = model->rank(rows.data());

  // the arrangements, canonical, sorted
  std::vector<Key> keys;
  out.complete = true;
  const auto room = [&](std::size_t have) {
    if (have < set.limit) {
      return true;
    }
    out.complete = false;
    return false;
  };
  const auto sorted = [](std::vector<Key>& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
  };
  if (set.every) {
    // each piece at each of its stops, none on another
    std::vector<std::uint64_t> occ(space.words, 0);
    const auto place = [&](const auto& self, unsigned int i) -> bool {
      if (i == n) {
        keys.push_back(space.canon(space.encode(rows.data())));
        return room(keys.size());
      }
      const PosTable& p = space.t[i];
      for (std::size_t k = 0; k < p.px.size(); k++) {
        if (p.rest[k] == 0) {
          continue;
        }
        const std::uint64_t* m = &p.mask[k * space.words];
        bool clear = true;
        for (std::size_t w = 0; w < space.words && clear; w++) {
          clear = (occ[w] & m[w]) == 0;
        }
        if (!clear) {
          continue;
        }
        for (std::size_t w = 0; w < space.words; w++) {
          occ[w] |= m[w];
        }
        rows[i] = asInt(k);
        const bool more = self(self, i + 1);
        for (std::size_t w = 0; w < space.words; w++) {
          occ[w] &= ~m[w];
        }
        if (!more) {
          return false;
        }
      }
      return true;
    };
    place(place, 0);
  } else {
    // breadth-first from each end, every level kept
    SlideMover<Key> mover(space);
    const auto reach = [&](Key from, unsigned int depth, bool back) {
      std::vector<Key> seen{from};
      std::vector<Key> level{from};
      for (unsigned int d = 0; d < depth && !level.empty() && out.complete; d++) {
        std::vector<Key> next;
        for (const Key k : level) {
          const auto emit = [&](Key raw, bool) {
            next.push_back(space.canon(raw));
            return false;
          };
          if (back) {
            mover.movesBack(k, emit);
          } else {
            mover.moves(k, emit);
          }
        }
        sorted(next);
        std::vector<Key> fresh;
        std::set_difference(next.begin(), next.end(), seen.begin(), seen.end(),
                            std::back_inserter(fresh));
        std::vector<Key> all;
        std::merge(seen.begin(), seen.end(), fresh.begin(), fresh.end(), std::back_inserter(all));
        seen.swap(all);
        level.swap(fresh);
        room(seen.size() + keys.size());
      }
      keys.insert(keys.end(), seen.begin(), seen.end());
    };
    reach(space.startCanon, set.fromStart, false);
    const std::optional<Key> goal = space.singleGoal();
    if (set.fromGoal > 0 && space.backMoves && goal) {
      reach(*goal, set.fromGoal, true);
      out.fromGoal = true;
    }
  }
  sorted(keys);
  out.arrangements = keys.size();

  std::vector<std::uint64_t> ranks;
  ranks.reserve(keys.size());
  std::vector<int> back(n);
  for (const Key k : keys) {
    space.positions(k, rows.data());
    const std::optional<std::uint64_t> r = model->rank(rows.data());
    if (!r) {
      out.refused++;
      continue;
    }
    ranks.push_back(*r);
    if (*r >= model->count() || !model->unrank(*r, back.data()) ||
        space.canon(space.encode(back.data())) != k) {
      out.wrong++;
    }
  }
  std::sort(ranks.begin(), ranks.end());
  for (std::size_t a = 1; a < ranks.size(); a++) {
    out.shared += ranks[a] == ranks[a - 1] ? 1 : 0;
  }
  return true;
}

}  // namespace

SlideRankCheck checkCellRanks(const Puzzle& puzzle, const Problem& problem,
                              const Assembly& start, const SlideSearch& search,
                              const SlideRankSet& set) {
  SlideRankCheck out;
  if (!problem.resultValid()) {
    out.why = "the problem has no tray";
    return out;
  }
  const bool nested = search.nested || search.partialNested;
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    out.why = "the start does not place every piece";
    return out;
  }
  setup.shapes(tray, nested, search.grid);
  bool fits = rankCheckIn<std::uint64_t>(tray, setup, search, set, out);
#ifdef __SIZEOF_INT128__
  fits = fits || rankCheckIn<WideKey>(tray, setup, search, set, out);
#else
  fits = fits || rankCheckIn<BigKey<2>>(tray, setup, search, set, out);
#endif
  fits = fits || rankCheckIn<BigKey<3>>(tray, setup, search, set, out);
  fits = fits || rankCheckIn<BigKey<4>>(tray, setup, search, set, out);
  fits = fits || rankCheckIn<BigKey<8>>(tray, setup, search, set, out);
  if (!fits) {
    out.why = "the tables fit no key";
  }
  return out;
}

std::vector<SlideShift> slideRoute(const Puzzle& puzzle, const Problem& problem,
                                   const Separation& path, unsigned int step,
                                   std::vector<unsigned int>* movers) {
  std::vector<SlideShift> none;
  if (movers != nullptr) {
    movers->clear();
  }
  if (!problem.resultValid() || step >= path.getMoves()) {
    return none;
  }
  const State& a = path.getState(step);
  const State& b = path.getState(step + 1);
  const unsigned int n = path.getPieceNumber();

  // The pieces that move all shift by the same amount: one piece, or an
  // outer piece and what is nested inside it.
  std::vector<unsigned int> moving;
  SlideShift shift{0, 0, 0};
  for (unsigned int i = 0; i < n; i++) {
    const SlideShift d{b.getX(i) - a.getX(i), b.getY(i) - a.getY(i), b.getZ(i) - a.getZ(i)};
    if (d == SlideShift{0, 0, 0}) {
      continue;
    }
    if (a.getOrient(i) != b.getOrient(i)) {
      return none;
    }
    if (!moving.empty() && d != shift) {
      return none;
    }
    shift = d;
    moving.push_back(i);
  }
  if (moving.empty()) {
    return none;
  }

  // the pieces in path order are the problem's parts, copy by copy
  std::vector<Cell3List> cells;
  SlideState st;
  if (!pathPieces(puzzle, problem, a, n, cells, st)) {
    return none;
  }
  if (movers != nullptr) {
    *movers = moving;
  }
  // a move that ends in its layer is drawn in it when it can be, which it
  // always can when the search kept the pieces in their layers
  const Voxel& tray = problem.resultShape(puzzle);
  if (shift[2] == 0) {
    ShiftList flat = fewestTurns(tray, cells, st, moving, shift, false);
    if (!flat.empty()) {
      return flat;
    }
  }
  return fewestTurns(tray, cells, st, moving, shift, true);
}

void applySlideRoutes(const Puzzle& puzzle, const Problem& problem, const Separation& path,
                      DisasmToMoves& anim) {
  for (unsigned int step = 0; step < path.getMoves(); step++) {
    std::vector<unsigned int> movers;
    const std::vector<SlideShift> route = slideRoute(puzzle, problem, path, step, &movers);
    // a straight run animates correctly without help
    if (route.size() < 3) {
      continue;
    }
    std::vector<std::array<float, 3>> offsets;
    offsets.reserve(route.size());
    for (const SlideShift& c : route) {
      offsets.push_back(
          {static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2])});
    }
    anim.setRoute(step, movers, offsets);
  }
}

std::string finalPlacementKey(const Separation& path) {
  const State& st = path.getState(path.getMoves());
  std::ostringstream os;
  for (unsigned int i = 0; i < path.getPieceNumber(); i++) {
    if (i != 0) {
      os << '|';
    }
    os << st.getX(i) << ',' << st.getY(i) << ',' << st.getZ(i) << ',' << st.getOrient(i);
  }
  return os.str();
}

}  // namespace sl::sliding
