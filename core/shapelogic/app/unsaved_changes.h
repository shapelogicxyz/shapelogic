// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What changed since the document was saved or opened: the base, a small
/// digest of each part of the saved state, and the list of how the document
/// differs from it (Document::unsavedChanges). The list is worked out by
/// comparing two states when it is asked for, never from a log of the
/// commands: a command cannot forget to tell it, an undo back to the saved
/// state lists nothing, and nothing grows with the session.
///
/// The digests of what the file writes as text hash that text, made by the
/// file writer's own code (shapelogic/io/puzzle_file.h: problemText,
/// shapeAttributesText and the others), so that a field the file comes to
/// hold is compared without a line here. The cells of a shape are hashed
/// from the voxel's bytes, and the solutions of a problem are told by their
/// ids, which a problem never gives twice.
///
/// A paused sliding or stacking search is not in the file: it is in the
/// cache folders, found again by a name made of the problem (decision 0044).
/// The list says what the document's search has there and whether the saved
/// file would carry it on (ChangeKind::Search), from the problem's name for
/// its searches then and now, the solve's run and the folders, which are
/// only read. A change can give a problem another name while its solve
/// stays as it is (a sliding problem's marks name shapes by their places: a
/// shape moved in the list, a board added), and an undo or an abort can
/// take the solve away while its search stays in the cache: so the list
/// also looks for the searches saved under the names the problem had (the
/// saved file's, and those the document's own solves saved under:
/// SearchesMade), and tells each one that the document as it is no longer
/// finds, with what would still carry it on.
///
/// A rescue copy carries the base (changeBaseText), so that the document
/// reopened from it after a crash lists what it listed before: the base is
/// written keyed by the copy's places, read back keyed by the reopened
/// document's ids (changeBaseFromText). What a problem's text names (its
/// pieces, its colors, its rod set) is hashed under the base's places of
/// those parts, never under ids, so those digests need no re-keying.

#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sl::app {

/// A stable runtime id of a shape, color, problem or rod set (document.h).
using Id = std::uint64_t;

/// What an entry of the list is about.
enum class ChangeKind : std::uint8_t {
  /// A file merged in (Document::applyMerge): heads the lines of the
  /// solutions it brought that the saved file does not have.
  Merge,
  Solutions,         ///< solutions the saved file does not have
  Solve,             ///< what a solve found beside them: its state and counts
  /// A solve that runs; a paused search and what carries it on; a saved
  /// search that nothing in the document finds any more.
  Search,
  Game,              ///< a game played by hand that the file does not have
  GameRemoved,       ///< the file's game set aside
  Disassemblies,     ///< solutions taken apart, or their take-aparts removed
  SolutionsRemoved,  ///< solutions of the file removed
  ProblemAdded,
  ProblemRemoved,
  Problem,           ///< its name, pieces, result, groups, color rules
  Layout,            ///< a sliding problem's starts and goals, a stacking one's stacks
  SolverSettings,    ///< the Solver tab's settings stored with a problem
  ShapeAdded,
  ShapeRemoved,
  Shape,             ///< its cells, name, weight, color
  Images,            ///< the pictures a shape shows
  Border,            ///< a board's border
  ColorAdded,
  ColorRemoved,
  Color,
  Notes,
  Tray,
  RodSets,
  Order,             ///< a list in another order
  Other,             ///< whatever else the file holds
  /// What opening the file dropped or converted, which the next save writes
  /// over the file (OpenedChange): told until that save.
  Opened,
};

/// What Don't Save, or Save, does to what an entry names.
enum class ChangeSeverity : std::uint8_t {
  /// Don't Save throws away what took computing or playing. Also a saved
  /// search that Save, or either choice, leaves with nothing to carry it
  /// on: its line says which.
  Lost,
  Removed,  ///< Save takes it out of the file
  Edit,
  Minor,    ///< only an order, or a number
};

/// What the saved state is, told with the list.
enum class ChangeOrigin : std::uint8_t {
  Opened,          ///< the file as opened or last saved
  New,             ///< a new, empty puzzle: the list is what was added
  Imported,        ///< another program's file: no ShapeLogic file holds it yet
  Converted,       ///< converted to another grid: the file holds the puzzle it was
  ImportedPaused,  ///< opened from a paused solve file
  Rescued,         ///< a rescue copy, with the base it carried (stage 5)
  RescuedUnknown,  ///< a rescue copy without one: the changes are not known in detail
};

/// What opening the file did that the file does not hold until a save
/// writes it (the file repairs plan, stage C): something the file holds was
/// dropped (the open report's losses: ChangeSeverity::Removed, Save takes it
/// out of the file), or BurrTools' layout was made ShapeLogic's (a
/// conversion, a BurrTools file: ChangeSeverity::Edit). The document is
/// unsaved for as long as it has one (Document::dirty), and the list tells
/// each (ChangeKind::Opened, of the subject "File"), whatever else is
/// compared: so the unsaved mark and the list agree. Worded when the file
/// opens (open_report.h: openedChanges); a rescue copy's base carries them
/// as they are.
struct OpenedChange {
  ChangeSeverity severity = ChangeSeverity::Removed;
  /// "Opened without its tray: a shape does not fit it (Save removes the
  /// tray from the file)".
  std::string text;

  bool operator==(const OpenedChange&) const = default;
};

/// The question a document's first save over its file still asks (the file
/// repairs plan's stage G): a BurrTools file is written in ShapeLogic's
/// format, a newer version's may lose what this one does not know. Set as
/// the file opens (open_report.h: firstSaveOf), kept by a grid conversion,
/// by Restore and by a rescue copy (its base, or the engine's record),
/// cleared by a save and by a document that stands for no file
/// (Document::firstSave).
enum class FirstSave : std::uint8_t {
  /// Nothing to ask.
  None,
  /// A BurrTools file (or an early ShapeLogic's): the save rewrites it.
  BurrTools,
  /// A newer version's file: the save may drop what this one does not know.
  Newer,
};

/// One line of the list: the front end shows "subject: text" and works
/// nothing out.
struct UnsavedChange {
  ChangeKind kind = ChangeKind::Other;
  ChangeSeverity severity = ChangeSeverity::Edit;
  /// What it is about, as the lists name it: "Problem “Board 1”", "Shape
  /// S3", "Notes"; of several entries made one, "12 shapes".
  std::string subject;
  /// What changed: "1 solution found (212 moves)", "cells and name changed".
  std::string text;
  /// The parts it is about that the document still has; 0 for none.
  Id problem = 0;
  Id shape = 0;
  Id color = 0;
  /// How many edits of the part can be undone back to the saved state
  /// (Document's undo steps); 0 when none or not known.
  std::int32_t edits = 0;
  /// A game's count of moves; -1 when not known or no game's entry.
  std::int64_t moves = -1;
  /// Of a paused search saved in the cache folders: its folders (those in
  /// the cache folder, then those in an offload folder) and the bytes of
  /// their files. Empty and 0 for any other entry.
  std::vector<std::string> folders;
  std::uint64_t bytes = 0;

  bool operator==(const UnsavedChange&) const = default;
};

/// The list: how the document differs from its saved state.
struct UnsavedChanges {
  /// The entries, at most ChangeQuery::limit: what would be lost first (by
  /// problem), then what Save removes, the edits and the minor ones, each by
  /// the lists' order.
  std::vector<UnsavedChange> entries;
  /// How many entries the limit left out, and how many of those are lost.
  std::size_t more = 0;
  std::size_t moreLost = 0;
  ChangeOrigin origin = ChangeOrigin::Opened;
  /// Document::dirty() or Document::playUnsaved().
  bool dirty = false;
  /// Dirty, and nothing differs: changes made and undone. Never of a state
  /// no file holds (imported, converted, opened from a paused solve file).
  bool sameAsSaved = false;

  bool operator==(const UnsavedChanges&) const = default;
};

/// The most entries a list answers, and how many it answers when not told.
inline constexpr unsigned int kMaxChangeLimit = 1000;
inline constexpr unsigned int kDefaultChangeLimit = 100;
/// The longest subject and text of an entry, in bytes; a longer one is cut
/// and ends with "…".
inline constexpr std::size_t kMaxChangeSubject = 80;
inline constexpr std::size_t kMaxChangeText = 160;
/// Entries of one kind in a row beyond this many are made one ("12 shapes
/// added"); those that are lost stay apart.
inline constexpr std::size_t kMaxChangeRow = 5;
/// The new solutions whose moves a list reads at most: with more, it tells
/// their count alone.
inline constexpr std::uint64_t kMaxChangeMovesRead = 10000;
/// The most solutions of a problem, and the most moves of them all
/// together, whose text is hashed (ResultsBase::content): with more, the
/// solutions are told by their ids alone, and the same ones found again
/// read as found and removed.
inline constexpr std::uint64_t kMaxChangeContentSolutions = 64;
inline constexpr std::uint64_t kMaxChangeContentMoves = 4096;

/// What a list is asked with.
struct ChangeQuery {
  /// The most entries to answer (kMaxChangeLimit at most).
  unsigned int limit = kDefaultChangeLimit;
  /// Where the sliding and the stacking searches are saved (the engine's
  /// Settings::slideFolder and panexFolder; the solves' workDir): what a
  /// paused search has there is read to tell it, nothing written. Empty:
  /// not known, and the list says nothing of the disk.
  std::string slideFolder;
  std::string panexFolder;
};

// ---- the base ---------------------------------------------------------------------

/// A game as the file has it: its text's hash and its count of moves (-1
/// when the file does not say it: a file of v2.3).
struct FileGame {
  std::uint64_t hash = 0;
  std::int64_t moves = -1;
  bool operator==(const FileGame&) const = default;
  /// Whether a live game of this text hash and count of moves is this one:
  /// the same text, and the same count where the file has one (the page
  /// reads a v2.3 game's counts from its text, so a count the file does
  /// not know matches any). The move shown is never compared.
  [[nodiscard]] bool holds(std::uint64_t textHash, std::int64_t liveMoves) const {
    return hash == textHash && (moves < 0 || moves == liveMoves);
  }
};

/// A shape's digest.
struct ShapeBase {
  std::string subject;  ///< "Shape “Heart”", "Board B1"
  /// The whole of it but its hotspot (a solve moves it): the hash of the
  /// element the file writes without its cells (io::shapeAttributesText),
  /// and of its size and cells.
  std::uint64_t attributes = 0;
  std::uint64_t cells = 0;
  // what the list words a difference with
  std::string name;           ///< the name the lists show
  std::uint64_t rawName = 0;  ///< the name the file holds (a board's has its number)
  int weight = 0;
  int color = -1;
  unsigned int diskSize = 0;
  std::uint64_t images = 0;  ///< its picture stack
  unsigned int imageCount = 0;
  std::uint64_t imageBytes = 0;
  std::uint64_t border = 0;

  bool operator==(const ShapeBase&) const = default;
};

/// A color's digest.
struct ColorBase {
  std::string subject;  ///< "Color C2"
  std::uint32_t rgb = 0;
  bool operator==(const ColorBase&) const = default;
};

/// A rod set's digest: the hash of its <rodSet> (io::rodSetText).
struct RodSetBase {
  std::string subject;  ///< "Rod set R2"
  std::uint64_t text = 0;
  bool operator==(const RodSetBase&) const = default;
};

/// What a solve left in a problem. The solutions are not hashed: `list`
/// names them by their ids, the stamps of their disassemblies and whether
/// they hold one, in order, which tells every change a document makes of
/// them (an id is never given twice, a solution is changed in place only by
/// a take-apart, which stamps it, and by the edits of its problem's pieces,
/// which the definition tells).
struct ResultsBase {
  /// The state and the counts: the hash of what the file writes of them
  /// (io::kProblemCounts).
  std::uint64_t counts = 0;
  /// The assemblies a paused solve has still to take apart: how many, and
  /// their numbers.
  std::uint64_t pending = 0;
  /// A tilted problem tried at the tray's other tilts (decision 0056): the
  /// hash of what the file writes of it (io::kProblemOtherTilts), 0 with
  /// none; and, to word a difference with, how many tilts and their
  /// assemblies (the least where a count is "at least").
  std::uint64_t otherTilts = 0;
  std::uint64_t tilts = 0;
  std::uint64_t tiltAssemblies = 0;
  std::uint64_t list = 0;  ///< the solutions in order
  std::uint64_t set = 0;   ///< the same whatever their order
  /// The solutions as the file writes them (io::kProblemSolutions), hashed,
  /// where they are few (kMaxChangeContentSolutions,
  /// kMaxChangeContentMoves): the same solutions under other ids (a solve
  /// run again that found what the file has) are then known as the file's.
  /// 0 where it was not taken: of a base, with more solutions than that; of
  /// the document now, also where the base has none or the ids are the
  /// base's (problemNow).
  std::uint64_t content = 0;
  std::uint64_t saved = 0;  ///< how many solutions are saved
  std::uint64_t apart = 0;  ///< how many of them have their full disassembly
  /// Problem::lastSolutionId(): a solution with a higher id was found since.
  std::uint64_t mark = 0;
  /// Of a base a rescue copy carried (changeBaseFromText): the ids at or
  /// below the mark that were found since all the same (sorted), the copy
  /// having given its solutions new ids; or, where the copy could tell only
  /// how many (kMaxChangeRanges), that count and how many of them have their
  /// full disassembly, counted off the solutions at or below the mark.
  std::vector<std::uint64_t> added;
  std::uint64_t unplaced = 0;
  std::uint64_t unplacedApart = 0;
  // what the list words a difference with
  ProblemState state = ProblemState::Unsolved;
  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;
  std::uint64_t usedMs = 0;
  std::uint64_t searched = 0;
  std::uint64_t searchDepth = 0;

  bool operator==(const ResultsBase&) const = default;
};

/// What a problem's saved searches go by: whether a file that holds the
/// problem so carries on a search saved in the cache folders. Each value is
/// of the problem's content alone (no document id), the same in every
/// process.
struct SearchBase {
  /// Left solving (ProblemState::Solving): the file holds a paused solve,
  /// which Continue carries on. A stacking problem's paused solve is its
  /// saved search alone, whatever its state.
  bool paused = false;
  /// The problem's uid (decision 0044); 0 for one paused by a version
  /// before uids.
  std::uint64_t uid = 0;
  /// What names its saved searches: a sliding problem's key
  /// (sliding::savedSearchesKey: the uid, the board with its starts and
  /// goals, the pieces), a stacking problem's folder (panex::searchFolder:
  /// the uid, the rules, the stacks). 0 where it has none.
  std::uint64_t name = 0;
  /// Whether the file read again gives the problem that name. Not for a
  /// problem without a uid that is not paused: it gets its uid as it is
  /// read (io: giveUids), and its searches another name.
  bool named = false;
  /// The starts a paused sliding solve keeps for its next run
  /// (Problem::getPending): how many, and their layouts as the file writes
  /// them. Another start's search is another search.
  std::uint64_t waiting = 0;
  std::uint64_t starts = 0;
  /// The grid of the optimized paths a sliding solve searched on
  /// (Problem::getSlideGrid): a search is named by it too.
  unsigned int grid = 0;

  bool operator==(const SearchBase&) const = default;
};

/// A problem's digest. The texts are written under the document's ids
/// (io::PlaceNames), so a shape moved in its list changes no problem.
struct ProblemBase {
  std::string subject;  ///< "Problem “Board 1”", "Problem P2"
  /// What defines it (io::kProblemDefinition), its starts, goals and stacks
  /// (io::kProblemLayout) and its stored Solver settings
  /// (io::kProblemSolverOptions): the hash of each.
  std::uint64_t definition = 0;
  std::uint64_t layout = 0;
  std::uint64_t solverOptions = 0;
  // what the list words a difference with
  std::string name;
  std::uint64_t pieces = 0;
  std::uint64_t groups = 0;
  std::uint64_t result = 0;
  std::uint64_t colorRules = 0;
  std::uint64_t start = 0;
  std::uint64_t goal = 0;
  std::uint64_t board = 0;  ///< a stacking problem's rod set
  ResultsBase results;
  SearchBase search;

  bool operator==(const ProblemBase&) const = default;
};

/// The base: one digest per part of the document, keyed by the document's
/// ids. It holds no cell, no solution and no game's text: its size follows
/// the count of shapes, colors, problems and rod sets alone.
struct ChangeBase {
  std::vector<Id> shapeIds;
  std::vector<Id> colorIds;
  std::vector<Id> problemIds;
  std::vector<Id> rodSetIds;
  std::map<Id, ShapeBase> shapes;
  std::map<Id, ColorBase> colors;
  std::map<Id, ProblemBase> problems;
  std::map<Id, RodSetBase> rodSets;
  /// The pictures the file holds (those a shape shows): their ids and bytes.
  std::uint64_t pictures = 0;
  std::uint64_t notes = 0;  ///< io::notesText
  std::uint64_t tray = 0;   ///< io::trayText; 0 without a tray
  std::string trayWords;    ///< "10 by 8, tilt 1/2": what the list says of it
  std::uint64_t rest = 0;   ///< io::restText
  /// The problems' definitions hashed with their uids, as a base of a
  /// rescue copy written before version 4 has them, and compared so; a
  /// base made since leaves the uid out (io::kProblemUid).
  bool uidInDefinitions = false;

  bool operator==(const ChangeBase&) const = default;
};

/// The ids of a document's parts, by place. (As the names a problem's text
/// gives the parts it names, the places they have in the base:
/// changeStateOf.)
struct ChangeIds {
  std::span<const Id> shapes;
  std::span<const Id> colors;
  std::span<const Id> problems;
  std::span<const Id> rodSets;
};

/// The new solutions of a problem, seen in the walk that digests its list:
/// those whose id is above the base's mark.
struct SolutionsSeen {
  std::uint64_t added = 0;  ///< ids above the mark
  std::uint64_t kept = 0;   ///< ids at or below it
  /// Of the kept ones, how many have their full disassembly.
  std::uint64_t keptApart = 0;
  /// The moves of the first new solutions (three at most), and the fewest
  /// of all of them; `movesRead` false when the puzzle's solutions have no
  /// moves to tell (bricks) or there were too many to read
  /// (kMaxChangeMovesRead).
  std::vector<std::uint64_t> firstMoves;
  std::uint64_t fewestMoves = 0;
  bool movesRead = false;
};

/// A problem as it is now: its digest and its new solutions.
struct ProblemNow {
  ProblemBase digest;
  SolutionsSeen seen;
};

/// A problem's digest, and its solutions the base's results `was` do not
/// have (those above its mark, and those its `added` names; all of them
/// for a problem the base does not have: null). `index` is its place;
/// `names` what its text calls the parts it names (changeStateOf). The
/// solutions' text is hashed (ResultsBase::content) for a base (`forBase`),
/// and else only where `was` has it and names as many solutions by other
/// ids. Reads the problem alone and what no solve writes of the puzzle, so
/// it may be called while the problem's solve does not write it
/// (Document::readProblem). The definition is hashed without the uid,
/// which the user never sees, unless `withUid` (an older base's way:
/// ChangeBase::uidInDefinitions).
[[nodiscard]] ProblemNow problemNow(const Puzzle& puzzle, const Problem& problem,
                                    unsigned int index, const ChangeIds& names,
                                    const ResultsBase* was, bool forBase = false,
                                    bool withUid = false);

/// The document as it is now: the base it would have, and each problem's
/// new solutions.
struct ChangeState {
  ChangeBase base;
  std::map<Id, SolutionsSeen> seen;
  /// The puzzle's solves search arrangements and its solutions have moves
  /// (sliding and stacking puzzles): what the list says of a solve.
  bool arrangements = false;
  /// A stacking puzzle: a problem's paused solve is its saved search (the
  /// file says "solved" of a search that was stopped), not its state.
  bool stacking = false;
};

/// Calls `visit` with problem `index` while no solve writes it
/// (Document::readProblem).
using ProblemReader =
    std::function<void(unsigned int index, const std::function<void(const Problem&)>& visit)>;

/// The state of a puzzle: the digest of every part, the problems' through
/// `read` (a problem may be written by a solve: Document::readProblem), each
/// with its solutions `base` does not have (none: all of them). The parts a
/// problem's text names are named by their places in `base` (a part it does
/// not have by its id, apart from every place); without a base, by their
/// places: so a part moved in its list changes no problem's digest, and a
/// rescue copy's base is compared with the reopened document as it was with
/// the one that wrote it. A shape, color or rod set the base does not have
/// whose digest is that of one the base has and the puzzle lacks (a part
/// removed and made again the same) stands under that one's id: the state
/// then names ids of the base, not of the puzzle, for those parts.
[[nodiscard]] ChangeState changeStateOf(const Puzzle& puzzle, const ChangeIds& ids,
                                        const ChangeBase* base, const ProblemReader& read);

/// The base of a puzzle no solve is writing.
[[nodiscard]] ChangeBase changeBaseOf(const Puzzle& puzzle, const ChangeIds& ids);
/// The base of a puzzle with its problems as `read` gives them: what a save
/// writes, a problem whose solve runs as its save copy has it
/// (Document::save).
[[nodiscard]] ChangeBase changeBaseOf(const Puzzle& puzzle, const ChangeIds& ids,
                                      const ProblemReader& read);

/// What a saved state of a shape or a problem is remembered by in the file
/// (`was`: Voxel::getHistory, Problem::getHistory, kept by Document::save):
/// of a shape, its attributes and cells (ShapeBase: neither its hotspot nor
/// its uid); of a problem, its definition, layout and stored Solver
/// settings (ProblemBase: not its results or game), taken from a base by
/// places (changeBaseOf), as every process takes it. Saved in files, so
/// the hashes and the texts they hash must not change: a digest made
/// another way is no earlier state of any part, which a merge then reads as
/// a change made on both sides.
[[nodiscard]] std::uint64_t historyDigest(const ShapeBase& shape);
[[nodiscard]] std::uint64_t historyDigest(const ProblemBase& problem);

/// A problem's live game, for the comparison: its text's hash, its count of
/// moves and the move shown (-1 each when not known).
struct LiveGame {
  std::uint64_t hash = 0;
  std::int64_t moves = -1;
  std::int64_t at = -1;
};

/// What the saved file holds of a solve that runs (RunNow::file): what a
/// save made while it ran wrote of it (Document::save, from its session's
/// SaveCopy), or else what the file's problem says. A stacking solve's
/// search is the cache folder's whatever the file holds, so its line goes
/// by the name the file's problem gives its searches instead.
enum class RunInFile : std::uint8_t {
  /// As the file's problem says: a paused solve, which the run carries on
  /// (as of its depth, for a sliding solve); a problem not paused, which
  /// the run began afresh; or none, the file lacking the problem.
  AsFile,
  /// The problem as before this Solve: a save while the run had nothing of
  /// its own to give (SaveCopy::Kind::Left), or a Solve begun since the save.
  BeforeSolve,
  /// A sliding solve as of a finished move (RunNow::fileMove), saved while
  /// it ran (SaveCopy::Kind::Move).
  Move,
  /// As it stood at the save, which found it paused at a save point
  /// (SaveCopy::Kind::Now).
  AtSave,
  /// As at a pause or save point before the save, saved while it ran
  /// (SaveCopy::Kind::SavePoint, or a Move copy whose search had not yet
  /// told where it stands).
  Earlier,
};

/// Of a running sliding solve, the search the saved file holds it in
/// (RunNow::fileSearch).
enum class FileSearch : std::uint8_t {
  /// The one running (or none known to differ).
  Same,
  /// The one the run was carried on from as another search (the switch to
  /// newest moves only, or to the relaxed puzzle's), still kept: the
  /// file's Continue takes it up only while it is.
  CarriedFrom,
  /// That one, since deleted by the search made from it, which no longer
  /// needs it (SolveProgress::slideFreedFolder): the file's Continue
  /// begins it again.
  Gone,
};

/// A problem's solve as its session has it, for the comparison.
struct RunNow {
  /// A run is active: the problem is being solved.
  bool running = false;
  /// Paused in memory (SolveState::Paused).
  bool paused = false;
  /// Its last sliding run found its start's saved search unreadable, and
  /// kept it (decision 0041): Continue tries it again.
  bool savedUnread = false;
  /// Of a running sliding or stacking search: how many moves deep it is,
  /// both ends together (SolveProgress::searchDepth); 0 before its first.
  std::uint64_t depth = 0;
  /// Of a running solve: what the saved file holds of it, and with
  /// RunInFile::Move the move (both ends together).
  RunInFile file = RunInFile::AsFile;
  std::uint64_t fileMove = 0;
  /// Of a running sliding solve the file holds as of a move (RunInFile::Move,
  /// or AsFile paused): whether in the search running.
  FileSearch fileSearch = FileSearch::Same;
};

/// What a problem's search has saved in the cache folders (searchOnDisk).
struct SearchOnDisk {
  /// A saved search of the problem is there: Continue has one to carry on.
  bool found = false;
  /// Its folders, those in an offload folder last (`offloaded`: there are
  /// some), and the bytes of their files.
  std::vector<std::string> folders;
  bool offloaded = false;
  std::uint64_t bytes = 0;
  /// A sliding search: how deep its two ends are, the start end's first,
  /// and whether it goes from both. All 0 for a stacking search, whose
  /// depth the problem keeps.
  std::array<unsigned int, 2> ends{};
  bool bothEnds = false;
};

/// What is saved of a problem's search in the query's folders: a sliding
/// problem's saved searches (sliding::savedSummary), a stacking problem's
/// (panex::savedSearch). None when that is not known: the query has no
/// folder for the puzzle's kind, or the puzzle is of another kind. Reads the
/// problem's definition and the folders; writes nothing. Without `sizes`
/// the files are not looked at (bytes 0): the states alone, for the depths
/// of a search that runs, with no walk of a folder its run writes or of an
/// offload folder. Not while a run writes a stacking problem's folder.
[[nodiscard]] std::optional<SearchOnDisk> searchOnDisk(const Puzzle& puzzle,
                                                       const Problem& problem,
                                                       const ChangeQuery& query,
                                                       bool sizes = true);

/// Reads what a problem's search has saved (searchOnDisk, with `sizes` or
/// not); none when not known. Called only for a problem whose search the
/// list tells.
using SearchOnDiskReader = std::function<std::optional<SearchOnDisk>(Id problem, bool sizes)>;

/// What names a problem's saved searches now (SearchBase::name): a sliding
/// problem's key, a stacking problem's folder; 0 where it has none.
[[nodiscard]] std::uint64_t searchNameOf(const Puzzle& puzzle, const Problem& problem);

/// What is saved in the query's folders under a name the searches of a
/// problem of this puzzle had (SearchBase::name), whatever the problem has
/// become since: a sliding problem's saved searches
/// (sliding::savedSummaryNamed), a stacking problem's folder
/// (panex::savedFolderNamed), with the bytes of their files. None when that
/// is not known (searchOnDisk). Reads the folders; writes nothing. Not
/// while a run writes a stacking search.
[[nodiscard]] std::optional<SearchOnDisk> searchOnDiskNamed(const Puzzle& puzzle,
                                                            std::uint64_t name,
                                                            const ChangeQuery& query);

/// Reads what is saved under a name a problem's searches had
/// (searchOnDiskNamed); none when not known.
using SearchNamedReader = std::function<std::optional<SearchOnDisk>(std::uint64_t name)>;

/// The most names of a problem's searches a document keeps
/// (SearchesMade::names).
inline constexpr std::size_t kMaxSearchNames = 4;

/// What the document's own solves of a problem saved, for the comparison:
/// where a search may be that no paused solve finds any more.
struct SearchesMade {
  /// The names (SearchBase::name) the problem's searches had when the
  /// document started its solves, the latest last (kMaxSearchNames at
  /// most).
  std::vector<std::uint64_t> names;
  /// An undo step, a redo step is a solve of the problem: Undo, Redo can
  /// bring a paused solve back.
  bool undo = false;
  bool redo = false;
};

/// The solutions a merge brought to a problem (Document::applyMerge's
/// step, or a rescue copy's base): the file merged in (its name) and their
/// ids in the problem, sorted.
struct MergedIds {
  std::string from;
  std::vector<Id> ids;
  bool operator==(const MergedIds&) const = default;
};

/// The solutions a merge brought (Document::applyMerge) that a problem
/// still has and the base does not (isNewSolution): the file merged in
/// (its name) and how many.
struct MergedSolutions {
  std::string from;
  std::uint64_t count = 0;
  bool operator==(const MergedSolutions&) const = default;
};

/// Whether a solution is one the base's results `was` do not have: above
/// its mark, or one it names as found since (a rescue copy's base). All are
/// of a problem the base does not have (null).
[[nodiscard]] bool isNewSolution(const ResultsBase* was, std::uint64_t id);

/// What the comparison takes beside the two states.
struct ChangeContext {
  /// The live games and the file's, by problem id (Document's play_ and
  /// playFile_).
  const std::map<Id, LiveGame>* live = nullptr;
  const std::map<Id, FileGame>* file = nullptr;
  /// The edits that can be undone back to the saved state, by id.
  const std::map<Id, std::int32_t>* edits = nullptr;
  /// The problems' solves, by problem id (a problem without a session has
  /// none); null: none is known to run or to be paused in memory.
  const std::map<Id, RunNow>* runs = nullptr;
  /// What the searches have saved in the cache folders; unset: not known,
  /// and nothing is said of the disk.
  SearchOnDiskReader onDisk;
  /// The same under a name a problem's searches had before; unset: not
  /// known, and no search left behind is told.
  SearchNamedReader onDiskNamed;
  /// What the document's own solves saved, by problem id; null: nothing.
  const std::map<Id, SearchesMade>* searches = nullptr;
  /// The solutions merges brought, by problem id, the oldest merge first:
  /// told "merged from <file>" instead of "found", under one line per file
  /// (ChangeKind::Merge). Null: none.
  const std::map<Id, std::vector<MergedSolutions>>* merged = nullptr;
  /// What opening the file dropped or converted (Document's opened_): an
  /// entry each, the first of its severity. Null: nothing.
  const std::vector<OpenedChange>* opened = nullptr;
  /// Whether a file holds the base (not a new puzzle, an import, a
  /// conversion or a paused solve file opened): only a saved file can carry
  /// a paused search on.
  bool fileHeld = true;
  ChangeQuery query;
};

/// The list: `now` against `base`. origin, dirty and sameAsSaved are the
/// caller's to set.
[[nodiscard]] UnsavedChanges compareChanges(const ChangeBase& base, const ChangeState& now,
                                            const ChangeContext& context);

/// The one entry of a document whose saved state is not known (a rescue
/// copy reopened without its base).
[[nodiscard]] UnsavedChange unknownChanges();

/// The entry of something opening the file dropped or converted
/// (ChangeKind::Opened), as compareChanges lists it.
[[nodiscard]] UnsavedChange openedEntry(const OpenedChange& opened);

// ---- the base a rescue copy carries -------------------------------------------------

/// The version of the text changeBaseText writes. A digest made another
/// way is another version: a text of a version not this one is refused,
/// but for those from kOldestChangeBaseVersion on.
inline constexpr unsigned int kChangeBaseVersion = 6;
/// The oldest version still read: version 5 is version 6 without the first
/// save's question (ChangeCarried::firstSave), read as none; version 4 is
/// version 5 without what opening the file dropped or converted
/// (ChangeCarried::opened), read as one with nothing; version 3 is version
/// 4 with the problems' definitions hashed with their uids
/// (ChangeBase::uidInDefinitions), and version 2 is
/// version 3 without the solutions merges brought (ChangeCarried::merged),
/// read as one with no merge, so a rescue copy written before merges keeps
/// its list.
inline constexpr unsigned int kOldestChangeBaseVersion = 2;
/// The most entries of what opening dropped or converted a base carries (a
/// report has one per kind of repair: far fewer), each of at most
/// kMaxChangeText bytes.
inline constexpr std::size_t kMaxOpenedChanges = 64;
/// The longest text changeBaseText answers; a longer one is none.
inline constexpr std::size_t kMaxChangeBaseBytes = std::size_t{1} << 20;
/// The most runs of new solutions a problem's are written as; with more,
/// their count alone (ResultsBase::unplaced).
inline constexpr std::size_t kMaxChangeRanges = 1000;

/// What a rescue copy carries beside the base: what the saved state is, the
/// file's games, and the edits that were counted, keyed by the document's
/// ids.
struct ChangeCarried {
  ChangeOrigin origin = ChangeOrigin::Opened;
  std::map<Id, FileGame> file;
  std::map<Id, std::int32_t> edits;
  /// The solutions merges brought, by problem, the oldest merge first: the
  /// copy's list tells them "merged from" as the document's did (version
  /// 3). Those the copy no longer has are left out.
  std::map<Id, std::vector<MergedIds>> merged;
  /// What opening the file dropped or converted, not saved since (version
  /// 5): the document reopened from the copy is unsaved by them and lists
  /// them, as the one that wrote the copy did.
  std::vector<OpenedChange> opened;
  /// The question its first save still asks (version 6): the document
  /// reopened from the copy asks it as the one that wrote the copy would.
  FirstSave firstSave = FirstSave::None;
};

/// The base and what goes with it as text, for a rescue copy of the puzzle
/// (`copy`, the document it is written from; `ids` its parts' ids, `read`
/// its problems): the base's parts in order, each with its place in the
/// copy or none (a part the copy no longer has), each problem's solutions
/// the saved file does not have as runs of the copy's places (at most
/// kMaxChangeRanges, else their count), the file's games, the edits of the
/// copy's parts, what opening the file dropped or converted, the first
/// save's question, and a check of
/// the copy (the count of its parts, the cells of its shapes and the count
/// of its problems' solutions). Versioned (kChangeBaseVersion); empty past
/// kMaxChangeBaseBytes.
[[nodiscard]] std::string changeBaseText(const ChangeBase& base, const ChangeCarried& carried,
                                         const Puzzle& copy, const ChangeIds& ids,
                                         const ProblemReader& read);

/// A rescue copy's base read back for the document reopened from the copy
/// (`copy`, `ids`), keyed by its ids: a part the copy no longer has gets an
/// id of `newId`, which the document never gave. A problem's new solutions
/// are known again by their places (ResultsBase::added). None when the text
/// is not one of this version (or kOldestChangeBaseVersion), is cut short,
/// or does not fit the copy (its parts, cells, solutions or places): the
/// changes are then not known.
/// No solve may write the copy's problems.
[[nodiscard]] std::optional<std::pair<ChangeBase, ChangeCarried>> changeBaseFromText(
    std::string_view text, const Puzzle& copy, const ChangeIds& ids,
    const std::function<Id()>& newId);

}  // namespace sl::app
