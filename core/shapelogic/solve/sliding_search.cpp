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

#include "shapelogic/base/error.h"
#include "shapelogic/base/file_lock.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/base/system.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/gzip_file.h"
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
#include <unordered_map>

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

// Whether the search of `board` as `search` names it is saved in the work
// folder: one of the attempts that only carry a saved search on finds its
// own (not one it would be made from: windowFromSaved plays no part).
bool savedAsNamed(const SlideBoard& board, const SlideSearch& search) {
  SlideSearch own = search;
  own.windowFromSaved = false;
  return std::ranges::any_of(
      slideAttempts(own, board.naming.nested, true), [&](const SlideAttempt& a) {
        return a.savedOnly &&
               eachKey(own, a.loose, triesRanked(own, a.savedOnly), triesRelaxed(own),
                       [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked,
                                      bool relaxed) {
                         return tableProbe<Key>(board, a.form(pack, ranked, relaxed), true, own);
                       }) == Tabled::Searched;
      });
}

// Whether a run of `board` with `search` would make the later relaxed
// switch (SlideSettings::relaxedFromWindow): the board has the relaxed
// puzzle (its tables, in the first key eachKey tries), and the board's own
// search with the window, named without it, is saved (rankedWindowSaved,
// boardWindowSaved). Where it has no relaxed puzzle the option plays no
// part, and that search is carried on as it is (searchTables).
bool relaxedFromWindowFound(const SlideBoard& board, const SlideSearch& search) {
  if (!search.relaxedFromWindow || !triesRelaxed(search) || board.naming.window == 0) {
    return false;
  }
  return std::ranges::any_of(
      slideAttempts(search, board.naming.nested, true), [&](const SlideAttempt& a) {
        if (a.loose || search.minKeyBits > 64) {
          return false;
        }
        const TableForm form = a.form(false, true, true);
        NamedSpace<std::uint64_t> named;
        if (nameSpace(board, form, named).has_value() || !named.space.relaxed) {
          return false;
        }
        const auto none = [](const auto&) {};
        return rankedWindowSaved(board, form, search, none) ||
               boardWindowSaved(board, form, search, none);
      });
}

// The table searches of one board, in the order slideAttempts gives, until
// one searches: false when none does (the tables fit no key).
bool searchAttempts(const SlideBoard& board, SlideSearch& search, bool resumeSaved,
                    std::vector<SlideState>& path) {
  for (const SlideAttempt& a : slideAttempts(search, board.naming.nested, resumeSaved)) {
    const Tabled done =
        eachKey(search, a.loose, triesRanked(search, a.savedOnly), triesRelaxed(search),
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

// An option of the search set for a run of searchTables (the relaxed puzzle
// off, the switch from a saved search on): the caller's again once the
// search has run.
class OptionFor {
 public:
  OptionFor(bool& option, bool value) : option_(option), was_(option) { option = value; }
  OptionFor(const OptionFor&) = delete;
  OptionFor& operator=(const OptionFor&) = delete;
  ~OptionFor() { option_ = was_; }

 private:
  bool& option_;
  bool was_;
};

// `board` named without the relaxed puzzle (the window and keys of the
// search made from a saved one before the relaxed switch was built, and of
// the board's own window: searchTables).
SlideBoard withoutRelaxed(const SlideBoard& board, SlideNaming& naming) {
  naming = board.naming;
  naming.relaxed = false;
  return SlideBoard{board.puzzle, board.problem, board.tray,  board.cells, board.outlines,
                    naming,       board.initial, board.goals, board.stops, board.part};
}

// The table searches of one board (searchAttempts).
//
// A search with a window of levels made from a saved search that keeps
// every level before such a search was carried on as the relaxed puzzle's
// (windowFromSaved as it was: a ranked or a linked window, named without
// the relaxed puzzle; SlideSavedAs::Window) is carried on as it is: asked
// for the relaxed puzzle and windowFromSaved, where this start has that
// search saved and not the one these options name, the run is that
// search's, as if the relaxed puzzle had not been asked for; but with
// SlideSettings::relaxedFromWindow, which makes it the relaxed puzzle's.
//
// The relaxed puzzle's switch from a saved search cut for it (SlideSettings::
// freeDisk) that could not go on (SlideSearch::boardWindowWhy: its guard,
// in the run of the switch or a later one of the search it made, or levels
// the cut did not keep) is followed in the same run by the board's own
// window from that cut search, named so too, made by the switch whatever
// windowFromSaved says (a cut search is carried on by the switch alone):
// nothing more of it is deleted, and a later run asked for the relaxed
// puzzle carries that window on as above. A stop asked for before that
// window is begun ends the run as stopped, with nothing told of the refused
// switch; boardWindowWhy stays only where that window was made or carried
// on.
bool searchTables(const SlideBoard& board, SlideSearch& search, std::vector<SlideState>& path) {
  // a grid, `resume`, and saved searches of the problem in the work folder
  const bool resumeSaved = board.naming.grid > 1 && search.resume &&
                           !savedFolders(board.puzzle, board.problem, search.workDir).empty();
  const bool asked = resumeSaved && search.windowFromSaved && board.naming.relaxed &&
                     board.naming.window != 0 && !board.part;
  SlideNaming earlierNaming;
  const SlideBoard earlier = withoutRelaxed(board, earlierNaming);
  // (with relaxedFromWindow, on a board with the relaxed puzzle, that
  // search is made the relaxed puzzle's: the later relaxed switch,
  // tableSearch)
  if (asked && !savedAsNamed(board, search) &&
      !(search.relaxedFromWindow && relaxedFromWindowFound(board, search))) {
    SlideSearch asEarlier = search;
    asEarlier.relaxed = false;
    if (savedAsNamed(earlier, asEarlier)) {
      if (search.onLog) {
        search.onLog(LogLevel::Info,
                     "This start has a search saved that was carried on with a window of levels "
                     "from one that keeps every level, not as the relaxed puzzle's: it is "
                     "carried on as it is.");
      }
      const OptionFor off(search.relaxed, false);
      return searchAttempts(earlier, search, resumeSaved, path);
    }
  }
  const bool searched = searchAttempts(board, search, resumeSaved, path);
  const bool relaxedWindow =
      resumeSaved && board.naming.relaxed && board.naming.window != 0 && !board.part;
  if (!relaxedWindow || search.boardWindowWhy.empty()) {
    return searched;
  }
  // The relaxed switch from a cut search could not go on: nothing of it is
  // left (its guard deleted the search it made, or it made none), and the
  // cut search is as the cut left it. The board's own window from it, as
  // a run of these options without the relaxed puzzle makes it.
  const std::string why = search.boardWindowWhy;
  const std::string cutFrom = search.cutFrom;
  // what the relaxed switch's refused first level recorded is not of the
  // search that goes on, nor of a run that stops here
  search.wallRepeats.clear();
  search.oneWayRepeats = 0;
  search.windowEdgeRepeats = 0;
  search.convertedFiles = 0;
  search.unconvertedFiles = 0;
  search.levelParts = 0;
  if (search.stop.stopRequested()) {
    // A stop came before the board's own window was begun: nothing of it is
    // made, so nothing of it is told (no refusal either: the next run goes
    // on so from the cut search, which is as the cut left it).
    search.boardWindowWhy.clear();
    search.error.clear();
    search.fromSavedRefused = false;
    search.savedUnread = false;
    search.diskHeldToFree = false;
    switchStopped(search, "before the saved search in " + cutFrom +
                              ", which was cut to free its disk, was carried on as the board's own "
                              "search, the relaxed puzzle's not going on from it: " +
                              why +
                              " It is kept as the cut left it, and a run that carries it on goes "
                              "on so.");
    return false;
  }
  if (search.onLog) {
    search.onLog(LogLevel::Warning,
                 "The relaxed puzzle's search could not be carried on from the saved search in " +
                     cutFrom + ", which was cut to free its disk: " + why +
                     " Nothing more of it is deleted: it is carried on as the board's own search "
                     "instead, with a window of the newest levels it keeps, not as the relaxed "
                     "puzzle's.");
  }
  // what the relaxed switch told is not of the search that goes on
  search.outcome = SlideOutcome::NoPath;
  search.error.clear();
  search.fromSavedRefused = false;
  search.savedUnread = false;
  search.saved = false;
  search.resumed = false;
  search.diskHeldToFree = false;
  search.diskStop.reset();
  search.convertedFrom.clear();
  search.convertedWindow = 0;
  search.carriedFrom = {};
  search.carriedVisited = 0;
  search.relaxedSearch = false;
  search.unrelaxedWhy.clear();
  search.visited = 0;
  search.depth = 0;
  search.meeting.reset();
  path.clear();
  const OptionFor off(search.relaxed, false);
  const OptionFor fromSaved(search.windowFromSaved, true);
  const bool again = searchAttempts(earlier, search, resumeSaved, path);
  // (the cut and what it freed in this run stay told: cutFrom, cutFreedBytes;
  // the board's own window only where it was made or carried on, not where a
  // stop or a refusal came first)
  const bool boardWindow = !search.convertedFrom.empty() || search.resumed;
  search.boardWindowWhy = boardWindow ? why : std::string();
  if (search.cutFrom.empty()) {
    search.cutFrom = cutFrom;
  }
  return again;
}

// What the search the attempts would begin for a board is saved as, with
// nothing saved to carry on (searchName).
SlideSearchName nameOf(const SlideBoard& board, const SlideSearch& search) {
  SlideSearchName out;
  for (const SlideAttempt& a : slideAttempts(search, board.naming.nested, false)) {
    const Tabled done =
        eachKey(search, a.loose, triesRanked(search, a.savedOnly), triesRelaxed(search),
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

// SlidingOptions::packedKeys (SlideSearch::packedKeysAsked): where the
// start has a search saved in ranked keys, which this search neither
// carries on nor deletes, the log says so, and how to carry it on.
void sayRankedLeftAlone(const SlideBoard& board, const SlideSearch& search) {
  if (!search.packedKeysAsked || !search.onLog || search.workDir.empty() || board.part) {
    return;
  }
  SlideSearch byDefault = search;
  byDefault.rankedDefault = true;
  const SlideSearchName ranked = nameOf(board, byDefault);
  std::error_code ec;
  if (!ranked.rankedKeys ||
      !std::filesystem::is_directory(std::filesystem::path(search.workDir) / ranked.folder, ec)) {
    return;
  }
  search.onLog(LogLevel::Info,
               "This start has a search saved in ranked keys (" + ranked.folder +
                   "), which a search with --slide-packed-keys leaves as it is and does not "
                   "carry on: this one is in the keys of before, beside it. Carry the saved "
                   "one on without --slide-packed-keys.");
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
//  - Where the whole was carried on as the relaxed puzzle's from a search of
//    the board (SlideMeeting::carriedFrom; docs/SLIDE-RELAXED-SWITCH-
//    PLAN.md), a + b = H is no fewer than the relaxed puzzle's fewest and no
//    more than the board's (C4): the rule is the same with H for the
//    relaxed puzzle's moves, but a relaxed half may come to fewer than its
//    end's depth, a half on the board to fewer or more, and H is never said
//    to be the relaxed puzzle's fewest (joinHalves, asMet).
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
//  - Where the whole was made from a saved search that keeps every level
//    and its ends met before it had deleted that saved search
//    (SavedSearch::source, in the meeting's state), the saved search stays
//    through the halves: a path that breaks the bound of a search carried
//    on as the relaxed puzzle's is refused, and the saved search is what
//    is gone back to. It is deleted once the path is whole and taken, right
//    before the meeting's folder; or before that for a half that stops for
//    the disk, which is then carried on with the disk it took (MoreDisk). A
//    path that breaks the bound with no such saved search there any more is
//    given all the same, with a warning and no bound told.

// How many times over a search may be split: a half searched with a window
// of levels in its turn, and its halves again. Every split leaves each half
// fewer moves than the whole, so this is more than any search comes to.
constexpr unsigned int kMaxSplits = 12;

// Asked by the search of a half that stopped for the disk: whether room was
// made for it just now (joinHalves: the saved search the whole search was
// made from, still held at its meeting, deleted), so that the half is
// carried on. Empty for none to ask.
using MoreDisk = std::function<bool()>;

bool searchSplit(const SlideBoard& board, SlideSearch& search, unsigned int splits,
                 std::vector<SlideState>& path, const MoreDisk& room = {});

// How the search of a half of a split search is set (halfSearch).
enum class HalfMode : std::uint8_t {
  // The board's own puzzle as a search without Efficiency mode's settings
  // runs it: every level kept, no ranked keys, not the relaxed puzzle, its
  // levels made in the whole's parts (as the disk needs, by default).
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
    // (nor ranked keys where they fit: a half searched with every level
    // kept runs in the keys it always had)
    half.rankedDefault = false;
    // (its parts the whole's: as the disk needs, or the number asked for;
    // the levels are the same in any, and a half with room makes each at
    // once)
  }
  half.meetingOnly = false;
  // (a half has its own start or goal: no saved search of the whole's is its)
  half.windowFromSaved = false;
  half.meetFrom = kNestedMeetFrom;
  half.maxDepth = 0;
  half.onDepth = nullptr;
  // (nor the tests' stop inside a move: its move is the whole's; nor their
  // look at the blocks a pause keeps)
  half.stopAtGrab = {};
  half.proveBlocksKept = false;
  half.onBlocksKept = nullptr;
  half.onKeptSave = nullptr;
  half.onKeptTakeUp = nullptr;
  half.depthProgress = nullptr;
  // the whole's halves are told, not a half's; nor is a half carried on
  half.halves = nullptr;
  half.carry = nullptr;
  // (nor its moves: the whole's are timed and told, a half's are not)
  half.moveTell = nullptr;
  // (nor its edge: a half keeps every level)
  half.windowEdgeTell = nullptr;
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
  // (a half is a search of its own, from its own start: never carried on)
  half.carriedFrom = {};
  half.carriedVisited = 0;
  half.depth = 0;
  half.diskBytes = 0;
  half.resumed = false;
  half.saved = false;
  half.savedAsStopped = false;
  half.levelCut = false;
  half.savedUnread = false;
  half.diskHeldToFree = false;
  half.diskStop.reset();
  half.meeting.reset();
  half.convertedFrom.clear();
  half.convertedWindow = 0;
  // (nor made from a saved search: it has none to delete)
  half.freed.reset();
  half.onFreed = nullptr;
  half.fromSavedRefused = false;
  // (nor cut one: a half's search is made, never switched)
  half.freeDisk = false;
  half.onCutStep = nullptr;
  half.cutFrom.clear();
  half.cutFreedBytes = 0;
  half.boardWindowWhy.clear();
  half.wallRepeats.clear();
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
//
// A half's search that stops for the disk asks `room` first (MoreDisk):
// where that made room, the same search is carried on as it stopped, before
// anything else is tried.
bool searchHalf(const SlideBoard& whole, const SlideState& initial, const GoalCheck& goals,
                unsigned int moves, const std::string& which, const std::filesystem::path& mark,
                SlideSearch& search, unsigned int splits, bool relaxed, const MoreDisk& room,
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
  const auto once = [&](HalfMode mode, bool carryOn) {
    SlideSearch half = halfSearch(search, mode, which);
    // (carried on where it stopped for the disk, whatever the whole was asked)
    half.resume = half.resume || carryOn;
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
    const bool searched =
        searchSplit(boardOf(naming), half, windowed ? splits - 1 : 0, out, room);
    // the whole's tables fit a key, and these are the same tables
    SL_ASSERT(searched);
    search.visited += half.visited;
    search.diskBytes = std::max(search.diskBytes, half.diskBytes);
    return half;
  };
  const auto run = [&](HalfMode mode) {
    SlideSearch half = once(mode, false);
    if (out.empty() && half.outcome == SlideOutcome::Disk && !half.savedUnread && room && room()) {
      // The disk it stopped for is no longer taken by the saved search the
      // whole was made from: the same search goes on from where it stopped
      // (its count is the one it ends with: what it visited before is in it).
      tellLog(search, LogLevel::Info,
              "The search of the path's " + which +
                  " stopped for the disk, and the saved search the whole search was made from "
                  "is deleted for it: it is carried on with the disk that freed.");
      search.visited -= std::min(search.visited, half.visited);
      half = once(mode, true);
    }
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
    search.savedAsStopped = half.savedAsStopped;
    search.levelCut = half.levelCut;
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
                unsigned int splits, const MoreDisk& outer, std::vector<SlideState>& path) {
  path.clear();
  const std::size_t n = board.initial.places.size();
  SL_ASSERT(met.alike.size() == n);
  const bool relaxed = met.relaxed;
  // (carried on as the relaxed puzzle's from a search of the board: then
  // `fewest` is H, no more than the board's fewest moves and no fewer than
  // the relaxed puzzle's, which a relaxed half may come to less than)
  const bool carried = met.carriedFrom[0] != 0 || met.carriedFrom[1] != 0;
  SL_ASSERT(!carried || relaxed);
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
          carried ? "The path is made of two halves searched on the board itself, not in the "
                    "relaxed puzzle: from the start to the arrangement the two ends met at (" +
                        a + " moves deep in the search carried on as the relaxed puzzle's, "
                        "fewer or more on the board), and from it to the goal (" +
                        b + " moves deep there)."
          : relaxed ? "The path is made of two halves searched on the board itself, not in the "
                      "relaxed puzzle: from the start to the arrangement the two ends met at (" +
                          a + " moves in the relaxed puzzle, as many or more on the board), and "
                          "from it to the goal (" +
                          b + " in the relaxed puzzle)."
                    : "The path is made of two halves: " + a +
                          " moves from the start to the arrangement the two ends met at, and " +
                          b + " moves from it to the goal.");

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
  // the board at a relaxed meeting (`onBoard`), no fewer.
  //
  // Of a meeting carried on as the relaxed puzzle's (`carried`), an end's
  // depth is only an upper bound of the relaxed puzzle's distance from that
  // end to the meeting (docs/SLIDE-RELAXED-SWITCH-PLAN.md, C4: the levels
  // taken along are the board's, told relaxed), so a half searched in the
  // relaxed puzzle has no more moves than it, and may have fewer. A half on
  // the board may have fewer or more: of an end that stood at its cut when
  // the ends met (as they were carried on, C5, or that end making no level
  // since), the meeting is an arrangement of that end's newest level taken
  // along, which may hold stops of older levels too, nearer that end; of an
  // end that made levels, the board takes no fewer. The two halves on the
  // board still come to no fewer than H, which is no more than the board's
  // fewest (C4).
  const auto movesFit = [&](std::size_t states, std::size_t moves, bool onBoard) {
    if (carried) {
      return onBoard || states <= moves + 1;
    }
    return states == moves + 1 || (relaxed && onBoard && states > moves + 1);
  };
  // So it is of a meeting this run found, always; one read back from a saved
  // search is taken up only as what that search must have written, but
  // resume can check its depths only so far without a search, and a damaged
  // file may still name wrong ones. That saved search is then not carried
  // on: it is kept as it is, as one that cannot be read is (decision 0041).
  //
  // A search carried on as the relaxed puzzle's rests on a bound that is
  // argued, not proven by the search itself (C4, and R3 behind it): a half
  // or a path that breaks it ends the search in the same way, never the
  // program, so that the user's long search and its meeting are kept.
  // (`also`: what else is kept, where something is)
  const auto refuseJoin = [&](const std::string& what, const std::string& also = "") {
    search.outcome = SlideOutcome::Disk;
    search.savedUnread = true;
    search.saved = false;
    search.error = (folder.empty() ? std::string("The search could not be carried on: ")
                                   : "The saved search in " + folder +
                                         " could not be carried on: ") +
                   what + ". It is kept as it is" + also + ".";
    tellLog(search, LogLevel::Error, search.error);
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

  // The saved search this search was made from, where the meeting's state
  // names it as still to delete (SavedSearch::source; LevelSearch::
  // saveMeeting): held through the halves, deleted once the path is whole
  // (`done` Path), or before that for a half that stopped for the disk
  // (HalfDisk: then true when its files went, all or some, for the half to
  // be carried on). By the checks and in the order of any such deletion
  // (freeSourceTold): the bytes it frees in the meeting's state first, the
  // saved search next, the state without it last. At the path's end a stop
  // no longer holds it off: nothing goes back to it then.
  SourceTries tries;
  const auto freeHeld = [&](SourceDone done) {
    // (keepSaved keeps no saved search cut for the switch: nothing in it to
    // go back to)
    if (!kept || !state.source.toFree ||
        (search.keepSaved && !savedCutAt(search.workDir, state.source.searchKey))) {
      return false;
    }
    const auto write = [&] {
      state.visited = search.visited;
      return writeState(met.saved, state);
    };
    const SourceEnd end = freeSourceTold(
        search, state.problemKey, met.saved, state.source, done, tries,
        done == SourceDone::Path ? StopToken() : search.stop, [&](const SavedSource& counted) {
          state.source = counted;
          (void)write();
        });
    if (end == SourceEnd::Deleted || end == SourceEnd::Gone || end == SourceEnd::Kept) {
      state.source = SavedSource{};
      // (at the path's end the folder goes next, the state with it)
      if (done != SourceDone::Path && !write()) {
        tellLog(search, LogLevel::Debug,
                "The meeting's state could not be written again in " + met.saved +
                    " without the saved search the search was made from.");
      }
    }
    return end == SourceEnd::Deleted || end == SourceEnd::Left;
  };
  const MoreDisk room = [&] { return freeHeld(SourceDone::HalfDisk) || (outer && outer()); };

  // A path, or a half, of a search carried on as the relaxed puzzle's that
  // breaks the search's bound (`what`). While the saved search it was made
  // from is still there for it (named in the meeting's state, and a saved
  // search in its folder), the search is refused (refuseJoin; true): that
  // one is gone back to. With none there, a refusal would leave nothing to
  // go on from, for good: the path found on the board is given all the
  // same (false), with a warning, and nothing is told of how near the
  // fewest moves it is (`doubt`).
  bool doubt = false;
  const auto broken = [&](const std::string& what) {
    if (kept && state.source.toFree) {
      const std::filesystem::path from =
          SearchFolder(search.workDir, state.source.searchKey).place();
      if (savedSourceThere(from, state.problemKey, state.source)) {
        refuseJoin(what, ", and so is the saved search it was made from, in " + from.string());
        return true;
      }
    }
    doubt = true;
    tellLog(search, LogLevel::Warning,
            (folder.empty() ? std::string("The search") : "The search in " + folder) +
                " breaks the bound its moves are held to: " + what +
                ". Its state names no saved search it was made from that is still there to go "
                "back to, so the path found on the board is given all the same, and nothing is "
                "said of how near the fewest moves it is.");
    return false;
  };
  // Whether a half has the moves its end's depth allows (movesFit); one
  // that has not is refused, or of a search carried on left in doubt
  // (broken).
  enum class Fit : std::uint8_t { Yes, Refused, Doubt };
  const auto asMet = [&](const std::vector<SlideState>& half, bool firstHalf, bool onBoard) {
    const std::size_t moves = firstHalf ? met.fromStart : met.fromGoal;
    if (movesFit(half.size(), moves, onBoard)) {
      return Fit::Yes;
    }
    SL_ASSERT(carried || (search.resumed && !folder.empty()));
    const std::string what = "its two ends met " + std::to_string(moves) + " moves from the " +
                             (firstHalf ? "start" : "goal") + ", as its state says, and the " +
                             (firstHalf ? "first" : "second") + " half of the path has " +
                             std::to_string(half.size() - 1);
    if (carried) {
      return broken(what) ? Fit::Refused : Fit::Doubt;
    }
    refuseJoin(what);
    return Fit::Refused;
  };

  // A path read back from the meeting's state is taken only as what it must
  // be: as many states of as many pieces, from `from` to `to` (which copy of
  // a piece sits where aside, at the meeting), of as many moves as it may
  // have (`sized`: movesFit, or of the whole path on the board no fewer than the
  // meeting's).
  const std::vector<unsigned int> each = [&] {
    std::vector<unsigned int> own(n);
    for (std::size_t i = 0; i < n; i++) {
      own[i] = static_cast<unsigned int>(i);
    }
    return own;
  }();
  const auto made = [&](const std::vector<SlideState>& half, const SlideState& from,
                        const std::optional<SlideState>& to, bool sized) {
    return !half.empty() && sized &&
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

  // The path of the halves searched on the board itself.
  std::vector<SlideState> onBoard;
  if (kept && relaxed &&
      made(state.boardPath, board.initial, std::nullopt,
           state.boardPath.size() >= std::size_t{fewest} + 1)) {
    onBoard = std::move(state.boardPath);
    tellLog(search, LogLevel::Info,
            "The path searched on the board was made by an earlier run: the search goes on with "
            "the relaxed puzzle's halves.");
  } else {
    // The first half: made by an earlier run, or searched now and kept.
    std::vector<SlideState> first;
    if (kept && made(state.firstHalf, board.initial, at,
                     movesFit(state.firstHalf.size(), met.fromStart, true))) {
      first = std::move(state.firstHalf);
      tellLog(search, LogLevel::Info,
              "The first half of the path was made by an earlier run: the search goes on with "
              "the second.");
    } else {
      // (searched on the board at a relaxed meeting, its moves are not known yet)
      begin(1, relaxed ? 0 : met.fromStart);
      if (!searchHalf(board, board.initial, atMeeting, met.fromStart, "first half",
                      halfMark("first-half"), search, deeper, false, room, first)) {
        cut();
        return;
      }
      // (a half on the board of a search carried on has any number of moves)
      if (asMet(first, true, true) != Fit::Yes) {
        return;
      }
      state.firstHalf = first;
      keep("first half of the path");
    }
    std::vector<SlideState> second;
    begin(2, relaxed ? 0 : met.fromGoal);
    if (!searchHalf(board, at, board.goals, met.fromGoal, "second half", halfMark("second-half"),
                    search, deeper, false, room, second)) {
      cut();
      return;
    }
    if (asMet(second, false, true) != Fit::Yes) {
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
  } else if (carried && onBoard.size() < std::size_t{fewest} + 1 &&
             broken("its two ends met after " + std::to_string(fewest) +
                    " moves, carried on as the relaxed puzzle's from move " +
                    std::to_string(met.carriedFrom[0] + met.carriedFrom[1]) +
                    ", which should be no more than the board's fewest, and the path searched "
                    "on the board through the arrangement they met at has " +
                    std::to_string(onBoard.size() - 1))) {
    // A path of the board has no fewer moves than the board's fewest, which
    // H is no more than (C4). One shorter breaks that bound: the search ends
    // with the meeting kept in its folder, and the first half with it, as
    // the saved search it was carried on from is (broken).
    return;
  }
  if (relaxed && onBoard.size() > std::size_t{fewest} + 1) {
    // More moves than the relaxed puzzle's: the path need not be the
    // board's shortest (the meeting may lie off every shortest path of the
    // board). The relaxed puzzle's own halves, replayed on the board, may
    // come to fewer: searched too (each with every level kept and no more;
    // one that outgrows its room leaves the path on the board as it is).
    state.boardPath = onBoard;
    keep("path searched on the board");
    tellLog(search, LogLevel::Info,
            "The path searched on the board has " + std::to_string(onBoard.size() - 1) +
                " moves, more than " +
                (carried ? "the " + std::to_string(fewest) +
                               " the board's fewest are at least (the moves at the meeting of "
                               "the search carried on as the relaxed puzzle's)"
                         : "the relaxed puzzle's " + std::to_string(fewest)) +
                ": the relaxed puzzle's halves are searched as well, and their path replayed "
                "on the board; the shorter path is kept.");
    // false when the relaxed puzzle's half was not made: cut short (the
    // search ends so) or out of room (the path on the board is kept)
    bool fits = true;
    const auto relaxedHalf = [&](bool firstHalf, std::vector<SlideState>& out) {
      const unsigned int moves = firstHalf ? met.fromStart : met.fromGoal;
      // (carried on, the relaxed puzzle's half has no more moves than its
      // end's depth, maybe fewer: known once it is searched)
      begin(firstHalf ? 1 : 2, carried ? 0 : moves);
      if (searchHalf(board, firstHalf ? board.initial : at, firstHalf ? atMeeting : board.goals,
                     moves,
                     firstHalf ? "first half in the relaxed puzzle"
                               : "second half in the relaxed puzzle",
                     {}, search, 0, true, room, out)) {
        const Fit fit = asMet(out, firstHalf, false);
        // (in doubt: the relaxed puzzle's halves are held to nothing, and
        // the path searched on the board is kept)
        fits = fits && fit != Fit::Doubt;
        return fit == Fit::Yes;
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
    if (kept && made(state.relaxedFirstHalf, board.initial, at,
                     movesFit(state.relaxedFirstHalf.size(), met.fromStart, false))) {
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
              "The relaxed puzzle's path of " + std::to_string(both->size() - 1) +
                  " moves is replayed on the board: " + std::to_string(replay.path.size() - 1) +
                  " moves, against " + std::to_string(onBoard.size() - 1) +
                  " searched on the board through the arrangement the ends met at.");
      if (carried && replay.path.size() < std::size_t{fewest} + 1 &&
          broken("its two ends met after " + std::to_string(fewest) +
                 " moves, carried on as the relaxed puzzle's from move " +
                 std::to_string(met.carriedFrom[0] + met.carriedFrom[1]) +
                 ", which should be no more than the board's fewest, and the relaxed puzzle's "
                 "path replayed on the board has " +
                 std::to_string(replay.path.size() - 1))) {
        // a path of the board, so no shorter than H either (C4): refused as
        // the path searched on the board would be
        return;
      }
      if (replay.path.size() < onBoard.size()) {
        onBoard = std::move(replay.path);
      }
    }
  }
  path = std::move(onBoard);
  if (relaxed) {
    // (in doubt no bound is told: SlideSearch::relaxedMoves)
    search.relaxedMoves = doubt ? 0 : fewest;
    search.addedMoves = static_cast<unsigned int>(path.size() - 1 - search.relaxedMoves);
  }
  search.outcome = SlideOutcome::Found;
  search.saved = false;
  search.error.clear();
  if (!folder.empty()) {
    // The path is whole and taken. The saved search the search was made
    // from, held until here for a path refused, goes first: a run killed
    // between the two finds the meeting, which still names it, and deletes
    // what is left as its path is made again.
    (void)freeHeld(SourceDone::Path);
    // then the search's folder, as a search's does (the meeting, or the
    // last save of a search whose meeting was not written)
    removeSearchFolder(folder);
    if (search.meeting) {
      search.meeting->saved.clear();
      search.meeting->lastSave.clear();
    }
  }
  // (carried on, H is not said to be the relaxed puzzle's fewest: C4)
  const std::string added = std::to_string(search.addedMoves);
  tellLog(search, LogLevel::Info,
          "The two halves of the path are joined: " + std::to_string(path.size() - 1) +
              " moves from the start to the goal." +
              (!relaxed ? std::string()
               : doubt
                   ? " The search was carried on as the relaxed puzzle's from move " +
                         std::to_string(met.carriedFrom[0] + met.carriedFrom[1]) +
                         ", and its path broke the bound its moves are held to: nothing is said "
                         "of how near the fewest moves this path is."
               : carried
                   ? " The search was carried on as the relaxed puzzle's from move " +
                         std::to_string(met.carriedFrom[0] + met.carriedFrom[1]) +
                         ", and the board's fewest moves are at least " +
                         std::to_string(fewest) +
                         (search.addedMoves == 0
                              ? ": a path with the fewest moves."
                              : ": at most " + added + " more than the fewest.")
               : search.addedMoves == 0
                   ? " As many as the relaxed puzzle's, which no path of the board has fewer "
                     "than: a path with the fewest moves."
                   : " The relaxed puzzle's goal is " + std::to_string(fewest) +
                         " moves from its start, and no path of the board has fewer: at most " +
                         added + " more than the fewest."));
}

// The search of one board: its table searches and, where one with a window
// of levels ended with its two ends met, the path made of its two halves
// (`splits`: how many times over a half may be split in its turn). False
// when the tables fit no key and nothing was searched.
bool searchSplit(const SlideBoard& board, SlideSearch& search, unsigned int splits,
                 std::vector<SlideState>& path, const MoreDisk& room) {
  if (!searchTables(board, search, path)) {
    return false;
  }
  if (search.outcome == SlideOutcome::Met && search.meeting && !search.meetingOnly) {
    // (a copy: the halves' outcomes are told in `search` as they go)
    const SlideMeeting met = *search.meeting;
    joinHalves(board, search, met, splits, room, path);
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

void SlideCarryProgress::writing(unsigned int ofSide, unsigned int which, unsigned int done,
                                 unsigned int of) {
  side.store(ofSide, std::memory_order_relaxed);
  level.store(which, std::memory_order_relaxed);
  written.store(done, std::memory_order_relaxed);
  levels.store(of, std::memory_order_release);
}

void SlideCarryProgress::wroteAll() { levels.store(0, std::memory_order_release); }

void SlidePartsProgress::begin(unsigned int ofSide, unsigned int which, unsigned int passes,
                               std::uint64_t free, std::uint64_t need) {
  side.store(ofSide, std::memory_order_relaxed);
  level.store(which, std::memory_order_relaxed);
  freeBytes.store(free, std::memory_order_relaxed);
  needBytes.store(need, std::memory_order_relaxed);
  parts.store(passes, std::memory_order_release);
}

void SlidePartsProgress::end() { parts.store(0, std::memory_order_release); }

namespace {

std::uint64_t msBetween(std::int64_t from, std::int64_t to) {
  return static_cast<std::uint64_t>(std::max<std::int64_t>(to - from, 0));
}

}  // namespace

void SlideMoveTell::searching(bool on, std::uint64_t depth, std::uint64_t search) {
  const std::lock_guard<std::mutex> lock(mutex_);
  State next;
  next.searching = on;
  if (on) {
    // the same search carried on where it stood: its ends' last levels say
    // what its next ones take
    if (search == search_ && depth == state_.depth) {
      next.split = state_.split;
    }
    next.depth = depth;
    search_ = search;
  } else {
    next.split = state_.split;
    next.depth = state_.depth;
    next.began = state_.began;
  }
  state_ = next;
  lastTaken_ = false;
  hit_ = false;
  waitMs_ = 0;
  tookUp_ = false;
  passBegins(0);
}

void SlideMoveTell::forget() {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.split = {};
}

void SlideMoveTell::passBegins(std::int64_t now) {
  state_.passSince = now;
  state_.expandedAt = 0;
  state_.mergeSince = 0;
  state_.flushMs = 0;
  lastTaken_ = false;
  threads_ = 0;
  writers_ = 0;
  writeThreadMs_ = 0;
  writeAt_ = now;
  state_.takenUp = 0;
  takenBytes_ = 0;
  done_.store(0, std::memory_order_relaxed);
  runBytes_.store(0, std::memory_order_relaxed);
}

void SlideMoveTell::begin(unsigned int ofSide, std::uint64_t level, bool visitedBeside) {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.began = slideClockMs();
  state_.stage = SlideMoveStage::Expanding;
  state_.made = false;
  state_.cut = true;
  state_.side = ofSide;
  state_.total = level;
  state_.pass = 1;
  state_.passes = 1;
  state_.visitedWhole = !visitedBeside;
  state_.passesDone = 0;
  state_.doneExpandMs = 0;
  state_.doneWriteMs = 0;
  state_.doneMergeMs = 0;
  state_.carried = false;
  hit_ = false;
  waitMs_ = 0;
  tookUp_ = false;
  keepable_ = false;
  laterPasses_ = true;
  doneBytes_ = 0;
  passBegins(state_.began);
}

void SlideMoveTell::keeping(bool can, bool laterPasses) {
  const std::lock_guard<std::mutex> lock(mutex_);
  keepable_ = can;
  laterPasses_ = laterPasses;
}

void SlideMoveTell::carriedOn() {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.carried = true;
}

void SlideMoveTell::tookUp(std::uint64_t n, std::uint64_t bytes) {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.takenUp = n;
  state_.carried = true;
  takenBytes_ = bytes;
  tookUp_ = true;
  done_.fetch_add(n, std::memory_order_relaxed);
}

void SlideMoveTell::pass(unsigned int which, unsigned int of, std::uint64_t doneBytes) {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.stage = SlideMoveStage::Expanding;
  // (an earlier pass's merges never keep the move whole: the next pass hears
  // a pause before its first block)
  state_.cut = true;
  state_.pass = which;
  state_.passes = of;
  doneBytes_ = doneBytes;
  passBegins(slideClockMs());
}

void SlideMoveTell::joined() {
  const std::lock_guard<std::mutex> lock(mutex_);
  threads_++;
}

void SlideMoveTell::accrue(std::int64_t now) {
  const std::uint64_t span = msBetween(writeAt_, now);
  if (state_.mergeSince != 0) {
    // (the pass's merges have begun: no thread of it writes a run)
  } else if (state_.expandedAt == 0) {
    writeThreadMs_ += span * writers_;
  } else if (writers_ > 0) {
    state_.flushMs += span;
  }
  writeAt_ = std::max(writeAt_, now);
}

std::uint64_t SlideMoveTell::writeShare(std::uint64_t threadMs) const {
  return threadMs / std::max(threads_, 1U);
}

void SlideMoveTell::writing(bool on) {
  const std::lock_guard<std::mutex> lock(mutex_);
  accrue(slideClockMs());
  if (on) {
    writers_++;
  } else if (writers_ > 0) {
    writers_--;
  }
}

void SlideMoveTell::settle() {
  if (state_.pass == state_.passes && lastTaken_ && state_.visitedWhole && !hit_) {
    state_.cut = false;
  }
}

void SlideMoveTell::tookLast() {
  const std::lock_guard<std::mutex> lock(mutex_);
  lastTaken_ = true;
  settle();
}

void SlideMoveTell::expanded() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (state_.expandedAt == 0) {
    const std::int64_t now = slideClockMs();
    accrue(now);
    state_.expandedAt = now;
  }
  if (!state_.visitedWhole && state_.stage == SlideMoveStage::Expanding) {
    state_.stage = SlideMoveStage::Visited;
  }
}

void SlideMoveTell::visitedMerged() {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.visitedWhole = true;
  settle();
}

void SlideMoveTell::hitGoal() {
  const std::lock_guard<std::mutex> lock(mutex_);
  hit_ = true;
  state_.cut = true;
}

void SlideMoveTell::merging() {
  const std::lock_guard<std::mutex> lock(mutex_);
  const std::int64_t now = slideClockMs();
  accrue(now);
  state_.mergeSince = now;
  if (state_.expandedAt == 0) {
    state_.expandedAt = state_.mergeSince;
  }
  state_.stage = SlideMoveStage::Merging;
  // (the expansion came back whole, the merge beside it with it: where a
  // level has no block for a thread to take, this is where it settles)
  state_.visitedWhole = true;
  lastTaken_ = true;
  settle();
}

void SlideMoveTell::passDone() {
  const std::lock_guard<std::mutex> lock(mutex_);
  const std::int64_t now = slideClockMs();
  // The pass's time to its merges: its expansion, of which the threads'
  // writing is told apart; then, to the merges' start, what the threads
  // still wrote, and the rest of it the wait for the merge into the visited
  // sets, which is no part of the split.
  const std::uint64_t expanding = msBetween(state_.passSince, state_.expandedAt);
  const std::uint64_t written = std::min(writeShare(writeThreadMs_), expanding);
  const std::uint64_t after = msBetween(state_.expandedAt, state_.mergeSince);
  const std::uint64_t flushed = std::min(state_.flushMs, after);
  state_.passesDone++;
  state_.doneExpandMs += expanding - written;
  state_.doneWriteMs += written + flushed;
  waitMs_ += after - flushed;
  state_.doneMergeMs += msBetween(state_.mergeSince, now);
}

void SlideMoveTell::goal() {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.stage = SlideMoveStage::Goal;
  state_.cut = true;
}

void SlideMoveTell::whole() {
  const std::lock_guard<std::mutex> lock(mutex_);
  // the tail: everything of the move that was neither a pass's expansion or
  // writing, nor the wait for the merge into the visited sets, nor a pass's
  // merges (what joins its parts, and what the level's end does with it)
  const std::uint64_t all = msBetween(state_.began, slideClockMs());
  const std::uint64_t apart =
      state_.doneExpandMs + state_.doneWriteMs + waitMs_ + state_.doneMergeMs;
  // (a move that went on from what a pause kept expanded only the rest of
  // a pass: its times say nothing of a whole level's, and the end keeps the
  // split it had)
  if (!tookUp_) {
    state_.split.at(state_.side == 0 ? 0 : 1) =
        SlideLevelSplit{.expandMs = state_.doneExpandMs,
                        .mergeMs = state_.doneMergeMs,
                        .passes = state_.passesDone,
                        .tailMs = all - std::min(all, apart),
                        .writeMs = state_.doneWriteMs,
                        .level = state_.total};
  }
  state_.stage = SlideMoveStage::None;
  state_.cut = false;
  state_.made = true;
  state_.depth++;
}

void SlideMoveTell::pastEnd() {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.made = false;
}

void SlideMoveTell::none() {
  const std::lock_guard<std::mutex> lock(mutex_);
  state_.stage = SlideMoveStage::None;
  state_.cut = false;
}

SlideMoveTell::State SlideMoveTell::snapshot() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  State now = state_;
  now.done = std::min(done_.load(std::memory_order_relaxed), now.total);
  // the pass's writing, with what is under way up to now
  std::uint64_t threadMs = writeThreadMs_;
  if (writers_ > 0 && state_.mergeSince == 0) {
    const std::uint64_t span = msBetween(writeAt_, slideClockMs());
    if (state_.expandedAt == 0) {
      threadMs += span * writers_;
    } else {
      now.flushMs += span;
    }
  }
  now.writeMs = writeShare(threadMs);
  // what a pause keeps of it (in a later pass's merges, the next pass halts
  // before its first block, and keeps the passes done: never of an end's
  // first level after a carry)
  const bool phase = now.stage == SlideMoveStage::Expanding ||
                     now.stage == SlideMoveStage::Visited ||
                     now.stage == SlideMoveStage::Merging;
  now.keeps = now.cut && keepable_ && !hit_ && phase &&
              (laterPasses_ || (now.pass <= 1 && now.stage != SlideMoveStage::Merging));
  now.heldBytes = held_.load(std::memory_order_relaxed);
  now.keptBytes = doneBytes_ + takenBytes_ + runBytes_.load(std::memory_order_relaxed);
  return now;
}

void SlideWindowEdgeProgress::tell(unsigned int levels, std::uint64_t count) {
  repeats.store(count, std::memory_order_relaxed);
  window.store(levels, std::memory_order_release);
}

void SlideWindowEdgeProgress::clear() {
  window.store(0, std::memory_order_release);
  repeats.store(0, std::memory_order_relaxed);
}

void SlideFolderUse::see(const std::filesystem::path& dir, bool offload) {
  if (dir.empty()) {
    return;
  }
  const std::filesystem::path d = dir.lexically_normal();
  const std::lock_guard<std::mutex> lock(mutex_);
  if (std::ranges::find(told_, d, &Told::dir) == told_.end()) {
    told_.push_back(Told{d, offload, 0});
  }
}

void SlideFolderUse::hold(const std::filesystem::path& dir, bool offload) {
  if (dir.empty()) {
    return;
  }
  const std::filesystem::path d = dir.lexically_normal();
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = std::ranges::find(told_, d, &Told::dir);
  if (it == told_.end()) {
    told_.push_back(Told{d, offload, 1});
  } else {
    it->held++;
  }
}

void SlideFolderUse::release(const std::filesystem::path& dir) {
  const std::filesystem::path d = dir.lexically_normal();
  const std::lock_guard<std::mutex> lock(mutex_);
  if (const auto it = std::ranges::find(told_, d, &Told::dir); it != told_.end() && it->held > 0) {
    it->held--;
  }
}

SlideFolderUse::Folders SlideFolderUse::folders() const {
  std::vector<Told> told;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    told = told_;
  }
  Folders out;
  for (const Told& t : told) {
    std::error_code ec;
    // (a folder that went, a narrower key's given up or one found whole, is
    // no longer the run's; one held is, made yet or not)
    if (t.held > 0 || std::filesystem::is_directory(t.dir, ec)) {
      (t.offload ? out.offload : out.work).push_back(t.dir.string());
    }
  }
  std::ranges::sort(out.work);
  std::ranges::sort(out.offload);
  return out;
}

void SlideFolderUse::clear() {
  const std::lock_guard<std::mutex> lock(mutex_);
  told_.clear();
}

void SlideCarryProgress::clear() {
  wroteAll();
  for (std::atomic<unsigned int>& cut : from) {
    cut.store(0, std::memory_order_relaxed);
  }
}

void SlideHalfProgress::end() {
  half.store(0, std::memory_order_release);
  since.store(0, std::memory_order_relaxed);
  moves.store(0, std::memory_order_relaxed);
  depth.store(0, std::memory_order_relaxed);
}

std::string bytesText(std::uint64_t bytes) {
  char t[32];
  if (bytes >= 1000000000ULL) {
    std::snprintf(t, sizeof(t), "%.2f GB", static_cast<double>(bytes) / 1e9);
  } else {
    std::snprintf(t, sizeof(t), "%.1f MB", static_cast<double>(bytes) / 1e6);
  }
  return t;
}

namespace {

// The folders in workDir whose saved searches carry the problem key `key`
// (savedFolders), sorted.
std::vector<std::string> foldersOfKey(std::uint64_t key, const std::string& workDir) {
  std::vector<std::string> out;
  if (workDir.empty()) {
    return out;
  }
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

// savedSummaryOf: what `folders` hold, each a saved search's own folder.
SlideSaved summaryOfFolders(const std::vector<std::string>& folders, bool bytes) {
  SlideSaved out;
  std::vector<std::string> away;
  for (const std::string& folder : folders) {
    SavedSearch st;
    if (!readState(folder, st, true)) {
      // (gone since foldersOfKey looked, or no state this version reads whole)
      continue;
    }
    out.folders.push_back(folder);
    for (const std::string& dir : st.offloadDirs) {
      if (std::ranges::find(away, dir) == away.end()) {
        away.push_back(dir);
      }
    }
    if (out.folders.size() == 1 ||
        std::uint64_t{st.side[0].depth} + st.side[1].depth >
            std::uint64_t{out.depth[0]} + out.depth[1]) {
      out.depth = {st.side[0].depth, st.side[1].depth};
      out.bothEnds = st.bidirectional;
    }
  }
  out.offloaded = away.size();
  out.folders.insert(out.folders.end(), away.begin(), away.end());
  if (bytes) {
    const std::vector<std::filesystem::path> paths(out.folders.begin(), out.folders.end());
    out.bytes = folderFileBytes(paths);
  }
  return out;
}

// savedSummary of the saved searches that carry the problem key `key`.
SlideSaved summaryOfKey(std::uint64_t key, const std::string& workDir, bool bytes) {
  return summaryOfFolders(foldersOfKey(key, workDir), bytes);
}

}  // namespace

std::vector<std::string> savedFolders(const Puzzle& puzzle, const Problem& problem,
                                      const std::string& workDir) {
  if (!problem.resultValid()) {
    return {};
  }
  return foldersOfKey(problemKeyOf(puzzle, problem), workDir);
}

std::vector<std::string> savedFoldersNamed(std::uint64_t name, const std::string& workDir) {
  // (0 is the name of a problem without a result: it has no saved search)
  return name == 0 ? std::vector<std::string>{} : foldersOfKey(name, workDir);
}

std::vector<std::string> savedOffloadFolders(const std::string& folder) {
  std::vector<std::string> out;
  for (const std::filesystem::path& d : offloadFoldersOf(folder)) {
    out.push_back(d.string());
  }
  return out;
}

std::string savedCutFolder(const Puzzle& puzzle, const Problem& problem,
                           const std::string& workDir) {
  for (const std::string& folder : savedFolders(puzzle, problem, workDir)) {
    SavedSearch st;
    // (the signature says it: the first bytes of the state are enough)
    if (readState(folder, st, false) && st.cutForSwitch) {
      return folder;
    }
  }
  return "";
}

std::uint64_t savedSearchesKey(const Puzzle& puzzle, const Problem& problem) {
  return problem.resultValid() ? problemKeyOf(puzzle, problem) : 0;
}

SlideSaved savedSummary(const Puzzle& puzzle, const Problem& problem,
                        const std::string& workDir, bool bytes) {
  if (!problem.resultValid()) {
    return {};
  }
  return summaryOfKey(problemKeyOf(puzzle, problem), workDir, bytes);
}

SlideSaved savedSummaryNamed(std::uint64_t name, const std::string& workDir, bool bytes) {
  // (0 is the name of a problem without a result: it has no saved search)
  return name == 0 ? SlideSaved{} : summaryOfKey(name, workDir, bytes);
}

SlideSaved savedSummaryOf(const std::vector<std::string>& folders, bool bytes) {
  return summaryOfFolders(folders, bytes);
}

bool pausedWithNothingSaved(const Puzzle& puzzle, const Problem& problem,
                            const std::string& workDir) {
  return problem.getSolveState() == ProblemState::Solving && !problem.getPending().empty() &&
         problem.getNumAssemblies() == 0 && problem.getNumSolutions() == 0 &&
         savedFolders(puzzle, problem, workDir).empty();
}

namespace {

// solveLockPath of the problem whose saved searches carry the key `key`.
std::filesystem::path lockPathOfKey(std::uint64_t key, const std::string& workDir) {
  char name[40];
  std::snprintf(name, sizeof(name), "solve-%016llx.lock", static_cast<unsigned long long>(key));
  return std::filesystem::path(workDir) / name;
}

}  // namespace

std::string solveLockPath(const Puzzle& puzzle, const Problem& problem,
                          const std::string& workDir) {
  if (workDir.empty() || !problem.resultValid()) {
    return "";
  }
  return lockPathOfKey(problemKeyOf(puzzle, problem), workDir).string();
}

void discardSaved(const Puzzle& puzzle, const Problem& problem, const std::string& workDir) {
  for (const std::string& dir : savedFolders(puzzle, problem, workDir)) {
    // its levels in an offload folder with it (decision 0050)
    removeSearchFolder(dir);
  }
  if (workDir.empty() || !problem.resultValid()) {
    return;
  }
  // and what is left of a saved search of the problem whose deletion was
  // cut short (removeSearchFolder; the program killed while a search
  // deleted the saved search it was made from): no saved search any more,
  // so not listed above
  for (const std::filesystem::path& dir : cutShortFolders(workDir, problemKeyOf(puzzle, problem))) {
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
               diskPercent, diskMinFree, offload, compression, failWriteAt, failWriteOnce,
               pretendDiskBytes, oneEnd, legacy, likePiecesApart, packing, minKeyBits,
               gridStopsApart, plainKeys, maxDepth, window, meetingOnly, windowFromSaved, ranked,
               relaxed, parts, wallExtra, thinWall, keepSaved, freeDisk, relaxedFromWindow,
               dropHalfBuilt, rankedDefault, flushPaceMs, keepNothing] = settings;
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
  // - failWriteAt, failWriteOnce, pretendDiskBytes: the tests' failing and small disks;
  // - oneEnd: a saved search with a goal end is carried on with it, and one from the
  //   start alone on a grid is found under its own name (slideAttempts); but for the
  //   window and the relaxed puzzle, which it turns off;
  // - maxDepth: a search stopped at a depth is carried on with a larger one, or none;
  // - meetingOnly: the same search, to where its ends meet; what it does there (ends,
  //   or goes on with the path's halves) is no part of what was searched;
  // - windowFromSaved: where the search with a window begins (made from a saved search that
  //   keeps every level), not which search it is: it is saved under the window's name.
  // - parts: how many passes a level is made in; the levels are the same, so a saved
  //   search is carried on with any number;
  // - wallExtra: how many levels of a saved search that keeps every level are taken
  //   along when the relaxed puzzle's search is made from it (windowFromSaved), not
  //   which search that is;
  // - thinWall: the tests' thinner wall for the first level of such a search;
  // - keepSaved: whether the saved search a search with a window was made from is
  //   kept or deleted once no longer needed: what becomes of that search, not which
  //   this one is.
  // - freeDisk: whether the saved search a search with a window is made from is cut
  //   to the levels the switch takes first, where the disk is short: the same.
  // - relaxedFromWindow: whether the relaxed puzzle's search is made from the board's
  //   own saved search with its window (the later relaxed switch): where it begins,
  //   as windowFromSaved, not which search it is.
  // - dropHalfBuilt: whether the work a pause kept of a move is dropped as the saved
  //   search is taken up: what becomes of that work, not which search this is.
  // - rankedDefault: ranked keys where they fit. The name follows the keys the search
  //   runs in (searchKeyOf: in ranked keys the ranked search's name, in any other the
  //   name it had without this), and a saved search is found under either
  //   (triesRanked), so Continue with the same options never begins beside one. Only
  //   SlidingOptions::packedKeys turns it off, an A/B switch of the command line.
  // - flushPaceMs, keepNothing: the tests' slower keeping of a move's work at a
  //   pause, and a pause that keeps none of it.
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
  const bool nested = options.nested || options.partialNested;
  const bool onGrid = nested && (options.grid > 1 || grid > 1);
  // Efficiency mode is the relaxed puzzle and newest moves only together,
  // where it applies (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model"):
  // the same settings, so the same names
  const bool efficient = efficiencyApplies(options, grid);
  const bool relaxedAsked = efficient || (options.relaxedPuzzle && onGrid);
  if (relaxedAsked) {
    // with windowFromSaved too: the board's own saved search is carried on
    // as the relaxed puzzle's (docs/SLIDE-RELAXED-SWITCH-PLAN.md); its keys
    // are ranked, and asked for so as Efficiency mode asked for them
    s.ranked = true;
    s.relaxed = true;
  }
  if ((efficient || (options.newestOnly && nested)) && s.window == 0) {
    // (a window of 3 on a grid, Efficiency mode's; 4 for a full search)
    s.window = freeDiskWindow(onGrid ? (options.grid > 1 ? options.grid : grid) : 0);
  }
  // (its levels in as many parts as the disk needs: every search's
  // default, parts 0, a number asked for kept)
  if (!relaxedAsked && kSlideRankedByDefault && onGrid && !options.packedKeys) {
    // where Efficiency mode would apply but for its box: ranked keys where
    // the search goes from both ends on a board with a cell model, and the
    // search named as before everywhere else (decision 0053's follow-up)
    s.rankedDefault = true;
  }
  return s;
}

bool windowApplies(const SlidingOptions& options, int grid) {
  return slideSettingsFor(options, grid).window != 0;
}

SlidingOptions windowOptionsOf(const SlidingOptions& options, int grid) {
  if (windowApplies(options, grid)) {
    return options;
  }
  SlidingOptions mode = options;
  mode.efficiency = true;
  return mode;
}

SlidingOptions fullOptionsOf(const SlidingOptions& options, bool relaxedOff) {
  SlidingOptions full = options;
  full.efficiency = false;
  full.newestOnly = false;
  full.windowFromSaved = false;
  full.relaxedFromWindow = false;
  if (relaxedOff) {
    full.relaxedPuzzle = false;
  }
  return full;
}

SlideSearch slideSearchFor(const SlidingOptions& options, int grid) {
  SlideSearch s;
  static_cast<SlideSettings&>(s) = slideSettingsFor(options, grid);
  s.grid = options.grid > 1 ? options.grid : grid > 1 ? grid : 0;
  if (options.packedKeys) {
    SlidingOptions byDefault = options;
    byDefault.packedKeys = false;
    s.packedKeysAsked = slideSettingsFor(byDefault, grid).rankedDefault;
  }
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

namespace {

// slideRelaxedWhy in one key: nullopt when the tables do not fit it (a
// wider key may), else why the board has no relaxed puzzle (empty: it has).
template <class Key>
std::optional<std::string> relaxedIn(const Voxel& tray, const SlideSetup& setup) {
  SlideSpace<Key> space;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  if (space.build(tray, setup.cells, setup.outlines, true, false, setup.initial, goals, false,
                  false, setup.stops, false, false, false, false, true)) {
    return std::string();
  }
  if (space.unrelaxedWhy.empty()) {
    return std::nullopt;
  }
  return space.unrelaxedWhy;
}

}  // namespace

std::string slideRelaxedWhy(const Puzzle& puzzle, const Problem& problem) {
  const SlideGrid grid = slideGridFor(puzzle, problem);
  if (grid.size <= 1) {
    return "the board fits no grid";
  }
  std::string why;
  const std::optional<std::vector<TrayCell>> at = startLayout(puzzle, problem, &why);
  if (!at) {
    return why.empty() ? "the starts place no whole layout" : why;
  }
  // the layout as a start assembly: each piece as drawn, placed by its
  // hotspot (the lowest corner less its lowest cell's offset), part by
  // part, copy by copy, as layoutPieces and a solve number them
  Assembly start(puzzle.getGridType());
  const std::vector<LayoutPiece> pieces = layoutPieces(problem);
  for (std::size_t i = 0; i < pieces.size() && i < at->size(); i++) {
    const Cell3List cells = cellsOf(problem.partShape(puzzle, pieces[i].part));
    if (cells.empty()) {
      return "a piece has no cells";
    }
    Cell3 low = cells.front();
    for (const Cell3& c : cells) {
      low = {std::min(low.x, c.x), std::min(low.y, c.y), std::min(low.z, c.z)};
    }
    const TrayCell& p = (*at)[i];
    start.addPlacement(0, p[0] - low.x, p[1] - low.y, p[2] - low.z);
  }
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    return "the starts place no whole layout";
  }
  setup.shapes(tray, true, grid.size);
  for (const auto& in : {relaxedIn<std::uint64_t>,
#ifdef __SIZEOF_INT128__
                         relaxedIn<WideKey>,
#else
                         relaxedIn<BigKey<2>>,
#endif
                         relaxedIn<BigKey<3>>, relaxedIn<BigKey<4>>, relaxedIn<BigKey<8>>}) {
    if (std::optional<std::string> found = in(tray, setup)) {
      return *found;
    }
  }
  return "the tables fit no key";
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
  search.carriedFrom = {};
  search.carriedVisited = 0;
  search.meeting.reset();
  search.savedAsStopped = false;
  search.levelCut = false;
  search.windowEdgeRepeats = 0;
  search.convertedFrom.clear();
  search.convertedWindow = 0;
  search.freed.reset();
  search.fromSavedRefused = false;
  search.cutFrom.clear();
  search.cutFreedBytes = 0;
  search.boardWindowWhy.clear();
  search.wallRepeats.clear();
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
    sayRankedLeftAlone(board, search);
    searched = searchSplit(board, search, kMaxSplits, path);
    // a search that keeps every level stopped for the disk, saved: what
    // Free Disk and Continue would do with it
    if (search.outcome == SlideOutcome::Disk && search.saved && search.diskStop) {
      freeDiskOffers(puzzle, problem, start, search, *search.diskStop);
    }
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
    return eachKey(search, a.loose, triesRanked(search, a.savedOnly), triesRelaxed(search),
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
// finds one; with windowFromSaved, also one it would be made from). With
// `folder`, the folder of the saved search found is told (tableProbe's).
bool savedSearchOf(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                   const SlideSearch& search, std::string* folder = nullptr) {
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
           eachKey(search, a.loose, triesRanked(search, a.savedOnly), triesRelaxed(search),
                   [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool relaxed) {
                     return tableProbe<Key>(board, a.form(pack, ranked, relaxed), true, search,
                                            folder);
                   }) == Tabled::Searched;
  });
}

// pendingSavedAs; with `folders`, those of the saved searches it found as
// what it answers, of every start waiting for its search, each once, in
// the order of the starts (set only where the answer is not None).
SlideSavedAs pendingSaved(const Puzzle& puzzle, const Problem& problem,
                          const SlidingOptions& options, std::vector<std::string>* folders) {
  if (problem.getPending().empty() || savedFolders(puzzle, problem, options.workDir).empty()) {
    return SlideSavedAs::None;
  }
  const int grid = searchGrid(puzzle, problem, options);
  // `earlier`: the window and keys named without the relaxed puzzle, as a
  // search made from a saved one was before it was carried on as the
  // relaxed puzzle's, and as newest moves only saves the board's own search
  // (SlideSavedAs::Window)
  const auto saved = [&](const SlidingOptions& with, bool earlier) {
    SlidingOptions o = with;
    o.windowFromSaved = false;
    SlideSearch search = slideSearchFor(o, grid);
    if (earlier) {
      search.relaxed = false;
    }
    // the search's own saved search only: not one it would be made from
    search.windowFromSaved = false;
    search.resume = true;
    if (folders == nullptr) {
      return std::ranges::any_of(problem.getPending(), [&](const PendingAssembly& p) {
        return savedSearchOf(puzzle, problem, p.assembly, search);
      });
    }
    // (every start's, not the first found alone)
    bool any = false;
    std::vector<std::string> found;
    for (const PendingAssembly& p : problem.getPending()) {
      std::string folder;
      if (savedSearchOf(puzzle, problem, p.assembly, search, &folder)) {
        any = true;
        if (!folder.empty() && std::ranges::find(found, folder) == found.end()) {
          found.push_back(std::move(folder));
        }
      }
    }
    if (any) {
      *folders = std::move(found);
    }
    return any;
  };
  // newest moves only as these options keep it, else as Efficiency mode did
  const SlidingOptions mode = windowOptionsOf(options, grid);
  if (windowApplies(mode, grid)) {
    if (saved(mode, false)) {
      return SlideSavedAs::Efficiency;
    }
    if (saved(mode, true)) {
      return SlideSavedAs::Window;
    }
  }
  // every level kept: of these options' puzzle, or of the board's own where
  // they ask for the relaxed puzzle (a switch makes that one from it)
  if (!saved(fullOptionsOf(options, false), false) &&
      !(options.relaxedPuzzle && saved(fullOptionsOf(options, true), false))) {
    return SlideSavedAs::None;
  }
  // (a start's search that keeps every level is the only kind ever cut)
  return savedCutFolder(puzzle, problem, options.workDir).empty() ? SlideSavedAs::Full
                                                                  : SlideSavedAs::Cut;
}

}  // namespace

SlideSavedAs pendingSavedAs(const Puzzle& puzzle, const Problem& problem,
                            const SlidingOptions& options) {
  return pendingSaved(puzzle, problem, options, nullptr);
}

bool pendingSavedNamed(const Puzzle& puzzle, const Problem& problem,
                       const SlidingOptions& options) {
  if (problem.getPending().empty() || savedFolders(puzzle, problem, options.workDir).empty()) {
    return false;
  }
  SlideSearch search = slideSearchFor(options, searchGrid(puzzle, problem, options));
  // the search's own saved search only: not one it would be made from
  search.windowFromSaved = false;
  search.resume = true;
  return std::ranges::any_of(problem.getPending(), [&](const PendingAssembly& p) {
    return savedSearchOf(puzzle, problem, p.assembly, search);
  });
}

SlideHalfBuiltFit halfBuiltFit(const SlideHalfBuiltRoom& room, std::uint64_t budget,
                               std::optional<std::uint64_t> free) {
  SlideHalfBuiltFit fit;
  // the levels as they were before the move began: its runs are never held
  // to the budget (the disk check between two levels counts the files there)
  const std::uint64_t levels = room.usedBytes - std::min(room.usedBytes, room.keptBytes);
  if (levels > budget) {
    fit.fits = false;
    fit.byLimit = true;
    fit.needBytes = room.restBytes;
    return fit;
  }
  if (!free) {
    return fit;
  }
  const std::uint64_t held = room.reserveBytes + room.memoryBytes;
  fit.needBytes = held + room.restBytes;
  fit.freeBytes = *free;
  if (*free >= fit.needBytes) {
    return fit;
  }
  fit.fits = false;
  // dropped, the kept files are free space again, and the move needs what
  // it needs made in the most passes it may be
  fit.dropMakesRoom = *free + room.keptBytes >= held + room.anewBytes;
  return fit;
}

std::optional<SlideHalfBuilt> halfBuiltIn(const std::string& folder) {
  if (folder.empty()) {
    return std::nullopt;
  }
  const std::filesystem::path dir(folder);
  SavedParts p;
  SavedSearch st;
  if (!readSavedParts(dir, p) || !readState(dir, st, true) || st.met || st.cutForSwitch) {
    return std::nullopt;
  }
  // of the state beside it, as LevelSearch::takeUpKept checks it (but for
  // the sets themselves, which it opens)
  if (p.problemKey != st.problemKey || p.searchKey != st.searchKey || p.end > 1 ||
      (p.end == 1 && !st.bidirectional) || p.passes == 0) {
    return std::nullopt;
  }
  const SavedSide& side = st.side[p.end];
  std::error_code ec;
  const std::uintmax_t curBytes = std::filesystem::file_size(dir / p.cur, ec);
  if (p.depth != side.depth || p.cur != side.cur || side.curAt != 0 || ec ||
      curBytes != p.curBytes ||
      (side.carriedFrom != 0 && side.depth == side.carriedFrom && p.nextPass != 0) ||
      (p.otherDepth && *p.otherDepth != st.side[1 - p.end].depth)) {
    return std::nullopt;
  }
  std::vector<const std::vector<std::pair<std::string, std::uint64_t>>*> lists = {&p.parts};
  if (p.blocks) {
    lists.push_back(&p.blocks->runs);
    lists.push_back(&p.blocks->oneWay);
  }
  for (const auto* list : lists) {
    for (const auto& [name, keys] : *list) {
      const std::filesystem::path file(name);
      if (name.empty() || file.filename() != file || !std::filesystem::is_regular_file(dir / file, ec)) {
        return std::nullopt;
      }
    }
  }
  SlideHalfBuilt h;
  h.folder = folder;
  h.move = std::uint64_t{st.side[0].depth} + st.side[1].depth + 1;
  h.end = p.end;
  h.bytes = savedPartsBytes(dir);
  h.passes = p.passes;
  h.passesDone = p.nextPass;
  h.blockKeys = p.blocks ? p.blocks->keys : 0;
  h.levelKeys = p.curKeys;
  if (p.curKeys != 0) {
    h.share = std::min(1.0, (static_cast<double>(p.nextPass) * static_cast<double>(p.curKeys) +
                             static_cast<double>(h.blockKeys)) /
                                (static_cast<double>(p.passes) * static_cast<double>(p.curKeys)));
  }
  return h;
}

std::optional<SlideHalfBuilt> pendingHalfBuilt(const Puzzle& puzzle, const Problem& problem,
                                               const SlidingOptions& options) {
  std::vector<std::string> folders;
  if (pendingSaved(puzzle, problem, options, &folders) == SlideSavedAs::None) {
    return std::nullopt;
  }
  for (const std::string& folder : folders) {
    if (std::optional<SlideHalfBuilt> h = halfBuiltIn(folder)) {
      return h;
    }
  }
  return std::nullopt;
}

SlideHalfBuiltFit halfBuiltFitNow(const SlidingOptions& options, const SlideHalfBuiltStop& stop) {
  const std::filesystem::path parent = std::filesystem::path(stop.folder).parent_path();
  // the disk settings as LevelSearch::setDiskBudget and reserve take them
  SlideSearch search = slideSearchFor(options, 1);
  SlideHalfBuiltRoom room = stop.room;
  room.reserveBytes = std::max(search.diskReserve, search.diskMinFree);
  const std::uint64_t budget = searchDiskFor(search, parent, room.ownBytes).disk.bytes;
  std::optional<std::uint64_t> free = availableDiskBytes(parent);
  if (free && options.pretendDiskBytes != 0) {
    free = std::min(*free, options.pretendDiskBytes -
                               std::min(options.pretendDiskBytes, room.usedBytes));
  }
  return halfBuiltFit(room, budget, free);
}

Result<SlideDropped> dropHalfBuilt(const std::string& folder, const std::string& workDir,
                                   const std::vector<std::string>& running) {
  SavedSearch st;
  if (folder.empty() || workDir.empty() || !readState(folder, st, false)) {
    return SlideDropped{};
  }
  // the lock a solve of the search's problem holds while it runs
  // (solveLockPath); a solve of the caller's own that runs without it (none
  // to be had: SolveSession::lockSearches goes on) is told by `running`
  const std::filesystem::path lockPath = lockPathOfKey(st.problemKey, workDir);
  const auto runs = [&](const std::string& other) {
    return !other.empty() &&
           std::filesystem::path(other).lexically_normal() == lockPath.lexically_normal();
  };
  const std::string pauseFirst = "the search in " + folder +
                                 " is running: pause it first, then drop its half-built move";
  if (std::ranges::any_of(running, runs)) {
    return fail(Errc::InvalidState, pauseFirst);
  }
  FileLock lock;
  switch (lock.tryAcquire(lockPath)) {
    case FileLock::Outcome::Held:
      break;
    case FileLock::Outcome::Busy:
      return fail(Errc::InvalidState, pauseFirst);
    case FileLock::Outcome::Failed:
      return fail(Errc::IoError, "the half-built move in " + folder +
                                     " is not dropped: the lock that keeps it from a solve of "
                                     "it (" + lockPath.string() +
                                     ") could not be taken, so one may be running");
  }
  const std::optional<SlideHalfBuilt> h = halfBuiltIn(folder);
  if (!h) {
    return SlideDropped{};
  }
  dropSavedParts(folder);
  std::error_code ec;
  if (std::filesystem::exists(std::filesystem::path(folder) / kPartsFile, ec)) {
    return fail(Errc::IoError, "the half-built move in " + folder + " could not be deleted");
  }
  io::syncFolder(folder);
  return SlideDropped{.dropped = true, .freed = h->bytes};
}

namespace {

// The members of SlidingOptions that the Solver's boxes set and that name
// a search (foundSaved), in the Solver tab's order.
struct SlideBoxes {
  bool nested = false;
  bool partialNested = false;
  bool verticalMoves = false;
  bool anyOrientation = false;
  bool mirroredOrientations = false;
  bool optimizedPaths = false;
  bool relaxed = false;
};

// The boxes as these options set them, each only where it plays a part
// (partially nested slides bring nested slides, mirrored orientations need
// any orientation, the relaxed puzzle nested slides and optimized paths);
// Efficiency mode is the relaxed puzzle.
SlideBoxes boxesOf(const SlidingOptions& o) {
  SlideBoxes b;
  b.nested = o.nested || o.partialNested;
  b.partialNested = o.partialNested;
  b.verticalMoves = o.verticalMoves;
  b.anyOrientation = o.anyOrientation;
  b.mirroredOrientations = o.anyOrientation && o.mirroredOrientations;
  b.optimizedPaths = o.optimizedPaths || o.grid > 1;
  b.relaxed = (o.relaxedPuzzle || o.efficiency) && b.nested && b.optimizedPaths;
  return b;
}

std::array<bool, 7> boxValues(const SlideBoxes& b) {
  return {b.nested,         b.partialNested,  b.verticalMoves, b.anyOrientation,
          b.mirroredOrientations, b.optimizedPaths, b.relaxed};
}

// `options` with the boxes `b`, the rest as they are: Efficiency mode read
// as the storage it gave (newest moves only), its type being a box here.
SlidingOptions withBoxes(const SlidingOptions& options, const SlideBoxes& b) {
  SlidingOptions o = options;
  o.newestOnly = options.newestOnly || options.efficiency;
  o.efficiency = false;
  o.nested = b.nested;
  o.partialNested = b.partialNested;
  o.verticalMoves = b.verticalMoves;
  o.anyOrientation = b.anyOrientation;
  o.mirroredOrientations = b.mirroredOrientations;
  o.optimizedPaths = b.optimizedPaths;
  if (!b.optimizedPaths) {
    o.grid = 0;
  }
  o.relaxedPuzzle = b.relaxed;
  return o;
}

// What of these options names a search as the boxes set it (SlideNaming's
// members of the boxes, as the search reads them on this board: the grid
// optimized paths find, none where it fits none), the rest at their
// defaults: two option sets name the same search but for their storage
// and the A/B switches when namesDiffer of these is empty.
SlideNaming boxNaming(const Puzzle& puzzle, const Problem& problem, const SlidingOptions& o) {
  SlidingOptions plain = fullOptionsOf(o, false);
  plain.relaxedPuzzle = o.relaxedPuzzle || o.efficiency;
  const SlideNaming n = slideNaming(plain, searchGrid(puzzle, problem, plain));
  SlideNaming out;
  out.nested = n.nested;
  out.partialNested = n.partialNested;
  out.verticalMoves = n.verticalMoves;
  out.anyOrientation = n.anyOrientation;
  out.mirroredOrientations = n.mirroredOrientations;
  out.grid = n.grid;
  out.relaxed = n.relaxed;
  return out;
}

SlideSearchType typeOf(bool relaxed, int grid) {
  return relaxed ? SlideSearchType::Relaxed
                 : (grid > 1 ? SlideSearchType::Optimized : SlideSearchType::Full);
}

// The type of what pendingSavedAs found as `as` under `o`: its window as
// windowOptionsOf keeps it (Efficiency mode's is the relaxed puzzle's), the
// board's own window (Window), or a search that keeps every level of these
// options' puzzle, else, where they ask for the relaxed puzzle, of the
// board's own (Full, Cut).
SlideSearchType savedType(const Puzzle& puzzle, const Problem& problem, const SlidingOptions& o,
                          SlideSavedAs as) {
  const int grid = searchGrid(puzzle, problem, o);
  switch (as) {
    case SlideSavedAs::Efficiency:
      return typeOf(slideSettingsFor(windowOptionsOf(o, grid), grid).relaxed, grid);
    case SlideSavedAs::Window:
      return typeOf(false, grid);
    case SlideSavedAs::Full:
    case SlideSavedAs::Cut:
    case SlideSavedAs::None:
      break;
  }
  const bool relaxed = boxNaming(puzzle, problem, o).relaxed;
  return typeOf(relaxed && pendingSavedNamed(puzzle, problem, fullOptionsOf(o, false)), grid);
}

// The sets of boxes nearest `shown`, never `shown` itself: fewest boxes
// changed first, then by the first box changed, in the Solver tab's order
// (the order the Solver's probes once had, with the relaxed puzzle after
// optimized paths). Partially nested only with nested, mirrored only with
// any orientation, the relaxed puzzle only with both nested and optimized
// paths, as the boxes allow.
std::vector<SlideBoxes> nearestBoxes(const SlideBoxes& shown) {
  struct Near {
    SlideBoxes boxes;
    int changed = 0;
    int first = 0;
  };
  std::vector<Near> all;
  const std::array<bool, 7> now = boxValues(shown);
  for (const int nest : {0, 1, 2}) {
    for (const bool vertical : {false, true}) {
      for (const int turns : {0, 1, 2}) {
        for (const int type : {0, 1, 2}) {
          if (type == 2 && nest == 0) {
            continue;
          }
          SlideBoxes b;
          b.nested = nest > 0;
          b.partialNested = nest == 2;
          b.verticalMoves = vertical;
          b.anyOrientation = turns > 0;
          b.mirroredOrientations = turns == 2;
          b.optimizedPaths = type > 0;
          b.relaxed = type == 2;
          const std::array<bool, 7> v = boxValues(b);
          Near n{b, 0, -1};
          for (std::size_t i = 0; i < v.size(); i++) {
            if (v.at(i) != now.at(i)) {
              n.changed++;
              n.first = n.first < 0 ? static_cast<int>(i) : n.first;
            }
          }
          if (n.changed > 0) {
            all.push_back(n);
          }
        }
      }
    }
  }
  std::ranges::stable_sort(all, [](const Near& a, const Near& b) {
    return a.changed != b.changed ? a.changed < b.changed : a.first < b.first;
  });
  std::vector<SlideBoxes> out;
  out.reserve(all.size());
  for (const Near& n : all) {
    out.push_back(n.boxes);
  }
  return out;
}

}  // namespace

std::optional<SlideFound> foundSaved(const Puzzle& puzzle, const Problem& problem,
                                     const SlidingOptions& options, const SlidingOptions* run) {
  if (problem.getPending().empty() || savedFolders(puzzle, problem, options.workDir).empty() ||
      pendingSavedAs(puzzle, problem, options) != SlideSavedAs::None) {
    return std::nullopt;
  }
  const SlideNaming shown = boxNaming(puzzle, problem, options);
  // each search's naming once (optimized paths on a board that fits no
  // grid name what they name off), never the options' own
  std::vector<SlideNaming> tried{shown};
  const auto found = [&](const SlideBoxes& b) -> std::optional<SlideFound> {
    SlidingOptions o = withBoxes(options, b);
    const SlideNaming naming = boxNaming(puzzle, problem, o);
    if (std::ranges::any_of(tried, [&](const SlideNaming& t) {
          return namesDiffer(t, naming).empty();
        })) {
      return std::nullopt;
    }
    tried.push_back(naming);
    const SlideSavedAs as = pendingSavedAs(puzzle, problem, o);
    const SlideSearchType type = typeOf(naming.relaxed, naming.grid);
    if (as == SlideSavedAs::None || savedType(puzzle, problem, o, as) != type) {
      return std::nullopt;
    }
    return SlideFound{std::move(o), type, as, namesDiffer(naming, shown), {}};
  };
  // the found search's own folders, not the problem's other saved searches
  const auto withFolders = [&](SlideFound f) {
    (void)pendingSaved(puzzle, problem, f.options, &f.folders);
    return f;
  };
  if (run != nullptr) {
    if (std::optional<SlideFound> f = found(boxesOf(*run))) {
      return withFolders(std::move(*f));
    }
  }
  for (const SlideBoxes& b : nearestBoxes(boxesOf(options))) {
    if (std::optional<SlideFound> f = found(b)) {
      return withFolders(std::move(*f));
    }
  }
  return std::nullopt;
}

std::string otherSearchRefusal(const std::vector<std::string_view>& differ) {
  std::string names;
  for (const std::string_view name : differ) {
    names.append(names.empty() ? "" : ", ").append(name);
  }
  return "the paused search was made with other search options (" + names +
         "): set them as they were to carry it on; to search with these instead, Abort, then "
         "Solve";
}

SlideCarryPlan slideCarryPlan(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                              const SlideSearch& search) {
  SlideCarryPlan out;
  const SlideNaming naming = slideNaming(search, search.grid);
  // what findSlidePath asks before its table searches
  if (!search.windowFromSaved || search.legacy || !search.resume || !problem.resultValid()) {
    return out;
  }
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  if (!setup.place(puzzle, problem, start) || setup.goals->all(setup.initial)) {
    return out;
  }
  setup.shapes(tray, naming.nested, naming.grid);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const SlideBoard board{puzzle, problem,       tray,  setup.cells, setup.outlines,
                         naming, setup.initial, goals, setup.stops};
  // searchTables, step by step
  const bool resumeSaved = naming.grid > 1 && !savedFolders(puzzle, problem, search.workDir).empty();
  // what tableCarry goes through, as searchTables would
  const auto attempts = [&](const SlideBoard& b, const SlideSearch& s, SlideCarryPlan& plan) {
    for (const SlideAttempt& a : slideAttempts(s, naming.nested, resumeSaved)) {
      const Tabled done =
          eachKey(s, a.loose, triesRanked(s, a.savedOnly), triesRelaxed(s),
                  [&]<class Key>(std::type_identity<Key>, bool pack, bool ranked, bool relaxed) {
                    return tableCarry<Key>(b, a.form(pack, ranked, relaxed), a.savedOnly, s,
                                           plan);
                  });
      if (done == Tabled::Searched) {
        break;
      }
    }
  };
  if (resumeSaved && naming.relaxed && naming.window != 0 && !savedAsNamed(board, search) &&
      !(search.relaxedFromWindow && relaxedFromWindowFound(board, search))) {
    // a search made from a saved one before such a search was carried on as
    // the relaxed puzzle's is carried on as it is: nothing is made (only
    // what it was made from told, `madeFrom`); with relaxedFromWindow it is
    // made into the relaxed puzzle's (tableCarry)
    SlideNaming earlierNaming = naming;
    earlierNaming.relaxed = false;
    const SlideBoard earlier{puzzle,  problem,       tray,  setup.cells, setup.outlines,
                             earlierNaming, setup.initial, goals, setup.stops};
    SlideSearch asEarlier = search;
    asEarlier.relaxed = false;
    if (savedAsNamed(earlier, asEarlier)) {
      SlideCarryPlan made;
      attempts(earlier, asEarlier, made);
      out.madeFrom = std::move(made.madeFrom);
      out.madeInto = std::move(made.madeInto);
      return out;
    }
  }
  attempts(board, search, out);
  return out;
}

SlideCarryPlan pendingCarryPlan(const Puzzle& puzzle, const Problem& problem,
                                const SlidingOptions& options) {
  SlideCarryPlan out;
  if (problem.getPending().empty() || savedFolders(puzzle, problem, options.workDir).empty()) {
    return out;
  }
  const int grid = searchGrid(puzzle, problem, options);
  // the switch these options ask for, else Efficiency mode's (as before the
  // search type and its storage were apart)
  SlidingOptions mode = windowOptionsOf(options, grid);
  mode.windowFromSaved = true;
  if (!windowApplies(mode, grid)) {
    return out;
  }
  SlideSearch search = slideSearchFor(mode, grid);
  search.resume = true;
  for (const PendingAssembly& p : problem.getPending()) {
    SlideCarryPlan plan = slideCarryPlan(puzzle, problem, p.assembly, search);
    if (plan.carryOn != SlideCarryOn::None) {
      return plan;
    }
    if (out.why.empty()) {
      out.why = std::move(plan.why);
    }
  }
  return out;
}

void freeDiskOffers(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                    const SlideSearch& full, SlideDiskStop& stop) {
  stop.freeDisk.reset();
  stop.freeDiskRelaxed.reset();
  if (full.window != 0 || !(full.nested || full.partialNested) || full.oneEnd || full.legacy ||
      full.workDir.empty()) {
    return;
  }
  // the switch to newest moves only, from the saved search `full` names:
  // with `relaxed` the one Efficiency mode makes with windowFromSaved
  // (slideSettingsFor: ranked keys, the relaxed puzzle); else the window of
  // `full`'s own puzzle in its keys (ranked as `full` asks, by name or by
  // default; asked for by name on a board without them, they would name a
  // window that no saved search is found for), a window of 4 for a full
  // search (answer 4 of docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md)
  const auto plan = [&](bool relaxed) {
    SlideSearch to;
    static_cast<SlideSettings&>(to) = full;
    // (and what of the search's own fields its room counts)
    to.grid = full.grid;
    to.diskReserve = full.diskReserve;
    to.copySavedLevels = full.copySavedLevels;
    to.window = relaxed ? kSlideEfficiencyWindow : freeDiskWindow(full.grid);
    to.ranked = relaxed || full.ranked;
    to.relaxed = relaxed;
    to.windowFromSaved = true;
    to.freeDisk = true;
    to.keepSaved = false;
    to.resume = true;
    return slideCarryPlan(puzzle, problem, start, to);
  };
  // (a search of the relaxed puzzle keeps it: its window is made by links)
  if (const SlideCarryPlan own = plan(full.relaxed); own.carryOn != SlideCarryOn::None) {
    stop.freeDisk = own.freeDisk;
  }
  // (the relaxed puzzle is a puzzle of optimized paths: none without a grid)
  if (full.relaxed || full.grid <= 1) {
    return;
  }
  if (const SlideCarryPlan relaxed = plan(true); relaxed.carryOn == SlideCarryOn::Relaxed) {
    stop.freeDiskRelaxed = relaxed.freeDisk;
  }
}

unsigned int freeDiskWindow(int grid) { return grid > 1 ? kSlideEfficiencyWindow : kSlideFullWindow; }

SlideCarrySource carrySource(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                             const SlidingOptions& options) {
  SlideCarrySource out;
  const int grid = searchGrid(puzzle, problem, options);
  if (!windowApplies(options, grid) || savedFolders(puzzle, problem, options.workDir).empty()) {
    return out;
  }
  // (the plan of the switch looks for the search with the window as well)
  SlidingOptions mode = options;
  mode.windowFromSaved = true;
  SlideSearch search = slideSearchFor(mode, grid);
  search.resume = true;
  SlideCarryPlan plan = slideCarryPlan(puzzle, problem, start, search);
  if (plan.carryOn != SlideCarryOn::None) {
    // without windowFromSaved no switch is made (Continue refuses the run)
    if (options.windowFromSaved) {
      out.full = std::move(plan.from);
      out.window = std::move(plan.into);
      out.fromWindow = plan.window;
    }
  } else if (!plan.madeFrom.empty()) {
    out.full = std::move(plan.madeFrom);
    out.window = std::move(plan.madeInto);
    out.fromWindow = plan.madeFromWindow;
  }
  return out;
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

// checkSlideCarriedOn's keys: the board's own with every stop told apart
// (128 bits hold "1 to 8 Heart"), and the relaxed puzzle's ranks.
using BoardKey = WideKey;
using RelaxedKey = std::uint64_t;

struct CarriedHash {
  static std::uint64_t mix(std::uint64_t h) {
    h ^= h >> 31;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 29;
    return h;
  }
  std::size_t operator()(RelaxedKey k) const noexcept {
    return static_cast<std::size_t>(mix(k * 0x9E3779B97F4A7C15ULL));
  }
  std::size_t operator()(BoardKey k) const noexcept {
    const auto a = static_cast<std::uint64_t>(k);
    const auto b = static_cast<std::uint64_t>(k >> 64);
    return static_cast<std::size_t>(
        mix(a * 0x9E3779B97F4A7C15ULL ^ (b + 0x632BE59BD9B4E019ULL + (a << 6) + (a >> 2))));
  }
};

// One end of a breadth-first search held in memory: the level of every
// arrangement reached, and the levels.
template <class Key>
struct CarriedBfs {
  std::unordered_map<Key, std::uint32_t, CarriedHash> depth;
  std::vector<std::vector<Key>> levels;

  void root(Key k) {
    depth.emplace(k, 0U);
    levels.push_back({k});
  }
  // The next level: what a move from the newest reaches that no level
  // holds. moves(k, f) calls f(to) for every move of k.
  template <class Moves>
  void step(Moves&& moves) {
    const auto d = static_cast<std::uint32_t>(levels.size());
    std::vector<Key> next;
    for (const Key k : levels.back()) {
      moves(k, [&](Key to) {
        if (depth.try_emplace(to, d).second) {
          next.push_back(to);
        }
      });
    }
    levels.push_back(std::move(next));
  }
  // Levels until level `to` is made or one comes out empty.
  template <class Moves>
  void reach(std::size_t to, Moves&& moves) {
    while (levels.size() <= to && !levels.back().empty()) {
      step(moves);
    }
  }
  [[nodiscard]] bool has(std::size_t level) const {
    return level < levels.size() && !levels[level].empty();
  }
  [[nodiscard]] std::vector<std::uint64_t> sizes() const {
    std::vector<std::uint64_t> out;
    for (const std::vector<Key>& level : levels) {
      if (!level.empty()) {
        out.push_back(level.size());
      }
    }
    return out;
  }
};

// The fewest moves between two ends, each searched a level at a time in
// turn (the levels are kept); none when a level comes out empty first, or
// with `over` when the two hold more than `limit` arrangements.
template <class Key, class Fwd, class Back>
std::optional<unsigned int> carriedFewest(CarriedBfs<Key>& s, CarriedBfs<Key>& g, Fwd&& fwd,
                                          Back&& back, std::uint64_t limit, bool& over) {
  if (g.depth.contains(s.levels[0][0])) {
    return 0;
  }
  for (;;) {
    for (const bool goalEnd : {false, true}) {
      CarriedBfs<Key>& a = goalEnd ? g : s;
      const CarriedBfs<Key>& b = goalEnd ? s : g;
      if (goalEnd) {
        a.step(back);
      } else {
        a.step(fwd);
      }
      if (a.levels.back().empty()) {
        return std::nullopt;
      }
      if (s.depth.size() + g.depth.size() > limit) {
        over = true;
        return std::nullopt;
      }
      std::optional<unsigned int> best;
      for (const Key k : a.levels.back()) {
        if (const auto it = b.depth.find(k); it != b.depth.end()) {
          const auto sum = static_cast<unsigned int>(a.levels.size() - 1) + it->second;
          best = best ? std::min(*best, sum) : sum;
        }
      }
      if (best) {
        return best;
      }
    }
  }
}

// The board in both tellings: its own arrangements and moves, and the
// relaxed puzzle's.
struct CarriedLab {
  SlideSpace<BoardKey> exact;
  SlideSpace<RelaxedKey> relaxed;
  std::unique_ptr<SlideMover<BoardKey>> boardMover;
  std::unique_ptr<SlideMover<RelaxedKey>> relaxedMover;
  std::vector<int> rows;
  // An arrangement of the board the relaxed model could not tell.
  bool untold = false;

  // An arrangement of the board told relaxed.
  RelaxedKey tell(BoardKey k) {
    exact.positions(k, rows.data());
    const std::optional<RelaxedKey> r = relaxed.rankOf(rows.data());
    untold = untold || !r;
    return r.value_or(0);
  }
  // f(to) for every move of the board from k, or with `back` every
  // arrangement k is one move from.
  template <class F>
  void boardMoves(BoardKey k, bool back, F&& f) {
    const auto emit = [&](BoardKey raw, bool) {
      f(exact.canon(raw));
      return false;
    };
    if (back) {
      boardMover->movesBack(k, emit);
    } else {
      boardMover->moves(k, emit);
    }
  }
  // The same of the relaxed puzzle: f(to, oneWay), as the level search is
  // told them.
  template <class F>
  void relaxedMoves(RelaxedKey k, bool back, F&& f) {
    const auto emit = [&](RelaxedKey raw, bool oneWay) {
      const RelaxedKey to = relaxed.canon(raw);
      if (to != k) {
        f(to, oneWay);
      }
      return false;
    };
    if (back) {
      relaxedMover->movesBack(k, emit);
    } else {
      relaxedMover->moves(k, emit);
    }
  }
};

// One end of the board's search, cut at a level and carried on as the
// relaxed puzzle's: the searched region, and the levels made past it, each
// against everything seen.
struct CarriedEnd {
  bool back = false;
  unsigned int cut = 0;
  // An arrangement of K: the oldest and the newest level that holds one of
  // its stops, and which of the newest 64 levels do (bit a: the cut - a).
  struct Held {
    std::uint32_t oldest = 0;
    std::uint32_t newest = 0;
    std::uint64_t levels = 0;
  };
  // The most levels below the cut that a repeat is told apart by.
  static constexpr unsigned int kMaxAge = 63;
  // K: every relaxed arrangement of the board's levels 0 to the cut.
  std::unordered_map<RelaxedKey, Held, CarriedHash> region;
  // The arrangements found past K: the level each is of (1 on).
  std::unordered_map<RelaxedKey, std::uint32_t, CarriedHash> found;
  // made[0] is E; made[s] the level s moves past the cut, sorted. What
  // making made[s] found is stats[s - 1].
  std::vector<std::vector<RelaxedKey>> made;
  std::vector<SlideCarriedLevel> stats;
  unsigned int stopSpread = 0;
  std::uint64_t missedByEdge = 0;

  // `told` are the board's levels of this end, each told relaxed.
  void begin(const std::vector<std::vector<RelaxedKey>>& told, unsigned int d, bool backwards) {
    back = backwards;
    cut = d;
    for (std::uint32_t level = 0; level <= d; level++) {
      for (const RelaxedKey r : told[level]) {
        Held& held = region.try_emplace(r, Held{.oldest = level}).first->second;
        held.newest = level;
        if (d - level <= kMaxAge) {
          held.levels |= std::uint64_t{1} << (d - level);
        }
      }
    }
    made.push_back(told[d]);
    for (const auto& [r, held] : region) {
      // (one with a stop in level d may have deeper ones, not searched)
      if (held.newest < d) {
        stopSpread = std::max(stopSpread, held.newest - held.oldest);
      }
    }
  }

  // The next level: the moves of the newest, less everything seen. What a
  // level search with a window of three levels would have looked the
  // repeats up in is counted beside (SlideCarriedLevel::outsideWindow): the
  // newest two levels for an arrangement some two-way move reached, the one
  // before them as well for one that only one-way moves reached, where the
  // levels are ..., the cut - 1, E, made[1], made[2], ...
  void step(CarriedLab& lab) {
    const auto from = static_cast<unsigned int>(made.size()) - 1;
    struct Reach {
      std::uint64_t moves = 0;
      bool twoWay = false;
      bool oneWay = false;
    };
    std::unordered_map<RelaxedKey, Reach, CarriedHash> reached;
    for (const RelaxedKey r : made[from]) {
      lab.relaxedMoves(r, back, [&](RelaxedKey to, bool oneWay) {
        Reach& at = reached[to];
        at.moves++;
        at.twoWay = at.twoWay || !oneWay;
        at.oneWay = at.oneWay || oneWay;
      });
    }
    SlideCarriedLevel level;
    std::vector<RelaxedKey> next;
    for (const auto& [to, how] : reached) {
      if (const auto in = region.find(to); in != region.end()) {
        const Held& held = in->second;
        const unsigned int age = std::min(cut - held.newest, kMaxAge);
        const unsigned int oldest = std::min(cut - held.oldest, kMaxAge);
        if (level.repeats.size() <= oldest) {
          level.repeats.resize(oldest + 1);
        }
        SlideCarriedRepeats& repeats = level.repeats[age];
        (how.twoWay ? repeats.twoWay : repeats.oneWay)++;
        repeats.byOneWay += how.oneWay ? 1 : 0;
        repeats.moves += how.moves;
        // (as the level search's two lookups count them, the newest two
        // levels taken out first: SlideCarriedRepeats::lookedUp)
        const std::uint64_t lookups = age >= 2 ? (how.twoWay ? 1U : 0U) + (how.oneWay ? 1U : 0U) : 0;
        for (unsigned int a = age; a <= oldest; a++) {
          const std::uint64_t has = (held.levels >> a) & 1;
          level.repeats[a].inLevel += has;
          level.repeats[a].lookedUp += has * lookups;
        }
        // (the first level made is looked up in the wall, not the window)
        if (from >= 1) {
          const bool inWindow = how.twoWay ? from == 1 && age == 0 : age + from <= 2;
          level.outsideWindow += inWindow ? 0 : 1;
        }
        continue;
      }
      if (const auto seen = found.find(to); seen != found.end()) {
        // 0: of the level expanded, 1: the one before, 2: the third
        const unsigned int levelsBack = from - seen->second;
        level.outsideWindow += levelsBack <= (how.twoWay ? 1U : 2U) ? 0 : 1;
        continue;
      }
      next.push_back(to);
    }
    std::sort(next.begin(), next.end());
    for (const RelaxedKey to : next) {
      found.emplace(to, from + 1);
    }
    level.size = next.size();
    made.push_back(std::move(next));
    stats.push_back(std::move(level));
  }

  // Makes the levels to made[s]; false when the end ran out before it.
  bool reach(CarriedLab& lab, unsigned int s) {
    while (made.size() <= s && !made.back().empty()) {
      step(lab);
    }
    return made.size() > s;
  }

  // C1, after the first level is made: the moves from K outside E that
  // leave K for an arrangement the first level does not hold.
  void edgeCheck(CarriedLab& lab) {
    for (const auto& [r, held] : region) {
      if (held.newest == cut) {
        continue;
      }
      lab.relaxedMoves(r, back, [&](RelaxedKey to, bool) {
        if (region.contains(to)) {
          return;
        }
        const auto seen = found.find(to);
        missedByEdge += seen != found.end() && seen->second == 1 ? 0 : 1;
      });
    }
  }
};

// Which end makes the next level.
enum class CarriedOrder : std::uint8_t {
  // the level search's: the end whose newest level is the smaller, the
  // start end when they are as large (LevelSearch::loop)
  Narrower,
  Wider,
  StartAlone,
  GoalAlone,
};

struct CarriedMeeting {
  std::optional<unsigned int> met;
  RelaxedKey where = 0;
  unsigned int startLevels = 0;
  unsigned int goalLevels = 0;
  bool noPath = false;
  bool over = false;
};

// The two ends carried on a level at a time until a new level holds an
// arrangement of the other end's newest (LevelSearch::step's intersect),
// one runs out, or each has made `steps` levels (0: no such end).
CarriedMeeting carriedMeet(CarriedLab& lab, CarriedEnd& s, CarriedEnd& g, CarriedOrder order,
                           unsigned int steps, std::uint64_t limit) {
  CarriedMeeting out;
  for (;;) {
    const std::size_t startSize = s.made[out.startLevels].size();
    const std::size_t goalSize = g.made[out.goalLevels].size();
    bool goalEnd = order == CarriedOrder::GoalAlone ||
                   (order == CarriedOrder::Narrower && goalSize < startSize) ||
                   (order == CarriedOrder::Wider && goalSize > startSize);
    if (steps != 0) {
      const bool startDone = out.startLevels >= steps;
      const bool goalDone = out.goalLevels >= steps;
      const bool alone = order == CarriedOrder::StartAlone || order == CarriedOrder::GoalAlone;
      if ((goalEnd ? goalDone : startDone) && (alone || (startDone && goalDone))) {
        return out;
      }
      // (an end with its levels made leaves the turn to the other)
      if (goalEnd ? goalDone : startDone) {
        goalEnd = !goalEnd;
      }
    }
    CarriedEnd& side = goalEnd ? g : s;
    const CarriedEnd& other = goalEnd ? s : g;
    unsigned int& levels = goalEnd ? out.goalLevels : out.startLevels;
    const unsigned int theirLevels = goalEnd ? out.startLevels : out.goalLevels;
    side.reach(lab, levels + 1);
    levels++;
    const std::vector<RelaxedKey>& fresh = side.made[levels];
    if (fresh.empty()) {
      out.noPath = true;
      return out;
    }
    if (s.found.size() + g.found.size() > limit) {
      out.over = true;
      return out;
    }
    const std::vector<RelaxedKey>& theirs = other.made[theirLevels];
    for (std::size_t a = 0, b = 0; a < fresh.size() && b < theirs.size();) {
      if (fresh[a] == theirs[b]) {
        out.met = s.cut + out.startLevels + g.cut + out.goalLevels;
        out.where = fresh[a];
        return out;
      }
      if (fresh[a] < theirs[b]) {
        a++;
      } else {
        b++;
      }
    }
  }
}

// What a run tells of one of its ends: the first `levels` made, or three.
SlideCarriedEnd carriedEndOf(const CarriedEnd& end,
                             const std::vector<std::vector<RelaxedKey>>& told,
                             const CarriedBfs<BoardKey>& board, unsigned int levels,
                             unsigned int show, const SlideCarriedAsk& ask,
                             unsigned int wallLevels) {
  SlideCarriedEnd out;
  out.cut = end.cut;
  out.boardEdge = board.levels[end.cut].size();
  for (unsigned int level = 0; level <= end.cut; level++) {
    out.boardRegion += board.levels[level].size();
  }
  out.region = end.region.size();
  out.edge = end.made[0].size();
  out.stopSpread = end.stopSpread;
  out.missedByEdge = end.missedByEdge;
  out.levels = levels;
  const std::size_t count = std::min<std::size_t>(std::max(show, 3U), end.stats.size());
  for (std::size_t s = 0; s < count; s++) {
    out.made.push_back(end.stats[s]);
    if (ask.keepSets) {
      out.made.back().keys = end.made[s + 1];
    }
  }
  if (!out.made.empty()) {
    const std::vector<SlideCarriedRepeats>& first = out.made[0].repeats;
    for (std::size_t age = wallLevels; age < first.size(); age++) {
      out.leaked += first[age].twoWay + first[age].oneWay;
    }
  }
  if (ask.keepSets) {
    out.told.assign(told.begin(), told.begin() + end.cut + 1);
  }
  return out;
}

}  // namespace

SlideCarriedCheck checkSlideCarriedOn(const Puzzle& puzzle, const Problem& problem,
                                      const Assembly& start, const SlideSearch& search,
                                      const SlideCarriedAsk& ask) {
  SlideCarriedCheck out;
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
  const auto build = [&](auto& space, bool relax) {
    return space.build(tray, setup.cells, setup.outlines, nested, search.partialNested,
                       setup.initial, goals, search.likePiecesApart, search.verticalMoves,
                       setup.stops, false, search.plainKeys, false, false, relax);
  };
  CarriedLab lab;
  if (!build(lab.relaxed, true)) {
    out.why = lab.relaxed.unrelaxedWhy.empty() ? "the tables fit no key" : lab.relaxed.unrelaxedWhy;
    return out;
  }
  if (!build(lab.exact, false)) {
    out.why = "the arrangements with every stop told apart do not fit 128 bits";
    return out;
  }
  const std::optional<BoardKey> goal = lab.exact.singleGoal();
  const std::optional<RelaxedKey> relaxedGoal = lab.relaxed.singleGoal();
  if (!goal || !relaxedGoal || !lab.exact.backMoves || !lab.relaxed.model) {
    out.why = "the board is not searched from both ends";
    return out;
  }
  const CellModel& model = *lab.relaxed.model;
  out.emptyCells = static_cast<unsigned int>(model.emptyCells());
  out.wallAsked = wallLevelsFor(model, 0);
  out.wallLevels = ask.wallLevels != 0 ? ask.wallLevels : wallLevelsFor(model, 1);
  lab.boardMover = std::make_unique<SlideMover<BoardKey>>(lab.exact);
  lab.relaxedMover = std::make_unique<SlideMover<RelaxedKey>>(lab.relaxed);
  lab.rows.resize(lab.exact.n);
  out.endsAgree = lab.tell(lab.exact.startCanon) == lab.relaxed.startCanon &&
                  lab.tell(*goal) == *relaxedGoal;

  const auto boardFwd = [&](BoardKey k, auto f) { lab.boardMoves(k, false, f); };
  const auto boardBack = [&](BoardKey k, auto f) { lab.boardMoves(k, true, f); };
  const auto relaxedFwd = [&](RelaxedKey k, auto f) {
    lab.relaxedMoves(k, false, [&](RelaxedKey to, bool) { f(to); });
  };
  const auto relaxedBack = [&](RelaxedKey k, auto f) {
    lab.relaxedMoves(k, true, [&](RelaxedKey to, bool) { f(to); });
  };
  CarriedBfs<BoardKey> boardStart;
  CarriedBfs<BoardKey> boardGoal;
  boardStart.root(lab.exact.startCanon);
  boardGoal.root(*goal);
  CarriedBfs<RelaxedKey> relaxedStart;
  CarriedBfs<RelaxedKey> relaxedEnd;
  relaxedStart.root(lab.relaxed.startCanon);
  relaxedEnd.root(*relaxedGoal);
  const auto tooMany = [&]() {
    out.why = "the search holds more arrangements than the limit";
    return out;
  };

  // DB and DR; then each search to the deepest cut asked of its end
  if (ask.fewest) {
    bool over = false;
    out.fewestBoard = carriedFewest(boardStart, boardGoal, boardFwd, boardBack, ask.limit, over);
    if (!over) {
      out.fewestRelaxed =
          carriedFewest(relaxedStart, relaxedEnd, relaxedFwd, relaxedBack, ask.limit, over);
    }
    if (over) {
      return tooMany();
    }
  }
  std::size_t deepStart = 0;
  std::size_t deepGoal = 0;
  for (const SlideCarriedCuts& cuts : ask.cuts) {
    deepStart = std::max<std::size_t>(deepStart, cuts.start);
    deepGoal = std::max<std::size_t>(deepGoal, cuts.goal);
  }
  for (std::size_t level = 1; level <= std::max(deepStart, deepGoal); level++) {
    boardStart.reach(std::min(level, deepStart), boardFwd);
    boardGoal.reach(std::min(level, deepGoal), boardBack);
    if (boardStart.depth.size() + boardGoal.depth.size() > ask.limit) {
      return tooMany();
    }
  }
  relaxedStart.reach(deepStart, relaxedFwd);
  relaxedEnd.reach(deepGoal, relaxedBack);
  out.boardStart = boardStart.sizes();
  out.boardGoal = boardGoal.sizes();
  out.relaxedStart = relaxedStart.sizes();
  out.relaxedGoal = relaxedEnd.sizes();

  // the board's levels told relaxed, as far as a cut asks
  const auto tellLevels = [&](const CarriedBfs<BoardKey>& board, std::size_t deepest) {
    std::vector<std::vector<RelaxedKey>> told;
    for (std::size_t level = 0; level <= deepest && board.has(level); level++) {
      std::vector<RelaxedKey>& into = told.emplace_back();
      for (const BoardKey k : board.levels[level]) {
        into.push_back(lab.tell(k));
      }
      std::sort(into.begin(), into.end());
      into.erase(std::unique(into.begin(), into.end()), into.end());
    }
    return told;
  };
  const std::vector<std::vector<RelaxedKey>> toldStart = tellLevels(boardStart, deepStart);
  const std::vector<std::vector<RelaxedKey>> toldGoal = tellLevels(boardGoal, deepGoal);
  if (lab.untold) {
    out.why = "the relaxed model cannot tell an arrangement of the board";
    return out;
  }

  // An end's levels past a cut are the same whatever the other end's cut
  // is: each is made once, for every run that has the cut.
  std::map<unsigned int, CarriedEnd> startEnds;
  std::map<unsigned int, CarriedEnd> goalEnds;
  const auto endAt = [&](std::map<unsigned int, CarriedEnd>& ends,
                         const std::vector<std::vector<RelaxedKey>>& told, unsigned int cut,
                         bool back) -> CarriedEnd& {
    const auto [it, fresh] = ends.try_emplace(cut);
    CarriedEnd& end = it->second;
    if (fresh) {
      end.begin(told, cut, back);
      // the first three levels, which C2 and C3 are of, and C1's check
      end.reach(lab, 3);
      end.edgeCheck(lab);
    }
    return end;
  };
  for (const SlideCarriedCuts& cuts : ask.cuts) {
    SlideCarriedRun& run = out.runs.emplace_back();
    run.cuts = cuts;
    if (!boardStart.has(cuts.start) || !boardGoal.has(cuts.goal)) {
      run.refused = "a cut is deeper than its end's levels";
      continue;
    }
    // an arrangement in the levels of both ends: the board's search has met
    bool metOnBoard = out.fewestBoard && cuts.start + cuts.goal >= *out.fewestBoard;
    for (unsigned int level = 0; !ask.fewest && !metOnBoard && level <= cuts.start; level++) {
      for (const BoardKey k : boardStart.levels[level]) {
        const auto there = boardGoal.depth.find(k);
        metOnBoard = metOnBoard || (there != boardGoal.depth.end() && there->second <= cuts.goal);
      }
    }
    if (metOnBoard) {
      run.refused = "the ends have met on the board";
      continue;
    }
    CarriedEnd& s = endAt(startEnds, toldStart, cuts.start, false);
    CarriedEnd& g = endAt(goalEnds, toldGoal, cuts.goal, true);

    // C5: an arrangement both regions hold already
    for (const auto& [r, held] : s.region) {
      if (const auto there = g.region.find(r); there != g.region.end()) {
        run.common.push_back(r);
        run.commonSlack = std::max(run.commonSlack, (cuts.start - held.oldest) +
                                                        (cuts.goal - there->second.oldest));
      }
    }
    std::sort(run.common.begin(), run.common.end());
    run.commonBefore = run.common.size();
    unsigned int startShow = 0;
    unsigned int goalShow = 0;
    if (run.commonBefore != 0) {
      run.met = cuts.start + cuts.goal;
      run.meeting = run.common.front();
      run.commonStartLevel = s.region.at(run.meeting).newest;
      run.commonGoalLevel = g.region.at(run.meeting).newest;
      if (ask.orders) {
        run.metWider = run.metStartAlone = run.metGoalAlone = run.met;
      }
    } else {
      const CarriedMeeting first =
          carriedMeet(lab, s, g, CarriedOrder::Narrower, ask.steps, ask.limit);
      bool over = first.over;
      run.met = first.met;
      run.meeting = first.where;
      run.noPath = first.noPath;
      run.start.levels = first.startLevels;
      run.goal.levels = first.goalLevels;
      startShow = first.startLevels;
      goalShow = first.goalLevels;
      const auto another = [&](CarriedOrder order, std::optional<unsigned int>& met) {
        const CarriedMeeting m = carriedMeet(lab, s, g, order, ask.steps, ask.limit);
        over = over || m.over;
        met = m.met;
        startShow = std::max(startShow, m.startLevels);
        goalShow = std::max(goalShow, m.goalLevels);
      };
      if (ask.orders && !over) {
        another(CarriedOrder::Wider, run.metWider);
        another(CarriedOrder::StartAlone, run.metStartAlone);
        another(CarriedOrder::GoalAlone, run.metGoalAlone);
      }
      if (over) {
        out.runs.clear();
        return tooMany();
      }
    }
    if (run.met) {
      for (const Place& place : lab.relaxed.decode(run.meeting).places) {
        run.meetingPlaces.push_back({place.x, place.y, place.z});
      }
    }
    if (!ask.keepSets) {
      run.common.clear();
    }
    const unsigned int startLevels = run.start.levels;
    const unsigned int goalLevels = run.goal.levels;
    run.start =
        carriedEndOf(s, toldStart, boardStart, startLevels, startShow, ask, out.wallLevels);
    run.goal = carriedEndOf(g, toldGoal, boardGoal, goalLevels, goalShow, ask, out.wallLevels);
  }
  out.checked = true;
  return out;
}

Result<std::vector<RecodedLevel>> detail::recodeSavedLevels(
    const Puzzle& puzzle, const Problem& problem, const Assembly& start, const SlideSearch& search,
    const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& levels,
    bool relaxed, std::uint64_t budget, bool fromRanked) {
  if (!problem.resultValid()) {
    return fail(Errc::InvalidArgument, "the problem has no tray");
  }
  const SlideNaming naming = slideNaming(search, search.grid);
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    return fail(Errc::InvalidArgument, "the start does not place every piece");
  }
  setup.shapes(tray, naming.nested, naming.grid);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const SlideBoard board{puzzle, problem,       tray,  setup.cells, setup.outlines,
                         naming, setup.initial, goals, setup.stops};
  // the keys written: the relaxed puzzle's, or the board's ranked
  NamedSpace<std::uint64_t> target;
  if (nameSpace(board,
                TableForm{.plainKeys = search.plainKeys, .bothEnds = true, .ranked = true,
                          .relaxed = relaxed},
                target)) {
    return fail(Errc::InvalidArgument,
                relaxed ? "the board has no relaxed puzzle: " + target.space.unrelaxedWhy
                        : "the board has no ranked keys: " + target.space.unrankedWhy);
  }
  if (fromRanked) {
    // the saved search in ranked keys: one pass a level
    SL_ASSERT(relaxed);
    NamedSpace<std::uint64_t> full;
    if (nameSpace(board,
                  TableForm{.plainKeys = search.plainKeys, .bothEnds = true, .ranked = true},
                  full)) {
      return fail(Errc::InvalidArgument,
                  "the board has no ranked keys: " + full.space.unrankedWhy);
    }
    std::vector<RecodedLevel> each;
    for (const auto& [in, out] : levels) {
      Result<RecodedLevel> one = relaxedLevel(full.space, target.space, in, out,
                                              search.compression, search.stop, search.phase);
      if (!one) {
        return std::unexpected(std::move(one).error());
      }
      each.push_back(*one);
    }
    return each;
  }
  const unsigned int threads =
      search.threads != 0 ? std::min(search.threads, kMaxThreads) : hardwareThreads();
  ThreadPool pool(threads);
  // the saved search's own tables and key: the first that holds them, as
  // the search from both ends tried them (slideAttempts, eachKey)
  std::optional<Result<std::vector<RecodedLevel>>> written;
  (void)eachKey(
      search, false, false, false, [&]<class Key>(std::type_identity<Key>, bool pack, bool, bool) {
        NamedSpace<Key> full;
        if (const std::optional<Tabled> no = nameSpace(
                board, TableForm{.plainKeys = search.plainKeys, .pack = pack, .bothEnds = true},
                full)) {
          return *no;
        }
        std::vector<RecodedLevel> each;
        for (const auto& [in, out] : levels) {
          Result<RecodedLevel> one = recodeLevel(full.space, target.space, in, out, pool, threads,
                                                 budget, search.compression, search.stop,
                                                 search.phase);
          if (!one) {
            written = std::unexpected(std::move(one).error());
            return Tabled::Searched;
          }
          each.push_back(*one);
        }
        written = std::move(each);
        return Tabled::Searched;
      });
  if (!written) {
    return fail(Errc::InvalidArgument, "the board is not searched from both ends in any key");
  }
  return *std::move(written);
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

SlideRelaxedOfCheck checkRelaxedOf(const Puzzle& puzzle, const Problem& problem,
                                   const Assembly& start, const SlideSearch& search,
                                   const SlideRankSet& set) {
  using Key = std::uint64_t;
  SlideRelaxedOfCheck out;
  if (!problem.resultValid()) {
    out.why = "the problem has no tray";
    return out;
  }
  const SlideNaming naming = slideNaming(search, search.grid);
  const Voxel& tray = problem.resultShape(puzzle);
  SlideSetup setup;
  if (!setup.place(puzzle, problem, start)) {
    out.why = "the start does not place every piece";
    return out;
  }
  setup.shapes(tray, naming.nested, naming.grid);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a setup that was placed has its goals
  const GoalCheck& goals = *setup.goals;
  const SlideBoard board{puzzle, problem,       tray,  setup.cells, setup.outlines,
                         naming, setup.initial, goals, setup.stops};
  // the two searches' tables, each made as its search makes them
  NamedSpace<Key> ranked;
  if (nameSpace(board, TableForm{.plainKeys = search.plainKeys, .bothEnds = true, .ranked = true},
                ranked)) {
    out.why = "the board has no ranked keys from both ends: " + ranked.space.unrankedWhy;
    return out;
  }
  NamedSpace<Key> relaxed;
  if (nameSpace(board,
                TableForm{.plainKeys = search.plainKeys, .bothEnds = true, .ranked = true,
                          .relaxed = true},
                relaxed)) {
    out.why = "the board has no relaxed puzzle: " + relaxed.space.unrelaxedWhy;
    return out;
  }
  const SlideSpace<Key>& space = ranked.space;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a ranked space has its model
  const CellModel& model = *space.model;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model
  const CellModel& relaxedModel = *relaxed.space.model;
  out.count = model.count();
  out.divisor = model.relaxedDivisor();
  out.relaxedCount = relaxedModel.count();
  out.emptyCells = model.emptyCells();
  const unsigned int n = space.n;
  std::vector<int> rows(n);

  // one arrangement of rank r, at rows
  std::vector<Key> told;
  const auto one = [&](Key r) {
    out.arrangements++;
    const std::optional<Key> real = relaxed.space.rankOf(rows.data());
    if (!real) {
      out.refused++;
      return;
    }
    const Key divided = model.relaxedOf(r);
    if (divided != *real || divided >= relaxedModel.count()) {
      out.differ++;
    }
    // (in the order of the ranks: each no less than the one before)
    if (!told.empty() && divided < told.back()) {
      out.outOfOrder++;
    }
    if (told.empty() || divided != told.back()) {
      told.push_back(divided);
    }
  };
  out.complete = true;
  if (set.every) {
    if (model.count() > set.limit) {
      out.why = "the board has more ranks than the limit";
      return out;
    }
    for (Key r = 0; r < model.count(); r++) {
      // an arrangement's rank: the one its unrank is ranked as
      if (model.unrank(r, rows.data()) && model.rank(rows.data()) == r) {
        one(r);
      }
    }
  } else {
    // breadth-first from each end, every level kept (as checkCellRanks)
    std::vector<Key> keys;
    SlideMover<Key> mover(space);
    const auto sorted = [](std::vector<Key>& v) {
      std::sort(v.begin(), v.end());
      v.erase(std::unique(v.begin(), v.end()), v.end());
    };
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
        if (seen.size() + keys.size() >= set.limit) {
          out.complete = false;
        }
      }
      keys.insert(keys.end(), seen.begin(), seen.end());
    };
    reach(space.startCanon, set.fromStart, false);
    const std::optional<Key> goal = space.singleGoal();
    if (set.fromGoal > 0 && goal) {
      reach(*goal, set.fromGoal, true);
    }
    sorted(keys);
    for (const Key k : keys) {
      space.positions(k, rows.data());
      one(k);
    }
  }
  out.relaxed = told.size();
  out.checked = true;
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
