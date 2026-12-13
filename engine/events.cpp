#include "shapelogic/app/tray_edits.h"
#include "convert.h"
#include "engine.h"

#include "app_log.h"

#include <algorithm>
#include <optional>

namespace sl::engine {

namespace {

constexpr std::chrono::milliseconds kProgressEvery(250);

std::string problemName(app::Id id) { return formatId(IdKind::Problem, id); }

// The solves of one problem.
void pollSolve(State& s, app::Id id, unsigned int index, State::Watch& w,
               std::chrono::steady_clock::time_point now) {
  app::Document& d = s.document();
  const bool due = now - w.progressAt >= kProgressEvery;
  // The state and the progress told with it are one picture: a run that
  // is due a progress tells the state that progress was taken in (a pause
  // that came meanwhile is told now, not with the progress of a running
  // search beside it). A state not active stays as it is until this
  // thread moves it, so a progress read later at the end goes with it.
  SolveState state = d.solveState(id);
  std::optional<SolveProgress> progress;
  if (isActive(state) && due) {
    if (Result<SolveProgress> g = d.solveProgress(id)) {
      state = g->state;
      progress = std::move(*g);
    }
  }
  const bool changed = state != w.state || w.launched;
  const bool ended = changed && !isActive(state);
  w.launched = false;
  // the solve's lines for the app's log (taken even with the log off, so
  // that they do not pile up)
  if (std::vector<LogLine> lines = d.takeSolveLog(id); !lines.empty() && s.settings.log != LogSetting::Off) {
    const std::string title = problemTitle(s, id);
    for (const LogLine& line : lines) {
      logLine(s, line.level, "Search Note", title + ": " + line.text);
    }
  }
  if (changed && s.settings.log != LogSetting::Off && !isActive(state) && state != SolveState::Idle) {
    const char* event = state == SolveState::Paused     ? "Solve Paused"
                        : state == SolveState::Finished ? "Solve Finished"
                                                        : "Solve Failed";
    logLine(s, state == SolveState::Error ? LogLevel::Error : LogLevel::Info, event,
            problemTitle(s, id) + ": the solve is " + std::string(solveStateName(state)) + ".");
    const std::string note = d.solveNote(id);
    if (!note.empty()) {
      const bool cut = note.find("not searched completely") != std::string::npos;
      logLine(s, cut ? LogLevel::Warning : LogLevel::Info, cut ? "Search Incomplete" : "Solve Note",
              problemTitle(s, id) + ": " + note);
    }
    if (const std::optional<FolderFailure> f = d.solveFolderFailure(id)) {
      logLine(s, LogLevel::Error, "Search Folder Failed",
              problemTitle(s, id) + ": the search folder " + f->folder + " could not be used: " + f->reason);
    }
  }
  if (changed) {
    s.out.notify("solve.state", Json{{"problem", problemName(id)}, {"state", solveStateName(state)}});
    if (state == SolveState::Error) {
      if (const std::optional<SolveFailure> f = d.solveFailure(id)) {
        s.out.notify("solve.error", Json{{"problem", problemName(id)}, {"failure", failureJson(*f)}});
        logLine(s, LogLevel::Error, "Solve Failed",
                problemTitle(s, id) + ": " + f->message +
                    (f->file.empty() ? std::string() : " (" + f->file + ":" + std::to_string(f->line) + ")"));
      }
    }
  }
  if (!progress && ended) {
    if (Result<SolveProgress> g = d.solveProgress(id)) {
      progress = std::move(*g);
    }
  }
  if (progress) {
    s.out.notify("solve.progress", Json{{"problem", problemName(id)},
                                        {"state", solveStateName(progress->state)},
                                        {"progress", progressJson(*progress)}});
  }
  if ((isActive(state) && due) || ended) {
    w.progressAt = now;
  }
  if (w.preview && isActive(state) && due) {
    // the picture asked for at the last tick, and the next one asked for
    if (const std::optional<SearchSnapshot> snap = d.takeSolveSample(id)) {
      const char* source = snap->source == SampleSource::TakeApart ? "takeApart" : "search";
      s.out.notify("solve.preview", Json{{"problem", problemName(id)},
                                         {"source", source},
                                         {"placements", placementsJson(snap->placements)}});
    }
    d.requestSolveSample(id);
  }
  if (isActive(state) || changed) {
    // the saved list: the problem counts its changes (a solution added, a
    // sorted insert at the limit, the list thinned)
    struct Seen {
      std::uint64_t version;
      std::size_t saved;
      std::uint64_t assemblies;
      std::uint64_t solutions;
    };
    const Seen seen = d.readProblem(index, [](const Problem& pr) {
      Seen v{pr.solutionsVersion(), pr.getNumberOfSavedSolutions(), 0, 0};
      if (pr.numAssembliesKnown()) {
        v.assemblies = pr.getNumAssemblies();
        v.solutions = pr.getNumSolutions();
      }
      return v;
    });
    if (seen.version != w.solutionsVersion && (due || ended)) {
      s.out.notify("solve.solutionsAdded", Json{{"problem", problemName(id)},
                                                {"saved", seen.saved},
                                                {"solutionsVersion", seen.version},
                                                {"assemblies", seen.assemblies},
                                                {"solutions", seen.solutions}});
      w.solutionsVersion = seen.version;
    }
  }
  w.state = state;
}

Json analyseEvent(app::Id id, const app::AnalyseProgress& a) {
  return Json{{"problem", problemName(id)},
              {"total", a.total},
              {"done", a.done},
              {"separated", a.separated},
              {"stopped", a.stopped},
              {"failure", a.failure ? Json(*a.failure) : Json(nullptr)}};
}

// The analysis of one problem.
void pollAnalysis(State& s, app::Id id, State::Watch& w,
                  std::chrono::steady_clock::time_point now) {
  if (!w.analysing) {
    return;
  }
  const Result<app::AnalyseProgress> a = s.document().analyseProgress(id);
  if (!a) {
    w.analysing = false;
    return;
  }
  if (a->active) {
    if (now - w.analyseAt >= kProgressEvery && a->done != w.analysed) {
      s.out.notify("solution.analyseProgress", analyseEvent(id, *a));
      w.analyseAt = now;
      w.analysed = a->done;
    }
    return;
  }
  if (a->failure) {
    // told even with the log off (as before the log had levels)
    s.log << "shapelogic_engine: ERROR: Analysis Failed: " << problemTitle(s, id) << ": " << *a->failure
          << '\n';
  }
  s.out.notify("solution.analyseEnded", analyseEvent(id, *a));
  w.analysing = false;
}

// The fit of the tray's placements with one problem.
void pollFit(State& s, app::Id id, State::Watch& w, std::chrono::steady_clock::time_point now) {
  if (!w.fitting) {
    return;
  }
  const Result<app::PlacementFitProgress> f =
      app::TrayEdits(s.document()).fitPlacementsProgress(id);
  if (!f) {
    w.fitting = false;
    return;
  }
  Json told = placementFitJson(*f);
  told["problem"] = problemName(id);
  // A fit that ended after this poll took in the ended work still freezes
  // the document: its end is told at the next poll, when a client that
  // hears of it can change the tray at once.
  if (f->active || app::TrayEdits(s.document()).fittingPlacements(id)) {
    if (f->active && now - w.fitAt >= kProgressEvery) {
      s.out.notify("tray.fitProgress", std::move(told));
      w.fitAt = now;
    }
    return;
  }
  if (f->failure) {
    logLine(s, LogLevel::Error, "Placements Failed", problemTitle(s, id) + ": " + *f->failure);
  }
  s.out.notify("tray.fitEnded", std::move(told));
  w.fitting = false;
}

// The try of the tray's other tilts with one problem (decision 0056): the
// one tray.tiltsStart started, or the one the document started as the
// problem's solve finished (Document::poll), which is first seen here.
void pollTilts(State& s, app::Id id, State::Watch& w, std::chrono::steady_clock::time_point now) {
  const app::TrayEdits edits(s.document());
  const bool trying = edits.tryingTilts(id);
  if (!w.tilting) {
    if (!trying) {
      return;
    }
    w.tilting = true;
    w.tiltsAt = {};
  }
  const Result<app::TiltFitProgress> t = edits.tiltsProgress(id);
  if (!t) {
    w.tilting = false;
    return;
  }
  Json told = tiltsJson(s.document(), id, *t);
  told["problem"] = problemName(id);
  // A try that ended after this poll took in the ended work still freezes
  // the document, and its last result is not the problem's yet: its end is
  // told at the next poll (as a fit's).
  if (trying) {
    if (t->active && now - w.tiltsAt >= kProgressEvery) {
      s.out.notify("tray.tiltsProgress", std::move(told));
      w.tiltsAt = now;
    }
    return;
  }
  if (t->failure) {
    logLine(s, LogLevel::Error, "Other Tilts Failed", problemTitle(s, id) + ": " + *t->failure);
  }
  s.out.notify("tray.tiltsEnded", std::move(told));
  w.tilting = false;
}

// The assembly explorers being prepared (explore.openAssembly): how far
// each build is, at most four times a second, and its end, when its handle
// becomes an explorer or is given up with the reason. The builds that were
// stopped go once they have ended.
void pollExplorers(State& s, std::chrono::steady_clock::time_point now) {
  for (auto it = s.explorerBuilds.begin(); it != s.explorerBuilds.end();) {
    State::ExplorerBuild& b = it->second;
    const std::string handle = formatId(IdKind::AssemblyExplorer, it->first);
    if (b.build->active()) {
      if (now - b.toldAt >= kProgressEvery) {
        s.out.notify("explore.preparing", Json{{"handle", handle},
                                               {"reducing", b.build->reducing()},
                                               {"progress", prepareJson(b.build->progress())}});
        b.toldAt = now;
      }
      ++it;
      continue;
    }
    Result<app::AssemblyExplorer> e = b.build->take();
    if (e) {
      s.out.notify("explore.ready", Json{{"handle", handle},
                                         {"ready", true},
                                         {"placementsSupported", e->placementsSupported()},
                                         {"finished", e->finished()},
                                         {"message", nullptr}});
      s.assemblyExplorers.emplace(it->first, std::move(*e));
    } else {
      // the handle is given up: the matrix could not be made
      s.out.notify("explore.ready", Json{{"handle", handle},
                                         {"ready", false},
                                         {"placementsSupported", false},
                                         {"finished", 0},
                                         {"message", e.error().message}});
    }
    it = s.explorerBuilds.erase(it);
  }
  std::erase_if(s.stoppedBuilds, [](const auto& build) { return !build->active(); });
}

// The comparisons of solutions run as jobs (solution.swaps): how far each
// is, at most four times a second, and its end with its groups (kept for
// solution.delete). One of a problem that is gone is stopped and told so.
// The ones that were stopped go once they have ended.
void pollSwaps(State& s, std::chrono::steady_clock::time_point now) {
  for (auto it = s.swapJobs.begin(); it != s.swapJobs.end();) {
    State::SwapJob& job = it->second;
    const app::Id id = it->first;
    const std::string problem = formatId(IdKind::Problem, id);
    if (!s.document().problemIndex(id)) {
      job.search->stop();
      s.out.notify("solution.swapsEnded", Json{{"problem", problem},
                                               {"limit", job.asked.limit},
                                               {"stopped", true},
                                               {"failure", nullptr},
                                               {"found", nullptr}});
      s.stoppedSwaps.push_back(std::move(job.search));
      it = s.swapJobs.erase(it);
      continue;
    }
    if (job.search->active()) {
      if (now - job.toldAt >= kProgressEvery) {
        s.out.notify("solution.swapsProgress", Json{{"problem", problem},
                                                    {"limit", job.asked.limit},
                                                    {"progress", job.search->progress()}});
        job.toldAt = now;
      }
      ++it;
      continue;
    }
    Result<app::SwapGroups> found = job.search->take();
    Json ended{{"problem", problem},
               {"limit", job.asked.limit},
               {"stopped", false},
               {"failure", nullptr},
               {"found", nullptr}};
    if (found) {
      // of the list the job copied, which the ids and shapes are read from
      const Puzzle& copy = job.search->puzzle();
      ended["found"] = swapsFoundJson(copy, copy.getProblem(0), *found);
      s.swapsKept[id] = State::SwapsKept{job.asked, std::move(*found)};
    } else {
      ended["failure"] = found.error().message;
    }
    s.out.notify("solution.swapsEnded", std::move(ended));
    it = s.swapJobs.erase(it);
  }
  std::erase_if(s.stoppedSwaps, [](const auto& search) { return !search->active(); });
}

}  // namespace

void announceChange(State& s) {
  if (s.revision() == s.announced) {
    return;
  }
  s.announced = s.revision();
  const app::ChangeSet& c = s.document().lastChange();
  Json what = Json::array();
  for (const auto& [name, bit] : changeKindNames()) {
    if ((c.what & bit) != 0) {
      what.push_back(name);
    }
  }
  // ids of items that are gone by now (a later command in a group) are left out
  Json shapes = Json::array();
  for (const app::Id id : c.shapes) {
    if (s.document().shapeIndex(id)) {
      shapes.push_back(formatId(IdKind::Shape, id));
    }
  }
  Json problems = Json::array();
  for (const app::Id id : c.problems) {
    if (s.document().problemIndex(id)) {
      problems.push_back(formatId(IdKind::Problem, id));
    }
  }
  Json changed{{"revision", s.revision()},
               {"what", std::move(what)},
               {"shapes", std::move(shapes)},
               {"problems", std::move(problems)}};
  if (!c.notice.empty()) {
    changed["notice"] = c.notice;
  }
  Json dropped = Json::array();
  for (const app::DroppedResults& d : c.dropped) {
    if (s.document().problemIndex(d.problem)) {
      dropped.push_back(Json{{"problem", formatId(IdKind::Problem, d.problem)},
                             {"solutions", d.solutions},
                             {"paused", d.paused},
                             {"ms", d.ms},
                             {"depth", d.depth}});
    }
  }
  if (!dropped.empty()) {
    changed["dropped"] = std::move(dropped);
  }
  s.out.notify("document.changed", std::move(changed));
}

void pollEvents(State& s, std::chrono::steady_clock::time_point now,
                const std::function<void()>& between) {
  app::Document& d = s.document();
  // What background work finished goes in first (a revision of its own,
  // announced below). Taken in, a run or an analysis has ended, so the
  // telling below sees its last state and its final counts and tells them
  // before that revision; work that ends after the taking in is told here
  // and taken in at the next poll. (Told first and taken in after, a run
  // ending in between had its document.changed before its last state, and
  // an analysis's analyseEnded came after its results, with zeros.)
  d.poll();
  if (between) {
    between();
  }
  const std::vector<app::Id>& ids = d.problemIds();
  for (unsigned int i = 0; i < ids.size(); i++) {
    const app::Id id = ids[i];
    const auto it = s.watches.find(id);
    if (it == s.watches.end() && d.solveState(id) == SolveState::Idle) {
      continue;
    }
    State::Watch& w = it != s.watches.end() ? it->second : s.watches[id];
    pollSolve(s, id, i, w, now);
    pollAnalysis(s, id, w, now);
    pollFit(s, id, w, now);
    pollTilts(s, id, w, now);
  }
  // problems that are gone
  std::erase_if(s.watches, [&d](const auto& w) { return !d.problemIndex(w.first); });
  std::erase_if(s.pageOrders, [&d](const auto& o) { return !d.problemIndex(o.first); });
  std::erase_if(s.swapsKept, [&d](const auto& k) { return !d.problemIndex(k.first); });
  pollExplorers(s, now);
  pollSwaps(s, now);
  // the revision of what was taken in (and of anything else not yet told)
  announceChange(s);
}

}  // namespace sl::engine
