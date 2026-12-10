// SPDX-License-Identifier: GPL-3.0-or-later
// Saving beside a live run (Document::save, saveBytes, writeBytes): a save
// never pauses or stops a solve; each problem whose solve runs is written as
// its session's save copy has it (SolveSession::saveCopy), the base of the
// list of changes is of what was written, the document stays unsaved while
// a run is active, and the list says what the file holds of the solve. For
// each family, the file saved mid-run, opened in a second document and
// carried on, ends as the straight solve, its solutions compared as a
// multiset (a sliding run and an assembly run saved at several moments too,
// each file holding what the file of the solve paused there holds; step
// 4.7); a file saved beside a sliding run holds the elements a paused
// solve's file holds (the plan's rule 7: one an earlier version reads); and
// saves again and again beside runs of each family. Every case saves
// beside runs ([parallel]). New (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md,
// step 4.3): the original saved a puzzle only while no solve ran.
#include "../scratch_dir.h"
#include "../solve/solve_session_test_access.h"
#include "../solve/solve_test_helpers.h"
#include "app_test_helpers.h"
#include "document_test_access.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/io/xml_document.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/xml_element.h"
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_progress.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using sl::test::ScratchDir;

namespace {

using Kind = SaveCopy::Kind;

constexpr const char* kKlotski = "sliding/slide_klotski.xmpuzzle";
constexpr const char* kPieces = "DemoPieceGenerator.xmpuzzle";
constexpr const char* kPanex = "stacking/stack_panex_swap_4.xmpuzzle";

// The document of a fixture with its problems' solves dropped.
Document fresh(const std::string& name) {
  Puzzle stripped = test::openFixture(name).puzzle();
  for (unsigned int i = 0; i < stripped.getNumberOfProblems(); i++) {
    stripped.getProblem(i).removeAllSolutions();
  }
  Result<Document> d = Document::openBytes(io::writePuzzle(stripped));
  REQUIRE(d.has_value());
  return std::move(*d);
}

Document opened(const std::filesystem::path& file) {
  Result<Document> d = Document::open(file);
  REQUIRE(d.has_value());
  return std::move(*d);
}

Document reopened(const std::string& bytes) {
  Result<Document> d = Document::openBytes(bytes);
  REQUIRE(d.has_value());
  return std::move(*d);
}

// Find Solutions, every solution kept; a sliding search kept in `work`, a
// stacking search in `work` too.
SolveOptions solveIn(const std::filesystem::path& work, unsigned int threads = 2) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = threads;
  o.solutionLimit = 0;
  o.sliding.workDir = (work / "sliding").string();
  o.stacking.workDir = (work / "panex").string();
  return o;
}

// What a finished solve found: the counts and each saved solution as its
// assembly and its take-apart (the moves of a sliding path), a multiset.
struct Answer {
  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;
  std::multiset<std::string> saved;
  bool operator==(const Answer&) const = default;
};

Answer answerOf(const Document& d, unsigned int problem) {
  return d.readProblem(problem, [](const Problem& pr) {
    REQUIRE(pr.getSolveState() == ProblemState::Solved);
    CHECK(pr.getPending().empty());
    Answer a;
    a.assemblies = pr.getNumAssemblies();
    a.solutions = pr.getNumSolutions();
    for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
      const Solution& s = pr.getSavedSolution(i);
      const Disassembly* t = s.getDisassemblyInfo();
      a.saved.insert(test::fingerprint(s.getAssembly()) + " " +
                     (t != nullptr ? t->movesText() : std::string("-")));
    }
    return a;
  });
}

// Carries a solve on (Continue) until it has finished.
void solveToEnd(Document& d, Id p, const SolveOptions& o) {
  for (int runs = 0; d.solveState(p) != SolveState::Finished; runs++) {
    REQUIRE(runs < 50);
    const Result<void> r = d.solveResume(p, o);
    INFO((r ? std::string() : r.error().message));
    REQUIRE(r.has_value());
    REQUIRE(d.solveWait(p).has_value());
    REQUIRE(d.solveState(p) != SolveState::Error);
  }
  (void)d.poll();
}

// The straight solve of a fixture's first problem, never saved or paused.
Answer straight(const std::string& name, const SolveOptions& o) {
  Document d = fresh(name);
  const Id p = d.problemIds().front();
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(d.solveWait(p).has_value());
  REQUIRE(d.solveState(p) == SolveState::Finished);
  return answerOf(d, 0);
}

// A file's solve, carried on to its end in a document of its own: Continue
// where the file holds a solve, Solve where it holds none.
Answer carriedOn(Document& e, const SolveOptions& o) {
  const Id p = e.problemIds().front();
  const ProblemState state = e.puzzle().getProblem(0).getSolveState();
  if (state == ProblemState::Solving) {
    solveToEnd(e, p, o);
  } else {
    REQUIRE(e.solveStart(p, o).has_value());
    REQUIRE(e.solveWait(p).has_value());
    REQUIRE(e.solveState(p) == SolveState::Finished);
  }
  return answerOf(e, 0);
}

// A run held at a point of its search: the search's thread waits there
// until the case lets it go, so that the case saves beside a run that is
// active, where it says.
class Hold {
 public:
  // On the search's thread: tells the case, and waits to be let go.
  void arrive() {
    std::unique_lock<std::mutex> lock(mutex_);
    arrived_ = true;
    changed_.notify_all();
    changed_.wait(lock, [this] { return released_; });
  }
  // Waits until the run has arrived, or has ended without arriving.
  bool awaitArrival(const Document& d, Id p) {
    std::unique_lock<std::mutex> lock(mutex_);
    for (int i = 0; i < 60000 && !arrived_; i++) {
      changed_.wait_for(lock, std::chrono::milliseconds(1));
      if (!arrived_ && !isActive(d.solveState(p))) {
        break;
      }
    }
    return arrived_;
  }
  void release() {
    const std::lock_guard<std::mutex> lock(mutex_);
    released_ = true;
    changed_.notify_all();
  }

 private:
  std::mutex mutex_;
  std::condition_variable changed_;
  bool arrived_ = false;
  bool released_ = false;
};

// A session's slide searches watched (SolveSessionTestAccess::onSearch):
// `at(depth)` is called on the search's thread after the session was told
// that the search is `depth` moves deep. Made while no run is active, and
// kept for as long as the session runs.
struct DepthWatch {
  DepthWatch(SolveSession& s, std::function<void(std::uint64_t)> f) : at(std::move(f)) {
    SolveSessionTestAccess::onSearch(s, [this](sliding::SlideSearch& search) {
      search.onDepth = [this, told = search.onDepth](std::uint64_t depth) {
        if (told) {
          told(depth);
        }
        at(depth);
      };
    });
  }
  std::function<void(std::uint64_t)> at;
};

// The entry of a problem's search in a list; null when it has none.
const UnsavedChange* searchIn(const UnsavedChanges& list, Id problem) {
  const auto it = std::ranges::find_if(list.entries, [problem](const UnsavedChange& e) {
    return e.kind == ChangeKind::Search && e.problem == problem;
  });
  return it == list.entries.end() ? nullptr : &*it;
}

std::string runLine(const Document& d, Id p) {
  const UnsavedChanges list = d.unsavedChanges();
  const UnsavedChange* e = searchIn(list, p);
  REQUIRE(e != nullptr);
  CHECK(e->severity == ChangeSeverity::Lost);
  CHECK(e->text.size() <= kMaxChangeText);
  return e->text;
}

// A saved file's XML (gzip or plain).
std::string xmlOf(const std::string& bytes) {
  Result<std::string> xml = io::gunzipIfCompressed(bytes);
  REQUIRE(xml.has_value());
  return std::move(*xml);
}

std::string xmlOf(const std::filesystem::path& file) {
  Result<std::string> bytes = io::readPlainFile(file);
  REQUIRE(bytes.has_value());
  return xmlOf(*bytes);
}

// The first problem's element of a file, as XML.
std::string problemElement(const std::string& xml) {
  const std::size_t from = xml.find("<problem ");
  const std::size_t to = xml.find("</problem>");
  REQUIRE(from != std::string::npos);
  REQUIRE(to != std::string::npos);
  return xml.substr(from, to - from);
}

// What an element holds, by name: each element below it as its path, and
// each attribute as its element's path and its name.
void namesIn(const XmlElement& e, const std::string& path, std::set<std::string>& out) {
  out.insert(path);
  for (const XmlAttribute& a : e.attributes) {
    out.insert(path + "@" + a.name);
  }
  for (const XmlElement& c : e.children) {
    namesIn(c, path + "/" + c.name, out);
  }
}

std::set<std::string> namesOf(const std::string& xml) {
  Result<XmlElement> root = io::parseXmlDocument(xml);
  REQUIRE(root.has_value());
  std::set<std::string> names;
  namesIn(*root, root->name, names);
  return names;
}

// The base's digest of a problem, as the list compares it, of what defines
// it and of what a solve left: what two bases of one file share whatever
// ids their documents gave (the solutions' ids aside).
struct Digest {
  std::uint64_t definition = 0;
  std::uint64_t layout = 0;
  std::uint64_t counts = 0;
  std::uint64_t pending = 0;
  ProblemState state = ProblemState::Unsolved;
  std::uint64_t saved = 0;
  std::uint64_t searchDepth = 0;
  std::uint64_t waiting = 0;
  bool operator==(const Digest&) const = default;
};

Digest digestOf(const ProblemBase& b) {
  return Digest{b.definition,      b.layout,           b.results.counts,
                b.results.pending, b.results.state,    b.results.saved,
                b.results.searchDepth, b.search.waiting};
}

Digest baseOf(const Document& d, unsigned int problem) {
  const std::optional<ChangeBase>& base = DocumentTestAccess::base(d);
  REQUIRE(base.has_value());
  return digestOf(base->problems.at(d.problemIds().at(problem)));
}

// The live problem's digest, read under its solve's lock.
Digest liveOf(const Document& d, unsigned int problem) {
  const ChangeIds ids{d.shapeIds(), d.colorIds(), d.problemIds(), d.rodSetIds()};
  const ChangeBase now =
      changeBaseOf(d.puzzle(), ids,
                   [&d](unsigned int index, const std::function<void(const Problem&)>& visit) {
                     d.readProblem(index, [&visit](const Problem& pr) { visit(pr); });
                   });
  return digestOf(now.problems.at(d.problemIds().at(problem)));
}

constexpr const char* kAfter = "; what it finds after that is not in the file.";

// What a file holds of a solve that Continue takes up: its state and depth,
// the assembler's position, what waits (the starts of a sliding solve, the
// take-aparts of an assembly solve), the counts and the solutions (their
// assemblies and take-aparts, a multiset); not the times.
struct Held {
  ProblemState state = ProblemState::Unsolved;
  std::uint64_t searchDepth = 0;
  std::string position;
  std::vector<PendingAssembly> pending;
  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;
  std::multiset<std::string> saved;
  bool operator==(const Held&) const = default;
};

Held heldIn(const std::string& bytes) {
  const Document e = reopened(bytes);
  const Problem& pr = e.puzzle().getProblem(0);
  Held h{pr.getSolveState(),    pr.getSearchDepth(),   pr.getAssemblerState(), pr.getPending(),
         pr.getNumAssemblies(), pr.getNumSolutions(), {}};
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    const Solution& s = pr.getSavedSolution(i);
    const Disassembly* t = s.getDisassemblyInfo();
    h.saved.insert(test::fingerprint(s.getAssembly()) + " " +
                   (t != nullptr ? t->movesText() : std::string("-")));
  }
  return h;
}

}  // namespace

// ---- sliding --------------------------------------------------------------------

// A save beside a sliding search writes the solve as of the last move the
// search finished (the start under search waiting, the assembler's
// position), never stops it, and leaves the document unsaved; the file
// opened in a second document, once the run is paused, takes the saved
// search up from the folder and ends as the straight solve; and so does
// the run that was saved beside, carried on.
TEST_CASE("document save: beside a sliding run, the solve as of its last finished move",
          "[app][save][sliding][parallel]") {
  const ScratchDir scratch("docsave_slide");
  const Answer expected = straight(kKlotski, solveIn(scratch.path() / "straight"));
  REQUIRE(expected.solutions > 0);
  const SolveOptions o = solveIn(scratch.path() / "work");
  const std::filesystem::path file = scratch.path() / "saved.xmpuzzle";

  Document d = fresh(kKlotski);
  REQUIRE(d.save(file).has_value());
  REQUIRE_FALSE(d.dirty());
  const Id p = d.problemIds().front();
  SolveSession& s = DocumentTestAccess::session(d, p, o);
  Hold hold;
  std::atomic<bool> holdArmed{true};
  std::atomic<bool> pauseArmed{true};
  const DepthWatch watch(s, [&](std::uint64_t depth) {
    if (depth == 50 && holdArmed.exchange(false)) {
      hold.arrive();
    }
    if (depth == 70 && pauseArmed.exchange(false)) {
      s.pause();
    }
  });
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(hold.awaitArrival(d, p));
  REQUIRE(isActive(d.solveState(p)));

  // Saved: the run goes on, as of move 50
  const Result<SaveReport> report = d.save(file);
  REQUIRE(report.has_value());
  CHECK(isActive(d.solveState(p)));
  REQUIRE(report->solving.size() == 1);
  const SavedSolve& written = report->solving[0];
  CHECK(written.problem == p);
  CHECK(written.copy.kind == Kind::Move);
  CHECK(written.copy.move == 50);
  CHECK(written.copy.problem == nullptr);
  CHECK(written.copy.solutions == 0);
  // the file is behind the run at once
  CHECK(d.dirty());
  const std::string line = runLine(d, p);
  INFO(line);
  CHECK(line.starts_with("solve running, "));
  CHECK(line.ends_with(". Saved as of move 50" + std::string(kAfter)));
  // What the file holds: a paused solve fifty moves deep, its start
  // waiting. The base is what was written, not the live problem (whose
  // start is out of the waiting ones while it is searched).
  {
    const Document e = opened(file);
    const Problem& pr = e.puzzle().getProblem(0);
    CHECK(pr.getSolveState() == ProblemState::Solving);
    CHECK_FALSE(pr.getAssemblerState().empty());
    CHECK(pr.getPending().size() == 1);
    CHECK(pr.getSearchDepth() == 50);
    CHECK(baseOf(d, 0) == baseOf(e, 0));
    CHECK(baseOf(d, 0).waiting == 1);
    CHECK(liveOf(d, 0) != baseOf(d, 0));
  }
  hold.release();
  REQUIRE(d.solveWait(p).has_value());
  REQUIRE(d.solveState(p) == SolveState::Paused);
  (void)d.poll();
  CHECK(d.dirty());

  // The file opened in a second document while the solve is paused, with
  // a copy of the search folder (so that each document carries its own
  // search on): its Continue takes the saved search up where the pause left
  // it (at least as deep as the file says), and ends as the straight solve.
  {
    const std::filesystem::path copied = scratch.path() / "copied";
    std::filesystem::copy(scratch.path() / "work", copied,
                          std::filesystem::copy_options::recursive);
    const SolveOptions other = solveIn(copied);
    Document e = opened(file);
    const Id q = e.problemIds().front();
    SolveSession& again = DocumentTestAccess::session(e, q, other);
    std::atomic<std::uint64_t> first{0};
    std::atomic<bool> told{false};
    const DepthWatch carried(again, [&](std::uint64_t depth) {
      if (!told.exchange(true)) {
        first = depth;
      }
    });
    CHECK(carriedOn(e, other) == expected);
    CHECK(first.load() >= 50);
  }
  // and the run saved beside, carried on
  solveToEnd(d, p, o);
  CHECK(answerOf(d, 0) == expected);
}

// Rule 7: a file saved beside a sliding run is one an earlier version reads:
// it holds the elements and attributes a file of the solve paused holds,
// and none else.
TEST_CASE("document save: beside a sliding run, the elements of a paused solve's file",
          "[app][save][sliding][parallel]") {
  const ScratchDir scratch("docsave_rule7");
  const SolveOptions o = solveIn(scratch.path() / "work");
  Document d = fresh(kKlotski);
  const Id p = d.problemIds().front();
  SolveSession& s = DocumentTestAccess::session(d, p, o);
  Hold hold;
  std::atomic<bool> holdArmed{true};
  std::atomic<bool> pauseArmed{true};
  const DepthWatch watch(s, [&](std::uint64_t depth) {
    if (depth == 15 && holdArmed.exchange(false)) {
      hold.arrive();
    }
    if (depth == 25 && pauseArmed.exchange(false)) {
      s.pause();
    }
  });
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(hold.awaitArrival(d, p));
  const Result<WrittenBytes> during = d.writeBytes();
  REQUIRE(during.has_value());
  REQUIRE(during->solving.size() == 1);
  CHECK(during->solving[0].copy.kind == Kind::Move);
  hold.release();
  REQUIRE(d.solveWait(p).has_value());
  REQUIRE(d.solveState(p) == SolveState::Paused);
  const Result<std::string> paused = d.saveBytes();
  REQUIRE(paused.has_value());

  const std::set<std::string> beside = namesOf(during->bytes);
  const std::set<std::string> asPaused = namesOf(*paused);
  CHECK(std::ranges::includes(asPaused, beside));
  CHECK(beside == asPaused);
  // (a paused sliding solve's file: the counts, the times of the moves,
  // the position and the start that waits)
  for (const char* name :
       {"puzzle/problems/problem@state", "puzzle/problems/problem@searchDepth",
        "puzzle/problems/problem@slideLevelMs", "puzzle/problems/problem/assembler",
        "puzzle/problems/problem/pending"}) {
    INFO(name);
    CHECK(beside.contains(name));
  }
}

// A sliding run saved at several moves (held at each, so that the save lands
// there): each file holds what the file of the solve paused at that move
// holds, and carried on with that paused solve's folder (the search saved at
// the same move) it ends as the straight solve, as do the solve paused there
// and the run saved beside.
TEST_CASE("document save: a sliding run saved at several moves, each file as the solve paused there",
          "[app][save][sliding][parallel][slow]") {
  const ScratchDir scratch("docsave_moves");
  const Answer expected = straight(kKlotski, solveIn(scratch.path() / "straight"));
  REQUIRE(expected.solutions > 0);
  const SolveOptions o = solveIn(scratch.path() / "work");
  constexpr std::array<std::uint64_t, 3> moves = {10, 30, 50};
  constexpr std::uint64_t kPauseAt = 60;

  Document d = fresh(kKlotski);
  const Id p = d.problemIds().front();
  SolveSession& s = DocumentTestAccess::session(d, p, o);
  std::array<Hold, moves.size()> holds;
  std::array<std::atomic<bool>, moves.size()> armed = {true, true, true};
  std::atomic<bool> pauseArmed{true};
  const DepthWatch watch(s, [&](std::uint64_t depth) {
    for (std::size_t i = 0; i < moves.size(); i++) {
      if (depth == moves.at(i) && armed.at(i).exchange(false)) {
        holds.at(i).arrive();
      }
    }
    if (depth == kPauseAt && pauseArmed.exchange(false)) {
      s.pause();
    }
  });
  REQUIRE(d.solveStart(p, o).has_value());
  std::vector<std::string> files;
  for (std::size_t i = 0; i < moves.size(); i++) {
    REQUIRE(holds.at(i).awaitArrival(d, p));
    const Result<WrittenBytes> w = d.writeBytes();
    REQUIRE(w.has_value());
    REQUIRE(w->solving.size() == 1);
    CHECK(w->solving[0].copy.kind == Kind::Move);
    CHECK(w->solving[0].copy.move == moves.at(i));
    files.push_back(w->bytes);
    holds.at(i).release();
  }
  REQUIRE(d.solveWait(p).has_value());
  REQUIRE(d.solveState(p) == SolveState::Paused);
  (void)d.poll();

  for (std::size_t i = 0; i < moves.size(); i++) {
    const std::uint64_t move = moves.at(i);
    INFO("move " << move);
    // the solve paused at that move, in a folder of its own
    const std::filesystem::path pausedWork = scratch.path() / ("paused" + std::to_string(move));
    const SolveOptions po = solveIn(pausedWork);
    Document f = fresh(kKlotski);
    const Id q = f.problemIds().front();
    SolveSession& fs = DocumentTestAccess::session(f, q, po);
    std::atomic<bool> fArmed{true};
    const DepthWatch pauseThere(fs, [&](std::uint64_t depth) {
      if (depth == move && fArmed.exchange(false)) {
        fs.pause();
      }
    });
    REQUIRE(f.solveStart(q, po).has_value());
    REQUIRE(f.solveWait(q).has_value());
    REQUIRE(f.solveState(q) == SolveState::Paused);
    (void)f.poll();
    const Result<std::string> paused = f.saveBytes();
    REQUIRE(paused.has_value());
    const Held asPaused = heldIn(*paused);
    CHECK(asPaused.state == ProblemState::Solving);
    CHECK(asPaused.searchDepth == move);
    CHECK(asPaused.pending.size() == 1);
    CHECK(heldIn(files.at(i)) == asPaused);

    // the file saved beside the run, carried on with a copy of that folder
    const std::filesystem::path copied = scratch.path() / ("copied" + std::to_string(move));
    std::filesystem::copy(pausedWork, copied, std::filesystem::copy_options::recursive);
    const SolveOptions co = solveIn(copied);
    Document e = reopened(files.at(i));
    SolveSession& again = DocumentTestAccess::session(e, e.problemIds().front(), co);
    std::atomic<std::uint64_t> first{0};
    std::atomic<bool> told{false};
    const DepthWatch carried(again, [&](std::uint64_t depth) {
      if (!told.exchange(true)) {
        first = depth;
      }
    });
    CHECK(carriedOn(e, co) == expected);
    CHECK(first.load() >= move);
    // and the solve paused there, carried on
    solveToEnd(f, q, po);
    CHECK(answerOf(f, 0) == expected);
  }
  solveToEnd(d, p, o);
  CHECK(answerOf(d, 0) == expected);
}

// ---- assembly ---------------------------------------------------------------------

// An assembly solve (both solvers): before its first save point a save
// writes the problem as before Solve; paused at a save point, as it stands
// (and the document is clean); carried on from there, as at that save
// point. Each file, carried on in a second document, ends as the straight
// solve, and the rescue copy's base is of the bytes written.
TEST_CASE("document save: beside an assembly run, as before Solve and as at a save point",
          "[app][save][parallel]") {
  const ScratchDir scratch("docsave_assembly");
  for (const SolverType solver : {SolverType::Classic, SolverType::Crowell}) {
    INFO("solver " << static_cast<int>(solver));
    SolveOptions o = solveIn(scratch.path() / "work", 1);
    o.solver = solver;
    const Answer expected = straight(kPieces, o);
    REQUIRE(expected.solutions > 100);

    // Before the first save point: the problem as before Solve. (A run that
    // ended before the save is tried again.)
    bool left = false;
    for (int attempt = 0; attempt < 40 && !left; attempt++) {
      Document d = fresh(kPieces);
      const std::filesystem::path file = scratch.path() / "left.xmpuzzle";
      REQUIRE(d.save(file).has_value());
      const Id p = d.problemIds().front();
      REQUIRE(d.solveStart(p, o).has_value());
      const Result<SaveReport> report = d.save(file);
      REQUIRE(report.has_value());
      if (report->solving.empty()) {
        REQUIRE(d.solveWait(p).has_value());
        continue;
      }
      left = true;
      REQUIRE(report->solving.size() == 1);
      CHECK(report->solving[0].copy.kind == Kind::Left);
      CHECK(d.dirty());
      if (isActive(d.solveState(p))) {
        const std::string line = runLine(d, p);
        INFO(line);
        CHECK(line == "solve running. Not saved: the file holds it as before Solve.");
      }
      Document e = opened(file);
      CHECK(e.puzzle().getProblem(0).getSolveState() == ProblemState::Unsolved);
      CHECK(e.puzzle().getProblem(0).getNumberOfSavedSolutions() == 0);
      CHECK(carriedOn(e, o) == expected);
      REQUIRE(d.solveWait(p).has_value());
      CHECK(answerOf(d, 0) == expected);
    }
    CHECK(left);

    // Paused at a save point, then carried on.
    bool carried = false;
    for (int attempt = 0; attempt < 40 && !carried; attempt++) {
      Document d = fresh(kPieces);
      const Id p = d.problemIds().front();
      REQUIRE(d.solveStart(p, o).has_value());
      for (;;) {
        const SolveProgress now = d.solveProgress(p).value();
        if (!isActive(now.state) || now.solutions >= 100) {
          break;
        }
        std::this_thread::yield();
      }
      while (isActive(d.solveState(p))) {
        REQUIRE(d.solvePauseAtSavePoint(p).has_value());
        std::this_thread::yield();
      }
      REQUIRE(d.solveWait(p).has_value());
      (void)d.poll();
      if (d.solveState(p) != SolveState::Paused) {
        continue;
      }
      REQUIRE(d.solveProgress(p).value().atSavePoint);
      const std::filesystem::path atPoint = scratch.path() / "point.xmpuzzle";
      const Result<SaveReport> now = d.save(atPoint);
      REQUIRE(now.has_value());
      REQUIRE(now->solving.size() == 1);
      CHECK(now->solving[0].copy.kind == Kind::Now);
      // the file holds the solve as it stands
      CHECK_FALSE(d.dirty());

      REQUIRE(d.solveResume(p, o).has_value());
      const std::filesystem::path besideRun = scratch.path() / "beside.xmpuzzle";
      const Result<SaveReport> report = d.save(besideRun);
      const Result<WrittenBytes> rescue = d.writeBytes(true);
      REQUIRE(report.has_value());
      REQUIRE(rescue.has_value());
      if (report->solving.empty() || rescue->solving.empty()) {
        REQUIRE(d.solveWait(p).has_value());
        continue;
      }
      carried = true;
      CHECK(report->solving[0].copy.kind == Kind::SavePoint);
      CHECK(rescue->solving[0].copy.kind == Kind::SavePoint);
      CHECK(d.dirty());
      if (isActive(d.solveState(p))) {
        const std::string line = runLine(d, p);
        INFO(line);
        CHECK(line == "solve running. Saved as at an earlier pause or save point" +
                          std::string(kAfter));
      }
      // what a save before the Continue wrote
      CHECK(problemElement(xmlOf(besideRun)) == problemElement(xmlOf(atPoint)));
      // the rescue copy's base fits its bytes (its solutions' count, by place)
      Document r = reopened(rescue->bytes);
      CHECK(r.adoptChangeBase(rescue->base));
      // and the file carried on ends as the straight solve, as does the run
      Document e = opened(besideRun);
      CHECK(carriedOn(e, o) == expected);
      REQUIRE(d.solveWait(p).has_value());
      solveToEnd(d, p, o);
      CHECK(answerOf(d, 0) == expected);
    }
    CHECK(carried);
  }
}

// An assembly run (both solvers) paused at a save point at several
// moments: each time the file of the solve paused there, and the file saved
// beside the run carried on from there (as at that save point), hold the
// same problem; each file, carried on in a document of its own, ends as the
// straight solve, its solutions compared as a multiset, and so does the
// run. (One thread: a save point waits for the take-aparts handed over, and
// on two threads the run is through in three.)
TEST_CASE("document save: an assembly run saved at several save points, each file carried on",
          "[app][save][parallel]") {
  const ScratchDir scratch("docsave_points");
  for (const SolverType solver : {SolverType::Classic, SolverType::Crowell}) {
    INFO("solver " << static_cast<int>(solver));
    SolveOptions o = solveIn(scratch.path() / "work", 1);
    o.solver = solver;
    const Answer expected = straight(kPieces, o);
    REQUIRE(expected.solutions > 100);
    // (a run that ends before its third save point is tried again)
    std::vector<std::string> files;
    for (int attempt = 0; attempt < 40 && files.size() < 3; attempt++) {
      files.clear();
      Document d = fresh(kPieces);
      const Id p = d.problemIds().front();
      REQUIRE(d.solveStart(p, o).has_value());
      std::uint64_t last = 0;
      while (files.size() < 3) {
        // a solution more than at the last save point, then the next
        for (;;) {
          const SolveProgress now = d.solveProgress(p).value();
          if (!isActive(now.state) || now.solutions > last) {
            break;
          }
          std::this_thread::yield();
        }
        while (isActive(d.solveState(p))) {
          REQUIRE(d.solvePauseAtSavePoint(p).has_value());
          std::this_thread::yield();
        }
        REQUIRE(d.solveWait(p).has_value());
        (void)d.poll();
        if (d.solveState(p) != SolveState::Paused) {
          break;
        }
        REQUIRE(d.solveProgress(p).value().atSavePoint);
        last = d.solveProgress(p).value().solutions;
        const Result<WrittenBytes> atPoint = d.writeBytes();
        REQUIRE(atPoint.has_value());
        REQUIRE(atPoint->solving.size() == 1);
        CHECK(atPoint->solving[0].copy.kind == Kind::Now);
        REQUIRE(d.solveResume(p, o).has_value());
        const Result<WrittenBytes> beside = d.writeBytes();
        REQUIRE(beside.has_value());
        if (!beside->solving.empty()) {
          CHECK(beside->solving[0].copy.kind == Kind::SavePoint);
          CHECK(problemElement(xmlOf(beside->bytes)) == problemElement(xmlOf(atPoint->bytes)));
        }
        files.push_back(atPoint->bytes);
      }
      REQUIRE(d.solveWait(p).has_value());
      solveToEnd(d, p, o);
      CHECK(answerOf(d, 0) == expected);
    }
    REQUIRE(files.size() == 3);
    std::uint64_t before = 0;
    for (const std::string& bytes : files) {
      const Held held = heldIn(bytes);
      CHECK(held.state == ProblemState::Solving);
      CHECK_FALSE(held.position.empty());
      CHECK(held.solutions >= before);
      before = held.solutions;
      Document e = reopened(bytes);
      CHECK(carriedOn(e, o) == expected);
    }
  }
}

// ---- stacking ---------------------------------------------------------------------

// A stacking search saves itself in its folder as it goes: a save beside it
// writes the problem as before the run, which names that folder, so the
// file carries the search on from there (Continue, in a second document,
// once the run is paused), to the straight solve's end. The run is held at
// a level while it is saved beside and its pause asked for, so that both
// land before its end however fast the build: the whole search of the
// four-disc swap takes about 10 ms in the release build, and a save 5 ms.
TEST_CASE("document save: beside a stacking run, the problem as before the run",
          "[app][save][stacking][parallel]") {
  const ScratchDir scratch("docsave_stacking");
  const Answer expected = straight(kPanex, solveIn(scratch.path() / "straight"));
  const std::filesystem::path file = scratch.path() / "saved.xmpuzzle";
  const SolveOptions o = solveIn(scratch.path() / "work");
  Document d = fresh(kPanex);
  REQUIRE(d.save(file).has_value());
  const Id p = d.problemIds().front();
  SolveSession& s = DocumentTestAccess::session(d, p, o);
  Hold hold;
  std::atomic<unsigned int> levels{0};
  std::atomic<bool> holdArmed{true};
  SolveSessionTestAccess::onPanexSearch(s, [&](panex::PanexSearch& search) {
    search.onLevel = [&](const std::string&) {
      if (++levels == 10 && holdArmed.exchange(false)) {
        hold.arrive();
      }
    };
  });
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(hold.awaitArrival(d, p));
  REQUIRE(isActive(d.solveState(p)));

  const Result<SaveReport> report = d.save(file);
  REQUIRE(report.has_value());
  CHECK(isActive(d.solveState(p)));
  REQUIRE(report->solving.size() == 1);
  CHECK(report->solving[0].problem == p);
  CHECK(report->solving[0].copy.kind == Kind::BeforeRun);
  CHECK(d.dirty());
  {
    const std::string line = runLine(d, p);
    INFO(line);
    CHECK(line.ends_with(". Its search is kept in the cache folder, and the saved file carries "
                         "it on from there."));
  }
  REQUIRE(d.solvePause(p).has_value());
  hold.release();
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();
  REQUIRE(d.solveState(p) == SolveState::Paused);
  CHECK(d.dirty());

  // the file names the folder, and its Continue carries the search on
  {
    Document e = opened(file);
    const Id q = e.problemIds().front();
    CHECK(e.puzzle().getProblem(0).getSolveState() == ProblemState::Unsolved);
    CHECK(e.savedSearch(q, o.stacking.workDir).value().has_value());
    solveToEnd(e, q, o);
    CHECK(answerOf(e, 0) == expected);
  }
  // and the run saved beside, which begins again (the file's Continue
  // finished the search it had saved)
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(d.solveWait(p).has_value());
  CHECK(answerOf(d, 0) == expected);
}

// ---- refusals, and the problems no run writes -------------------------------------

// ---- what the document says after the save ----------------------------------------

// A save made after a run has ended and before the document has polled its
// end writes the problem as the run left it (no run is active: its copy is
// None, or Now at a save point): the run's end, polled, is then no change
// of the file's, and the document is clean, its list empty. A run that
// ends after the save still makes it unsaved at its poll. (Audit S,
// finding 2: the poll made it unsaved again, its list saying the changes
// were undone; the engine handles a request before its poll, up to 50 ms
// after a run's end.)
TEST_CASE("document save: between a run's end and its poll, the file holds it whole",
          "[app][save][parallel]") {
  const ScratchDir scratch("docsave_endpoll");
  const SolveOptions o = solveIn(scratch.path() / "work");
  const std::filesystem::path file = scratch.path() / "saved.xmpuzzle";
  for (const char* name : {kPieces, kKlotski}) {
    INFO(name);
    Document d = fresh(name);
    REQUIRE(d.save(file).has_value());
    const Id p = d.problemIds().front();
    REQUIRE(d.solveStart(p, o).has_value());
    REQUIRE(d.solveWait(p).has_value());
    REQUIRE(d.solveState(p) == SolveState::Finished);
    // (not polled yet)
    const Result<SaveReport> report = d.save(file);
    REQUIRE(report.has_value());
    CHECK(report->solving.empty());
    CHECK_FALSE(d.dirty());
    CHECK(d.poll());
    CHECK_FALSE(d.dirty());
    const UnsavedChanges list = d.unsavedChanges();
    CHECK_FALSE(list.dirty);
    CHECK(list.entries.empty());
    CHECK(opened(file).puzzle().getProblem(0).getSolveState() == ProblemState::Solved);

    // a run that ends after the save: unsaved at its poll, as ever
    REQUIRE(d.solveStart(p, o).has_value());
    REQUIRE(d.solveWait(p).has_value());
    (void)d.poll();
    CHECK(d.dirty());
    // and saved after its end again, before the poll of a third run's end
    REQUIRE(d.save(file).has_value());
    REQUIRE(d.solveStart(p, o).has_value());
    REQUIRE(d.solveWait(p).has_value());
    REQUIRE(d.save(file).has_value());
    (void)d.poll();
    CHECK_FALSE(d.dirty());
  }

  // An assembly run paused at a save point, saved before the poll (Now):
  // in the file as it stands, so clean once polled; carried on, unsaved.
  SolveOptions one = o;
  one.threads = 1;
  bool paused = false;
  for (int attempt = 0; attempt < 40 && !paused; attempt++) {
    Document d = fresh(kPieces);
    REQUIRE(d.save(file).has_value());
    const Id p = d.problemIds().front();
    REQUIRE(d.solveStart(p, one).has_value());
    for (;;) {
      const SolveProgress now = d.solveProgress(p).value();
      if (!isActive(now.state) || now.solutions >= 20) {
        break;
      }
      std::this_thread::yield();
    }
    while (isActive(d.solveState(p))) {
      REQUIRE(d.solvePauseAtSavePoint(p).has_value());
      std::this_thread::yield();
    }
    REQUIRE(d.solveWait(p).has_value());
    if (d.solveState(p) != SolveState::Paused) {
      continue;
    }
    paused = true;
    const Result<SaveReport> report = d.save(file);
    REQUIRE(report.has_value());
    REQUIRE(report->solving.size() == 1);
    CHECK(report->solving[0].copy.kind == Kind::Now);
    (void)d.poll();
    CHECK_FALSE(d.dirty());
    CHECK(d.unsavedChanges().entries.empty());
    REQUIRE(d.solveResume(p, one).has_value());
    CHECK(d.dirty());
    REQUIRE(d.solveAbort(p).has_value());
    (void)d.poll();
  }
  CHECK(paused);
}

// A sliding run saved as of a move, paused, and carried on as another
// search (the switch: Efficiency mode's Continue from a full search, as the
// relaxed puzzle's): the file holds the search it was carried on from,
// which its Continue takes up only while that search's folder is there,
// and which the search made from it deletes once its ends have met. The
// running line says so, and once the folder is gone, that the file's
// Continue begins that search again; the same of a file saved while the
// solve was paused, and of that file opened in a second document (with a
// copy of the folder) and carried on there as the relaxed puzzle's, no
// save of its own made. (Audit S, finding 3: the line said "Saved as of
// move 2" all through.)
TEST_CASE("document save: a run carried on as another search, the file's search kept and gone",
          "[app][save][sliding][parallel]") {
  const ScratchDir scratch("docsave_switch");
  const auto optionsIn = [](const std::filesystem::path& work) {
    SolveOptions o = solveIn(work, 1);
    o.sliding.nested = true;
    o.sliding.optimizedPaths = true;
    return o;
  };
  const auto relaxedOf = [](SolveOptions o) {
    o.sliding.efficiency = true;
    o.sliding.windowFromSaved = true;
    return o;
  };
  // The full search's folder in a work folder: the one the paused solve has.
  const auto folderIn = [](const std::filesystem::path& work) {
    std::filesystem::path full;
    for (const auto& e : std::filesystem::directory_iterator(work / "sliding")) {
      if (e.is_directory()) {
        REQUIRE(full.empty());
        full = e.path();
      }
    }
    REQUIRE_FALSE(full.empty());
    return full;
  };
  // A paused solve carried on as the relaxed puzzle's, its running line
  // read at the first level end with the full search's folder there, and at
  // the first with it gone.
  const auto switched = [](Document& d, Id p, const SolveOptions& relaxed,
                           const std::filesystem::path& full, std::uint64_t move) {
    SolveSession& s = DocumentTestAccess::session(d, p, relaxed);
    Hold kept;
    Hold gone;
    std::atomic<bool> keptArmed{true};
    std::atomic<bool> goneArmed{true};
    const DepthWatch watch(s, [&](std::uint64_t /*depth*/) {
      if (std::filesystem::exists(full)) {
        if (keptArmed.exchange(false)) {
          kept.arrive();
        }
      } else if (goneArmed.exchange(false)) {
        gone.arrive();
      }
    });
    REQUIRE(d.solveResume(p, relaxed).has_value());
    REQUIRE(kept.awaitArrival(d, p));
    {
      const std::string line = runLine(d, p);
      INFO(line);
      CHECK(line.ends_with(". Saved as of move " + std::to_string(move) +
                           " of the search it was carried on from, which the file takes up only "
                           "while that is kept."));
    }
    kept.release();
    REQUIRE(gone.awaitArrival(d, p));
    {
      const std::string line = runLine(d, p);
      INFO(line);
      CHECK(line.ends_with(". Not saved: the file holds the search it was carried on from, which "
                           "is deleted, so Continue begins it again."));
    }
    gone.release();
    REQUIRE(d.solveWait(p).has_value());
    (void)d.poll();
  };

  enum class Saved : std::uint8_t { Beside, Paused, Opened };
  for (const Saved saved : {Saved::Beside, Saved::Paused, Saved::Opened}) {
    INFO((saved == Saved::Beside   ? "saved beside the run"
          : saved == Saved::Paused ? "saved while paused"
                                   : "the file opened in a second document"));
    const std::filesystem::path work = scratch.path() / ("w" + std::to_string(static_cast<int>(saved)));
    const SolveOptions o = optionsIn(work);
    const std::filesystem::path file =
        scratch.path() / ("saved" + std::to_string(static_cast<int>(saved)) + ".xmpuzzle");

    Document d = fresh("sliding/slide_carried_cells.xmpuzzle");
    REQUIRE(d.save(file).has_value());
    const Id p = d.problemIds().front();
    {
      SolveSession& s = DocumentTestAccess::session(d, p, o);
      Hold atSave;
      const DepthWatch watch(s, [&](std::uint64_t depth) {
        if (depth == 2 && saved == Saved::Beside) {
          atSave.arrive();
        } else if (depth == 3) {
          s.pause();
        }
      });
      REQUIRE(d.solveStart(p, o).has_value());
      if (saved == Saved::Beside) {
        REQUIRE(atSave.awaitArrival(d, p));
        const Result<SaveReport> report = d.save(file);
        REQUIRE(report.has_value());
        REQUIRE(report->solving.size() == 1);
        REQUIRE(report->solving[0].copy.kind == Kind::Move);
        REQUIRE(report->solving[0].copy.move == 2);
        atSave.release();
      }
      REQUIRE(d.solveWait(p).has_value());
      (void)d.poll();
      REQUIRE(d.solveState(p) == SolveState::Paused);
    }
    if (saved != Saved::Beside) {
      REQUIRE(d.save(file).has_value());
    }
    const std::uint64_t move = saved == Saved::Beside ? 2 : 3;
    if (saved != Saved::Opened) {
      switched(d, p, relaxedOf(o), folderIn(work), move);
      continue;
    }
    const std::filesystem::path copied = scratch.path() / "copied";
    std::filesystem::copy(work, copied, std::filesystem::copy_options::recursive);
    Document e = opened(file);
    switched(e, e.problemIds().front(), relaxedOf(optionsIn(copied)), folderIn(copied), move);
  }
}

// A background job still refuses a save; a run does not, and a problem whose
// solve is not running is written as it is, its game the live one.
TEST_CASE("document save: refused beside a background job, written beside a run",
          "[app][save][parallel]") {
  const ScratchDir scratch("docsave_jobs");
  Document d = fresh(kPieces);
  const Id p = d.problemIds().front();
  SolveOptions o = solveIn(scratch.path() / "work", 1);
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();

  // an analysis (its job is the document's until poll() takes its results)
  AnalyseOptions a;
  a.which = AnalyseWhich::One;
  a.solution = d.puzzle().getProblem(0).getSavedSolution(0).getId();
  a.threads = 1;
  REQUIRE(d.analyseStart(p, a).value() == 1);
  const std::uint64_t rev = d.revision();
  const Result<SaveReport> refused = d.save(scratch.path() / "no.xmpuzzle");
  REQUIRE_FALSE(refused.has_value());
  CHECK(refused.error().code == Errc::InvalidState);
  CHECK(d.saveBytes().error().code == Errc::InvalidState);
  CHECK(d.writeBytes(true).error().code == Errc::InvalidState);
  CHECK(d.revision() == rev);
  CHECK_FALSE(std::filesystem::exists(scratch.path() / "no.xmpuzzle"));
  while (d.solving()) {
    (void)d.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  // a second problem solved beside the first's game: the first is written as
  // it is, with its game, and the report names the running one alone; the
  // running one's game is written too (the live one), and its problem given
  // it once its run is over (a run holds its problem)
  const Id other = d.duplicateProblem(p).value();
  REQUIRE(d.setPlayState(p, PlayGame{"a game", -1, -1}).has_value());
  REQUIRE(d.solveStart(other, o).has_value());
  REQUIRE(d.setPlayState(other, PlayGame{"the other's", -1, -1}).has_value());
  const Result<SaveReport> report = d.save(scratch.path() / "beside.xmpuzzle");
  REQUIRE(report.has_value());
  for (const SavedSolve& s : report->solving) {
    CHECK(s.problem == other);
  }
  {
    const Document e = opened(scratch.path() / "beside.xmpuzzle");
    CHECK(e.puzzle().getProblem(0).getNumberOfSavedSolutions() ==
          d.puzzle().getProblem(0).getNumberOfSavedSolutions());
    CHECK(e.puzzle().getProblem(0).getPlayState().text == "a game");
    CHECK(e.puzzle().getProblem(1).getPlayState().text == "the other's");
  }
  CHECK(d.puzzle().getProblem(0).getPlayState().text == "a game");
  REQUIRE(d.solveWait(other).has_value());
  (void)d.poll();
  CHECK(d.puzzle().getProblem(1).getPlayState().text == "the other's");
  CHECK_FALSE(d.playUnsaved());
}

// ---- saves again and again beside runs ------------------------------------------

// Saves (to a file and as bytes with the rescue copy's base) and lists of
// changes again and again while runs of each family write their problems:
// for ThreadSanitizer (the writer never reads a problem a run writes), with
// a puzzle whose result has a symmetry breaker. Each file opens, and the
// runs end as the straight solves. A run that ended before any save was
// taken beside it is solved again: in the release build Bermuda's search
// after Prepare, the assembly run and the four-disc swap are each through
// in a few saves (one takes about 5 ms), and on a busy machine before the
// first.
TEST_CASE("document save: saved again and again beside runs of each family",
          "[app][save][parallel][slow]") {
  const ScratchDir scratch("docsave_again");
  struct Family {
    const char* fixture;
    bool prepareFirst;
    bool takeApart;
    unsigned int threads;
  };
  const Family families[] = {
      // the rotation checks run on the worker threads; Prepare first, its
      // search being short beside its preparing
      {"Bermuda.xmpuzzle", true, false, 4},
      // take-aparts writing solutions while the copies are taken
      {kPieces, false, true, 2},
      {kKlotski, false, true, 2},
      {kPanex, false, true, 2},
  };
  for (const Family& f : families) {
    INFO(f.fixture);
    const std::filesystem::path work = scratch.path() / std::filesystem::path(f.fixture).stem();
    SolveOptions straightOptions = solveIn(work / "straight", f.threads);
    straightOptions.disassemble = f.takeApart;
    const Answer expected = straight(f.fixture, straightOptions);
    std::filesystem::create_directories(work);
    const std::filesystem::path file = work / "saved.xmpuzzle";

    unsigned int beside = 0;
    unsigned int saves = 0;
    unsigned int runs = 0;
    for (; runs < 20 && beside == 0; runs++) {
      // (a folder each: a run's search is never another's)
      SolveOptions o = solveIn(work / ("work" + std::to_string(runs)), f.threads);
      o.disassemble = f.takeApart;
      Document d = fresh(f.fixture);
      const Id p = d.problemIds().front();
      if (f.prepareFirst) {
        REQUIRE(d.solvePrepare(p, o).has_value());
        REQUIRE(d.solveWait(p).has_value());
        (void)d.poll();
        REQUIRE(d.solveState(p) == SolveState::Paused);
        REQUIRE(d.solveResume(p, o).has_value());
      } else {
        REQUIRE(d.solveStart(p, o).has_value());
      }
      // (each save asks a sliding search to save its level soon, which
      // slows it: enough saves beside the run, then it goes on alone)
      for (unsigned int now = 0; (isActive(d.solveState(p)) && beside < 20) || now < 3; now++) {
        const Result<SaveReport> report = d.save(file);
        INFO((report ? std::string() : report.error().message));
        REQUIRE(report.has_value());
        const Result<WrittenBytes> bytes = d.writeBytes(true);
        REQUIRE(bytes.has_value());
        (void)d.unsavedChanges();
        if (!report->solving.empty()) {
          beside++;
          CHECK(report->solving[0].copy.kind != Kind::None);
        }
        CHECK(Document::openBytes(bytes->bytes).has_value());
        Result<Document> reopen = Document::open(file);
        CHECK(reopen.has_value());
        saves++;
      }
      REQUIRE(d.solveWait(p).has_value());
      solveToEnd(d, p, o);
      CHECK(answerOf(d, 0) == expected);
    }
    INFO(runs << " runs, " << saves << " saves, " << beside << " beside a run");
    CHECK(beside > 0);
  }
}
