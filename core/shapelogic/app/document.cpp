// SPDX-License-Identifier: GPL-3.0-or-later
// The document's core: ids, the undo history (src/gui/shapehistory.cpp,
// generalised: each step keeps the parts of the document it changed, as
// they were, and undo and redo swap them back and forth), the guards of
// decision 0011, files, solving and queries. The commands are in
// document_commands.cpp.
#include "shapelogic/app/document.h"

#include "shapelogic/app/document_internal.h"
#include "shapelogic/app/open_report.h"
#include "shapelogic/app/solve_setup.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/base/version.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/io/imports.h"
#include "shapelogic/io/paused_solve.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/mesh/stl.h"
#include "shapelogic/model/grid_convert.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/solve/disassembler.h"
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solver_type.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace sl::app {

// ---- construction and files ---------------------------------------------------------

Document::Document(GridKind grid, DocumentSettings settings)
    : Document(std::make_unique<Puzzle>(GridType(grid)), std::move(settings)) {
  origin_ = ChangeOrigin::New;
}

Document::Document(std::unique_ptr<Puzzle> puzzle, DocumentSettings settings,
                   io::LoadReport report)
    : puzzle_(std::move(puzzle)), settings_(std::move(settings)), openReport_(std::move(report)) {
  // Each repair below goes into the open report beside the reader's (the
  // file repairs plan, stage B). The cleanups come first, then the base of
  // the list of changes, then the losses (stage C): the base holds what the
  // file has and a save would remove, so the list tells it.
  // a tilted puzzle's board and shapes follow its tray; one a shape does
  // not fit is left as read until the base is taken
  const bool trayFits = !puzzle_->tray() || adoptTray();
  assignIds();
  takeFilePlay();
  // A file from the original may list a board below a piece. A piece moved
  // past the 255th place loses its starts and goals, which only a puzzle of
  // more shapes than that can: its base is taken first, and kept when one
  // did.
  std::optional<ChangeBase> asRead;
  if (sliding::isSliding(*puzzle_)) {
    if (puzzle_->getNumberOfShapes() > SlideMarks::kMaxMark) {
      asRead = changeBaseOf(*puzzle_, changeIds());
    }
    const BoardsRaised raised = boardsAbovePieces();
    openReport_.add(io::RepairKind::BoardsMoved, raised.boards);
    openReport_.add(io::RepairKind::SlideMarksLost, raised.marksLost);
    if (raised.marksLost == 0) {
      asRead.reset();
    }
  }
  // the document as read is its saved state (the factories that make
  // another kind of document say which: origin_)
  if (asRead) {
    takeBase(ChangeOrigin::Opened, std::move(*asRead));
  } else {
    takeBase(ChangeOrigin::Opened);
  }
  if (!trayFits) {
    dropTray();
  }
  // without a tray there are no other tilts (a file edited by hand, or one
  // whose tray was just dropped)
  if (!puzzle_->tray()) {
    for (unsigned int p = 0; p < puzzle_->getNumberOfProblems(); p++) {
      Problem& pr = puzzle_->getProblem(p);
      if (!pr.otherTilts().empty()) {
        pr.clearOtherTilts();
        openReport_.add(io::RepairKind::OtherTiltsCleared);
      }
    }
  }
  // (a report with no version read is of no file: a new puzzle, an import,
  // a conversion, a paused solve imported)
  saveOnOpen_ = !openReport_.version.empty() && savesOnOpen(openReport_);
  firstSave_ = openReport_.version.empty() ? FirstSave::None : firstSaveOf(openReport_);
  // what was dropped or converted leaves the document unsaved, and is listed
  setOpened(app::openedChanges(openReport_));
}

void Document::setOpened(std::vector<OpenedChange> opened) {
  opened_ = std::move(opened);
  openDirty_ = !opened_.empty();
  changesKept_.reset();
}

void Document::openedUntitled() {
  openedAsCopy();
  // (Save As writes it: no file of the kind it was read from is written over)
  firstSave_ = FirstSave::None;
  if (opened_.empty()) {
    return;
  }
  setOpened({});
  // The puzzle as it opened is all this document stands for: its saved
  // state, with nothing of a file to tell as removed. (Not a rescue copy's,
  // which has the base it carried or none.)
  if (base_ && origin_ == ChangeOrigin::Opened && !solveDirty_) {
    takeBase(ChangeOrigin::Opened);
  }
}

Document::Document(Document&&) noexcept = default;

Document::~Document() {
  // the background jobs and solves first: they hold the puzzle
  jobs_.clear();
  sessions_.clear();
}

Result<Document> Document::open(const std::filesystem::path& path, DocumentSettings settings) {
  io::LoadReport report(versionString());
  Result<Puzzle> p = io::loadPuzzle(path, &report);
  if (!p) {
    return std::unexpected(p.error());
  }
  return Document(std::make_unique<Puzzle>(std::move(*p)), std::move(settings),
                  std::move(report));
}

Result<Document> Document::openBytes(std::string_view bytes, DocumentSettings settings) {
  // a file's bytes: gzip, or plain XML
  Result<std::string> xml = io::gunzipIfCompressed(bytes);
  if (!xml) {
    return std::unexpected(xml.error());
  }
  io::LoadReport report(versionString());
  Result<Puzzle> p = io::parsePuzzle(*xml, &report);
  if (!p) {
    return std::unexpected(p.error());
  }
  return Document(std::make_unique<Puzzle>(std::move(*p)), std::move(settings),
                  std::move(report));
}

std::string_view Document::fileVersion() const {
  return settings_.fileVersion.empty() ? io::fileVersionFor(versionString())
                                       : std::string_view(settings_.fileVersion);
}

Result<std::pair<Document, Id>> Document::importPaused(const std::filesystem::path& path,
                                                     DocumentSettings settings,
                                                     const std::string& stackingWorkDir) {
  // where Continue looks for a stacking problem's saved search
  const io::SavedSearchFolder folder = [&stackingWorkDir](const Puzzle& puzzle,
                                                          unsigned int problem) {
    return std::filesystem::path(
        panex::searchFolder(puzzle, puzzle.getProblem(problem), stackingWorkDir));
  };
  Result<io::PausedSolve> ps = io::loadPausedSolve(path, folder);
  if (!ps) {
    return std::unexpected(ps.error());
  }
  Document d(std::make_unique<Puzzle>(std::move(ps->puzzle)), std::move(settings));
  // a new, untitled puzzle: it is not saved anywhere yet
  d.solveDirty_ = true;
  d.origin_ = ChangeOrigin::ImportedPaused;
  const Id problem = d.ids_.problems[ps->problem];
  return std::pair<Document, Id>(std::move(d), problem);
}

Result<Document> Document::importBytes(ImportFormat format, std::string_view bytes,
                                       DocumentSettings settings) {
  Result<Puzzle> p = format == ImportFormat::PuzzleSolver3D ? io::readPuzzleSolver3D(bytes)
                                                            : io::readPuzzlecad(bytes);
  if (!p) {
    return std::unexpected(p.error());
  }
  Document d(std::make_unique<Puzzle>(std::move(*p)), std::move(settings));
  // no file name: the source is another format, which Save must not write
  // over (cb_Load_Ps3d's setFileName("") and changed = true)
  d.solveDirty_ = true;
  d.origin_ = ChangeOrigin::Imported;
  return d;
}

Result<Document> Document::importFile(ImportFormat format, const std::filesystem::path& path,
                                      DocumentSettings settings) {
  const Result<std::string> bytes = io::readPlainFile(path);
  if (!bytes) {
    return std::unexpected(bytes.error());
  }
  return importBytes(format, *bytes, std::move(settings));
}

Result<Document> Document::convertGrid(GridKind target) const {
  if (Result<void> r = checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  Result<Puzzle> p = sl::convertGrid(*puzzle_, target);
  if (!p) {
    return std::unexpected(p.error());
  }
  Document d(std::make_unique<Puzzle>(std::move(*p)), settings_);
  d.solveDirty_ = true;
  d.origin_ = ChangeOrigin::Converted;
  // the file it is saved to is the one it was read from (the engine keeps
  // the path): its first save asks what this one's would
  d.firstSave_ = firstSave_;
  // the games go with their problems, by place; no file holds them
  d.playFile_ = std::map<Id, FileGame>{};
  for (unsigned int i = 0; i < ids_.problems.size() && i < d.ids_.problems.size(); i++) {
    const auto it = play_.find(ids_.problems[i]);
    if (it != play_.end()) {
      d.play_[d.ids_.problems[i]] = it->second;
    }
  }
  return d;
}

Result<std::string> Document::exportPuzzlecad(std::optional<Id> problem,
                                              std::string_view sourceName,
                                              const io::PuzzlecadOptions& options) const {
  if (const std::string why = io::puzzlecadRefusal(*puzzle_, nullptr, options); !why.empty()) {
    return fail(Errc::InvalidArgument, why);
  }
  std::optional<std::string> text;
  if (problem) {
    const Result<unsigned int> p = problemIndex(*problem);
    if (!p) {
      return std::unexpected(p.error());
    }
    // the copies' cap, now that the problem is known
    if (const std::string why = io::puzzlecadRefusal(*puzzle_, &puzzle_->getProblem(*p), options);
        !why.empty()) {
      return fail(Errc::InvalidArgument, why);
    }
    // a problem being solved keeps its parts; its solve writes the rest
    text = readProblem(*p, [this, sourceName, &options](const Problem& pr) {
      return io::writePuzzlecad(*puzzle_, &pr, sourceName, options);
    });
  } else {
    text = io::writePuzzlecad(*puzzle_, nullptr, sourceName, options);
  }
  if (!text) {
    return fail(Errc::InvalidArgument, "Could not export puzzlecad file.");
  }
  return std::move(*text);
}

Result<void> Document::exportPaused(Id problem, const std::filesystem::path& path,
                                    const PausedExport& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  const Problem& pr = puzzle_->getProblem(*p);
  // a stacking solve is paused when its search is saved (problemPaused)
  if (stacking::isStacking(*puzzle_)) {
    if (panex::savedSearch(*puzzle_, pr, options.stackingWorkDir).empty()) {
      return fail(Errc::InvalidState, "pause a solve first: the problem has no paused solve");
    }
    const io::SavedSearchFiles search{
        panex::searchFolder(*puzzle_, pr, options.stackingWorkDir), options.withLevels};
    return io::savePausedSolve(*puzzle_, *p, path, &search, 0, fileVersion());
  }
  if (pr.getSolveState() != ProblemState::Solving) {
    return fail(Errc::InvalidState, "pause a solve first: the problem has no paused solve");
  }
  return io::savePausedSolve(*puzzle_, *p, path, nullptr, 0, fileVersion());
}

void Document::assignIds() {
  ids_ = Ids{};
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    ids_.shapes.push_back(newId());
  }
  for (unsigned int i = 0; i < puzzle_->colorNumber(); i++) {
    ids_.colors.push_back(newId());
  }
  for (unsigned int i = 0; i < puzzle_->getNumberOfProblems(); i++) {
    ids_.problems.push_back(newId());
  }
  for (unsigned int i = 0; i < puzzle_->rodSetCount(); i++) {
    ids_.rodSets.push_back(newId());
  }
}

Result<SaveReport> Document::save(const std::filesystem::path& path) {
  if (Result<void> r = checkNoJobs(); !r) {
    return std::unexpected(r.error());
  }
  catchUpSaved();
  // A problem whose solve runs is written as its session's save copy has
  // it, never read from the problem the run writes; the others are the
  // document's own, which nothing else writes (this thread starts the runs,
  // and starts none until the file is written).
  const SaveCopies copies = takeSaveCopies();
  const ProblemReader written = writtenReader(copies);
  // What is written is the next base. Each shape and problem that changed
  // since the last one keeps that one's digest in its history (`was`),
  // written with it; the histories go back as they were if the write fails.
  // A copied problem's history is the writer's to put in its place.
  ChangeBase base = changeBaseOf(*puzzle_, changeIds(), written);
  const SavedHistories before = savedHistories(&copies);
  const SavedHistories after = historiesFor(base, written);
  putHistories(after, &copies);
  const io::PlayGames games = liveGames();
  std::vector<io::ProblemWrite> problems(ids_.problems.size());
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    if (copies.copied(i)) {
      problems[i] = io::ProblemWrite{copies.problems[i].get(), &after.problems[i]};
    }
  }
  std::vector<const std::vector<std::uint64_t>*> shapes;
  if (copies.running) {
    for (const std::vector<std::uint64_t>& h : after.shapes) {
      shapes.push_back(&h);
    }
  }
  const io::PuzzleWrite write{&games, &problems, copies.running ? &shapes : nullptr,
                              fileVersion()};
  if (Result<void> r = io::savePuzzle(*puzzle_, path, write); !r) {
    putHistories(before, &copies);
    return std::unexpected(r.error());
  }
  askSaveSoon(copies);
  shapeHistoriesHeld_ = shapeHistoriesHeld_ || copies.running;
  for (unsigned int i = 0; i < ids_.shapes.size(); i++) {
    savedHistory_[ids_.shapes[i]] = after.shapes[i];
  }
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    savedHistory_[ids_.problems[i]] = after.problems[i];
  }
  // the live games are the file's now; a problem a run writes is given its
  // game, and its history, once the run is over
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    PlayGame game = games[i] != nullptr ? *games[i] : PlayGame{};
    if (copies.copied(i)) {
      savedWhileRunning_[ids_.problems[i]] = std::move(game);
    } else {
      puzzle_->getProblem(i).setPlayState(std::move(game));
    }
  }
  filePlayFromLive();
  cleanStamp_ = currentStamp();
  // what was written is the saved state now (neither a history nor a game
  // is in a digest: the base taken before the write is the file's)
  takeBase(ChangeOrigin::Opened, std::move(base));
  // A run that goes on is behind the file at once: the document stays
  // unsaved, and the list says what the file holds of the solve. (A solve
  // paused at a save point is in the file as it stands.) A run that had
  // ended, its end not polled yet, is in the file whole: its end makes the
  // document unsaved no more (poll).
  solveDirty_ = false;
  // (the repairs made on open are in the file now, and so is what opening
  // dropped or converted)
  saveOnOpen_ = false;
  setOpened({});
  firstSave_ = FirstSave::None;
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    const Id id = ids_.problems[i];
    if (!copies.copied(i) && runsStarted_.contains(id)) {
      savedEnded_.insert(id);
    }
  }
  for (const SavedSolve& s : copies.solving) {
    using Kind = SaveCopy::Kind;
    FileRun run;
    switch (s.copy.kind) {
      case Kind::Move:
        run.file = s.copy.move ? RunInFile::Move : RunInFile::Earlier;
        run.move = s.copy.move.value_or(0);
        break;
      case Kind::Now:
        run.file = RunInFile::AtSave;
        break;
      case Kind::SavePoint:
        run.file = RunInFile::Earlier;
        break;
      case Kind::BeforeRun:
      case Kind::Left:
      case Kind::None:
        run.file = RunInFile::BeforeSolve;
        break;
    }
    fileRuns_[s.problem] = run;
    solveDirty_ = solveDirty_ || s.copy.kind != Kind::Now;
  }
  keepFileSearches();
  revision_++;
  lastChange_ = ChangeSet{};
  return SaveReport{copies.solving};
}

void Document::keepFileSearches() {
  if (!sliding::isSliding(*puzzle_)) {
    return;
  }
  for (const Id id : ids_.problems) {
    const auto session = sessions_.find(id);
    const auto naming = runNamings_.find(id);
    if (session == sessions_.end() || naming == runNamings_.end()) {
      continue;
    }
    // written as of a move of the run under way, or paused by the last run
    // (the file's problem, which the next Continue carries on)
    const auto f = fileRuns_.find(id);
    const bool asOfMove = f != fileRuns_.end() && f->second.file == RunInFile::Move;
    if (!asOfMove && (f != fileRuns_.end() || session->second->state() != SolveState::Paused)) {
      continue;
    }
    fileRuns_[id].naming = naming->second;
  }
}

Result<void> Document::checkNoJobs() const {
  if (!jobs_.empty()) {
    return fail(Errc::InvalidState,
                "solutions are being taken apart or the tray tried: wait for it to finish, or "
                "stop it first");
  }
  return {};
}

Document::SaveCopies Document::takeSaveCopies() const {
  SaveCopies copies;
  copies.problems.resize(ids_.problems.size());
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    const Id id = ids_.problems[i];
    const auto it = sessions_.find(id);
    if (it == sessions_.end()) {
      continue;
    }
    // (None and Now: no run is active, and none starts before the write,
    // so the problem itself is written)
    SaveCopy copy = it->second->saveCopy();
    if (copy.kind == SaveCopy::Kind::None) {
      continue;
    }
    copies.running = copies.running || copy.kind != SaveCopy::Kind::Now;
    copies.problems[i] = std::move(copy.problem);
    copy.problem.reset();
    copies.solving.push_back(SavedSolve{id, std::move(copy)});
  }
  return copies;
}

ProblemReader Document::writtenReader(const SaveCopies& copies) const {
  return [this, &copies](unsigned int index, const std::function<void(const Problem&)>& visit) {
    if (copies.copied(index)) {
      visit(*copies.problems[index]);
    } else {
      readProblem(index, [&visit](const Problem& pr) { visit(pr); });
    }
  };
}

void Document::askSaveSoon(const SaveCopies& copies) const {
  for (const SavedSolve& s : copies.solving) {
    if (s.copy.kind == SaveCopy::Kind::Move) {
      if (const auto it = sessions_.find(s.problem); it != sessions_.end()) {
        it->second->saveSoon();
      }
    }
  }
}

FileSearch Document::fileSearchOf(Id problem, const FileRun& run,
                                  const SolveProgress& progress) const {
  if (!run.naming) {
    // nothing recorded (the file's own solve, opened and not saved since):
    // the run says whether it took the file's search up as the relaxed
    // puzzle's, and whether it has deleted the search it was made from
    if (!progress.slideFreedFolder.empty()) {
      return FileSearch::Gone;
    }
    return progress.slideCarriedFrom[0] != 0 || progress.slideCarriedFrom[1] != 0
               ? FileSearch::CarriedFrom
               : FileSearch::Same;
  }
  const auto now = runNamings_.find(problem);
  if (now == runNamings_.end() || sliding::namesDiffer(*run.naming, now->second).empty()) {
    return FileSearch::Same;
  }
  // carried on as another search since: the file's search is the one it
  // was carried on from, which that deletes once it no longer needs it
  // (and says so: slideFreedFolder)
  return progress.slideFreedFolder.empty() ? FileSearch::CarriedFrom : FileSearch::Gone;
}

void Document::catchUpSaved() {
  for (auto it = savedWhileRunning_.begin(); it != savedWhileRunning_.end();) {
    const auto s = sessions_.find(it->first);
    if (s != sessions_.end() && isActive(s->second->state())) {
      ++it;
      continue;
    }
    if (const Result<unsigned int> p = problemIndex(it->first); p) {
      Problem& pr = puzzle_->getProblem(*p);
      pr.setPlayState(std::move(it->second));
      if (const auto h = savedHistory_.find(it->first); h != savedHistory_.end()) {
        pr.setHistory(h->second);
      }
    }
    it = savedWhileRunning_.erase(it);
  }
  if (shapeHistoriesHeld_ && !solving()) {
    for (unsigned int i = 0; i < ids_.shapes.size(); i++) {
      if (const auto h = savedHistory_.find(ids_.shapes[i]); h != savedHistory_.end()) {
        puzzle_->getShape(i).setHistory(h->second);
      }
    }
    shapeHistoriesHeld_ = false;
  }
}

void Document::markUnsaved() {
  solveDirty_ = true;
  // a rescue copy: its file is not what it holds (what opening the copy
  // itself dropped or converted stays: opened_)
  saveOnOpen_ = false;
  playFile_.reset();
  // the copy's changes against its file are not known
  base_.reset();
  origin_ = ChangeOrigin::RescuedUnknown;
  edits_.clear();
  merged_.clear();
  fileRuns_.clear();
  changesKept_.reset();
}

// ---- what changed since the save (unsaved_changes.h) ---------------------------------

ChangeIds Document::changeIds() const {
  return ChangeIds{ids_.shapes, ids_.colors, ids_.problems, ids_.rodSets};
}

ProblemReader Document::problemReader() const {
  return [this](unsigned int index, const std::function<void(const Problem&)>& visit) {
    readProblem(index, [&visit](const Problem& pr) { visit(pr); });
  };
}

std::string Document::changeBaseText() const {
  // (the file's games are known whenever the base is)
  if (!base_ || !playFile_) {
    return {};
  }
  return app::changeBaseText(
      *base_, ChangeCarried{origin_, *playFile_, edits_, merged_, opened_, firstSave_}, *puzzle_,
      changeIds(), problemReader());
}

void Document::addMerged(const Step& step) {
  if (!step.merge) {
    return;
  }
  for (const auto& [problem, ids] : step.merge->solutions) {
    if (ids.empty()) {
      continue;
    }
    MergedIds m{step.merge->otherName, ids};
    std::ranges::sort(m.ids);
    merged_[problem].push_back(std::move(m));
  }
}

void Document::takeMerged(const Step& step) {
  if (!step.merge) {
    return;
  }
  for (const auto& [problem, ids] : step.merge->solutions) {
    const auto it = merged_.find(problem);
    if (ids.empty() || it == merged_.end()) {
      continue;
    }
    MergedIds m{step.merge->otherName, ids};
    std::ranges::sort(m.ids);
    // (the step undone is the latest merge still done: its entry is the
    // last one equal to it; a new base since has none)
    std::vector<MergedIds>& files = it->second;
    const auto last = std::ranges::find(files.rbegin(), files.rend(), m);
    if (last != files.rend()) {
      files.erase(std::next(last).base());
    }
    if (files.empty()) {
      merged_.erase(it);
    }
  }
}

bool Document::adoptChangeBase(std::string_view text) {
  markUnsaved();
  std::optional<std::pair<ChangeBase, ChangeCarried>> taken =
      changeBaseFromText(text, *puzzle_, changeIds(), [this] { return newId(); });
  if (!taken) {
    return false;
  }
  base_ = std::move(taken->first);
  // (what no file holds stays so: a new puzzle, an import, a conversion)
  origin_ = taken->second.origin == ChangeOrigin::Opened ? ChangeOrigin::Rescued
                                                         : taken->second.origin;
  playFile_ = std::move(taken->second.file);
  edits_ = std::move(taken->second.edits);
  merged_ = std::move(taken->second.merged);
  // what opening the file dropped or converted, as the document that wrote
  // the copy had it, then what opening the copy itself did
  std::vector<OpenedChange> opened = std::move(taken->second.opened);
  for (OpenedChange& own : opened_) {
    if (std::ranges::find(opened, own) == opened.end()) {
      opened.push_back(std::move(own));
    }
  }
  setOpened(std::move(opened));
  // the question of the file the copy is of (the copy's own file is this
  // version's)
  if (taken->second.firstSave != FirstSave::None) {
    firstSave_ = taken->second.firstSave;
  }
  return true;
}

void Document::takeBase(ChangeOrigin origin) {
  // (no run is active: at construction there is none; a save takes the
  // base of what it wrote)
  takeBase(origin, changeBaseOf(*puzzle_, changeIds()));
}

void Document::takeBase(ChangeOrigin origin, ChangeBase base) {
  base_ = std::move(base);
  origin_ = origin;
  edits_.clear();
  merged_.clear();
  fileRuns_.clear();
  changesKept_.reset();
}

// ---- the histories of the saved states (`was`) --------------------------------------

Document::SavedHistories Document::savedHistories(const SaveCopies* copies) const {
  SavedHistories h;
  for (unsigned int i = 0; i < ids_.shapes.size(); i++) {
    h.shapes.push_back(puzzle_->getShape(i).getHistory());
  }
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    h.problems.push_back(copies != nullptr && copies->copied(i)
                             ? std::vector<std::uint64_t>{}
                             : puzzle_->getProblem(i).getHistory());
  }
  return h;
}

namespace {

// A history with `digest`, the state saved before, put first: once only,
// and at most io::kMaxHistory of them.
std::vector<std::uint64_t> withSaved(std::vector<std::uint64_t> history, std::uint64_t digest) {
  std::erase(history, digest);
  history.insert(history.begin(), digest);
  if (history.size() > io::kMaxHistory) {
    history.resize(io::kMaxHistory);
  }
  return history;
}

}  // namespace

std::vector<std::uint64_t> unitedHistory(std::vector<std::uint64_t> first,
                                         const std::vector<std::uint64_t>& second) {
  for (const std::uint64_t digest : second) {
    if (first.size() >= io::kMaxHistory) {
      break;
    }
    if (std::ranges::find(first, digest) == first.end()) {
      first.push_back(digest);
    }
  }
  if (first.size() > io::kMaxHistory) {
    first.resize(io::kMaxHistory);
  }
  return first;
}

Document::SavedHistories Document::historiesFor(const ChangeBase& written,
                                                const ProblemReader& read) const {
  // A part's history as last saved: savedHistory_ has it once the document
  // saved it, with what a merge since gave the part beside it (the other
  // puzzle's line of saved states: unitedHistory, which leaves the last
  // save's as it is where no merge added any); else the part's own, as the
  // file gave it.
  const auto last = [this](Id id, const std::vector<std::uint64_t>& own) {
    const auto it = savedHistory_.find(id);
    return it != savedHistory_.end() ? unitedHistory(it->second, own) : own;
  };
  SavedHistories h;
  for (unsigned int i = 0; i < ids_.shapes.size(); i++) {
    const Id id = ids_.shapes[i];
    std::vector<std::uint64_t> history = last(id, puzzle_->getShape(i).getHistory());
    if (base_) {
      if (const auto was = base_->shapes.find(id); was != base_->shapes.end()) {
        const std::uint64_t before = historyDigest(was->second);
        if (before != historyDigest(written.shapes.at(id))) {
          history = withSaved(std::move(history), before);
        }
      }
    }
    h.shapes.push_back(std::move(history));
  }
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    const Id id = ids_.problems[i];
    std::vector<std::uint64_t> own;
    read(i, [&own](const Problem& pr) { own = pr.getHistory(); });
    std::vector<std::uint64_t> history = last(id, own);
    if (base_) {
      if (const auto was = base_->problems.find(id); was != base_->problems.end()) {
        const std::uint64_t before = historyDigest(was->second);
        if (before != historyDigest(written.problems.at(id))) {
          history = withSaved(std::move(history), before);
        }
      }
    }
    h.problems.push_back(std::move(history));
  }
  return h;
}

void Document::keepSavedHistories() {
  // (with what a merge's step put beside it, which the step's undo takes
  // back: a part from before that save holds an older line of the same
  // states, which adds nothing)
  for (unsigned int i = 0; i < ids_.shapes.size(); i++) {
    if (const auto it = savedHistory_.find(ids_.shapes[i]); it != savedHistory_.end()) {
      Voxel& v = puzzle_->getShape(i);
      v.setHistory(unitedHistory(it->second, v.getHistory()));
    }
  }
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    if (const auto it = savedHistory_.find(ids_.problems[i]); it != savedHistory_.end()) {
      Problem& p = puzzle_->getProblem(i);
      p.setHistory(unitedHistory(it->second, p.getHistory()));
    }
  }
}

void Document::putHistories(const SavedHistories& histories, const SaveCopies* copies) {
  for (unsigned int i = 0; i < ids_.shapes.size() && (copies == nullptr || !copies->running);
       i++) {
    puzzle_->getShape(i).setHistory(histories.shapes[i]);
  }
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    if (copies == nullptr || !copies->copied(i)) {
      puzzle_->getProblem(i).setHistory(histories.problems[i]);
    }
  }
}

UnsavedChanges Document::unsavedChanges(const ChangeQuery& asked) const {
  ChangeQuery query = asked;
  query.limit = std::min(query.limit, kMaxChangeLimit);
  // The solves first: a run that is active now is told as running, whatever
  // its problem reads as a moment later; one that is not cannot begin while
  // this goes on (the owner's thread starts the runs).
  std::map<Id, RunNow> runs;
  bool running = false;
  for (const auto& [id, session] : sessions_) {
    const SolveState state = session->state();
    RunNow run;
    run.running = isActive(state);
    run.paused = state == SolveState::Paused;
    run.savedUnread = session->slideSavedUnread();
    if (run.running) {
      const SolveProgress progress = session->progress();
      run.depth = progress.searchDepth;
      running = true;
      if (const auto f = fileRuns_.find(id); f != fileRuns_.end()) {
        run.file = f->second.file;
        run.fileMove = f->second.move;
        run.fileSearch = fileSearchOf(id, f->second, progress);
      } else {
        run.fileSearch = fileSearchOf(id, FileRun{}, progress);
      }
    }
    runs.emplace(id, run);
  }
  // what the answer follows: every command and every end of a run is a
  // revision; a run's solutions come without one, and a game sent too
  std::vector<std::uint64_t> versions;
  versions.reserve(ids_.problems.size());
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    versions.push_back(readProblem(i, [](const Problem& pr) { return pr.solutionsVersion(); }));
  }
  if (!running && changesKept_ && changesKept_->revision == revision_ &&
      changesKept_->playSends == playSends_ && changesKept_->query.limit == query.limit &&
      changesKept_->query.slideFolder == query.slideFolder &&
      changesKept_->query.panexFolder == query.panexFolder &&
      changesKept_->solutionsVersions == versions) {
    return changesKept_->answer;
  }
  UnsavedChanges list;
  if (!base_) {
    list.entries.push_back(unknownChanges());
    // (what opening the copy dropped or converted is known all the same)
    for (const OpenedChange& o : opened_) {
      if (list.entries.size() < query.limit) {
        list.entries.push_back(openedEntry(o));
      } else {
        list.more++;
      }
    }
  } else {
    const ChangeState now = changeStateOf(*puzzle_, changeIds(), &*base_, problemReader());
    const std::map<Id, LiveGame> live = liveGameDigests();
    // (the file's games are known whenever the base is)
    const std::map<Id, FileGame> none;
    ChangeContext context;
    context.live = &live;
    context.file = playFile_ ? &*playFile_ : &none;
    context.edits = &edits_;
    context.runs = &runs;
    // What a search has saved in the cache folders, read when the list
    // tells that search. The problem's definition is read for the name of
    // its searches, which no run writes; a stacking search's folder is not
    // looked at while another problem's run writes it (sharedSearchActive).
    context.onDisk = [this, &query](Id problem, bool sizes) -> std::optional<SearchOnDisk> {
      const Result<unsigned int> p = problemIndex(problem);
      if (!p || sharedSearchActive(*p, query.panexFolder)) {
        return std::nullopt;
      }
      return searchOnDisk(*puzzle_, puzzle_->getProblem(*p), query, sizes);
    };
    // The same under a name a problem's searches had. A stacking folder
    // named so may be one a run is writing (two problems paused before
    // uids share theirs): not looked at while anything runs.
    context.onDiskNamed = [this, &query,
                           running](std::uint64_t name) -> std::optional<SearchOnDisk> {
      if (running && stacking::isStacking(*puzzle_)) {
        return std::nullopt;
      }
      return searchOnDiskNamed(*puzzle_, name, query);
    };
    // what the document's own solves saved, and whether an undo or a redo
    // would bring a solve back
    std::map<Id, SearchesMade> searches;
    for (const auto& [id, names] : searchNames_) {
      searches[id].names = names;
    }
    for (const Step& step : undo_) {
      if (step.run == RunKind::Solve) {
        searches[step.runOf].undo = true;
      }
    }
    for (const Step& step : redo_) {
      if (step.run == RunKind::Solve) {
        searches[step.runOf].redo = true;
      }
    }
    context.searches = &searches;
    // The solutions merges brought that a problem has and the saved file
    // does not: told as merged, not found. (Ids are never given twice in a
    // problem, so an id a merge gave is that solution's while the problem
    // has it.)
    std::map<Id, std::vector<MergedSolutions>> merged;
    for (const auto& [problem, files] : merged_) {
      const Result<unsigned int> p = problemIndex(problem);
      if (!p) {
        continue;
      }
      const auto was = base_->problems.find(problem);
      const ResultsBase* results = was == base_->problems.end() ? nullptr : &was->second.results;
      readProblem(*p, [&](const Problem& pr) {
        for (const MergedIds& m : files) {
          std::uint64_t n = 0;
          for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
            const Id id = pr.getSavedSolution(i).getId();
            n += std::ranges::binary_search(m.ids, id) && isNewSolution(results, id) ? 1 : 0;
          }
          if (n != 0) {
            merged[problem].push_back(MergedSolutions{m.from, n});
          }
        }
      });
    }
    context.merged = &merged;
    context.opened = &opened_;
    // only a file carries a paused search on: a new puzzle, an import, a
    // conversion and a paused solve file opened have none yet
    context.fileHeld = origin_ == ChangeOrigin::Opened || origin_ == ChangeOrigin::Rescued;
    context.query = query;
    list = compareChanges(*base_, now, context);
  }
  list.origin = origin_;
  list.dirty = dirty() || playUnsaved();
  // "as it was saved" is said of a state a file holds (or a new puzzle's):
  // an import or a conversion is dirty with nothing listed, and no file has it
  const bool held = origin_ == ChangeOrigin::Opened || origin_ == ChangeOrigin::New ||
                    origin_ == ChangeOrigin::Rescued;
  list.sameAsSaved = held && list.dirty && list.entries.empty() && list.more == 0;
  // Kept for the next call, unless a solve ran or a search is told: a run's
  // depth and what a search has in the cache folders change with no
  // revision (the search's own saves, the cache manager, another window).
  // A list cut short may tell one among the entries left out.
  const bool search =
      std::ranges::any_of(list.entries,
                          [](const UnsavedChange& e) { return e.kind == ChangeKind::Search; }) ||
      (list.more != 0 && (sliding::isSliding(*puzzle_) || stacking::isStacking(*puzzle_)));
  if (running || search) {
    changesKept_.reset();
  } else {
    changesKept_ = ChangesKept{revision_, playSends_, query, std::move(versions), list};
  }
  return list;
}

Result<std::string> Document::saveBytes() const {
  Result<WrittenBytes> written = writeBytes();
  if (!written) {
    return std::unexpected(written.error());
  }
  return std::move(written->bytes);
}

Result<WrittenBytes> Document::writeBytes(bool withBase) const {
  if (Result<void> r = checkNoJobs(); !r) {
    return std::unexpected(r.error());
  }
  // as save writes them (a problem whose solve runs as its save copy has
  // it), the histories as the problems hold them; but a problem a save
  // wrote while its run went on holds that save's history only once the
  // run is over (catchUpSaved), so its file's is written
  const SaveCopies copies = takeSaveCopies();
  const auto lastSaved = [this](Id id) -> const std::vector<std::uint64_t>* {
    const auto h = savedHistory_.find(id);
    return h != savedHistory_.end() ? &h->second : nullptr;
  };
  std::vector<io::ProblemWrite> problems(ids_.problems.size());
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    problems[i].problem = copies.problems[i].get();
    if (savedWhileRunning_.contains(ids_.problems[i])) {
      problems[i].history = lastSaved(ids_.problems[i]);
    }
  }
  std::vector<const std::vector<std::uint64_t>*> shapes;
  if (shapeHistoriesHeld_) {
    for (const Id id : ids_.shapes) {
      shapes.push_back(lastSaved(id));
    }
  }
  const io::PlayGames games = liveGames();
  WrittenBytes out;
  out.bytes = io::writePuzzle(*puzzle_, io::PuzzleWrite{&games, &problems,
                                                       shapeHistoriesHeld_ ? &shapes : nullptr,
                                                       fileVersion()});
  // the base keyed by these bytes' places and counted by their solutions
  // (the file's games are known whenever the base is)
  if (withBase && base_ && playFile_) {
    out.base = app::changeBaseText(
        *base_, ChangeCarried{origin_, *playFile_, edits_, merged_, opened_, firstSave_},
        *puzzle_, changeIds(), writtenReader(copies));
  }
  askSaveSoon(copies);
  out.solving = copies.solving;
  return out;
}

bool Document::dirty() const {
  return solveDirty_ || openDirty_ || currentStamp() != cleanStamp_;
}

std::uint64_t Document::currentStamp() const {
  return undo_.empty() ? baseStamp_ : undo_.back().stamp;
}

std::size_t Document::Snapshot::bytes() const {
  std::size_t n = 0;
  if (shape) {
    n += shape->getXYZ() * sizeof(VoxelType);
  }
  if (problem) {
    n += problem->solutionBytes();
  }
  if (game) {
    n += game->text.size();
  }
  if (whole) {
    for (unsigned int i = 0; i < whole->getNumberOfShapes(); i++) {
      n += whole->getShape(i).getXYZ() * sizeof(VoxelType);
    }
    for (unsigned int i = 0; i < whole->getNumberOfProblems(); i++) {
      n += whole->getProblem(i).solutionBytes();
    }
  }
  return n;
}

void Document::Step::count() {
  bytes = 0;
  for (const Snapshot& s : parts) {
    bytes += s.bytes();
  }
}

void Document::dropOldestSteps() {
  while (undo_.size() > settings_.undoDepth ||
         (undo_.size() > 1 && undoBytesHeld() > settings_.undoBytes)) {
    // the state below the steps left is the one after the step that goes
    baseStamp_ = undo_.front().stamp;
    undo_.erase(undo_.begin());
  }
}

void Document::setSettings(const DocumentSettings& settings) {
  settings_ = settings;
  dropOldestSteps();
}

// ---- ids ----------------------------------------------------------------------------

namespace {

Result<unsigned int> indexIn(const std::vector<Id>& ids, Id id, const char* what) {
  const auto it = std::find(ids.begin(), ids.end(), id);
  if (id == 0 || it == ids.end()) {
    return fail(Errc::NotFound, std::string("there is no such ") + what);
  }
  return static_cast<unsigned int>(it - ids.begin());
}

}  // namespace

Result<unsigned int> Document::shapeIndex(Id id) const { return indexIn(ids_.shapes, id, "shape"); }

Result<unsigned int> Document::colorIndex(Id id) const {
  return indexIn(ids_.colors, id, "color");
}

Result<unsigned int> Document::problemIndex(Id id) const {
  return indexIn(ids_.problems, id, "problem");
}

Result<unsigned int> Document::rodSetIndex(Id id) const {
  return indexIn(ids_.rodSets, id, "rod set");
}

Result<unsigned int> Document::solutionIndex(Id problem, Id solution) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return p;
  }
  return readProblem(*p, [solution](const Problem& pr) -> Result<unsigned int> {
    for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
      if (pr.getSavedSolution(i).getId() == solution) {
        return i;
      }
    }
    return fail(Errc::NotFound, "there is no such solution");
  });
}

std::string Document::shapeLabel(unsigned int index) { return "S" + std::to_string(index + 1); }

std::string Document::shapeLabelOf(unsigned int index) const {
  // a tilted puzzle: the board, then the pieces from S1
  if (tilted()) {
    return index == 0 ? "B" : "S" + std::to_string(index);
  }
  return sliding::shapeLabel(*puzzle_, index);
}

std::string Document::colorLabel(unsigned int index) { return "C" + std::to_string(index + 1); }

std::string Document::problemLabel(unsigned int index) { return "P" + std::to_string(index + 1); }

std::string Document::rodSetLabel(unsigned int index) { return "R" + std::to_string(index + 1); }

// ---- the history --------------------------------------------------------------------

namespace {

// What a problem lost added to a list of what edits threw away: a problem
// once (a command that edits several of its shapes, a color deleted or a
// tray changed, or a group's commands, finds it emptied by the first)
void addDropped(std::vector<DroppedResults>& list, const DroppedResults& lost) {
  const auto at = std::ranges::find(list, lost.problem, &DroppedResults::problem);
  if (at == list.end()) {
    list.push_back(lost);
    return;
  }
  at->solutions += lost.solutions;
  if (lost.paused && !at->paused) {
    at->paused = true;
    at->ms = lost.ms;
    at->depth = lost.depth;
  }
}

}  // namespace

Document::StepGuard::StepGuard(Document& doc, std::string label)
    : doc_(doc), grouped_(doc.grouping_), touches_(doc.touches_) {
  doc_.lastChange_ = ChangeSet{};
  if (!grouped_) {
    SL_ASSERT(doc_.open_ == nullptr);
    doc_.open_ = std::make_unique<Step>();
    doc_.open_->label = std::move(label);
  }
  first_ = doc_.open_->parts.size();
}

// undoing moves what the step holds: only a failed allocation could throw:
// NOLINTNEXTLINE(bugprone-exception-escape)
Document::StepGuard::~StepGuard() {
  if (committed_) {
    return;
  }
  // a command that failed half way (a broken invariant) leaves nothing
  // behind: what it changed goes back
  Step& s = *doc_.open_;
  while (s.parts.size() > first_) {
    doc_.swapIn(s.parts.back());
    s.parts.pop_back();
  }
  if (!grouped_) {
    doc_.open_.reset();
  }
}

void Document::StepGuard::commit(std::uint32_t what) {
  committed_ = true;
  Step& s = *doc_.open_;
  const bool saved = s.parts.size() > first_;
  // a command touches only what it changes; in a group a part touched
  // before is saved once, so the touches say whether this command changed
  // anything (a second batch of a drag on the same shape saves nothing
  // new, and is still a change with a revision of its own)
  const bool any = saved || doc_.touches_ > touches_;
  // with what the command's helpers reported (shapeChanged, syncSliding):
  // undo and redo tell it again
  s.what |= what | doc_.lastChange_.what;
  // in a group what the edits threw away is told once, by endGroup (a
  // stroke's first batch empties the problems, the later ones find none)
  if (grouped_ && !doc_.lastChange_.dropped.empty()) {
    for (const DroppedResults& d : doc_.lastChange_.dropped) {
      addDropped(doc_.groupDropped_, d);
    }
    doc_.lastChange_.dropped.clear();
  }
  // and so are its notices, beside what was thrown away: one told already
  // (a later batch of the stroke) is not told twice
  if (grouped_ && !doc_.lastChange_.notice.empty()) {
    std::string& all = doc_.groupNotice_;
    if (("\n" + all + "\n").find("\n" + doc_.lastChange_.notice + "\n") == std::string::npos) {
      all += (all.empty() ? "" : "\n") + doc_.lastChange_.notice;
    }
    doc_.lastChange_.notice.clear();
  }
  // the parts the command named, each once a step (the edit counts)
  const auto named = [&s](Id id) {
    if (std::find(s.ids.begin(), s.ids.end(), id) == s.ids.end()) {
      s.ids.push_back(id);
    }
  };
  for (const Id id : doc_.lastChange_.shapes) {
    named(id);
  }
  for (const Id id : doc_.lastChange_.problems) {
    named(id);
  }
  for (std::size_t i = first_; i < s.parts.size(); i++) {
    if (s.parts[i].kind == SnapshotKind::Color && s.parts[i].index < doc_.ids_.colors.size()) {
      named(doc_.ids_.colors[s.parts[i].index]);
    }
  }
  if (!grouped_) {
    if (saved) {
      doc_.pushStep(std::move(s));
    }
    doc_.open_.reset();
  }
  if (any) {
    doc_.changed(what);
  }
}

bool Document::covered(SnapshotKind kind, unsigned int index) const {
  SL_ASSERT_MSG(open_ != nullptr, "an edit outside a command");
  for (const Snapshot& s : open_->parts) {
    // after a whole copy nothing more is needed: undo puts it back last
    if (s.kind == SnapshotKind::Whole) {
      return true;
    }
    if (s.kind == kind && s.index == index) {
      return true;
    }
  }
  return false;
}

void Document::touchShape(unsigned int index) {
  touches_++;
  if (covered(SnapshotKind::Shape, index)) {
    return;
  }
  Snapshot s;
  s.kind = SnapshotKind::Shape;
  s.index = index;
  s.shape = puzzle_->getShape(index).clone();
  open_->parts.push_back(std::move(s));
}

void Document::touchProblem(unsigned int index) {
  touches_++;
  SL_ASSERT_MSG(open_ != nullptr, "an edit outside a command");
  Snapshot* settings = nullptr;
  for (Snapshot& s : open_->parts) {
    // after a whole copy nothing more is needed: undo puts it back last
    if (s.kind == SnapshotKind::Whole) {
      return;
    }
    if (s.kind == SnapshotKind::Problem && s.index == index) {
      if (!s.settingsOnly) {
        return;
      }
      settings = &s;
    }
  }
  if (settings != nullptr) {
    // The step has the problem without its solutions (touchProblemSettings,
    // an earlier command of the group), and this command may change them:
    // they are added to that copy. They are still what they were when it
    // was made, since nothing changes them without coming through here or
    // through touchWhole first.
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a problem's snapshot holds its problem
    settings->problem->copySolutionsFrom(puzzle_->getProblem(index));
    settings->settingsOnly = false;
    return;
  }
  Snapshot s;
  s.kind = SnapshotKind::Problem;
  s.index = index;
  s.problem = puzzle_->getProblem(index);
  open_->parts.push_back(std::move(s));
}

void Document::touchProblemSettings(unsigned int index) {
  touches_++;
  // (a copy with or without the solutions, or a whole copy)
  if (covered(SnapshotKind::Problem, index)) {
    return;
  }
  Snapshot s;
  s.kind = SnapshotKind::Problem;
  s.index = index;
  s.settingsOnly = true;
  s.problem = puzzle_->getProblem(index).copyWithoutSolutions();
  open_->parts.push_back(std::move(s));
}

void Document::touchColor(unsigned int index) {
  touches_++;
  if (covered(SnapshotKind::Color, index)) {
    return;
  }
  Snapshot s;
  s.kind = SnapshotKind::Color;
  s.index = index;
  s.color = puzzle_->getColor(index);
  open_->parts.push_back(std::move(s));
}

void Document::touchNotes() {
  touches_++;
  if (covered(SnapshotKind::Notes, 0)) {
    return;
  }
  Snapshot s;
  s.kind = SnapshotKind::Notes;
  s.comment = puzzle_->getComment();
  s.commentPopup = puzzle_->getCommentPopup();
  s.kept = puzzle_->preserved();
  open_->parts.push_back(std::move(s));
}

void Document::touchAppendedShape() {
  touches_++;
  const unsigned int index = puzzle_->getNumberOfShapes();
  if (covered(SnapshotKind::AppendedShape, index)) {
    return;
  }
  // no shape saved: the document has it, after the command
  Snapshot s;
  s.kind = SnapshotKind::AppendedShape;
  s.index = index;
  open_->parts.push_back(std::move(s));
}

void Document::touchAppendedProblem() {
  touches_++;
  const unsigned int index = puzzle_->getNumberOfProblems();
  if (covered(SnapshotKind::AppendedProblem, index)) {
    return;
  }
  // no problem saved: the document has it, after the command
  Snapshot s;
  s.kind = SnapshotKind::AppendedProblem;
  s.index = index;
  open_->parts.push_back(std::move(s));
}

void Document::touchGame(Id problem) {
  touches_++;
  SL_ASSERT_MSG(open_ != nullptr, "an edit outside a command");
  // (a whole copy does not hold the games: they are kept beside the puzzle)
  for (const Snapshot& s : open_->parts) {
    if (s.kind == SnapshotKind::Game && s.gameOf == problem) {
      return;
    }
  }
  Snapshot s;
  s.kind = SnapshotKind::Game;
  s.gameOf = problem;
  if (const auto it = play_.find(problem); it != play_.end()) {
    s.game = it->second;
  }
  open_->parts.push_back(std::move(s));
}

void Document::touchWhole() {
  touches_++;
  if (covered(SnapshotKind::Whole, 0)) {
    return;
  }
  Snapshot s;
  s.kind = SnapshotKind::Whole;
  s.whole = std::make_unique<Puzzle>(*puzzle_);
  s.ids = ids_;
  open_->parts.push_back(std::move(s));
}

// Puts the saved part in and keeps what was there, so that the same call
// undoes and redoes.
void Document::swapIn(Snapshot& s) {
  switch (s.kind) {
    case SnapshotKind::Shape:
      s.shape = puzzle_->replaceShape(s.index, std::move(s.shape));
      return;
    case SnapshotKind::Problem:
      if (s.settingsOnly) {
        // the solutions stay where they are, their ids and version too
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a problem's snapshot holds its problem
        puzzle_->getProblem(s.index).swapButSolutions(*s.problem);
        return;
      }
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a problem's snapshot holds its problem
      std::swap(puzzle_->getProblem(s.index), *s.problem);
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): as above
      puzzle_->getProblem(s.index).countOnFrom(*s.problem);
      return;
    case SnapshotKind::Color: {
      const Rgb now = puzzle_->getColor(s.index);
      puzzle_->changeColor(s.index, s.color.r, s.color.g, s.color.b);
      s.color = now;
      return;
    }
    case SnapshotKind::Notes: {
      std::string comment = puzzle_->getComment();
      const bool popup = puzzle_->getCommentPopup();
      puzzle_->setComment(s.comment);
      puzzle_->setCommentPopup(s.commentPopup);
      s.comment = std::move(comment);
      s.commentPopup = popup;
      std::swap(puzzle_->preserved(), s.kept);
      return;
    }
    case SnapshotKind::Whole:
      std::swap(*puzzle_, *s.whole);
      std::swap(ids_, s.ids);
      // each problem that was there before counts on from itself as it was
      for (unsigned int i = 0; i < ids_.problems.size(); i++) {
        const auto was = std::find(s.ids.problems.begin(), s.ids.problems.end(), ids_.problems[i]);
        if (was != s.ids.problems.end()) {
          puzzle_->getProblem(i).countOnFrom(
              s.whole->getProblem(static_cast<unsigned int>(was - s.ids.problems.begin())));
        }
      }
      return;
    case SnapshotKind::AppendedShape:
      if (s.shape == nullptr) {
        // the shape is in the document: out with it (it is last, and no
        // problem uses it)
        SL_ASSERT(puzzle_->getNumberOfShapes() == s.index + 1);
        s.shape = puzzle_->getShape(s.index).clone();
        s.ids.shapes = {ids_.shapes.back()};
        puzzle_->removeShape(s.index);
        ids_.shapes.pop_back();
      } else {
        SL_ASSERT(puzzle_->getNumberOfShapes() == s.index);
        (void)puzzle_->addShape(std::move(s.shape));
        ids_.shapes.push_back(s.ids.shapes.front());
      }
      return;
    case SnapshotKind::AppendedProblem:
      if (!s.problem) {
        // the problem is in the document: out with it (it is last; undo
        // and redo end the sessions first)
        SL_ASSERT(puzzle_->getNumberOfProblems() == s.index + 1);
        s.problem = std::move(puzzle_->getProblem(s.index));
        s.ids.problems = {ids_.problems.back()};
        puzzle_->removeProblem(s.index);
        ids_.problems.pop_back();
      } else {
        SL_ASSERT(puzzle_->getNumberOfProblems() == s.index);
        (void)puzzle_->appendProblem(std::move(*s.problem));
        s.problem.reset();
        ids_.problems.push_back(s.ids.problems.front());
      }
      return;
    case SnapshotKind::Game: {
      std::optional<PlayGame> now;
      const auto it = play_.find(s.gameOf);
      if (it != play_.end()) {
        now = std::move(it->second);
        play_.erase(it);
      }
      if (s.game) {
        play_[s.gameOf] = std::move(*s.game);
      }
      s.game = std::move(now);
      // (an answer of unsavedChanges() kept from before is of other games)
      playSends_++;
      return;
    }
  }
}

void Document::pushStep(Step step) {
  step.stamp = ++stamps_;
  step.count();
  // one more edit of each part the step's commands named
  for (const Id id : step.ids) {
    edits_[id]++;
  }
  addMerged(step);
  undo_.push_back(std::move(step));
  redo_.clear();
  dropOldestSteps();
}

void Document::changed(std::uint32_t what) {
  revision_++;
  // added to what the command's helpers reported, never in their place
  // (cleanup item 15.3: assigned, an edit that removed a problem's
  // solutions through shapeChanged told of the shape alone)
  lastChange_.what |= what;
}

Result<void> Document::undo() {
  if (grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  if (undo_.empty()) {
    return fail(Errc::InvalidState, "there is nothing to undo");
  }
  endSessions();
  Step step = std::move(undo_.back());
  undo_.pop_back();
  for (auto it = step.parts.rbegin(); it != step.parts.rend(); ++it) {
    swapIn(*it);
  }
  keepSavedHistories();
  for (const Id id : step.ids) {
    edits_[id]--;
  }
  takeMerged(step);
  const std::uint32_t what = step.what;
  redo_.push_back(std::move(step));
  lastChange_ = ChangeSet{};
  changed(what);
  return {};
}

Result<void> Document::redo() {
  if (grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  if (redo_.empty()) {
    return fail(Errc::InvalidState, "there is nothing to redo");
  }
  endSessions();
  Step step = std::move(redo_.back());
  redo_.pop_back();
  for (Snapshot& s : step.parts) {
    swapIn(s);
  }
  keepSavedHistories();
  for (const Id id : step.ids) {
    edits_[id]++;
  }
  addMerged(step);
  const std::uint32_t what = step.what;
  // the step holds the state before it again, which may be the larger one
  step.count();
  undo_.push_back(std::move(step));
  dropOldestSteps();
  lastChange_ = ChangeSet{};
  changed(what);
  return {};
}

std::uint64_t Document::undoBytesHeld() const {
  std::uint64_t held = 0;
  for (const Step& s : undo_) {
    held += s.bytes;
  }
  return held;
}

bool Document::canUndo() const { return !undo_.empty(); }

bool Document::canRedo() const { return !redo_.empty(); }

HistoryInfo Document::history() const {
  HistoryInfo h;
  for (const Step& s : undo_) {
    h.undo.push_back(s.label);
  }
  for (auto it = redo_.rbegin(); it != redo_.rend(); ++it) {
    h.redo.push_back(it->label);
  }
  return h;
}

Result<void> Document::beginGroup(std::string label) {
  if (grouping_) {
    return fail(Errc::InvalidState, "groups of edits do not nest");
  }
  open_ = std::make_unique<Step>();
  open_->label = std::move(label);
  grouping_ = true;
  groupDropped_.clear();
  groupNotice_.clear();
  return {};
}

Result<void> Document::endGroup() {
  if (!grouping_) {
    return fail(Errc::InvalidState, "no group of edits is open");
  }
  grouping_ = false;
  if (!open_->parts.empty()) {
    pushStep(std::move(*open_));
    // the step is on the undo stack only now: a revision of its own, so
    // that a client told of the group's edits reads canUndo and the step's
    // label again (the edits changed what they changed, this changes none),
    // and what its edits threw away, now that it can be undone whole
    lastChange_ = ChangeSet{};
    lastChange_.dropped = std::move(groupDropped_);
    lastChange_.notice = std::move(groupNotice_);
    changed(0);
  }
  groupDropped_.clear();
  groupNotice_.clear();
  open_.reset();
  return {};
}

// ---- the guards of decision 0011 ------------------------------------------------------

bool Document::solving() const {
  return !jobs_.empty() ||
         std::any_of(sessions_.begin(), sessions_.end(),
                     [](const auto& s) { return isActive(s.second->state()); });
}

Result<void> Document::checkNotSolving() const {
  if (solving()) {
    return fail(Errc::InvalidState, "a problem is being solved: pause it first");
  }
  return {};
}

Result<void> Document::checkProblemFree(unsigned int problem) const {
  const auto it = sessions_.find(ids_.problems[problem]);
  if (it != sessions_.end() && isActive(it->second->state())) {
    return fail(Errc::InvalidState, "the problem is being solved: pause it first");
  }
  const Id id = ids_.problems[problem];
  for (auto j = jobs_.lower_bound({id, BackgroundJob::Kind{}}); j != jobs_.end() && j->first.first == id;
       ++j) {
    switch (j->first.second) {
      case BackgroundJob::Kind::Analysis:
        return fail(Errc::InvalidState,
                    "the problem's solutions are being taken apart: stop it first");
      case BackgroundJob::Kind::PlacementFit:
        return fail(Errc::InvalidState,
                    "the tray's placements are being tried with the problem: stop it first");
      case BackgroundJob::Kind::TiltFit:
        return fail(Errc::InvalidState,
                    "the tray's other tilts are being tried with the problem: stop it first");
    }
  }
  return {};
}

Result<unsigned int> Document::editableShape(Id shape) const {
  if (Result<void> r = checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  return shapeIndex(shape);
}

Result<unsigned int> Document::freeProblem(Id problem) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return p;
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return std::unexpected(r.error());
  }
  return p;
}

void Document::endSessions() {
  SL_ASSERT(!solving());
  sessions_.clear();
  fitEnds_.clear();
}

void Document::endSession(unsigned int problem) {
  // what the last fit of the tray's placements counted was this problem's
  // as it was
  fitEnds_.erase(ids_.problems[problem]);
  const auto it = sessions_.find(ids_.problems[problem]);
  if (it != sessions_.end()) {
    SL_ASSERT(!isActive(it->second->state()));
    sessions_.erase(it);
  }
}

// ---- the original's changeShape and changeProblem -------------------------------------

void Document::shapeChanged(unsigned int shape) {
  for (unsigned int p = 0; p < puzzle_->getNumberOfProblems(); p++) {
    Problem& pr = puzzle_->getProblem(p);
    if (!pr.usesShape(shape)) {
      continue;
    }
    if (pr.getSolveState() != ProblemState::Unsolved || pr.getNumberOfSavedSolutions() > 0 ||
        !pr.getPending().empty() || !pr.otherTilts().empty()) {
      touchProblem(p);
      const DroppedResults before = resultsOf(p);
      pr.removeAllSolutions();
      noteDropped(before, p);
      lastChange_.what |= kChangeSolutions;
    }
    endSession(p);
  }
  // a sliding piece whose shape changed loses its starts and goals
  slidingShapeChanged(shape);
}

DroppedResults Document::resultsOf(unsigned int problem) const {
  const Problem& pr = puzzle_->getProblem(problem);
  DroppedResults r;
  r.problem = ids_.problems[problem];
  r.solutions = pr.getNumberOfSavedSolutions();
  r.paused = pr.getSolveState() == ProblemState::Solving;
  if (r.paused) {
    r.ms = pr.getUsedMs();
    r.depth = pr.getSearchDepth();
  }
  return r;
}

void Document::noteDropped(const DroppedResults& before, unsigned int problem) {
  const DroppedResults after = resultsOf(problem);
  DroppedResults lost;
  lost.problem = before.problem;
  lost.solutions = before.solutions > after.solutions ? before.solutions - after.solutions : 0;
  lost.paused = before.paused && !after.paused;
  if (lost.paused) {
    lost.ms = before.ms;
    lost.depth = before.depth;
  }
  if (lost.solutions == 0 && !lost.paused) {
    return;
  }
  addDropped(lastChange_.dropped, lost);
}

void Document::problemChanged(unsigned int problem) {
  Problem& pr = puzzle_->getProblem(problem);
  touchProblem(problem);
  pr.removeAllSolutions();
  endSession(problem);
}

// ---- solving ------------------------------------------------------------------------

// A solve only reads the shapes once they are as a run leaves them: the
// hotspots where a run puts them and the caches warm. Then the document
// can read them while it runs. A hotspot is saved with its shape, so a
// shape whose hotspot moves here goes into the open step (the run's or the
// take-apart's, openRunStep) as it was: undoing the step gives the file's
// bytes back.
void Document::prepareShapesForSolving() {
  struct Hotspot {
    int x, y, z;
    bool operator==(const Hotspot&) const = default;
  };
  const auto hotspotOf = [](const Voxel& v) { return Hotspot{v.getHx(), v.getHy(), v.getHz()}; };
  std::vector<Hotspot> was;
  was.reserve(puzzle_->getNumberOfShapes());
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    was.push_back(hotspotOf(puzzle_->getShape(i)));
  }
  app::prepareShapesForSolving(*puzzle_);
  if (open_ == nullptr) {
    return;
  }
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    const Voxel& v = puzzle_->getShape(i);
    if (hotspotOf(v) == was[i] || covered(SnapshotKind::Shape, i)) {
      continue;
    }
    Snapshot s;
    s.kind = SnapshotKind::Shape;
    s.index = i;
    s.shape = v.clone();
    s.shape->setHotspot(was[i].x, was[i].y, was[i].z);
    open_->parts.push_back(std::move(s));
    touches_++;
  }
}

// ---- the step of a run (decision 0011, amended 2026-11-24) ---------------------------

void Document::openRunStep(unsigned int problem, RunKind kind) {
  SL_ASSERT(open_ == nullptr && !grouping_);
  const Id id = ids_.problems[problem];
  open_ = std::make_unique<Step>();
  const char* const what = kind == RunKind::Solve       ? "Solve "
                           : kind == RunKind::TakeApart ? "Take apart "
                                                        : "Try other tilts ";
  open_->label = std::string(what) + problemLabel(problem);
  open_->run = kind;
  open_->runOf = id;
  // The step on top is this problem's, of the same kind: the document is
  // as that run (or one after it) left it, and the state to go back to is
  // the one that step holds already. Nothing more is saved, so a solve
  // carried on run after run (the autosave) copies its solutions once.
  if (!undo_.empty() && undo_.back().run == kind && undo_.back().runOf == id) {
    return;
  }
  touchProblem(problem);
}

void Document::closeRunStep(bool started) {
  SL_ASSERT(open_ != nullptr);
  std::unique_ptr<Step> step = std::move(open_);
  if (!started) {
    // refused: nothing was started, and nothing is recorded
    return;
  }
  if (step->parts.empty()) {
    // the step on top stands for this run too; as after any new change,
    // what was undone before it can no longer be redone (a redone edit of
    // a shape would leave this run's solutions beside it)
    redo_.clear();
    return;
  }
  step->what = kChangeSolutions | kChangeProblems;
  for (const Snapshot& s : step->parts) {
    if (s.kind == SnapshotKind::Shape) {
      step->what |= kChangeShapes;
    }
  }
  pushStep(std::move(*step));
}

SolveSession& Document::sessionFor(unsigned int problem, const SolveOptions& options) {
  const Id id = ids_.problems[problem];
  auto it = sessions_.find(id);
  if (it == sessions_.end()) {
    it = sessions_
             .emplace(id, std::make_unique<SolveSession>(*puzzle_, puzzle_->getProblem(problem),
                                                         options))
             .first;
  }
  return *it->second;
}

Result<void> Document::solveStart(Id problem, const SolveOptions& options) {
  return solveLaunch(problem, options, LaunchMode::Start);
}

Result<void> Document::solvePrepare(Id problem, const SolveOptions& options) {
  return solveLaunch(problem, options, LaunchMode::Prepare);
}

Result<void> Document::solveResume(Id problem, const SolveOptions& options) {
  return solveLaunch(problem, options, LaunchMode::Resume);
}

std::optional<SolveOptions> Document::pausedOptions(Id problem) const {
  const auto it = sessions_.find(problem);
  if (it == sessions_.end() || it->second->state() != SolveState::Paused) {
    return std::nullopt;
  }
  return it->second->options();
}

Result<void> Document::solveLaunch(Id problem, const SolveOptions& options, LaunchMode mode) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  // a sliding solve paused here is carried on as the search it is, or not
  // at all: with other search options it would begin again unasked
  if (mode == LaunchMode::Resume) {
    const auto it = sessions_.find(problem);
    if (it != sessions_.end() && it->second->state() == SolveState::Paused) {
      const std::string why = it->second->resumeRefusal(options);
      if (!why.empty()) {
        return fail(Errc::InvalidArgument, why);
      }
    } else if (sliding::isSliding(*puzzle_) && !isActive(solveState(problem))) {
      // None paused here (a file left the problem solving): with options
      // that name none of its saved searches the run would search from the
      // first move beside them, and throw them away once through; refused
      // where one is found under other options, which are told (decision
      // 0043's refusal, extended to it). Where none is found, nothing is
      // told, and nothing refused.
      if (const std::optional<sliding::SlideFound> found =
              sliding::foundSaved(*puzzle_, puzzle_->getProblem(*p), options.sliding)) {
        return fail(Errc::InvalidArgument, sliding::otherSearchRefusal(found->differ));
      }
    }
  }
  // A stacking solve whose saved-search folder another problem's run is on
  // (two problems paused before uids, sharedSearchActive): not while that
  // run is active (Solve would throw the search away under it, and the end
  // of either removes it)
  if (mode != LaunchMode::Prepare) {
    if (Result<void> r = checkSharedSearchFree(*p, options.stacking.workDir); !r) {
      return r;
    }
  }
  // A sliding puzzle: what the original's Solve checked (the start/goal
  // shape valid, no stamp larger than its piece; solveRefusal: what the
  // session would refuse too, asked before anything changes). What its
  // solve thread set up as it began, the problem's maximum of holes, is the
  // session's to set once nothing can refuse the run
  // (sliding::prepareForSolving): it changes the problem being solved and
  // nothing else, so a solve of another problem may be running meanwhile
  // (cleanup item 15.4: the document set it up here and refused while any
  // run was active, from the time when it repainted the pieces).
  if (sliding::isSliding(*puzzle_)) {
    if (Result<void> r = solveRefusal(*puzzle_, puzzle_->getProblem(*p)); !r) {
      return r;
    }
  }
  // The run's undo step (decision 0011, amended: D1 of the cleanup plan):
  // the problem as it is now, before the session drops or adds anything,
  // on the undo stack once the run has started. Undo then takes a run's
  // results out before the edits made before it, and redo brings them
  // back.
  RunStepGuard step(*this, *p, RunKind::Solve);
  // the shapes are read by runs from now on; with a run of another
  // problem active they are prepared already
  if (!solving()) {
    prepareShapesForSolving();
  }
  SolveSession& s = sessionFor(*p, options);
  if (Result<void> r = s.setOptions(options); !r) {
    return r;
  }
  // (read before the run starts: of the problem's definition alone, which
  // a run does not write)
  const std::uint64_t searchName = searchNameOf(*puzzle_, puzzle_->getProblem(*p));
  std::optional<sliding::SlideNaming> naming;
  if (sliding::isSliding(*puzzle_)) {
    naming = sliding::slideNaming(
        options.sliding, sliding::searchGrid(*puzzle_, puzzle_->getProblem(*p), options.sliding));
  }
  Result<void> r = mode == LaunchMode::Start     ? s.start()
                   : mode == LaunchMode::Prepare ? s.prepare()
                                                 : s.resume();
  if (!r) {
    return r;
  }
  step.started = true;
  solveDirty_ = true;
  runsStarted_.insert(problem);
  // (this run's end is not one a save wrote)
  savedEnded_.erase(problem);
  // Solve and Prepare begin afresh: whatever the saved file holds of the
  // problem's solve, this run does not carry it on (a Continue carries on
  // the solve the problem held, which a save during an earlier run wrote,
  // or the file's own)
  if (mode != LaunchMode::Resume) {
    fileRuns_[problem] = FileRun{RunInFile::BeforeSolve, 0, std::nullopt};
  }
  // the options that name its searches, for what a save records of the
  // search it writes the solve in (FileRun::naming)
  if (naming) {
    runNamings_[problem] = *naming;
  }
  // the name its search is saved under, for the list of changes
  // (searchNames_): no command changes the problem while the run goes on
  if (searchName != 0) {
    const std::uint64_t name = searchName;
    std::vector<std::uint64_t>& names = searchNames_[problem];
    std::erase(names, name);
    names.push_back(name);
    if (names.size() > kMaxSearchNames) {
      names.erase(names.begin());
    }
  }
  lastChange_ = ChangeSet{kChangeSolutions | kChangeProblems, {}, {problem}, {}, {}};
  changed(lastChange_.what);
  return {};
}

namespace {

template <class F>
Result<void> withSession(const std::map<Id, std::unique_ptr<SolveSession>>& sessions, Id id,
                         F&& f) {
  const auto it = sessions.find(id);
  if (it == sessions.end()) {
    return fail(Errc::InvalidState, "the problem is not being solved");
  }
  std::forward<F>(f)(*it->second);
  return {};
}

}  // namespace

Result<void> Document::solvePause(Id problem, bool dropMove) {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  return withSession(sessions_, problem, [dropMove](SolveSession& s) {
    // (the drop first, so that the pause it goes with never keeps the move)
    if (dropMove) {
      s.dropMove();
    }
    s.pause();
  });
}

Result<void> Document::solvePauseAtSavePoint(Id problem) {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  return withSession(sessions_, problem, [](SolveSession& s) { s.pauseAtSavePoint(); });
}

Result<void> Document::solvePauseAtLevelEnd(Id problem, bool on) {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  Result<void> answer;
  if (Result<void> found = withSession(sessions_, problem, [&](SolveSession& s) {
        answer = s.pauseAtLevelEnd(on);
      });
      !found) {
    return found;
  }
  return answer;
}

Result<void> Document::solveAbort(Id problem, const std::string& stackingWorkDir) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (job<Analysis>(problem) != nullptr) {
    return fail(Errc::InvalidState, "the problem's solutions are being taken apart: stop it first");
  }
  // the hard stop of a solve under way (the original's Abort button was
  // grayed out once the solve thread had ended): a finished solve's
  // solutions are removed with deleteSolutions, which can be undone
  const auto it = sessions_.find(problem);
  // a saved-search folder that another problem's active run is on
  // (sharedSearchActive) is that run's to write: not thrown away under it
  if (it == sessions_.end() || !isActive(it->second->state())) {
    if (Result<void> r = checkSharedSearchFree(*p, stackingWorkDir); !r) {
      return r;
    }
  }
  if (it == sessions_.end() ||
      (!isActive(it->second->state()) && it->second->state() != SolveState::Paused)) {
    // a stacking search saved in its folder is a paused solve, on disk,
    // and so is a problem a file left solving (its assembler position):
    // the GUI's Abort threw either away with the problem's results
    // (cb_BtnAbort, abortable())
    Problem& pr = puzzle_->getProblem(*p);
    const bool savedSearch =
        stacking::isStacking(*puzzle_) && !panex::savedSearch(*puzzle_, pr, stackingWorkDir).empty();
    if (!savedSearch && pr.getSolveState() != ProblemState::Solving) {
      return fail(Errc::InvalidState,
                  "the problem has no solve under way: remove its solutions instead");
    }
    endSession(*p);
    pr.removeAllSolutions();
    if (savedSearch) {
      panex::discardSaved(*puzzle_, pr, stackingWorkDir);
    }
    solveDirty_ = true;
    lastChange_ = ChangeSet{kChangeSolutions | kChangeProblems, {}, {problem}, {}, {}};
    changed(kChangeSolutions | kChangeProblems);
    return {};
  }
  it->second->abort();
  solveDirty_ = true;
  lastChange_ = ChangeSet{kChangeSolutions | kChangeProblems, {}, {problem}, {}, {}};
  changed(kChangeSolutions | kChangeProblems);
  return {};
}

Result<void> Document::solveReset(Id problem, const std::string& stackingWorkDir) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a solve under way (paused in memory, left solving by a file, or a
  // stacking search saved) is solveAbort's, which cannot be undone; so a
  // Reset that a run's pause overtook throws nothing away
  const auto it = sessions_.find(problem);
  Problem& pr = puzzle_->getProblem(*p);
  if ((it != sessions_.end() && it->second->state() == SolveState::Paused) ||
      pr.getSolveState() == ProblemState::Solving ||
      (stacking::isStacking(*puzzle_) &&
       !panex::savedSearch(*puzzle_, pr, stackingWorkDir).empty())) {
    return fail(Errc::InvalidState, "the problem has a solve under way: abort it instead");
  }
  if (pr.getSolveState() == ProblemState::Unsolved && pr.getNumberOfSavedSolutions() == 0 &&
      pr.getPending().empty() && pr.otherTilts().empty()) {
    return {};
  }
  // the GUI's Reset (cb_BtnAbort when resettable()), a step here
  StepGuard g(*this, "Reset solve");
  touchProblem(*p);
  pr.removeAllSolutions();
  endSession(*p);
  lastChange_.problems = {problem};
  g.commit(kChangeSolutions | kChangeProblems);
  return {};
}

Result<void> Document::solveWait(Id problem) {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  const auto it = sessions_.find(problem);
  if (it != sessions_.end()) {
    it->second->wait();
  }
  return {};
}

SolveState Document::solveState(Id problem) const {
  const auto it = sessions_.find(problem);
  return it == sessions_.end() ? SolveState::Idle : it->second->state();
}

Result<SolveProgress> Document::solveProgress(Id problem) const {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  const auto it = sessions_.find(problem);
  if (it == sessions_.end()) {
    return SolveProgress{};
  }
  return it->second->progress();
}

Result<SolveStats> Document::solveStats(Id problem) const {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  const auto it = sessions_.find(problem);
  if (it == sessions_.end()) {
    return SolveStats{};
  }
  return it->second->stats();
}

void Document::requestSolveSample(Id problem) {
  const auto it = sessions_.find(problem);
  if (it != sessions_.end()) {
    it->second->requestSample();
  }
}

std::optional<SearchSnapshot> Document::takeSolveSample(Id problem) {
  const auto it = sessions_.find(problem);
  if (it == sessions_.end()) {
    return std::nullopt;
  }
  return it->second->takeSample();
}

std::vector<LogLine> Document::takeSolveLog(Id problem) {
  const auto it = sessions_.find(problem);
  return it == sessions_.end() ? std::vector<LogLine>{} : it->second->takeLog();
}

std::optional<SolveFailure> Document::solveFailure(Id problem) const {
  const auto it = sessions_.find(problem);
  return it == sessions_.end() ? std::nullopt : it->second->failure();
}

std::string Document::solveNote(Id problem) const {
  const auto it = sessions_.find(problem);
  return it == sessions_.end() ? std::string() : it->second->note();
}

std::optional<FolderFailure> Document::solveFolderFailure(Id problem) const {
  const auto it = sessions_.find(problem);
  return it == sessions_.end() ? std::nullopt : it->second->folderFailure();
}

std::optional<sliding::SlideDiskStop> Document::solveSlideDiskStop(Id problem) const {
  const auto it = sessions_.find(problem);
  return it == sessions_.end() ? std::nullopt : it->second->slideDiskStop();
}

bool Document::solveAbortKeepsPaused(Id problem) const {
  const auto it = sessions_.find(problem);
  return it != sessions_.end() && it->second->slideAbortKeepsPaused();
}

Result<std::optional<SavedSearchInfo>> Document::savedSearch(Id problem,
                                                             const std::string& workDir) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes its search's files (problemPaused: nothing while one runs),
  // this problem's or another's on the same folder (sharedSearchActive)
  if (!stacking::isStacking(*puzzle_) || isActive(solveState(problem)) ||
      sharedSearchActive(*p, workDir)) {
    return std::nullopt;
  }
  const Problem& pr = puzzle_->getProblem(*p);
  std::string description = panex::savedSearch(*puzzle_, pr, workDir);
  if (description.empty()) {
    return std::nullopt;
  }
  SavedSearchInfo info;
  info.description = std::move(description);
  info.ms = panex::savedMs(*puzzle_, pr, workDir);
  info.levelBytes = io::savedLevelBytes(panex::searchFolder(*puzzle_, pr, workDir));
  return info;
}

Result<bool> Document::slideFromStartAlone(Id problem,
                                           const sliding::SlidingOptions& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps for the next one, and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return false;
  }
  return sliding::pendingFromStartAlone(*puzzle_, puzzle_->getProblem(*p), options);
}

Result<sliding::SlideSavedAs> Document::slideSavedAs(
    Id problem, const sliding::SlidingOptions& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps for the next one, and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return sliding::SlideSavedAs::None;
  }
  return sliding::pendingSavedAs(*puzzle_, puzzle_->getProblem(*p), options);
}

Result<bool> Document::slideFullSaved(Id problem, const sliding::SlidingOptions& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps for the next one, and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return false;
  }
  // every level kept: of these options' puzzle, or of the board's own where
  // they ask for the relaxed puzzle (what a switch to it is made from)
  const Problem& pr = puzzle_->getProblem(*p);
  return sliding::pendingSavedNamed(*puzzle_, pr, sliding::fullOptionsOf(options, false)) ||
         (options.relaxedPuzzle &&
          sliding::pendingSavedNamed(*puzzle_, pr, sliding::fullOptionsOf(options, true)));
}

Result<std::optional<sliding::SlideFound>> Document::slideFound(
    Id problem, const sliding::SlidingOptions& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps for the next one, and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return std::nullopt;
  }
  std::optional<sliding::SlidingOptions> run;
  if (const auto it = sessions_.find(problem); it != sessions_.end()) {
    run = it->second->pausedSlideOptions();
  }
  return sliding::foundSaved(*puzzle_, puzzle_->getProblem(*p), options,
                             run ? &*run : nullptr);
}

Result<sliding::SlideCarryPlan> Document::slideCarryPlan(
    Id problem, const sliding::SlidingOptions& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps for the next one, and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return sliding::SlideCarryPlan{};
  }
  return sliding::pendingCarryPlan(*puzzle_, puzzle_->getProblem(*p), options);
}

Result<std::optional<SlideHalfBuiltInfo>> Document::slideHalfBuilt(
    Id problem, const sliding::SlidingOptions& options) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps for the next one, and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return std::nullopt;
  }
  const Problem& pr = puzzle_->getProblem(*p);
  std::optional<sliding::SlideHalfBuilt> move = sliding::pendingHalfBuilt(*puzzle_, pr, options);
  if (!move) {
    return std::nullopt;
  }
  SlideHalfBuiltInfo info;
  // (the time held in the work kept, not the move's whole time: work a
  // pause or a drop let go is no part of what Continue goes on from)
  if (const SlideCutTime cut = pr.getSlideCut(); cut.move == move->move && cut.keptMs != 0) {
    info.workMs = cut.keptMs;
  }
  if (const std::optional<sliding::SlideDiskStop> stop = solveSlideDiskStop(problem);
      stop && stop->halfBuilt && stop->halfBuilt->move == move->move &&
      std::filesystem::path(stop->halfBuilt->folder).lexically_normal() ==
          std::filesystem::path(move->folder).lexically_normal()) {
    info.room = sliding::halfBuiltFitNow(options, *stop->halfBuilt);
  }
  info.move = std::move(*move);
  return info;
}

Result<sliding::SlideDropped> Document::slideDropHalfBuilt(const std::string& folder,
                                                           const std::string& slideDir) const {
  // The locks (solveLockPath) of the active runs: a run works in its
  // folders whether or not it could take its lock, and the lock names the
  // problem a saved search is of.
  std::vector<std::string> running;
  if (sliding::isSliding(*puzzle_)) {
    const std::vector<Id>& ids = problemIds();
    for (std::size_t i = 0; i < ids.size(); i++) {
      if (!isActive(solveState(ids[i]))) {
        continue;
      }
      std::string lock = sliding::solveLockPath(
          *puzzle_, puzzle_->getProblem(static_cast<unsigned int>(i)), slideDir);
      if (!lock.empty()) {
        running.push_back(std::move(lock));
      }
    }
  }
  return sliding::dropHalfBuilt(folder, slideDir, running);
}

Result<bool> Document::continueStartsOver(Id problem, const std::string& slideDir) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // a run writes the starts it keeps and its search's files
  if (!sliding::isSliding(*puzzle_) || isActive(solveState(problem))) {
    return false;
  }
  const auto it = sessions_.find(problem);
  if (it != sessions_.end() && it->second->slideSavedUnread()) {
    return false;
  }
  return sliding::pausedWithNothingSaved(*puzzle_, puzzle_->getProblem(*p), slideDir);
}

Result<std::vector<std::string>> Document::searchFolders(Id problem, const std::string& slideDir,
                                                         const std::string& panexDir) const {
  Result<std::vector<SearchFolderUse>> use = searchFolderUse(problem, slideDir, panexDir);
  if (!use) {
    return std::unexpected(use.error());
  }
  std::vector<std::string> out;
  out.reserve(use->size());
  for (SearchFolderUse& u : *use) {
    out.push_back(std::move(u.folder));
  }
  return out;
}

Result<std::vector<SearchFolderUse>> Document::searchFolderUse(Id problem,
                                                               const std::string& slideDir,
                                                               const std::string& panexDir) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const bool slide = sliding::isSliding(*puzzle_);
  if (!slide && !stacking::isStacking(*puzzle_)) {
    return std::vector<SearchFolderUse>{};
  }
  // What names a problem's searches: on the sliding grid the key their
  // states carry, on the stacking grid its one folder; empty for none. Read
  // while no run writes the problem (the definition no run changes).
  const auto nameOf = [&](unsigned int index) {
    return readProblem(index, [&](const Problem& pr) -> std::string {
      if (slide) {
        const std::uint64_t key = sliding::savedSearchesKey(*puzzle_, pr);
        return key == 0 ? std::string() : std::to_string(key);
      }
      const std::string f = panex::searchFolder(*puzzle_, pr, panexDir);
      return f.empty() ? std::string() : std::filesystem::path(f).lexically_normal().string();
    });
  };
  const std::string name = nameOf(*p);
  if (name.empty()) {
    return std::vector<SearchFolderUse>{};
  }
  // The run that holds the problem's search folders (decision 0035): its
  // own, or that of another problem whose searches go by the same name (a
  // copy of it, or on the stacking grid two problems paused before uids)
  std::optional<sliding::SlideFolderUse::Folders> run;
  for (const auto& [id, session] : sessions_) {
    std::optional<sliding::SlideFolderUse::Folders> used = session->foldersInUse();
    if (!used) {
      continue;
    }
    if (id != problem) {
      const Result<unsigned int> other = problemIndex(id);
      if (!other || nameOf(*other) != name) {
        continue;
      }
    }
    run = std::move(used);
    break;
  }
  std::vector<SearchFolderUse> out;
  const auto add = [&out](const std::string& folder) {
    const std::string f = std::filesystem::path(folder).lexically_normal().string();
    if (std::ranges::find(out, f, &SearchFolderUse::folder) == out.end()) {
      out.push_back(SearchFolderUse{f, false, {}});
    }
  };
  if (slide) {
    for (const std::string& f : sliding::savedFoldersNamed(std::stoull(name), slideDir)) {
      add(f);
    }
    if (run) {
      for (const std::string& f : run->work) {
        add(f);
      }
    }
  } else {
    // (a run's folder is named before its search has made it)
    std::error_code ec;
    if (run || std::filesystem::is_directory(name, ec)) {
      add(name);
    }
  }
  std::ranges::sort(out, {}, &SearchFolderUse::folder);
  for (SearchFolderUse& u : out) {
    u.inUse = run.has_value();
    if (!slide) {
      continue;
    }
    // its folders in offload folders: what its state names, and what the
    // run told of its own (named as the search's folder there)
    u.offloaded = sliding::savedOffloadFolders(u.folder);
    if (run) {
      const std::filesystem::path own = std::filesystem::path(u.folder).filename();
      for (const std::string& d : run->offload) {
        if (std::filesystem::path(d).filename() == own) {
          u.offloaded.push_back(d);
        }
      }
    }
    for (std::string& d : u.offloaded) {
      d = std::filesystem::path(d).lexically_normal().string();
    }
    std::ranges::sort(u.offloaded);
    const auto [first, last] = std::ranges::unique(u.offloaded);
    u.offloaded.erase(first, last);
  }
  return out;
}

// ---- analysing and what background work did -----------------------------------------

Result<unsigned int> Document::analyseStart(Id problem, const AnalyseOptions& options) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  // a tilted tray's pieces lie flat in it: the player offers no take-apart either
  if (tilted()) {
    return fail(Errc::Unsupported, Disassembler::kNoTakeApartOnTray);
  }
  if (!Disassembler::canDisassemble(*puzzle_)) {
    return fail(Errc::Unsupported, "Sorry, this space grid doesn't have a disassembler (yet)!");
  }
  const Problem& pr = puzzle_->getProblem(*p);
  // a take-apart starts from the pieces placed in the result (a file may
  // keep solutions without one), as a solve refuses without it
  if (!pr.resultValid()) {
    return fail(Errc::InvalidArgument, "a result shape must be defined");
  }
  std::vector<std::pair<std::uint64_t, Assembly>> work;
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    const Solution& sol = pr.getSavedSolution(i);
    const bool wanted = options.which == AnalyseWhich::All ||
                        (options.which == AnalyseWhich::Missing && sol.getDisassembly() == nullptr) ||
                        (options.which == AnalyseWhich::One && sol.getId() == options.solution);
    if (wanted) {
      work.emplace_back(sol.getId(), sol.getAssembly());
    }
  }
  if (options.which == AnalyseWhich::One && work.empty()) {
    return fail(Errc::NotFound, "there is no such solution");
  }
  const auto n = static_cast<unsigned int>(work.size());
  if (n == 0) {
    return 0U;
  }
  // The take-apart's undo step, as a run's (solveLaunch): the problem as it
  // is now, so that undo takes out the disassemblies poll() puts in (and
  // gives back the ones they replaced). Recorded now, not when the results
  // come: poll() runs outside any command.
  RunStepGuard step(*this, *p, RunKind::TakeApart);
  // the shapes as a run leaves them, so that solves may start meanwhile
  if (!solving()) {
    prepareShapesForSolving();
  }
  analysisEnds_.erase(problem);
  startJob<Analysis>(problem, *puzzle_, pr, std::move(work), options);
  step.started = true;
  // the step is news (canUndo and its label, nothing to redo): a revision
  // of its own, as a group's end has; the problem itself changes when
  // poll() puts the results in
  lastChange_ = ChangeSet{};
  changed(0);
  return n;
}

Result<void> Document::analyseStop(Id problem) {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  Analysis* a = job<Analysis>(problem);
  if (a == nullptr) {
    return fail(Errc::InvalidState, "the problem is not being analysed");
  }
  a->stop();
  return {};
}

Result<AnalyseProgress> Document::analyseProgress(Id problem) const {
  if (Result<unsigned int> p = problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  if (const Analysis* a = job<Analysis>(problem)) {
    return a->progress();
  }
  const auto e = analysisEnds_.find(problem);
  return e == analysisEnds_.end() ? AnalyseProgress{} : e->second;
}

bool Document::analysing(Id problem) const {
  return jobs_.contains({problem, Analysis::kKind});
}

bool Document::poll() {
  std::vector<Id> touched;
  // the jobs that ended: a fit changed nothing and is noted only, so that
  // whoever mirrors solving() learns it is over; an analysis's separations
  // go in (the problem cannot have changed: it was frozen)
  bool results = false;
  // what the saved file does not hold (all of it but a run's end that a
  // save wrote after it: savedEnded_)
  bool dirtied = false;
  const auto touch = [&touched](Id id) {
    if (std::find(touched.begin(), touched.end(), id) == touched.end()) {
      touched.push_back(id);
    }
  };
  for (auto it = jobs_.begin(); it != jobs_.end();) {
    const Id id = it->first.first;
    // whether it has ended is read first: what a job that has ended found
    // is then all there to take
    const bool ended = !it->second->active();
    if (it->first.second == BackgroundJob::Kind::TiltFit) {
      // each tilt's result goes in as the tilt ends, the job running on
      // (the problem is frozen, and the job works on a puzzle of its own)
      auto& t = static_cast<TiltFit&>(*it->second);
      std::vector<TiltResult> found = t.takeResults();
      if (!found.empty()) {
        const Result<unsigned int> p = problemIndex(id);
        SL_ASSERT_MSG(p.has_value(), "a problem was removed while its other tilts were tried");
        for (TiltResult& r : found) {
          puzzle_->getProblem(*p).setOtherTilt(std::move(r));
        }
        results = true;
        dirtied = true;
        touch(id);
      }
      if (ended) {
        const TiltFitProgress end = t.progress();
        tiltEnds_[id] = TiltEnd{end.stopped, end.failure};
      }
    }
    if (!ended) {
      ++it;
      continue;
    }
    switch (it->first.second) {
      case BackgroundJob::Kind::TiltFit:
        break;
      case BackgroundJob::Kind::PlacementFit:
        fitEnds_[id] = static_cast<const PlacementFit&>(*it->second).progress();
        break;
      case BackgroundJob::Kind::Analysis: {
        auto& a = static_cast<Analysis&>(*it->second);
        const Result<unsigned int> p = problemIndex(id);
        SL_ASSERT_MSG(p.has_value(), "a problem was removed while being analysed");
        Problem& pr = puzzle_->getProblem(*p);
        analysisEnds_[id] = a.progress();
        // where each solution is, looked up once (a search of the list for
        // each result was its square for "take apart all"); the first of
        // an id, as the search found it
        std::unordered_map<std::uint64_t, unsigned int> at;
        at.reserve(pr.getNumberOfSavedSolutions());
        for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
          at.emplace(pr.getSavedSolution(i).getId(), i);
        }
        for (auto& [sol, separation] : a.takeResults()) {
          if (const auto found = at.find(sol); found != at.end()) {
            pr.setSolutionDisassembly(found->second, std::move(separation));
          }
        }
        results = true;
        dirtied = true;
        break;
      }
    }
    touch(id);
    it = jobs_.erase(it);
  }
  // the runs that ended
  std::vector<Id> solved;
  for (auto it = runsStarted_.begin(); it != runsStarted_.end();) {
    const auto s = sessions_.find(*it);
    if (s != sessions_.end() && isActive(s->second->state())) {
      ++it;
      continue;
    }
    if (s != sessions_.end() && s->second->state() == SolveState::Finished) {
      solved.push_back(*it);
    }
    touch(*it);
    results = true;
    // (a save since the run ended wrote what it left: no change of the file's)
    dirtied = dirtied || !savedEnded_.contains(*it);
    savedEnded_.erase(*it);
    it = runsStarted_.erase(it);
  }
  // what a save while they ran wrote, given to the parts now nothing
  // touches them
  catchUpSaved();
  // A tilted problem solved to its end: its pieces are tried at the other
  // tilts of the tray, with the run's options, unless the problem's stored
  // settings turn that off (decision 0056). Told with the run's end, in the
  // same revision.
  if (tilted() && !grouping_) {
    for (const Id id : solved) {
      const Result<unsigned int> p = problemIndex(id);
      if (!p || !storedOtherTilts(puzzle_->getProblem(*p)) ||
          !checkProblemFree(*p).has_value() || puzzle_->getProblem(*p).getNumberOfPieces() == 0) {
        continue;
      }
      // (a copy: starting the job may prepare the shapes, never the session)
      const SolveOptions options = sessions_.at(id)->options();
      (void)startTilts(*p, options, TiltLimits{});
    }
  }
  if (touched.empty()) {
    return false;
  }
  solveDirty_ = solveDirty_ || dirtied;
  lastChange_ = ChangeSet{(results ? kChangeSolutions : 0U) | kChangeProblems, {},
                          std::move(touched), {}, {}};
  revision_++;
  return true;
}

// ---- queries ------------------------------------------------------------------------

Result<FitStats> Document::fit(Id problem) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // the definition only, which no solve writes
  return problemFit(*puzzle_, *p);
}

std::vector<ShapeInfo> Document::shapeTable() const { return app::shapeTable(*puzzle_); }

Result<ShapeInfo> Document::shapeInfo(Id shape) const {
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  return app::shapeInfo(*puzzle_, *s);
}

Result<mesh::DrawMesh> Document::shapeMesh(Id shape, mesh::MeshStyle style,
                                           std::optional<unsigned int> transformation) const {
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (!transformation) {
    return mesh::shapeDrawMesh(puzzle_->getShape(*s), style);
  }
  return orientedMesh(puzzle_->getShape(*s), *transformation, style);
}

namespace {

// The place of a solution, found under the lock the caller reads with (a
// running solve moves solutions about).
std::optional<unsigned int> findSolution(const Problem& pr, Id solution) {
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    if (pr.getSavedSolution(i).getId() == solution) {
      return i;
    }
  }
  return std::nullopt;
}

}  // namespace

Result<mesh::Polyhedron> Document::stlMesh(Id shape, std::span<const double> values) const {
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  try {
    return mesh::stlMesh(puzzle_->getShape(*s), values);
  } catch (const InternalError&) {
    // the dialog's catch (...): parameters that make a degenerate mesh
    // (the sphere grid at 6 recursions, say); nothing outside the mesh
    // being built is touched
    return fail(Errc::InvalidArgument,
                "The generated mesh is faulty in some way, try to tweak the parameter");
  }
}

Result<std::vector<StlPiece>> Document::stlPieces(Id problem, Id solution) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  return readProblem(*p, [this, solution](const Problem& pr) -> Result<std::vector<StlPiece>> {
    const std::optional<unsigned int> s = findSolution(pr, solution);
    if (!s) {
      return fail(Errc::NotFound, "there is no such solution");
    }
    return app::stlPieces(*puzzle_, pr, pr.getSavedSolution(*s));
  });
}

Result<PlaybackSampler> Document::playback(Id problem, Id solution) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  return readProblem(*p, [this, &p, solution](const Problem& pr) -> Result<PlaybackSampler> {
    const std::optional<unsigned int> s = findSolution(pr, solution);
    if (!s) {
      return fail(Errc::NotFound, "there is no such solution");
    }
    return PlaybackSampler::make(*puzzle_, *p, *s);
  });
}

Result<AssemblyExplorer> Document::exploreAssembly(Id problem, SolverType solver,
                                                   const MatrixOptions& matrix) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  // Only the copy under the lock a solve of the problem writes with: the
  // matrix is built from the copy, by the caller, outside it (cleanup item
  // 18.1: built in here, a big problem's matrix stalled its running solve
  // and whoever called for as long as it took).
  return readProblem(*p, [this, &p, solver, &matrix](const Problem&) {
    return AssemblyExplorer::copy(*puzzle_, *p, solver, matrix);
  });
}

Result<MovementExplorer> Document::exploreMovements(Id problem, Id solution,
                                                    bool rotations) const {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  return readProblem(*p, [this, &p, solution, rotations](const Problem& pr) -> Result<MovementExplorer> {
    const std::optional<unsigned int> s = findSolution(pr, solution);
    if (!s) {
      return fail(Errc::NotFound, "there is no such solution");
    }
    return MovementExplorer::make(*puzzle_, *p, *s, rotations);
  });
}

}  // namespace sl::app
