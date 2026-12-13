// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The document: a puzzle being edited, with its undo history, stable ids
/// for its shapes, colors, problems and solutions, a revision number and
/// a dirty flag; every editing action of the front end as a command (one
/// undo step each, or grouped); the solves of its problems; and the
/// queries, meshes, playback and explorers the front end shows.
///
/// Ported from the original GUI: the shape history (src/gui/shapehistory.cpp,
/// generalised to every edit), the callbacks of src/gui/mainwindow.cpp
/// (shapes, colors, problems, pieces, groups, color rules, solutions,
/// changeShape / changeProblem), mainwindow_file.cpp (assemblies to
/// shapes, the imports, the Puzzlecad export, grid conversion) and
/// mainwindow_solve.cpp (deleting solutions), and for sliding
/// puzzles mainwindow.cpp's and mainwindow_rods.cpp's start/goal shapes,
/// stamps and the problems that follow them (decision 0014), and for
/// stacking puzzles mainwindow_rods.cpp's rod sets, BlockList.cpp's disc
/// sizes and mainwindow.cpp's stacking branches of the Problems tab
/// (decision 0015). The rules for edits while solving are decision 0011.

#include "shapelogic/app/analysis.h"
#include "shapelogic/app/placement_fit.h"
#include "shapelogic/app/explorers.h"
#include "shapelogic/app/playback.h"
#include "shapelogic/app/queries.h"
#include "shapelogic/app/shape_tools.h"
#include "shapelogic/app/solution_swaps.h"
#include "shapelogic/app/tilt_fit.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/base/error.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/io/imports.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/mesh/draw_mesh.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_progress.h"
#include "shapelogic/solve/solve_session.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sl::app {

struct MergePlan;
struct MergeChoices;
struct MergeOutcome;

/// The largest space a command makes, in cells: a guard against sizes typed
/// by mistake, far above any real puzzle (grid.geometry draws no larger).
inline constexpr std::uint64_t kMaxShapeCells = std::uint64_t{1} << 24;

/// A stable runtime id: names a shape, color or problem while the
/// document is open, whatever its place in the list (labels like "S1"
/// follow the place). Never 0, never given twice in a document. A
/// solution's id is Solution::getId(), unique within its problem.
using Id = std::uint64_t;

/// What a change touched (document.changed).
enum ChangeFlag : std::uint32_t {
  kChangeShapes = 1,
  kChangeColors = 2,
  kChangeProblems = 4,
  kChangeSolutions = 8,
  kChangeNotes = 16,
  kChangeRodSets = 32,  ///< a stacking puzzle's rod sets
  kChangeTray = 64,     ///< a Tilted Square puzzle's tray
};

/// What the undo steps of a document may hold together, in bytes, unless
/// its settings say otherwise (DocumentSettings::undoBytes): the depth
/// counts steps, and a few steps that each hold every solution of a problem
/// that keeps them all would be gigabytes (cleanup item 17.10).
inline constexpr std::uint64_t kUndoByteBudget = std::uint64_t{512} << 20;

/// The settings of a document that are not UI (configuration.cpp).
struct DocumentSettings {
  /// Undo steps kept (the web UI offers 25 to 500).
  unsigned int undoDepth = 25;
  /// The memory the undo steps may hold together, about (kUndoByteBudget):
  /// past it the oldest go, as past the depth, down to the newest, which
  /// always stays. A step holds what it changed, and a step that changed a
  /// problem's solutions holds them all.
  std::uint64_t undoBytes = kUndoByteBudget;
  /// The `version` the document's files get (io::PuzzleWrite::version,
  /// decision 0062): empty for this build's (io::fileVersionFor of
  /// versionString()). Tests that compare written bytes give
  /// io::kFormatVersion.
  std::string fileVersion{};
};

/// How a save wrote a problem whose solve was running, or stood paused at a
/// save point (Document::save, writeBytes): the save copy it was written
/// from (SolveSession::saveCopy: its kind, the move or its age, what it
/// counts, why no save point), its problem left out. For the words of
/// whoever saved (document.save's `solving`).
struct SavedSolve {
  Id problem = 0;
  /// Never SaveCopy::Kind::None; `copy.problem` is null.
  SaveCopy copy;
};

/// What a save did beside writing the file (Document::save).
struct SaveReport {
  /// Each problem written from its save copy, in list order: those whose
  /// solve was running, and those paused at a save point
  /// (SaveCopy::Kind::Now).
  std::vector<SavedSolve> solving;
};

/// The file's bytes as a save would write them now (Document::writeBytes).
struct WrittenBytes {
  /// Plain XML.
  std::string bytes;
  /// As SaveReport::solving.
  std::vector<SavedSolve> solving;
  /// The base a rescue copy of these bytes carries (Document::changeBaseText
  /// of the document as they hold it, the problems that run as their copies
  /// have them); empty when not asked for or not known.
  std::string base;
};

/// The labels of the undo and redo steps, for edit.history.
struct HistoryInfo {
  std::vector<std::string> undo;  ///< oldest first; the last is undone next
  std::vector<std::string> redo;  ///< the first is redone next
};

/// A box of cells, corners included, in cell coordinates.
struct CellBox {
  int x1 = 0;
  int y1 = 0;
  int z1 = 0;
  int x2 = 0;
  int y2 = 0;
  int z2 = 0;
};

/// The color rules a problem can be set to at once.
enum class ColorPreset : std::uint8_t {
  EachOnItself,  ///< every color may go on itself, nothing else
  AllowAll,      ///< every color on every color
  Clear,         ///< no rules
};

/// Which solutions solution.delete removes (relative to `solution`).
enum class SolutionsToDelete : std::uint8_t {
  One,
  Before,
  After,
  WithoutDisassembly,
  All,
  /// All but the first of each group of solutions that are one another
  /// with one piece moved or two similar pieces swapped (findSwaps, limit 2).
  Swaps2,
  /// The same with three similar pieces rearranged too (limit 3).
  Swaps3,
};

/// How deleteSolutions' Swaps2 and Swaps3 take the list.
struct SwapsToDelete {
  /// The saved list's places in the order whose first solution of each
  /// group stays (the order the list is shown in: solution.page's sort);
  /// empty: the list's own order.
  std::vector<unsigned int> order;
  /// findSwapsInOrder's answer on the list as it is now, in `order`, with
  /// the limit deleteSolutions is given, where the caller kept one (the
  /// engine keeps a finished comparison's while the document's revision
  /// and the list's version stand); none: it is worked out.
  const SwapGroups* found = nullptr;
};

/// The options of "Convert assemblies to pieces" (assmImportWindow_c).
struct AssemblyImport {
  /// The solution to turn into a shape; none: all of them.
  std::optional<Id> solution;
  bool dropDisconnected = false;
  bool dropMirror = false;     ///< shapes whose symmetry contains a mirror
  bool dropSymmetric = false;  ///< shapes with any symmetry
  bool dropNonMillable = false;
  bool dropNonNotchable = false;
  bool dropIdentical = false;  ///< a shape identical to one added before
  unsigned int minCells = 0;
  unsigned int maxCells = std::numeric_limits<unsigned int>::max();
  /// Where the shapes go as pieces: nowhere, into a new problem, or into
  /// problem `target`, with `min` to `max` of each.
  enum class AddTo : std::uint8_t { Nothing, NewProblem, Problem } addTo = AddTo::Nothing;
  std::optional<Id> target;
  unsigned int min = 1;
  unsigned int max = 1;
};

/// What an edit of a shape threw away of one problem's results
/// (ChangeSet::dropped): saved solutions, and a solve it had started and
/// not finished (paused, or saved so in its file), which starts anew.
struct DroppedResults {
  Id problem = 0;
  std::uint64_t solutions = 0;  ///< saved solutions removed
  bool paused = false;          ///< a solve started and not finished was reset
  std::uint64_t ms = 0;         ///< that solve's time spent
  std::uint64_t depth = 0;      ///< that sliding or stacking search's depth; 0 unknown
};

/// What the last successful command changed.
struct ChangeSet {
  std::uint32_t what = 0;  ///< ChangeFlag bits
  std::vector<Id> shapes;
  std::vector<Id> problems;
  /// What the original GUI said of the change on its status line (a
  /// sliding piece whose new shape lost its start and goal); mostly empty.
  /// For the commands of a group told by endGroup, as `dropped` is (the
  /// notices of several, a line each), so the two come in one change.
  std::string notice;
  /// The results edits of shapes threw away (Document::shapeChanged, a
  /// shape deleted), told once the undo step is whole: by the command
  /// itself, or for the commands of a group, summed, by endGroup (each
  /// command inside tells none), so a stroke or a drag tells it once. Undo
  /// and redo tell none. A problem appears once.
  std::vector<DroppedResults> dropped;
};

/// What an export of a paused stacking solve takes along
/// (Document::exportPaused): its saved search in `stackingWorkDir`, with
/// the levels or not.
struct PausedExport {
  std::string stackingWorkDir;
  bool withLevels = true;
};

/// A stacking problem's saved search (Document::savedSearch): what the
/// original GUI said of it when Solve would throw it away ("a saved search
/// 200 moves deep, 3.4M stackings"), the solving time it holds, and the
/// bytes its levels take (an export asked about them beyond 1 GB).
struct SavedSearchInfo {
  std::string description;
  std::uint64_t ms = 0;
  std::uint64_t levelBytes = 0;
};

/// A folder of the cache folder that holds a problem's search, or that the
/// problem's run under way uses (Document::searchFolderUse;
/// solve.searchFolders).
struct SearchFolderUse {
  /// Its full path: a search's folder in the slide or Panex folder, or the
  /// folder a sliding switch is made in (`<search>.making`).
  std::string folder;
  /// The problem's run under way (or that of another problem of the same
  /// saved searches) holds the problem's search folders (decision 0035)
  /// and may read, write or delete this one before it ends; it may not be
  /// made yet.
  bool inUse = false;
  /// The search's folders in offload folders (decision 0050), sorted:
  /// those its state names and, in use, those the run told; deleted with
  /// it.
  std::vector<std::string> offloaded;
};

/// The half-built move of a sliding problem's paused search
/// (Document::slideHalfBuilt; sliding.resumeAdvice's halfBuilt): what a
/// pause kept of the move it cut short, which Continue goes on from.
struct SlideHalfBuiltInfo {
  /// What is kept, and where (sliding::halfBuiltIn).
  sliding::SlideHalfBuilt move;
  /// The time held in that work: the problem's runs' work on that move
  /// that the kept work holds (Problem::getSlideCut's keptMs, where it is
  /// of that move: a run's work that a pause or a drop let go not in it);
  /// none where the problem does not keep it.
  std::optional<std::uint64_t> workMs;
  /// Where the problem's last run stopped for the disk before the move went
  /// on from it (SlideDiskStop::halfBuilt, of the same folder and move): its
  /// room as the disk is now (sliding::halfBuiltFitNow). None otherwise:
  /// nothing reckoned yet, and Continue reckons it before the move goes on.
  std::optional<sliding::SlideHalfBuiltFit> room;
};

/// The other programs' files File ▸ Import reads (shapelogic/io/imports.h).
enum class ImportFormat : std::uint8_t {
  PuzzleSolver3D,  ///< a PuzzleSolver3D file (.puz)
  Puzzlecad,       ///< a puzzlecad OpenSCAD file (.scad)
};

/// A puzzle being edited. The owner calls it from one thread. Solves run
/// on their own threads; while a run is active (decision 0011) the
/// document refuses (InvalidState) edits of shapes, of the shape, color
/// and problem lists, of problems being solved, undo, redo and saving;
/// other problems, color values and the notes can still be edited, and a
/// problem can be added at the end (new or a copy). A problem being solved
/// is read through readProblem().
class Document {
 public:
  /// A new empty puzzle on a grid (document.new); the grid never changes.
  explicit Document(GridKind grid, DocumentSettings settings = {});
  /// A new Tilted Square puzzle (decision 0045): a cube-grid puzzle with
  /// `tray`, its board (shape 0) and one problem whose result is the board.
  /// The tray's shift is the best one, or with a custom placement the one
  /// given. InvalidArgument when the tray is not valid().
  static Result<Document> newTilted(tilted::Tray tray, DocumentSettings settings = {});
  /// Loads a .xmpuzzle file (document.open).
  static Result<Document> open(const std::filesystem::path& path, DocumentSettings settings = {});
  /// The same from the file's bytes (document.openBytes).
  static Result<Document> openBytes(std::string_view bytes, DocumentSettings settings = {});
  /// The open report (decision 0062; the file repairs plan, stage B): the
  /// version the file says, where it came from against this build's
  /// release, and what opening it repaired, the reader's repairs and this
  /// document's own (the tray refitted or dropped, the sliding boards moved
  /// above the pieces, the other tilts of a puzzle without a tray), each
  /// with its class (io::RepairClass). Of open and openBytes; any other
  /// document has no version and FileOrigin::Current (no file was read),
  /// with what its construction repaired of the puzzle it was given. What
  /// opening found: a save or an edit changes none of it.
  [[nodiscard]] const io::LoadReport& openReport() const { return openReport_; }
  /// Whether the document is to be saved to its file at once as it opens
  /// (the renderer saves it through its save path): a file this build or an
  /// older ShapeLogic wrote (FileOrigin::Current, OlderShapeLogic), whose
  /// repairs are cleanups alone, at least one; read by open or openBytes
  /// and standing for that file (not openedAsCopy, nor reopened as a rescue
  /// copy: markUnsaved, adoptChangeBase). A loss or a conversion, a
  /// BurrTools file and a newer one are never saved on open. False once
  /// the document is saved.
  [[nodiscard]] bool saveOnOpen() const { return saveOnOpen_; }
  /// The document does not stand for the file it was read from (a rescue
  /// copy or a backup opened as the file it is of, or as none; document.open
  /// with `as`, document.openBytes without a path): it is never saved as it
  /// opens (saveOnOpen). Called at once after the open.
  void openedAsCopy() { saveOnOpen_ = false; }
  /// The document stands for no file (document.open with `as` null,
  /// document.openBytes without a path: an example, a file dropped in, a
  /// copy): openedAsCopy, and what opening dropped or converted
  /// (openedChanges) neither leaves it unsaved nor is listed, since its save
  /// writes over no file; the puzzle as it opened is its saved state.
  /// Called at once after the open (after adoptChangeBase or markUnsaved,
  /// for a rescue copy of an untitled document, which stays unsaved and
  /// keeps its base).
  void openedUntitled();
  /// What opening the file dropped or converted that no save has written
  /// yet (the file repairs plan, stage C): the open report's losses and
  /// conversions and a BurrTools origin (open_report.h: openedChanges), or
  /// those a rescue copy's base carried (adoptChangeBase). While there is
  /// one the document is dirty() and unsavedChanges() lists each
  /// (ChangeKind::Opened); no undo takes one away. Empty once saved, and
  /// for a document that stands for no file (openedUntitled).
  [[nodiscard]] const std::vector<OpenedChange>& openedChanges() const { return opened_; }
  /// The question the first save over the document's file still asks
  /// (FirstSave): set as a BurrTools or a newer version's file opens
  /// (open_report.h: firstSaveOf), kept by convertGrid, markUnsaved and
  /// openedAsCopy (Restore), carried by a rescue copy's base
  /// (adoptChangeBase) or given back by its record (setFirstSave); None
  /// once a save wrote, and for a document that stands for no file
  /// (openedUntitled).
  [[nodiscard]] FirstSave firstSave() const { return firstSave_; }
  /// Gives back the first save's question of a rescue copy whose record
  /// carried it without a base (the engine's document.open `firstSave`).
  void setFirstSave(FirstSave question) { firstSave_ = question; }
  /// The `version` this document's files get (DocumentSettings::fileVersion).
  [[nodiscard]] std::string_view fileVersion() const;

  Document(Document&&) noexcept;
  /// Not assignable: the solves of the document assigned over would
  /// outlive its puzzle.
  Document& operator=(Document&&) = delete;
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  /// Pauses the solves and waits for them.
  ~Document();

  /// Opens a paused solve exported as a .slsolve file (cb_ImportPaused): a
  /// new, untitled document (dirty: it has no file yet) and the paused
  /// problem, which solveResume() carries on. A stacking solve's saved
  /// search goes into its folder in `stackingWorkDir` (where the solves'
  /// SolveOptions::stacking.workDir look), replacing what was there; a
  /// stacking file whose search has no place there is refused.
  static Result<std::pair<Document, Id>> importPaused(const std::filesystem::path& path,
                                                      DocumentSettings settings = {},
                                                      const std::string& stackingWorkDir = {});

  /// A puzzle from another program's file (cb_Load_Ps3d, cb_Load_Scad;
  /// shapelogic/io/imports.h): a new, untitled document with unsaved changes, so
  /// Save asks where to write the ShapeLogic file and never writes over
  /// the source. ParseError as the format's reader says (the original's
  /// "Could not load puzzle, sorry!"), IoError when the file cannot be
  /// read; the file is read as it is, at most io::kMaxInflatedBytes.
  static Result<Document> importFile(ImportFormat format, const std::filesystem::path& path,
                                     DocumentSettings settings = {});
  /// The same from the file's bytes.
  static Result<Document> importBytes(ImportFormat format, std::string_view bytes,
                                      DocumentSettings settings = {});

  /// The puzzle on another grid (cb_Convert; shapelogic/model/grid_convert.h): a
  /// new document with unsaved changes, the shapes converted, the problems'
  /// definitions copied without their solutions. The original replaced its
  /// puzzle so, its undo history gone and its file name kept (the caller
  /// keeps the path). Unsupported for a grid this puzzle does not convert
  /// to; refused while solving (the original replaced the puzzle under its
  /// solver thread).
  [[nodiscard]] Result<Document> convertGrid(GridKind target) const;

  /// The Puzzlecad OpenSCAD file of a problem's pieces (cb_Export_Scad;
  /// io::writePuzzlecad): `problem`'s distinct shapes but its result (when
  /// it has none, every other shape), or every shape when no problem is
  /// given, with the copies and trays `options` asks for; `sourceName`,
  /// the puzzle's file (or the export's when it has none), is named in its
  /// header. InvalidArgument with the original's words for a puzzle not on
  /// the cube or sliding grid, without shapes, or without a cell to write,
  /// for a tray off the sliding grid, and for copies of more than
  /// io::kMaxPuzzlecadCopies pieces. Allowed while the problem is being
  /// solved (read through readProblem: a solve keeps its problem's parts).
  [[nodiscard]] Result<std::string> exportPuzzlecad(std::optional<Id> problem,
                                                    std::string_view sourceName,
                                                    const io::PuzzlecadOptions& options = {}) const;

  /// Saves (gzip, as the original); the document is clean afterwards, but
  /// while a solve runs. Allowed while solves run, none of them paused or
  /// stopped: each problem whose solve runs is written as its session's
  /// save copy has it (SolveSession::saveCopy: the solve as of its last
  /// finished move or save point, or the problem as before Solve), never
  /// read from the problem the run writes; the base of the list of changes
  /// is of what was written, and the document stays unsaved while a run is
  /// active (the file is behind it at once). A sliding search written so is
  /// asked to save itself at the end of its move (SolveSession::saveSoon).
  /// Answers how each such problem was written. Refused while an analysis,
  /// a fit of the tray's placements or a try of the other tilts runs.
  Result<SaveReport> save(const std::filesystem::path& path);
  /// The file's bytes (plain XML), without marking the document clean: as
  /// save would write them, and refused as it is.
  Result<std::string> saveBytes() const;
  /// The same with how each problem whose solve runs was written and, with
  /// `withBase`, the base a rescue copy of these bytes carries, of the same
  /// copies (document.saveRescue: changeBaseText() read beside a run would
  /// not be of the bytes).
  [[nodiscard]] Result<WrittenBytes> writeBytes(bool withBase = false) const;
  /// Marks the document as holding changes no file has (a rescue copy
  /// reopened after the engine died): dirty until it is saved. The file's
  /// games are not known then, so every live game counts as unsaved, and
  /// neither is the saved state: unsavedChanges() answers the one entry that
  /// says so (ChangeOrigin::RescuedUnknown), and what opening this copy
  /// dropped or converted (openedChanges), which is kept.
  void markUnsaved();
  /// The base of the saved state as a rescue copy of the document carries
  /// it (unsaved_changes.h changeBaseText), keyed by the parts' places in
  /// the copy saveBytes() writes now, with the file's games, the edit
  /// counts and what the saved state is: so the document reopened from the
  /// copy lists what this one lists (adoptChangeBase). Empty when the saved
  /// state is not known (markUnsaved) or past kMaxChangeBaseBytes. Of the
  /// problems themselves: with a solve running, writeBytes(true) gives the
  /// base of the bytes it writes.
  [[nodiscard]] std::string changeBaseText() const;
  /// Marks the document reopened from a rescue copy (markUnsaved) and takes
  /// on the base the copy carried (changeBaseText of the document that
  /// wrote it): the list is what it was there, its file's games known
  /// again. A saved state a file holds is ChangeOrigin::Rescued; a new
  /// puzzle, an import or a conversion stays what it was. Answers whether
  /// the base was taken: one of another version, cut short or of another
  /// copy is not, and the changes stay not known (RescuedUnknown). What
  /// opening the file dropped or converted comes with the base
  /// (openedChanges: the carried ones, then this copy's own). Called at once
  /// after the open, before any solve.
  bool adoptChangeBase(std::string_view text);
  /// What opening the file changed and said (the original's load
  /// message), to tell the user. Empty mostly.
  [[nodiscard]] const std::string& openNotice() const { return openNotice_; }

  // ---- reading ----------------------------------------------------------------

  /// The puzzle. A problem being solved is written by its solve: read it
  /// through readProblem() while a run is active.
  [[nodiscard]] const Puzzle& puzzle() const { return *puzzle_; }
  /// Incremented by every change.
  [[nodiscard]] std::uint64_t revision() const { return revision_; }
  /// Changed since it was opened or saved (undoing back to there is clean;
  /// solving makes it dirty until saved, and a save while a solve runs
  /// leaves it so), or opened with something dropped or converted that no
  /// save has written yet (openedChanges: no undo makes that clean).
  [[nodiscard]] bool dirty() const;
  /// What the last successful command changed.
  [[nodiscard]] const ChangeSet& lastChange() const { return lastChange_; }
  /// How the document differs from its saved state (unsaved_changes.h): the
  /// file as opened or last saved, or what the document began as (a new
  /// puzzle, an import, a conversion; the list's origin says which). Worked
  /// out when asked, by comparing the document with the digest it took of
  /// that state (the base), the live games with the file's; undone edits
  /// list nothing. Allowed while solving: a problem being solved is read
  /// under its solve's lock, its new solutions counted by their ids, and
  /// told as running. A paused sliding or stacking search is told with what
  /// it has saved in the query's folders and whether the saved file carries
  /// it on (ChangeKind::Search), and so is a search saved under a name the
  /// problem had that nothing in the document finds any more (the saved
  /// file's, which Save would leave behind; one of a solve since undone);
  /// the folders are read, never written. The
  /// answer is kept until the document, a problem's solutions or a game
  /// changes, but never one worked out while a solve ran or that tells a
  /// search: the folders change without the document.
  [[nodiscard]] UnsavedChanges unsavedChanges(const ChangeQuery& query = {}) const;

  [[nodiscard]] const DocumentSettings& settings() const { return settings_; }
  /// Changes the settings; a smaller undo depth drops the oldest steps.
  void setSettings(const DocumentSettings& settings);

  // ---- ids --------------------------------------------------------------------

  /// The ids in list order.
  [[nodiscard]] const std::vector<Id>& shapeIds() const { return ids_.shapes; }
  [[nodiscard]] const std::vector<Id>& colorIds() const { return ids_.colors; }
  [[nodiscard]] const std::vector<Id>& problemIds() const { return ids_.problems; }
  /// A stacking puzzle's rod sets (empty on other grids).
  [[nodiscard]] const std::vector<Id>& rodSetIds() const { return ids_.rodSets; }
  /// The place of an id in its list (colors: 0 is color number 1);
  /// NotFound for an unknown id.
  [[nodiscard]] Result<unsigned int> shapeIndex(Id id) const;
  [[nodiscard]] Result<unsigned int> colorIndex(Id id) const;
  [[nodiscard]] Result<unsigned int> problemIndex(Id id) const;
  [[nodiscard]] Result<unsigned int> rodSetIndex(Id id) const;
  /// The place of a solution in its problem's list.
  [[nodiscard]] Result<unsigned int> solutionIndex(Id problem, Id solution) const;
  /// The labels the front end shows: "S1", "C1", "P1" by place.
  [[nodiscard]] static std::string shapeLabel(unsigned int index);
  /// The label of a shape of this puzzle: shapeLabel, but on a sliding
  /// puzzle "B1, B2, ..." for the boards (start/goal shapes) and "S1,
  /// S2, ..." for the pieces, each by place among its kind
  /// (sliding::shapeLabel).
  [[nodiscard]] std::string shapeLabelOf(unsigned int index) const;
  [[nodiscard]] static std::string colorLabel(unsigned int index);
  [[nodiscard]] static std::string problemLabel(unsigned int index);
  /// "R1": a rod set's label (the original's rod-set list).
  [[nodiscard]] static std::string rodSetLabel(unsigned int index);

  // ---- history ----------------------------------------------------------------

  Result<void> undo();
  Result<void> redo();
  [[nodiscard]] bool canUndo() const;
  [[nodiscard]] bool canRedo() const;
  [[nodiscard]] HistoryInfo history() const;
  /// About the bytes the undo steps hold together: what
  /// DocumentSettings::undoBytes bounds.
  [[nodiscard]] std::uint64_t undoBytesHeld() const;
  /// Groups the following commands into one undo step (edit.begin), for
  /// a drag over many cells; groups do not nest.
  Result<void> beginGroup(std::string label);
  /// Ends the group (edit.end); an empty group leaves no step.
  Result<void> endGroup();

  // ---- notes ------------------------------------------------------------------

  /// The puzzle's comment (document.setNotes).
  Result<void> setNotes(const std::string& text);

  // ---- games played by hand -----------------------------------------------------

  // The Play tab's games (decision 0039, amended): the page keeps the game
  // as it is played and hands the whole of it to the document after its
  // changes (document.setPlayState). The document keeps the latest copy
  // beside the problems, never in an undo step and never in a ChangeSet,
  // and writes it into every file it writes (save, saveBytes, so the
  // rescue copy). A game is no edit: no step, no revision, dirty() as it
  // was; playUnsaved() says whether the games differ from the file's. The
  // one exception is a merge (applyMerge): the games it sets are part of
  // its step, so that undoing the merge gives back the games it replaced.

  /// A problem's live game (document.playStates): `saved` when it is the
  /// game the file has (by text and count of moves; the move shown aside).
  struct PlayState {
    Id problem = 0;
    PlayGame game;
    bool saved = false;
  };
  /// The live games of the problems, in list order; problems without one
  /// are left out. Allowed while solving.
  [[nodiscard]] std::vector<PlayState> playStates() const;
  /// Sets a problem's live game, or none (std::nullopt), and answers
  /// whether it changed (its text, counts or move shown). The text's
  /// CR LF and lone CR are kept as LF, as a file read back gives them, so
  /// the game saved and read again is the same game. No edit: no undo
  /// step, no revision, dirty() unchanged; allowed while solving (no
  /// Problem is written). NotFound for a problem the document does not
  /// have; InvalidArgument for an empty text, one with control characters
  /// other than tab and line breaks (the file is XML 1.0), one longer than
  /// Problem::kMaxPlayStateBytes, counts above Problem::kMaxPlayMoves,
  /// `at` above `moves`, or one count known and the other not. Nothing is
  /// set when it fails.
  Result<bool> setPlayState(Id problem, std::optional<PlayGame> game);
  /// A live game differs from the file's (its text or count of moves, a
  /// count the file does not know matching any: FileGame::holds; a game
  /// added or set aside) for a problem the document has; every live game
  /// when the file's are not known (markUnsaved).
  [[nodiscard]] bool playUnsaved() const;

  // ---- shapes -----------------------------------------------------------------

  /// Adds an empty shape (shape.create): of the given size in cells, or of
  /// the grid's default size. On a stacking puzzle a disc of size 1
  /// (cb_NewShape), and no size may be given.
  Result<Id> createShape(std::optional<std::array<unsigned int, 3>> size = std::nullopt);
  /// Adds a copy of a shape at the end (shape.duplicate).
  Result<Id> duplicateShape(Id shape);
  /// Removes a shape; the problems drop it (shape.delete).
  Result<void> deleteShape(Id shape);
  /// Moves a shape to place `toIndex`; labels renumber (shape.move).
  Result<void> moveShape(Id shape, unsigned int toIndex);
  Result<void> renameShape(Id shape, std::string name);
  /// The weight (heavier shapes stay in place when taken apart).
  Result<void> setShapeWeight(Id shape, int weight);
  /// The shape's own color, 0xRRGGBB, or none for the default one.
  Result<void> setShapeColor(Id shape, std::optional<std::uint32_t> rgb);
  /// A picture for a shape (shape.setImage, decision 0038): new image bytes
  /// (PNG or JPEG) or the id of one the puzzle has, how it was fitted, and
  /// the part of it shown, in pixels.
  struct ImageChoice {
    std::optional<std::string> bytes;
    std::optional<unsigned int> id;
    ImageFit fit = ImageFit::Crop;
    std::array<int, 4> src{0, 0, 1, 1};
    /// The picture of the tray's border (decision 0046), not the shape's
    /// own: over the whole tray, for a board only.
    bool border = false;
  };
  /// Lays a picture over the shape's bounding box, upright, on a sliding
  /// puzzle (InvalidArgument elsewhere, for an empty shape, bytes that are
  /// not a picture, or a part outside it); with `choice.border`, over the
  /// tray of a board, shown on its border (InvalidArgument for a shape
  /// that is no board). Returns the picture's id.
  Result<unsigned int> setShapeImage(Id shape, const ImageChoice& choice);
  /// One picture of a stack for setShapeImages: its file (the bytes, or
  /// the id of one the puzzle has), its fit and the part shown, which may
  /// reach past the picture's edges but must overlap it.
  struct ImageLayer {
    std::optional<std::string> bytes;
    std::optional<unsigned int> id;
    ImageFit fit = ImageFit::Crop;
    std::array<int, 4> src{0, 0, 1, 1};
  };
  /// Lays a stack of pictures over the shape's bounding box (with
  /// `border`, over the board's tray), the bottom one first, in place of
  /// the ones it has (decision 0047): one undo step, none when nothing
  /// differs; an empty stack takes them off. InvalidArgument as for
  /// setShapeImage, and for more than kMaxShapeImages.
  Result<void> setShapeImages(Id shape, const std::vector<ImageLayer>& layers,
                              bool border = false);
  /// Takes the shape's picture off, or with `border` its border's
  /// (nothing when it has none).
  Result<void> clearShapeImage(Id shape, bool border = false);
  /// What setTrayBorder changes: each field that is given.
  struct BorderChange {
    std::optional<bool> enabled;
    std::optional<BorderCorners> corners;
    std::optional<BorderMaterial> material;
    /// 0 for thin, else the rim's width in voxels (up to kMaxBorderThickness).
    std::optional<unsigned int> thickness;
    /// The border's own color, 0xRRGGBB; an empty inner value takes it off.
    std::optional<std::optional<std::uint32_t>> color;
    /// Where the title is written on the rim.
    std::optional<BorderTitlePlace> titlePlace;
    /// The title's text (up to kMaxBorderTitle bytes).
    std::optional<std::string> title;
  };
  /// Changes the border of a sliding puzzle's board (decision 0046): one
  /// undo step, none when nothing differs. InvalidArgument for a shape
  /// that is no sliding puzzle's board, a color over 0xFFFFFF, a
  /// thickness over kMaxBorderThickness or a title over kMaxBorderTitle.
  Result<void> setTrayBorder(Id shape, const BorderChange& change);
  /// Applies a cell tool to cells (shape.setCells); `color` is a color
  /// id, or 0 for none. Returns the number of cells changed (0 changes
  /// leave no undo step).
  Result<unsigned int> editCells(Id shape, CellTool tool, Id color, std::uint8_t symmetry,
                                 const std::vector<CellEdit>& cells);
  /// The same for every cell of a box (shape.selectionFill / selectionClear).
  Result<unsigned int> editBox(Id shape, CellTool tool, Id color, std::uint8_t symmetry,
                               const CellBox& box);
  /// Sets the size in the editor's units (sizeUnit(); shape.resize): with
  /// `toAll` the other shapes grow by as much as this one (never shrink).
  Result<void> resizeShape(Id shape, unsigned int x, unsigned int y, unsigned int z, bool toAll);
  /// A button of the tool tabs (shape.transform, prune, center, minimize,
  /// scale, fillHoles, surface); with `toAll` and a task that allows it,
  /// on every shape. Returns what it did to this shape.
  Result<TaskOutcome> shapeTask(Id shape, ShapeTask task, bool toAll = false);
  /// The drawing mesh of a shape as `shapeTask` would leave it, on a copy:
  /// nothing changes (shape.taskPreview). The same refusals as `shapeTask`
  /// (a nudge out of the grid is InvalidArgument), but allowed while solving.
  [[nodiscard]] Result<mesh::DrawMesh> shapeTaskPreview(Id shape, ShapeTask task) const;

  // ---- colors ----------------------------------------------------------------

  /// Adds a constraint color; every problem allows it on itself.
  Result<Id> addColor(Rgb rgb);
  Result<void> editColor(Id color, Rgb rgb);
  /// Removes a color: its cells become neutral, the colors above move
  /// down, the problems with shapes using it lose their solutions.
  Result<void> deleteColor(Id color);

  // ---- problems ---------------------------------------------------------------

  /// Adds a problem; it allows each color on itself. Allowed while
  /// solving: the sessions go on.
  Result<Id> createProblem();
  /// Adds a copy of a problem's definition (no name, no solutions), of a
  /// problem being solved too. Allowed while solving: the sessions go on.
  Result<Id> duplicateProblem(Id problem);
  Result<void> deleteProblem(Id problem);
  Result<void> moveProblem(Id problem, unsigned int toIndex);
  Result<void> renameProblem(Id problem, const std::string& name);
  /// Makes a shape the result (it stops being a piece).
  Result<void> setResult(Id problem, Id shape);
  /// Leaves the problem without a result; its solutions go (not in the original).
  Result<void> clearResult(Id problem);
  /// The count range of a shape as pieces; max 0 removes it.
  Result<void> setPieceCount(Id problem, Id shape, unsigned int min, unsigned int max);
  /// One more (one fewer) of a shape: minimum and maximum both.
  Result<void> addPiece(Id problem, Id shape);
  Result<void> removePiece(Id problem, Id shape);
  /// One range for every piece (bulk range).
  Result<void> setRangeAll(Id problem, unsigned int min, unsigned int max);
  /// One more of every shape but the result.
  Result<void> addOneOfEach(Id problem);
  Result<void> removeAllPieces(Id problem);
  /// Moves a shape's part one place earlier (-1) or later (+1).
  Result<void> movePart(Id problem, Id shape, int delta);
  /// Puts `count` pieces of a shape in group `group` (0 removes; the
  /// groups editor).
  Result<void> setGroupCount(Id problem, Id shape, unsigned int group, unsigned int count);
  /// Puts all pieces of a shape in one group, or none (0).
  Result<void> setGroup(Id problem, Id shape, unsigned int group);
  /// Removes a group from every shape.
  Result<void> deleteGroup(Id problem, unsigned int group);
  /// Allows or forbids piece color on result color (color ids).
  Result<void> setColorRule(Id problem, Id pieceColor, Id resultColor, bool allowed);
  Result<void> setColorRules(Id problem, ColorPreset preset);
  /// In a sliding puzzle the result is the start/goal shape, a piece with
  /// starts or goals there keeps at least a copy for each
  /// (sliding::stampedCopies), bulk changes leave such pieces alone, and
  /// there are no groups: those commands are refused (InvalidArgument).
  /// Problems are made, copied and deleted as on other grids (the original
  /// grayed that out: its problems followed the start/goal shapes). Colors
  /// and their rules are the user's, as on every grid.
  ///
  /// Stores the Solver tab's settings with a problem (cb_SolverOptions:
  /// the original's names and values, saved in the file; the front end
  /// decides what they mean). Replaces them all; not while the problem is
  /// being solved.
  Result<void> setSolverOptions(Id problem, const std::map<std::string, std::string>& options);

  // ---- solutions --------------------------------------------------------------

  /// Removes saved solutions (solution.delete); `solution` names the one
  /// that One, Before and After are relative to, `swaps` how Swaps2 and
  /// Swaps3 take the list (their steps are named "Remove swaps of 2
  /// similar pieces" and "Remove swaps of 2 or 3 similar pieces"; the
  /// problem's counts stay). Nothing to remove: no step.
  Result<void> deleteSolutions(Id problem, SolutionsToDelete which, Id solution = 0,
                               const SwapsToDelete& swaps = {});
  /// Drops the disassembly of one solution, or of all.
  Result<void> deleteDisassemblies(Id problem, std::optional<Id> solution);
  /// Turns assemblies into new shapes (solution.toShapes); returns their ids.
  Result<std::vector<Id>> assembliesToShapes(Id problem, const AssemblyImport& options);

  // ---- merging another puzzle in (merge.h) ---------------------------------------

  /// Merges another puzzle into this one (decision record to come; the plan
  /// is docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md): `plan` is mergePlan()
  /// of this document and `other`, `choices` what to do with its items (an
  /// item left out keeps its default). `other` is only read. One undo step,
  /// "Merge “Bob.xmpuzzle”", or none when nothing changes (no revision
  /// then). The choices are resolved as mergePreview resolves them (what a
  /// taken item needs comes with it); B's parts are appended in B's order,
  /// each number of B that names a part mapped to A's, the solutions moved
  /// to A's hotspots where they differ; A's parts stay where they are, and
  /// one is replaced only by a TakeB. Before the step is kept, every part
  /// taken is keyed again in this document and compared with B's (shape
  /// content, problem definition, each solution's key): on any mismatch
  /// everything is put back and the merge refused (Internal).
  ///
  /// InvalidState while either document is solving, inside a group of
  /// edits, for a plan with a refusal, and for a plan made at another
  /// revision of either document ("make it again"). InvalidArgument for a
  /// choice the plan's item does not allow, for one that contradicts what a
  /// taken item needs (naming both), for a plan that is not of these two
  /// documents, for colors past Puzzle::kMaxColors, and on the sliding grid
  /// for choices that would leave a piece with a start or a goal past the
  /// 255th place in the list (the plan offers none). A refusal changes
  /// nothing.
  ///
  /// On the sliding grid a merge that adds or changes shapes or problems
  /// ends as every sliding edit does (syncSliding): the boards stand above
  /// the pieces, so a board added moves A's pieces down the list, their
  /// ids, starts and goals following. A piece replaced by one of other
  /// cells loses the starts and goals that are not the piece as B has it; a
  /// board replaced keeps those that still fit. A rod set replaced by one
  /// of other rules takes the counts of A's problems on it, as a shape
  /// replaced does. No saved search is moved or deleted: where a paused
  /// sliding or stacking problem no longer goes by the name its search was
  /// saved under, MergeOutcome::notes says so.
  ///
  /// lastChange() names the shapes and the problems changed or added (a
  /// problem whose game the merge set among them), or, where shapes moved
  /// in the list, names none (the lists themselves changed); MergeOutcome
  /// says what was added and replaced, and which solutions and games came
  /// in.
  Result<MergeOutcome> applyMerge(const Document& other, const MergePlan& plan,
                                  const MergeChoices& choices);

  // ---- sliding, tilted and stacking puzzles -------------------------------------
  //
  // Each kind's own commands are a class of their own, beside its .cpp
  // (cleanup item 21.6): SlidingEdits (sliding_edits.h: the start/goal
  // shapes and the starts and goals, decision 0014), TrayEdits
  // (tray_edits.h: a tilted tray and the trying of its placements, decision
  // 0045) and StackingEdits (stacking_edits.h: the rod sets, the disc sizes
  // and the stacks, decision 0015). They are the Document's friends; a
  // command added to one compiles its callers alone. What the commands here
  // do on each kind stays here:
  // - a sliding puzzle's problems on a board keep its stamped pieces as
  //   parts (syncSlidingParts) whatever changes them: deleting, moving,
  //   duplicating and editing shapes, as well as SlidingEdits;
  // - on a stacking puzzle, what the original GUI hid is refused
  //   (InvalidArgument): the cell editor and the tool tabs (editCells,
  //   editBox, resizeShape, shapeTask, a shape of a given size), and the
  //   Problems tab's brick commands, whose buttons did the stacking ones
  //   there (setResult, the piece counts and ranges, movePart, the
  //   groups); shape.create makes a disc of size 1 (cb_NewShape).

  // ---- tilted trays (decision 0045; their commands are TrayEdits') -------------
  //
  // A Tilted Square puzzle is a cube-grid puzzle with a tray
  // (Puzzle::tray()). Shape 0 is its board: the tray's whole cells, as
  // variable cells (the pieces must fit the board, not fill it), made from
  // the tray and never edited. Every shape has the board's size, one layer,
  // and a piece's cells lie on whole cells. So on such a puzzle: the board
  // is not deleted, copied, moved, edited or used as a piece; no shape is
  // resized; a problem's result is the board; and a shape task that would
  // leave a piece off the whole cells is refused (InvalidArgument each).

  /// True when the puzzle has a tilted tray.
  [[nodiscard]] bool tilted() const { return puzzle_->tray().has_value(); }
  /// True when every cell of shape `index` lies on a whole cell of the
  /// board (always so off a tilted puzzle, and for the board).
  [[nodiscard]] bool fitsTray(unsigned int index) const;
  /// The board the tray gives (tilted() only), worked out once a tray.
  [[nodiscard]] const tilted::Layout& trayLayout() const;
  /// Every board the tray can give that is worth trying
  /// (tilted::placements(), tilted() only), worked out once a tray: the best
  /// placement's first, `inUse` the board the tray lies at.
  [[nodiscard]] const tilted::Placements& trayPlacements() const;
  /// Where the other tilts of the tray stand for a problem (decision 0056):
  /// one entry for each tilt of otherTiltsOf() the tray, in that order. A
  /// tilt whose result the problem holds is Finished or Stopped, with its
  /// counts; one the try under way (TrayEdits::tiltsStart, or the one a
  /// finished solve starts) is on or has not taken in yet is Running; any
  /// other is Waiting. `read` is the problem as readProblem() gives it.
  /// Empty off a tilted puzzle.
  [[nodiscard]] std::vector<TiltProgress> otherTilts(Id problem, const Problem& read) const;

  // ---- queries ----------------------------------------------------------------

  [[nodiscard]] Result<FitStats> fit(Id problem) const;
  [[nodiscard]] std::vector<ShapeInfo> shapeTable() const;
  /// One row of the table (shape.info), the other shapes' rows not worked out.
  [[nodiscard]] Result<ShapeInfo> shapeInfo(Id shape) const;
  /// The drawing mesh of a shape (shape.mesh), in its own orientation or
  /// turned by one of the grid's transformations (a Placement's number;
  /// InvalidArgument beyond the grid's table).
  [[nodiscard]] Result<mesh::DrawMesh> shapeMesh(
      Id shape, mesh::MeshStyle style, std::optional<unsigned int> transformation = {}) const;

  // ---- solving ----------------------------------------------------------------

  /// Solves a problem from the start (solve.start). A stacking problem is
  /// refused (InvalidState, here and in solveResume) while another
  /// problem's run is active on the same saved-search folder
  /// (sharedSearchActive). Solves of different problems run side by side,
  /// on every grid. A run that starts (this one, solvePrepare's,
  /// solveResume's) records an undo step, "Solve P1", that holds the
  /// problem as it was: undo takes the run's results out, redo brings
  /// them back (decision 0011, amended; openRunStep says when a run
  /// records none). A launch that is refused records nothing.
  Result<void> solveStart(Id problem, const SolveOptions& options);
  /// Prepares the search and pauses (solve.prepare).
  Result<void> solvePrepare(Id problem, const SolveOptions& options);
  /// Carries a solve on (solve.continue), with these options. Refused
  /// (InvalidArgument) when they name another search than the one a
  /// sliding solve paused in memory has saved
  /// (SolveSession::resumeRefusal), and, for a solve with none paused in
  /// memory (one a file left solving), when they name no saved search of
  /// it while another is found under other options (sliding::foundSaved,
  /// slideFound): it would search from the first move, and throw the saved
  /// search away once through.
  Result<void> solveResume(Id problem, const SolveOptions& options);
  /// The options of the last run of a problem's solve paused in memory:
  /// what solve.continue without options carries it on with. None when
  /// the problem has no solve paused in memory (never run here, running,
  /// finished, or paused only in the file).
  [[nodiscard]] std::optional<SolveOptions> pausedOptions(Id problem) const;
  /// Asks the run to pause; does not wait. With `dropMove`, a sliding
  /// run's pause keeps nothing of the move under way, also where the run
  /// is already stopping (SolveSession::dropMove).
  Result<void> solvePause(Id problem, bool dropMove = false);
  /// Asks the run to pause at a save point (autosave).
  Result<void> solvePauseAtSavePoint(Id problem);
  /// Asks a sliding run to pause at the end of the level its search is
  /// making, or takes that back (solve.pauseAtLevelEnd;
  /// SolveSession::pauseAtLevelEnd, whose refusals it passes on).
  /// InvalidState when the problem has no run in memory.
  Result<void> solvePauseAtLevelEnd(Id problem, bool on);
  /// Stops a solve under way (active or paused in memory) and throws it
  /// away: the results, the paused state and the saved position; waits
  /// for the run to end. Refused (InvalidState) when the problem has no
  /// such solve: a finished solve's solutions go through
  /// deleteSolutions(All), which can be undone. A paused solve with no run
  /// in memory is a solve under way too (the GUI's Abort was offered for
  /// it): a problem a file left solving, and a stacking problem whose
  /// search is saved in `stackingWorkDir`; its results, its saved position
  /// and its saved search go (cb_BtnAbort); refused (InvalidState) while
  /// another problem's run is active on the same folder
  /// (sharedSearchActive).
  Result<void> solveAbort(Id problem, const std::string& stackingWorkDir = {});
  /// Throws away the results of a problem whose solve is over (finished,
  /// stopped at a limit, failed, or left by a change: the GUI's Reset):
  /// its solutions, counts and state, as one undo step; nothing when it
  /// has none. Refused (InvalidState) while a solve is under way, paused
  /// included (solveAbort's), or the solutions are being taken apart.
  Result<void> solveReset(Id problem, const std::string& stackingWorkDir = {});
  /// Waits for the run of a problem to end.
  Result<void> solveWait(Id problem);
  /// The state of a problem's solve (Idle when it has none).
  [[nodiscard]] SolveState solveState(Id problem) const;
  [[nodiscard]] Result<SolveProgress> solveProgress(Id problem) const;
  [[nodiscard]] Result<SolveStats> solveStats(Id problem) const;
  [[nodiscard]] std::optional<SolveFailure> solveFailure(Id problem) const;
  /// Asks a problem's run for a picture of where its search is, and takes
  /// the newest that has come (SolveSession::requestSample, takeSample):
  /// a live preview. Nothing when the problem has no solve.
  void requestSolveSample(Id problem);
  [[nodiscard]] std::optional<SearchSnapshot> takeSolveSample(Id problem);
  /// The lines the problem's solve has for the application's log since the
  /// last call (SolveSession::takeLog); none without a solve.
  [[nodiscard]] std::vector<LogLine> takeSolveLog(Id problem);
  /// What a sliding or stacking solve's last run said (SolveSession::note:
  /// once through, or a stacking search that paused and saved itself);
  /// empty otherwise.
  [[nodiscard]] std::string solveNote(Id problem) const;
  /// Why a sliding or stacking solve's last run paused before its search
  /// began: the search's folder could not be written
  /// (SolveSession::folderFailure); empty otherwise.
  [[nodiscard]] std::optional<FolderFailure> solveFolderFailure(Id problem) const;
  /// Why the problem's last sliding run paused before a level that would
  /// not fit the disk (SolveSession::slideDiskStop); empty otherwise.
  [[nodiscard]] std::optional<sliding::SlideDiskStop> solveSlideDiskStop(Id problem) const;
  /// Whether solveAbort now would keep the paused search that keeps every
  /// level which the problem's sliding run carries on in Efficiency mode
  /// (SolveSession::slideAbortKeepsPaused); false without such a run.
  [[nodiscard]] bool solveAbortKeepsPaused(Id problem) const;
  /// Whether any run, analysis, fit of the tray's placements or try of its
  /// other tilts is active (the guards of decision 0011 hold for all four).
  [[nodiscard]] bool solving() const;

  /// Writes a paused solve of a problem as a .slsolve file
  /// (cb_ExportPaused): refused unless the problem holds a solve that can
  /// be carried on (Solving, no run active; a stacking problem: a saved
  /// search in the work folder) and while anything runs.
  Result<void> exportPaused(Id problem, const std::filesystem::path& path,
                            const PausedExport& options = {}) const;

  // the saved searches of sliding and stacking problems

  /// The saved search of a stacking problem in `workDir`, which Continue
  /// carries on and Solve would throw away; none while the problem's run
  /// is active (the GUI asked only when nothing ran) or another problem's
  /// run is on the same folder (sharedSearchActive), and none on other
  /// grids.
  [[nodiscard]] Result<std::optional<SavedSearchInfo>> savedSearch(
      Id problem, const std::string& workDir) const;
  /// The folders that hold this problem's saved searches (solve.searchFolders):
  /// on the sliding grid one in slideDir for each start whose search was
  /// saved, on the stacking grid its search's folder in panexDir when it is
  /// there; none on the other grids. What the app's cache manager names
  /// after the puzzle. While the problem's run holds its search folders,
  /// the run's folders too (searchFolderUse's folders).
  [[nodiscard]] Result<std::vector<std::string>> searchFolders(Id problem,
                                                               const std::string& slideDir,
                                                               const std::string& panexDir) const;
  /// searchFolders with what each is (SearchFolderUse), sorted by folder:
  /// while a run that holds the problem's search folders is active (its
  /// own, or another problem's of the same saved searches: a copy), also
  /// the folders that run told it uses (SolveSession::foldersInUse), made
  /// yet or not, and every folder named is in use. The answer changes as
  /// the run goes on: a sliding run's folder for a start is named once
  /// the search of that start begins, a switch's once it begins.
  [[nodiscard]] Result<std::vector<SearchFolderUse>> searchFolderUse(
      Id problem, const std::string& slideDir, const std::string& panexDir) const;

  /// Whether Continue would carry a sliding problem's paused search on from
  /// the start alone where Solve would search from both ends
  /// (sliding::pendingFromStartAlone, sliding.resumeAdvice): a search saved
  /// by a version before the two ends. `options` are the solve's. False
  /// while the problem's run is active, and on the other grids.
  [[nodiscard]] Result<bool> slideFromStartAlone(Id problem,
                                                 const sliding::SlidingOptions& options) const;

  /// Which mode a sliding problem's paused search was saved in, for
  /// Continue with Efficiency mode (sliding::pendingSavedAs,
  /// sliding.resumeAdvice). `options` are the solve's. None while the
  /// problem's run is active, and on the other grids.
  [[nodiscard]] Result<sliding::SlideSavedAs> slideSavedAs(
      Id problem, const sliding::SlidingOptions& options) const;

  /// Whether a start of a sliding problem's paused solve has a search saved
  /// that keeps every level, under the name these options give it keeping
  /// every level (sliding::fullOptionsOf: newestOnly and Efficiency mode
  /// off; with relaxedPuzzle, as it is or off) (sliding::pendingSavedNamed,
  /// sliding.resumeAdvice's fullSaved): what Continue with those options
  /// carries on, beside whatever else is saved. False while the problem's
  /// run is active, and on the other grids.
  [[nodiscard]] Result<bool> slideFullSaved(Id problem,
                                            const sliding::SlidingOptions& options) const;

  /// The saved search of a sliding problem's paused solve that these
  /// options do not name (sliding::foundSaved, sliding.resumeAdvice's
  /// found): of a solve paused in memory its last run's options tried
  /// first, then the nearest the Solver's boxes make. None while the
  /// problem's run is active, and on the other grids.
  [[nodiscard]] Result<std::optional<sliding::SlideFound>> slideFound(
      Id problem, const sliding::SlidingOptions& options) const;

  /// What Continue with a switch to newest moves only (these options' own,
  /// else Efficiency mode's: sliding::windowOptionsOf; and windowFromSaved)
  /// would make of a sliding problem's paused search that keeps every level
  /// (sliding::pendingCarryPlan, sliding.resumeAdvice), nothing written.
  /// `options` are the solve's. Nothing (SlideCarryOn::None) while the
  /// problem's run is active, and on the other grids.
  [[nodiscard]] Result<sliding::SlideCarryPlan> slideCarryPlan(
      Id problem, const sliding::SlidingOptions& options) const;

  /// The half-built move of the sliding problem's paused search that
  /// Continue with `options` (the solve's) carries on (sliding::
  /// pendingHalfBuilt), with the time spent on it and its room where the
  /// last run reckoned it (SlideHalfBuiltInfo). None while the problem's
  /// run is active, and on the other grids.
  [[nodiscard]] Result<std::optional<SlideHalfBuiltInfo>> slideHalfBuilt(
      Id problem, const sliding::SlidingOptions& options) const;

  /// Drops the half-built move of the saved search in `folder`, in
  /// slideDir (sliding::dropHalfBuilt, sliding.dropHalfBuilt): refused
  /// (InvalidState) while a solve of this document's of that search's
  /// problem is active, whether or not it holds the problem's lock (one
  /// that could not take it goes on without: SolveSession::lockSearches),
  /// as while a solve anywhere holds it; IoError where the lock cannot be
  /// taken. The document is left as it is: its problems' cut time
  /// (SlideCutTime) is read for kept work only beside a sidecar of that
  /// move, or by a run that took that work up, and neither is there once
  /// it is dropped.
  [[nodiscard]] Result<sliding::SlideDropped> slideDropHalfBuilt(const std::string& folder,
                                                                 const std::string& slideDir) const;

  /// Whether Continue would search a sliding problem all over again, as
  /// Solve would (sliding::pausedWithNothingSaved): paused with its starts
  /// waiting, none searched to its end, and no search of them saved in
  /// slideDir (the cache's saved search deleted, say). False while the
  /// problem's run is active, after a run that found its start's saved
  /// search unreadable (Continue tries it again), and on the other grids.
  [[nodiscard]] Result<bool> continueStartsOver(Id problem, const std::string& slideDir) const;

  // ---- analysing ----------------------------------------------------------------

  /// Takes saved assemblies apart afterwards (solution.analyse) on a thread
  /// of its own. Refused while the problem is being solved or analysed,
  /// for grids without a take-apart (sliding and stacking puzzles), for a
  /// problem without a result shape (InvalidArgument: a file may keep
  /// solutions without one), and when there is nothing to take apart.
  /// While it lasts the document is
  /// frozen as while solving (decision 0011); its results go in at poll()
  /// once it has ended. Returns the number of assemblies to take apart.
  /// With any, it records an undo step as a run does, "Take apart P1"
  /// (undo takes out the disassemblies it found), and the step is a
  /// revision of its own that names no change.
  Result<unsigned int> analyseStart(Id problem, const AnalyseOptions& options);
  /// Asks an analysis to stop; what it finished is kept. Does not wait.
  Result<void> analyseStop(Id problem);
  /// Where it stands: running; or, once poll() put its results in, how
  /// the last one ended (inactive, its counts kept until the next one
  /// starts); inactive with zeros when there was none.
  [[nodiscard]] Result<AnalyseProgress> analyseProgress(Id problem) const;
  /// An analysis of the problem exists: running, or ended and not yet put
  /// in by poll().
  [[nodiscard]] bool analysing(Id problem) const;

  /// Takes in what background work did: the results of the analyses that
  /// have ended go into their problems, each other tilt's result goes into
  /// its problem as the tilt ends (decision 0056), and the runs and the
  /// fits that ended since the last call are noted. Either gives a new
  /// revision, with lastChange() saying what (the undo step of a run or a
  /// take-apart was recorded as it started). A tilted problem whose run
  /// ended finished, and whose stored solver settings do not turn it off
  /// (storedOtherTilts), has its other tilts tried from here, with the
  /// run's options: the document stays frozen until that has ended too.
  /// Returns whether there was any. The owner calls it now and then (the
  /// engine every 50 ms while solving() and after each request).
  bool poll();

  /// Calls f(problem) while the problem's solve does not write it.
  template <class F>
  decltype(auto) readProblem(unsigned int index, F&& f) const {
    const Id id = ids_.problems[index];
    const auto it = sessions_.find(id);
    if (it != sessions_.end()) {
      return it->second->readProblem(std::forward<F>(f));
    }
    return std::forward<F>(f)(std::as_const(puzzle_->getProblem(index)));
  }

  // ---- the STL export ----------------------------------------------------------

  /// A shape's STL mesh for the values of its grid's parameters
  /// (mesh::stlMesh; the export dialog's preview and file). A mesh that
  /// fails one of the meshers' assertions is refused with the words the
  /// original's dialog used (InvalidArgument), as the dialog caught them.
  [[nodiscard]] Result<mesh::Polyhedron> stlMesh(Id shape, std::span<const double> values) const;
  /// The pieces of a solution's STL export (stlPieces), read while its
  /// solve does not move the solutions.
  [[nodiscard]] Result<std::vector<StlPiece>> stlPieces(Id problem, Id solution) const;

  // ---- playback and explorers -------------------------------------------------

  /// The playback of a saved solution (playback.open): its disassembly
  /// when it has one, else the assembled pose alone (stepCount() 0).
  [[nodiscard]] Result<PlaybackSampler> playback(Id problem, Id solution) const;
  /// The assembly explorer of a problem, copied but not built
  /// (AssemblyExplorer::copy, under the lock a solve of the problem writes
  /// with): the caller builds it, outside any lock (AssemblyExplorer::build,
  /// or an AssemblyExplorerBuild on a thread of its own).
  [[nodiscard]] Result<AssemblyExplorer> exploreAssembly(Id problem, SolverType solver,
                                                         const MatrixOptions& matrix) const;
  [[nodiscard]] Result<MovementExplorer> exploreMovements(Id problem, Id solution,
                                                          bool rotations) const;

 private:
  // each kind's commands (sliding_edits.h, tray_edits.h, stacking_edits.h)
  friend class SlidingEdits;
  friend class TrayEdits;
  friend class StackingEdits;
  // the tests' seam (tests/unit/app/document_test_access.h)
  friend struct DocumentTestAccess;

  struct Ids {
    std::vector<Id> shapes;
    std::vector<Id> colors;
    std::vector<Id> problems;
    std::vector<Id> rodSets;
  };
  /// What a snapshot saved: a shape, a problem, a color's value, the
  /// notes, or everything; a shape or a problem added at the end; a
  /// problem's game played by hand (a merge's alone).
  enum class SnapshotKind : std::uint8_t {
    Shape,
    Problem,
    Color,
    Notes,
    Whole,
    AppendedShape,
    AppendedProblem,
    Game
  };
  enum class LaunchMode : std::uint8_t { Start, Prepare, Resume };
  /// What a step stands for beside a command: a run of a solve, a
  /// take-apart of solutions, or a try of a tilted problem's other tilts
  /// started by hand (openRunStep).
  enum class RunKind : std::uint8_t { None, Solve, TakeApart, Tilts };
  struct Snapshot;
  struct Step;
  class StepGuard;
  struct RunStepGuard;
  /// What applyMerge does, step by step (merge_apply.cpp).
  class MergeApplier;

  /// The document of `puzzle`; `report` is what reading its file found
  /// (open, openBytes), which the construction's own repairs finish
  /// (openReport), or none for a puzzle no file was read for.
  Document(std::unique_ptr<Puzzle> puzzle, DocumentSettings settings, io::LoadReport report = {});
  void assignIds();
  /// The live games and the file's from what the reader gave each problem
  /// (Problem::getPlayState), at construction.
  void takeFilePlay();
  /// The file's games are the live games of the problems the document has
  /// (a save wrote them); a removed problem's live game stays live.
  void filePlayFromLive();
  /// Each problem's live game for the writers (io::PlayGames).
  [[nodiscard]] io::PlayGames liveGames() const;
  /// Whether a problem's live game is the file's (playUnsaved, playStates).
  [[nodiscard]] bool playSaved(Id problem) const;
  /// The live games as the list compares them (unsavedChanges): each one's
  /// text hashed as the file's games are.
  [[nodiscard]] std::map<Id, LiveGame> liveGameDigests() const;
  /// Takes the base anew: the document as it is now is its saved state
  /// (at construction and after a save), the edit counts back to none.
  void takeBase(ChangeOrigin origin);
  /// The same with the base already taken (save: of what it writes).
  void takeBase(ChangeOrigin origin, ChangeBase base);
  /// The problems a save writes from their sessions' save copies, by place
  /// (null: the problem itself, no run writing it), with how each was
  /// written. Taken one problem at a time on the owner's thread, which
  /// starts no run until the file is written.
  struct SaveCopies {
    std::vector<std::shared_ptr<const Problem>> problems;
    std::vector<SavedSolve> solving;
    /// A run was active: the shapes are read by runs (which copy them,
    /// histories and all), so nothing of them is written meanwhile.
    bool running = false;
    /// Whether problem `index` is written from a copy.
    [[nodiscard]] bool copied(unsigned int index) const { return problems[index] != nullptr; }
  };
  [[nodiscard]] SaveCopies takeSaveCopies() const;
  /// The problems as a save of `copies` writes them, for the digests: a
  /// copied one as its copy, the others through readProblem.
  [[nodiscard]] ProblemReader writtenReader(const SaveCopies& copies) const;
  /// After a file was written from `copies`: each sliding search written as
  /// it stands is asked to save itself at the end of its move
  /// (SolveSession::saveSoon), so that its folder is soon as far as the file.
  void askSaveSoon(const SaveCopies& copies) const;
  /// What a save during a run wrote that the parts themselves get once
  /// nothing reads or writes them any more: a problem whose run is over its
  /// game and history (savedWhileRunning_), and the shapes, once no run or
  /// job is active, theirs (shapeHistoriesHeld_), from savedHistory_.
  /// Called from poll() and save().
  void catchUpSaved();
  /// After a save, of each sliding problem whose run the file holds as of a
  /// move or which is paused: the search the file holds it in
  /// (FileRun::naming).
  void keepFileSearches();
  /// Refuses what may not run beside a background job (an analysis, a fit of
  /// the tray's placements, a try of the other tilts): a save.
  [[nodiscard]] Result<void> checkNoJobs() const;
  /// The histories (`was`) of the shapes and the problems, by place.
  struct SavedHistories {
    std::vector<std::vector<std::uint64_t>> shapes;
    std::vector<std::vector<std::uint64_t>> problems;
  };
  /// The parts' histories as they hold them now; with `copies`, none of the
  /// problems written from a save copy.
  [[nodiscard]] SavedHistories savedHistories(const SaveCopies* copies = nullptr) const;
  /// The histories a save that writes `written` gives the parts: each
  /// part's as last saved, with the base's digest of it put first where
  /// the part changed since (app::historyDigest). The problems' own are
  /// read through `read` (writtenReader).
  [[nodiscard]] SavedHistories historiesFor(const ChangeBase& written,
                                            const ProblemReader& read) const;
  /// Gives the parts those histories (no edit: no step, no revision); with
  /// `copies`, not the problems written from a save copy (a run writes
  /// them), nor the shapes while a run reads them (SaveCopies::running).
  void putHistories(const SavedHistories& histories, const SaveCopies* copies = nullptr);
  /// Gives each part the history the last save wrote of it (savedHistory_),
  /// after an undo or a redo put back a copy of it from before that save:
  /// so the part holds what the file holds, and a rescue copy writes it.
  void keepSavedHistories();
  /// The ids of the parts, by place, for the digests.
  [[nodiscard]] ChangeIds changeIds() const;
  /// The problems as the digests read them: through readProblem.
  [[nodiscard]] ProblemReader problemReader() const;
  /// Adds the solutions a merge's step brought to merged_ (its push and
  /// its redo); nothing for another step.
  void addMerged(const Step& step);
  /// Takes them out again (its undo).
  void takeMerged(const Step& step);
  Id newId() { return nextId_++; }

  // the guards of decision 0011
  [[nodiscard]] Result<void> checkNotSolving() const;
  [[nodiscard]] Result<void> checkProblemFree(unsigned int problem) const;
  /// A shape's place, for a command that edits shapes: checkNotSolving()'s
  /// refusal first, then NotFound for an unknown id.
  [[nodiscard]] Result<unsigned int> editableShape(Id shape) const;
  /// A problem's place, for a command that edits it: NotFound for an
  /// unknown id, then checkProblemFree()'s refusal.
  [[nodiscard]] Result<unsigned int> freeProblem(Id problem) const;
  /// deleteSolutions' Swaps2 and Swaps3 of the problem at `index`, free.
  Result<void> deleteSwaps(Id problem, unsigned int index, unsigned int limit,
                           const SwapsToDelete& swaps);
  /// A command that sets one field of a shape and nothing else (its
  /// weight, its own color), the one way such a command goes (cleanup item
  /// 19.2): editableShape(); `value(shape)` gives what the field is set
  /// to, or the command's refusal; nothing happens when `get(shape)` is
  /// that already; else one step named `label` that saves the shape, with
  /// `set(shape, value)` made and the shape named in the report.
  template <class Value, class Get, class Set>
  Result<void> editShapeField(Id shape, const char* label, Value value, Get get, Set set);
  /// The same for a field of a problem that is no part of what a solve
  /// reads or writes (its name, its stored solver options): freeProblem();
  /// the step keeps the problem without its solutions
  /// (touchProblemSettings), and the report names the problem.
  template <class Value, class Get, class Set>
  Result<void> editProblemField(Id problem, const char* label, Value value, Get get, Set set);
  void endSessions();
  void endSession(unsigned int problem);
  SolveSession& sessionFor(unsigned int problem, const SolveOptions& options);
  void prepareShapesForSolving();

  Result<void> solveLaunch(Id problem, const SolveOptions& options, LaunchMode mode);

  // recording a step
  [[nodiscard]] bool covered(SnapshotKind kind, unsigned int index) const;
  void touchShape(unsigned int index);
  void touchProblem(unsigned int index);
  /// touchProblem for a command that changes neither the problem's saved
  /// solutions nor its assemblies to take apart: the step keeps the problem
  /// without them, so it costs nothing where they are many (its name, its
  /// solver options, its groups, its rods and stacks). A later touchProblem
  /// of the same step (in a group of edits) adds them.
  void touchProblemSettings(unsigned int index);
  void touchColor(unsigned int index);
  /// The notes, with the puzzle's own XML this version does not read (a
  /// merge keeps or leaves it out).
  void touchNotes();
  void touchWhole();
  /// Before a shape is added at the end: undo takes it out again.
  void touchAppendedShape();
  /// Before a problem is added at the end: undo takes it out again. Saves
  /// nothing, so it may be called while a run writes another problem.
  void touchAppendedProblem();
  /// Before a merge sets the live game of problem `problem` (its id): the
  /// step keeps the game it had, or that it had none. The only way a game
  /// comes into a step (decision 0039's games are otherwise no edits).
  void touchGame(Id problem);
  void swapIn(Snapshot& s);
  /// Opens the undo step of a run or a take-apart of problem `problem`
  /// (decision 0011, amended 2026-11-24), "Solve P1" or "Take apart P1":
  /// it saves the problem as it is now, unless the step on top of the undo
  /// stack is that problem's of the same kind already (the state to go
  /// back to is the same). prepareShapesForSolving() adds the shapes whose
  /// hotspot it moves. Closed by closeRunStep.
  void openRunStep(unsigned int problem, RunKind kind);
  /// Ends the step openRunStep opened. Started: it goes on the undo stack
  /// when it saved anything, and nothing can be redone any more. Not
  /// started (the launch was refused): it is dropped.
  void closeRunStep(bool started);
  void pushStep(Step step);
  /// Drops the oldest undo steps past the depth and past the byte budget
  /// (never the newest), moving baseStamp_ up.
  void dropOldestSteps();
  /// The stamp of the state the document is in: the step on top of the
  /// undo stack, or baseStamp_ with none.
  [[nodiscard]] std::uint64_t currentStamp() const;
  /// A new revision whose change is `what` beside what lastChange_ holds
  /// already: a command's ChangeSet starts empty (StepGuard, or assigned
  /// by the command) and its helpers add to it before this does.
  void changed(std::uint32_t what);

  // the original's changeShape / changeProblem
  void shapeChanged(unsigned int shape);
  void problemChanged(unsigned int problem);
  /// A problem's results as an edit of a shape could throw them away: its
  /// saved solutions and an unfinished solve (DroppedResults' fields).
  [[nodiscard]] DroppedResults resultsOf(unsigned int problem) const;
  /// Adds to lastChange_.dropped what problem `problem` lost since
  /// `before` (resultsOf, taken before the edit), when it lost anything.
  void noteDropped(const DroppedResults& before, unsigned int problem);

  // sliding puzzles
  /// syncSlidingParts: saves the whole puzzle for undo and ends the
  /// sessions first (pieces' locks and parts change).
  void syncSliding();
  /// What boardsAbovePieces did.
  struct BoardsRaised {
    /// The boards that moved up.
    unsigned int boards = 0;
    /// The pieces that lost their marks past the 255th place (a mark is a
    /// byte).
    unsigned int marksLost = 0;
  };
  /// Moves the boards above the pieces, the marks and ids following.
  BoardsRaised boardsAbovePieces();
  /// The sliding part of changeShape, after shape `shape` was edited.
  void slidingShapeChanged(unsigned int shape);
  /// Before an edit of shape `shape`, made on `v` (the shape itself or the
  /// copy that will replace it): when it is a sliding puzzle's start/goal
  /// shape, what takes its problems' starts and goals along
  /// (sliding::beginBoardEdit); empty for any other shape. Read the tags
  /// (sliding::readBoardTags) once `v` is edited, before it is compared.
  [[nodiscard]] std::vector<sliding::BoardEdit> beginBoardEdit(unsigned int shape, Voxel& v) const;
  /// After the edited shape is the puzzle's: the problems on it get the
  /// starts and goals that are still whole, where their cells now are, and
  /// follow the board (syncSliding), with a notice of the pieces that lost
  /// one. Nothing for an empty `edit`.
  void finishBoardEdit(const std::vector<sliding::BoardEdit>& edit);
  /// After moveShape took piece `shape` past the 255th place and its marks
  /// off the start/goal shapes `trays` (sliding::noteShapeSwap): the
  /// problems follow, with a notice.
  void slidingMarksLost(Id shape, const std::vector<Id>& trays);
  /// A sliding piece with a start or goal on the problem's start/goal
  /// shape: it stays in the problem.
  [[nodiscard]] bool slidingRequired(unsigned int problem, unsigned int shape) const;

  // stacking puzzles
  /// What the original GUI hid on a stacking puzzle (InvalidArgument with
  /// `why`); nothing on other grids.
  [[nodiscard]] Result<void> refuseOnStacking(const char* why) const;

  // ---- tilted trays (document_tilted.cpp) ------------------------------------------
  /// InvalidArgument with `why` when the puzzle is tilted and `shape` is
  /// its board.
  [[nodiscard]] Result<void> refuseTiltedBoard(unsigned int shape, const char* why) const;
  /// A tilted puzzle's piece after shape task `task` made `after` of it:
  /// back on the board's grid on whole cells (a nudge where it took the
  /// piece, the other tools as near as can be to where it lay). An error
  /// when it cannot be.
  [[nodiscard]] Result<std::unique_ptr<Voxel>> onTrayAfterTask(unsigned int shape,
                                                               const Voxel& after,
                                                               ShapeTask task) const;
  /// After a file is read: makes the board and the shapes agree with the
  /// tray, and says so in the open report (io::RepairKind::TrayRefit).
  /// False, with nothing changed, when a shape cannot: the constructor then
  /// opens the puzzle without its tray (dropTray), after the base is taken.
  [[nodiscard]] bool adoptTray();
  /// Opens the puzzle without its tray, which a shape does not fit: the
  /// tray dropped, the open notice, io::RepairKind::TrayDropped.
  void dropTray();
  /// A puzzle for a job that solves a tilted problem board by board
  /// (PlacementFit, TiltFit): the tray, the colors, every shape in its
  /// place (so that the problem's shape numbers hold) and the problem's
  /// definition, as its problem 0.
  [[nodiscard]] std::unique_ptr<Puzzle> trayScratch(unsigned int problem) const;
  /// Starts the try of a tilted problem's other tilts (TrayEdits::tiltsStart
  /// and poll(), which have checked that it may start): the tilts the
  /// problem holds no finished result of, or all of them when it has every
  /// one; the results of the tilts tried again go. Returns how many tilts.
  unsigned int startTilts(unsigned int problem, const SolveOptions& options,
                          const TiltLimits& limits);
  /// cb_NewShape's stacking branch: a disc of size 1.
  Result<Id> addDisc();
  /// True while a run of another problem is active on the folder of
  /// `problem`'s saved search in `workDir` (that run writes the folder, and
  /// its end removes it). Since decision 0044 a problem's uid names its
  /// folder, so copies have their own. Two problems share one only when
  /// both were paused by a version before uids, have the same rules and
  /// stacks, and differ elsewhere (their stored Solver settings, which of
  /// two rod sets with the same rules): io/puzzle_file.cpp's giveUids
  /// leaves the first of each definition paused that way without a uid, so
  /// that it finds the search it saved. Every copy shared one so in the
  /// original, which never ran two solves at once.
  [[nodiscard]] bool sharedSearchActive(unsigned int problem, const std::string& workDir) const;
  /// sharedSearchActive's refusal (InvalidState), or nothing.
  [[nodiscard]] Result<void> checkSharedSearchFree(unsigned int problem,
                                                   const std::string& workDir) const;

  std::unique_ptr<Puzzle> puzzle_;
  Ids ids_;
  std::string openNotice_;
  /// trayLayout()'s answer and the tray it is for.
  mutable std::unique_ptr<std::pair<tilted::Tray, tilted::Layout>> trayLayout_;
  /// trayPlacements()'s answer and the tray it is for.
  mutable std::unique_ptr<std::pair<tilted::Tray, tilted::Placements>> trayPlacements_;
  Id nextId_ = 1;
  DocumentSettings settings_;

  std::vector<Step> undo_;
  std::vector<Step> redo_;
  /// The step being recorded: a group, or the command under way.
  std::unique_ptr<Step> open_;
  bool grouping_ = false;
  /// What the commands of the open group threw away (ChangeSet::dropped)
  /// and their notices, told by endGroup.
  std::vector<DroppedResults> groupDropped_;
  std::string groupNotice_;
  /// Every touch of a part by a command (saved or already covered).
  std::uint64_t touches_ = 0;
  std::uint64_t stamps_ = 0;
  /// The state with no step left to undo: 0, the file as opened, until the
  /// depth drops the oldest step, then the stamp of the last step dropped
  /// (cleanup item 4.4: an empty stack counted as the file as opened, so
  /// more edits than the depth, all undone, looked saved).
  std::uint64_t baseStamp_ = 0;
  /// The state when the document was clean (currentStamp then).
  std::uint64_t cleanStamp_ = 0;
  bool solveDirty_ = false;

  std::uint64_t revision_ = 0;
  ChangeSet lastChange_;

  /// The live games by problem id (setPlayState). A problem removed keeps
  /// its entry while its id is out of the document, left out of writes and
  /// of playUnsaved, so the undo that brings it back brings its game.
  std::map<Id, PlayGame> play_;
  /// The file's games by problem id (none: no game), from the reader and
  /// set from play_ by save; std::nullopt when not known (markUnsaved).
  std::optional<std::map<Id, FileGame>> playFile_ = std::map<Id, FileGame>{};
  /// How many calls of setPlayState changed a game: with the revision and
  /// the solutions' versions, what an answer of unsavedChanges() is kept by.
  std::uint64_t playSends_ = 0;

  /// The digest of the saved state the document is compared with
  /// (unsavedChanges); none when that state is not known (markUnsaved).
  /// Taken at construction and by save, of what it writes (a problem whose
  /// solve runs as its save copy has it).
  std::optional<ChangeBase> base_;
  /// Each shape's and problem's history (`was`) as the last save wrote it,
  /// by id: what the next save adds to, and what an undo or a redo gives
  /// back to a part it puts back from before that save
  /// (keepSavedHistories). A part the document has not saved yet has none
  /// here (its own is the file's). Entries of parts removed stay, so the
  /// undo that brings one back finds it.
  std::map<Id, std::vector<std::uint64_t>> savedHistory_;
  /// What the saved file holds of a problem's solve while it runs, where
  /// the file's problem does not say it (RunNow::file): what a save made
  /// while it ran wrote (from the session's SaveCopy), or BeforeSolve where
  /// a Solve began since the save. Kept until the next save or base, by
  /// problem id; none: as the file's problem says.
  struct FileRun {
    RunInFile file = RunInFile::AsFile;
    std::uint64_t move = 0;
    /// Of a sliding solve the save wrote as of a move, or paused: the
    /// options that name the search the file holds it in (the run's under
    /// way, or the last one's: runNamings_). A run carried on since as
    /// another search (the switch) leaves the file with one it takes up
    /// only until the search made from it deletes it (RunNow::fileSearch).
    /// None where not known.
    std::optional<sliding::SlideNaming> naming;
  };
  std::map<Id, FileRun> fileRuns_;
  /// The options that name the searches of each sliding problem's last run
  /// started here (sliding::slideNaming), by problem id: what a save
  /// records of the search it wrote the solve in (FileRun::naming), and
  /// what the list compares it with while a run goes on.
  std::map<Id, sliding::SlideNaming> runNamings_;
  /// Whether the search a save recorded (`run`) is the one the problem's
  /// run under way goes by, and else whether that run (its `progress`) has
  /// deleted it (RunNow::fileSearch). Where no save recorded one (the
  /// file's own solve), whether the run took it up as the relaxed
  /// puzzle's (SolveProgress::slideCarriedFrom), and whether it deleted it.
  [[nodiscard]] FileSearch fileSearchOf(Id problem, const FileRun& run,
                                        const SolveProgress& progress) const;
  /// The games a save during a run wrote for its problem, by problem id,
  /// which the problem itself is given once the run is over (catchUpSaved),
  /// with the history the save wrote: the document never writes a problem a
  /// run writes.
  std::map<Id, PlayGame> savedWhileRunning_;
  /// A save while runs read the shapes wrote histories of shapes that the
  /// shapes are given once no run or job is active (catchUpSaved).
  bool shapeHistoriesHeld_ = false;
  /// What the saved state is.
  ChangeOrigin origin_ = ChangeOrigin::Opened;
  /// What opening the file found and repaired (openReport()).
  io::LoadReport openReport_;
  /// saveOnOpen(): set by the constructor from the report, cleared by
  /// openedAsCopy, markUnsaved and save.
  bool saveOnOpen_ = false;
  /// openedChanges(): set by the constructor from the report, added to by
  /// adoptChangeBase, cleared by save and openedUntitled; and whether there
  /// is one, which dirty() reads beside solveDirty_ (always
  /// !opened_.empty(): setOpened).
  std::vector<OpenedChange> opened_;
  bool openDirty_ = false;
  /// Sets opened_ and openDirty_.
  void setOpened(std::vector<OpenedChange> opened);
  /// firstSave(): set by the constructor from the report, cleared by save
  /// and openedUntitled.
  FirstSave firstSave_ = FirstSave::None;
  /// The edits of each shape, problem and color that can be undone back to
  /// the saved state, by id: a command's step adds one for each id it
  /// named, its undo takes it off, its redo adds it again; a new base
  /// clears them. Negative past the saved state. A decoration of the list
  /// ("3 edits"), never what decides an entry.
  std::map<Id, std::int32_t> edits_;
  /// The solutions the merges still done brought, by problem, the oldest
  /// merge first: kept as edits_ is (a merge's step adds its own, its undo
  /// takes them off, its redo adds them again; a new base clears them), so
  /// a step dropped past the undo depth leaves them told "merged from",
  /// not "found". A rescue copy's base carries them (adoptChangeBase).
  std::map<Id, std::vector<MergedIds>> merged_;
  /// The names the searches of each sliding or stacking problem had
  /// (searchNameOf) when a solve of it started here, the latest last
  /// (kMaxSearchNames at most): where the list looks for a search that no
  /// paused solve finds any more (a solve undone, a shape moved in the list
  /// after it). Kept for as long as the document: no undo takes a search
  /// out of the cache folder.
  std::map<Id, std::vector<std::uint64_t>> searchNames_;
  /// The last answer of unsavedChanges() and what it was worked out from.
  /// None while it would say anything of a search or a run (unsavedChanges).
  struct ChangesKept {
    std::uint64_t revision = 0;
    std::uint64_t playSends = 0;
    ChangeQuery query;
    std::vector<std::uint64_t> solutionsVersions;
    UnsavedChanges answer;
  };
  mutable std::optional<ChangesKept> changesKept_;

  /// One solve per problem, by problem id; destroyed before the puzzle.
  std::map<Id, std::unique_ptr<SolveSession>> sessions_;
  /// The problems whose run started since poll() last looked.
  std::set<Id> runsStarted_;
  /// Of those, the ones whose run had ended when a save wrote the problem
  /// itself (no run active: its copy None or Now): the file holds what the
  /// run left, so poll() does not count the run's end as a change to save
  /// (Audit S, finding 2: a save between a run's end and the poll left the
  /// document unsaved with nothing to list). Taken out by poll() and by a
  /// run of the problem launched since.
  std::set<Id> savedEnded_;
  /// The background jobs, one of each kind per problem: an analysis until
  /// poll() puts its results in, a fit of the tray's placements (on a
  /// puzzle of its own) until poll() sees it ended, a try of the tray's
  /// other tilts (on a puzzle of its own) until poll() has its last result.
  /// solving(),
  /// checkProblemFree(), poll() and the destructor walk them all, so a new
  /// kind is a new BackgroundJob::Kind (cleanup item 11.12).
  std::map<std::pair<Id, BackgroundJob::Kind>, std::unique_ptr<BackgroundJob>> jobs_;
  /// Starts a job of class `Job` for a problem, filed under the class's
  /// kind (Job::kKind): the one place a job goes into jobs_.
  template <class Job, class... Args>
  void startJob(Id problem, Args&&... args);
  /// The problem's job of class `Job` (found by Job::kKind); null for none.
  template <class Job>
  [[nodiscard]] Job* job(Id problem) const;
  /// How each problem's last analysis ended, kept by poll() as it puts the
  /// results in: an owner that looks after poll() still learns its counts.
  std::map<Id, AnalyseProgress> analysisEnds_;
  /// How each problem's last fit ended, kept by poll(): dropped when what
  /// it counted is no longer what the document holds.
  std::map<Id, PlacementFitProgress> fitEnds_;
  /// How a try of the other tilts ended (TrayEdits::tiltsProgress).
  struct TiltEnd {
    bool stopped = false;
    std::optional<std::string> failure;
  };
  /// How each problem's last try of the other tilts ended, kept by poll()
  /// until the next one starts.
  std::map<Id, TiltEnd> tiltEnds_;
};

}  // namespace sl::app
