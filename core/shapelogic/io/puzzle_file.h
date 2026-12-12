// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Reading and writing .xmpuzzle files: gzip-compressed XML (plain XML is
/// read too). The reader accepts what the original accepts and keeps what
/// it does not model (decisions 0006 and 0008); the writer produces the
/// original's element order and layout.
/// Ported from the load and save functions of src/lib/puzzle.cpp,
/// problem.cpp, solution.cpp, assembly.cpp, disassembly.cpp, voxel.cpp and
/// gridtype.cpp.

#include "shapelogic/base/error.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/xml_element.h"

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sl::io {

// ---- the version in the file (decision 0062) ------------------------------------

/// A release number, X.Y.Z (cmake/ProjectVersion.cmake); compared part by
/// part. (Not `major` and `minor`: glibc's <sys/sysmacros.h> has macros of
/// those names.)
struct Release {
  std::uint32_t x = 0;
  std::uint32_t y = 0;
  std::uint32_t z = 0;
  auto operator<=>(const Release&) const = default;
};

/// `text` as a release: "X.Y.Z", "X.Y" or "X" (the parts left out are 0),
/// each part digits only, at most 9 of them. None for anything else.
[[nodiscard]] std::optional<Release> parseRelease(std::string_view text);

/// The `version` a writer writes when its caller gives none: the format's
/// mark, as BurrTools and ShapeLogic before 2.4 wrote it. A build reads the
/// major of what is written as the format (v2.3 and earlier take only 1
/// and 2), so a writer that should stay readable by those builds writes a
/// major of 2.
inline constexpr std::string_view kFormatVersion = "2";

/// The `version` a build of release `release` (versionString()) writes:
/// the release itself, or kFormatVersion for a build without one ("0.0.0",
/// which an older reader would refuse, or what is not X.Y.Z). The view is
/// of `release` or of kFormatVersion.
[[nodiscard]] std::string_view fileVersionFor(std::string_view release);

/// Where a file came from, as its `version` and what it holds tell
/// (LoadReport::origin).
enum class FileOrigin : std::uint8_t {
  /// A release no newer than the reader's wrote it (its `version` is X.Y.Z).
  Current,
  /// A newer release wrote it: what this one does not know may be in it.
  Newer,
  /// No release named (`version` 1 or 2), but marks only ShapeLogic writes
  /// (ShapeLogicMark): a ShapeLogic before 2.4.
  OlderShapeLogic,
  /// No release named and none of those marks: BurrTools, or a ShapeLogic
  /// before 2.1 (from 2.1 every problem has a uid) whose file uses none of
  /// what the marks are, so wrote what BurrTools writes.
  BurrTools,
};

/// What only ShapeLogic writes (never BurrTools: v1.0's writer was the
/// original's), each with the release that began writing it. Fixed from the
/// writer's history; a file that names no release and holds one of these is
/// an older ShapeLogic's (FileOrigin::OlderShapeLogic).
enum ShapeLogicMark : std::uint32_t {
  /// A shape's `start` attribute, its sliding starts (1.6 to 1.7.1).
  kMarkShapeStarts = 1U << 0U,
  /// The puzzle's `slideMarks` attribute and a problem's <slideMarks>
  /// (1.7.2, decision 0027).
  kMarkSlideMarks = 1U << 1U,
  /// A problem's `slideGrid` or `slideLevelMs`: a sliding solve's counts
  /// (1.8.1).
  kMarkSlideCounts = 1U << 2U,
  /// <images>, or a shape's `image…` attributes (2.0, decision 0038).
  kMarkImages = 1U << 3U,
  /// <tray>, or a shape's `border…` attributes (2.1, decisions 0045, 0046).
  kMarkTray = 1U << 4U,
  /// A problem's `uid` (2.1, decision 0044), or a shape's (after 2.3,
  /// decision 0044 amended).
  kMarkUid = 1U << 5U,
  /// A problem's <play> (2.3, decision 0039).
  kMarkPlay = 1U << 6U,
  /// A shape's or a problem's `was` (after 2.3, decision 0044 amended).
  kMarkHistory = 1U << 7U,
  /// A problem's <otherTilts> (after 2.3, decision 0056).
  kMarkOtherTilts = 1U << 8U,
  /// A grid the original does not have: <gridType type="7"> (hexagonal
  /// prisms) or "8" (cairo prisms), 1.7 (decision 0023). The sliding and
  /// stacking grids (5, 6) are the original's (decisions 0014, 0015).
  kMarkNewGrid = 1U << 9U,
};

/// One ShapeLogicMark and the release that began writing it.
struct ShapeLogicMarkInfo {
  ShapeLogicMark mark;
  /// What it is, for words: "uids".
  std::string_view what;
  /// The first release that writes it (2.4.0: builds after 2.3 only).
  Release since;
};

/// Every ShapeLogicMark, oldest first.
inline constexpr std::array<ShapeLogicMarkInfo, 10> kShapeLogicMarks{{
    {kMarkShapeStarts, "a shape's sliding starts", {1, 6, 0}},
    {kMarkNewGrid, "a hexagonal or cairo grid", {1, 7, 0}},
    {kMarkSlideMarks, "a problem's sliding marks", {1, 7, 2}},
    {kMarkSlideCounts, "a sliding solve's counts", {1, 8, 1}},
    {kMarkImages, "pictures", {2, 0, 0}},
    {kMarkTray, "a tilted tray or its border", {2, 1, 0}},
    {kMarkUid, "uids", {2, 1, 0}},
    {kMarkPlay, "a game played by hand", {2, 3, 0}},
    {kMarkHistory, "saved states (was)", {2, 4, 0}},
    {kMarkOtherTilts, "other tilts", {2, 4, 0}},
}};

/// What opening a file changed of what it holds (the open report: the file
/// repairs plan, stage B), one value a repair. The reader makes the first
/// ones (readPuzzle), the document that opens the file the last ones
/// (app::Document's constructor). Each has its class (repairClass): what a
/// save of the file as opened does to it.
enum class RepairKind : std::uint8_t {
  // ---- the reader
  /// Problems given a uid: none, a duplicate or a malformed one (decision
  /// 0044). A problem paused before uids keeps none and is not counted.
  ProblemUids,
  /// Shapes given a uid: none, or another shape's (decision 0044 amended).
  ShapeUids,
  /// Sliding starts held as the boards' cell colors (BurrTools' layout)
  /// made the problems' marks, the colors gone; counted by board.
  SlideColorStarts,
  /// Starts and goals on a board's own cells (`start`, ShapeLogic 1.6 to
  /// 1.7.1) made its problems' marks; counted by board.
  ShapeStarts,
  /// Starts and goals on a shape that go nowhere: a board no problem is on,
  /// a shape that is no board, a puzzle whose marks are the problems' or
  /// that is not sliding; counted by shape.
  ShapeMarksDropped,
  /// Pictures taken off their shapes (and their tray borders) that the file
  /// does not have: no <image> of that id, or none at all.
  PicturesDropped,
  /// Pictures the file holds (an <image> of that id) taken off their shapes
  /// (and their tray borders): the image refused (its type is not its
  /// bytes, its bytes cannot be read), a part shown that misses it, an
  /// attribute that cannot be read, or past the most a stack holds. A save
  /// writes the shape without it, and the image too when no other shape
  /// shows it.
  PicturesLost,
  /// A tilted tray on another grid than bricks, dropped.
  TrayOffGrid,
  /// A stacking puzzle without a board given one.
  StackingBoard,
  /// Problems whose solve time the file gives in seconds alone (`time`, no
  /// `timeMs`): a save writes both.
  SecondsOnly,
  /// Paused sliding solves of a version that kept no times: each move
  /// searched listed untimed.
  SlideTimesPadded,
  /// A paused solve's `<pending>` items without an assembly that hold
  /// something else (an attribute, an element), dropped.
  PendingDropped,
  /// A paused solve's `<pending>` items that hold nothing (no attribute, no
  /// element), dropped.
  EmptyPendingDropped,
  /// Games played by hand (`<play>`) longer than any game, dropped.
  GameDropped,
  /// Results at other tilts (`<otherTilts>`) that cannot be read or come
  /// twice, dropped (with the solutions they kept).
  OtherTiltsDropped,
  /// A problem's result or goal that names no shape of the puzzle, cleared.
  ShapeRefsCleared,
  /// What this version does not know and keeps nowhere (decision 0008
  /// keeps the rest): each attribute and element (with what it holds) is
  /// one; and a value of a known attribute this version does not know,
  /// read as its default.
  UnknownDropped,
  // ---- the document that opens the file (app::Document)
  /// A tilted puzzle's board and pieces made to agree with its tray: the
  /// board added or filled, each piece moved onto the board's grid.
  TrayRefit,
  /// The tray dropped: a shape cannot lie on its board (opened as a Brick
  /// puzzle; app::Document::openNotice tells it too).
  TrayDropped,
  /// Sliding boards moved above the pieces (a file of the original's may
  /// list one below).
  BoardsMoved,
  /// Pieces moved past the 255th place by the boards' move, which lose
  /// their starts and goals.
  SlideMarksLost,
  /// Problems whose results at the other tilts go, the puzzle having no
  /// tray (decision 0056).
  OtherTiltsCleared,
};

/// The last RepairKind (the tables of every value).
inline constexpr RepairKind kLastRepairKind = RepairKind::OtherTiltsCleared;

/// What a repair is to the file (RepairKind): what a save of the document
/// as opened does.
enum class RepairClass : std::uint8_t {
  /// The data was missing or broken and is now what the file should have
  /// held; nothing the user made is lost, and nothing the file holds is
  /// dropped but references to what it does not have and items that hold
  /// nothing.
  Cleanup,
  /// Something the file holds is dropped: the save loses it.
  Loss,
  /// BurrTools' layout written in ShapeLogic's.
  Conversion,
};

/// The class of a repair.
[[nodiscard]] RepairClass repairClass(RepairKind kind);

/// One repair of the open report, and how many of what it counts (its
/// RepairKind says what: problems, shapes, pictures, pieces of data); 1
/// for one that counts nothing.
struct Repair {
  RepairKind kind = RepairKind::ProblemUids;
  std::uint32_t count = 1;
  bool operator==(const Repair&) const = default;
};

/// What a read found of who wrote the file and what it repaired (the open
/// report). Given to the readers below, which fill it; the document that
/// opens the file adds its own repairs (app::Document::openReport).
struct LoadReport {
  LoadReport() = default;
  /// A report for a build of release `reader` (versionString()), against
  /// which a newer file is told; "0.0.0", or what is not a release, tells
  /// none.
  explicit LoadReport(std::string_view reader);

  /// The reader's release, given (none: no file is Newer).
  std::optional<Release> reader;
  /// The file's `version` as written, cut to its first 32 bytes.
  std::string version;
  /// The release that wrote the file, when it names one (X.Y.Z); none for
  /// "1" and "2", the format's mark alone.
  std::optional<Release> release;
  /// The ShapeLogicMark bits the file holds, read whatever its version.
  std::uint32_t marks = 0;
  /// Where the file came from, set by every read. Current before one: what
  /// no file was read for (a new puzzle, an import) is this build's.
  FileOrigin origin = FileOrigin::Current;
  /// What was repaired, each kind once, in the order of RepairKind; empty
  /// for a file with nothing to repair.
  std::vector<Repair> repairs;

  /// Counts `count` more of `kind` (none for 0; the count stops at its
  /// largest).
  void add(RepairKind kind, std::uint64_t count = 1);
  /// The count of `kind`; 0 when it was not repaired.
  [[nodiscard]] std::uint32_t count(RepairKind kind) const;
  /// Whether a repair of class `cls` was made.
  [[nodiscard]] bool has(RepairClass cls) const;
};

/// A puzzle from its <puzzle> element. Errors are ParseError, with the line
/// of the offending element. A file is untrusted: no reader here throws,
/// whatever the file holds (a number that breaks an invariant of the model
/// or asks for more memory than there is ends as a ParseError, "the file
/// could not be read: ..."). The `version` is "1", "2" or a release; a file
/// whose version is not a number is refused, any number read (a newer
/// release's too). With `report`, what the read found goes into it.
[[nodiscard]] Result<Puzzle> readPuzzle(const XmlElement& root, LoadReport* report = nullptr);

/// A puzzle from XML text.
[[nodiscard]] Result<Puzzle> parsePuzzle(std::string_view xml, LoadReport* report = nullptr);

/// A puzzle from a file, gzip-compressed or plain. A missing or unreadable
/// file is an IoError; everything else wrong with it a ParseError.
[[nodiscard]] Result<Puzzle> loadPuzzle(const std::filesystem::path& path,
                                        LoadReport* report = nullptr);

/// The most digests of earlier saved states a shape or a problem keeps
/// (`was`: Voxel::getHistory, Problem::getHistory); the reader takes the
/// first this many.
inline constexpr std::size_t kMaxHistory = 8;

/// Each problem's game to write in place of the problem's own
/// (Problem::getPlayState), by the problem's place; null for none. The
/// document's live games go so into the file without a Problem written
/// beside a run (app::Document::setPlayState).
using PlayGames = std::vector<const PlayGame*>;

/// What to write at a problem's place in the place of the puzzle's own:
/// `problem`, when given (a problem whose solve runs, as its session's save
/// copy has it, so that the writer never reads a problem a run writes), and
/// `history` as its `was`, when given. Null fields write the puzzle's
/// problem, or its own history.
struct ProblemWrite {
  const Problem* problem = nullptr;
  const std::vector<std::uint64_t>* history = nullptr;
};

/// What a writer writes in the place of what the puzzle holds
/// (app::Document's writers beside its solves, which write their problems
/// and read the shapes): each a vector by place, or null for the puzzle's
/// own.
struct PuzzleWrite {
  /// Each problem's game (PlayGames).
  const PlayGames* games = nullptr;
  /// Each problem, or its history (ProblemWrite).
  const std::vector<ProblemWrite>* problems = nullptr;
  /// Each shape's history (`was`) in the place of its own; a null entry for
  /// its own.
  const std::vector<const std::vector<std::uint64_t>*>* shapeHistories = nullptr;
  /// The <puzzle>'s `version` (decision 0062): the release that writes
  /// (fileVersionFor), or the format's mark. The tests write the mark, so
  /// that what they compare stays byte for byte.
  std::string_view version = kFormatVersion;
};

/// The puzzle as XML text, in the original's layout; with `games`, one
/// for each problem, those are the problems' <play>. Its `version` is
/// kFormatVersion.
[[nodiscard]] std::string writePuzzle(const Puzzle& puzzle, const PlayGames* games = nullptr);
/// The same with what `write` gives in the place of the puzzle's own, and
/// its version.
[[nodiscard]] std::string writePuzzle(const Puzzle& puzzle, const PuzzleWrite& write);

/// Saves the puzzle gzip-compressed, as the original does; `games` as for
/// writePuzzle.
[[nodiscard]] Result<void> savePuzzle(const Puzzle& puzzle, const std::filesystem::path& path,
                                      const PlayGames* games = nullptr);
/// The same with what `write` gives in the place of the puzzle's own.
[[nodiscard]] Result<void> savePuzzle(const Puzzle& puzzle, const std::filesystem::path& path,
                                      const PuzzleWrite& write);

// ---- the parts of the file, as text ---------------------------------------------
//
// What the document's comparison with its saved state hashes
// (app/unsaved_changes.h): each a piece of what writePuzzle writes, written
// by the writer's own code, so that whatever the file comes to hold is in
// one of them. tests/unit/io/test_puzzle_file.cpp checks that the parts of
// a problem and of a shape are their whole elements.

/// The parts of a problem's element (problemText): each attribute and child
/// of the element is in exactly one.
enum ProblemPart : unsigned int {
  /// Its name and hole limit, its pieces with their groups, its result and
  /// goal, its color rules, and the XML kept for it.
  kProblemDefinition = 1,
  /// <stacking> and <slideMarks>: a stacking problem's rod set and stacks, a
  /// sliding problem's starts and goals.
  kProblemLayout = 2,
  /// <solverOptions>: the Solver tab's settings stored with it.
  kProblemSolverOptions = 4,
  /// What a solve left beside its solutions: the state and the counts (the
  /// attributes state, assemblies, solutions, time, timeMs, searched,
  /// searchDepth, triedApart, slideGrid, slideLevelMs, slideCutMs,
  /// slideCutMove, slideCutSolveMs, slideCutKeptMs) and <assembler>.
  kProblemCounts = 8,
  /// <pending>: the assemblies a paused solve still has to take apart.
  kProblemPending = 16,
  /// <solutions>, or <solutionsWithRotations>.
  kProblemSolutions = 32,
  /// <play>: the game played by hand.
  kProblemPlay = 64,
  /// <otherTilts>: a tilted problem tried at the tray's other tilts
  /// (decision 0056).
  kProblemOtherTilts = 128,
  /// `was`: the digests of its definition at its earlier saves
  /// (Problem::getHistory). In no digest the document hashes: they are
  /// made of the other parts, and change only as a save writes them.
  kProblemHistory = 256,
  /// `uid`: what names it for good (decision 0044). In no digest the list
  /// of changes since the save hashes (decision 0058's amendment of
  /// 2026-12-08): a merge gives a problem the other copy's uid, which the
  /// user never sees.
  kProblemUid = 512,
  kProblemAll = 1023,
};

/// Names for what a problem's element names by its place in the puzzle: its
/// pieces, result, goal, stacks and marks name shapes, its color rules
/// colors, its board a rod set. With them (the document's ids, by place) a
/// problem's text stays the same when a shape, a color or a rod set moves in
/// its list, and changes when the problem names another one. The color
/// rules, a set, are then written in the order of their colors' names, so
/// two puzzles with the same colors at other places give the same text.
struct PlaceNames {
  std::span<const std::uint64_t> shapes;
  std::span<const std::uint64_t> colors;
  std::span<const std::uint64_t> rodSets;
};

/// The `parts` (ProblemPart bits) of a problem's element as the file writes
/// them, `play` its game; under `names`, by name where the file has places.
[[nodiscard]] std::string problemText(const Puzzle& puzzle, const Problem& problem,
                                      unsigned int parts, const PlaceNames* names = nullptr,
                                      const PlayGame& play = {});

/// What a problem is, as text: its definition and its layout (kProblemDefinition
/// and kProblemLayout) without its name and its uid, so neither what names
/// it nor what a solve left, its stored Solver settings or its game, nor
/// the XML of it this version does not read (decision 0008). Under
/// `names` two problems of two puzzles have the same text when they are the
/// same problem over the parts given the same names: what a merge of two
/// files compares (app/merge_keys.h).
[[nodiscard]] std::string problemDefinitionText(const Puzzle& puzzle, const Problem& problem,
                                                const PlaceNames* names = nullptr);

/// The uid a shape at `place` gets when its file gives it none (decision
/// 0044, amended): made of the place and the shape's element alone. A
/// shape whose uid is this one is named by no more than where it stands and
/// what it holds, so two such uids being equal in two files says only that:
/// a merge leaves those to its rules of content (app/merge.h).
[[nodiscard]] std::uint64_t placeMadeShapeUid(const Voxel& shape, unsigned int place);

/// Whether the uid of the problem at `place` is the one a problem gets
/// there when its file gives it none (decision 0044): made of the place and
/// the problem's definition as the file writes it (as it is now, with or
/// without the Solver settings the app has stored since), which names the
/// shapes by their places, not by their cells. The problems of any two
/// files without uids that stand at the same place and have the same build
/// ("the result is shape 1, two of shape 2") get the same uid, whatever
/// their shapes are: such a uid names its problem by no more than where it
/// stands and how it is built, and a merge asks the definition over the
/// shapes themselves (app/merge.h). False for a problem without a uid.
[[nodiscard]] bool problemUidIsPlaceMade(const Puzzle& puzzle, unsigned int place);

/// A shape's element without its hotspot (a solve moves it), its cells,
/// its uid and its history (`was`): what the shape is, not what names it,
/// nor what a save writes of its earlier states. A shape removed and made
/// again the same reads as the one the base had (app/unsaved_changes.h),
/// whatever its new uid.
[[nodiscard]] std::string shapeAttributesText(const Voxel& shape);

/// The puzzle's <tray>; empty without one.
[[nodiscard]] std::string trayText(const Puzzle& puzzle);

/// One <rodSet>.
[[nodiscard]] std::string rodSetText(const stacking::RodSet& rodSet);

/// The puzzle's <comment>: its notes.
[[nodiscard]] std::string notesText(const Puzzle& puzzle);

/// What the file holds beside its shapes, colors, pictures, rod sets,
/// problems, tray and notes: the puzzle's attributes, its grid, and the XML
/// kept for it.
[[nodiscard]] std::string restText(const Puzzle& puzzle);

/// What a puzzle holds that this version does not read and keeps to write
/// back (decisions 0006 and 0008): the puzzle's, a shape's, a problem's or
/// a solution's unknown attributes and elements.
struct Unrecognized {
  /// Each unknown attribute and each unknown element (with what it holds)
  /// is one.
  std::uint32_t pieces = 0;
  /// The pieces as XML in the elements they stand in, each level indented
  /// two spaces below the one it is in: of those elements only their start
  /// and end tags, with the name a shape or a problem has and a comment
  /// with its label; the unknown elements whole. Empty with no pieces.
  std::string text;
};

/// The unrecognized data of `puzzle` (a merge shows it and lets the user
/// keep or drop it: app/merge.h). `shapeLabels` and `problemLabels`, by
/// place, are the labels the comments give (none past their ends).
[[nodiscard]] Unrecognized unrecognizedData(const Puzzle& puzzle,
                                            const std::vector<std::string>& shapeLabels,
                                            const std::vector<std::string>& problemLabels);

}  // namespace sl::io
