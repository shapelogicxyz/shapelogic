// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Merging two puzzle files: the list of what differs between the open
/// puzzle (A, which a merge goes into) and another one (B, which is only
/// read), with what a merge would do with each difference
/// (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md).
///
/// mergePlan() matches A's parts with B's and makes the list: one item for
/// each match and for each part only one puzzle has, with its status, the
/// choices it allows, the default one, and the items it cannot be taken
/// without. The matching, in this order (each step needs those before it):
///
/// - pictures by their bytes;
/// - shapes by uid (decision 0044, amended) where the uid names the shape
///   in either puzzle: where it is more than the hash of the shape's place
///   and element (io::placeMadeShapeUid: a shape of a file without uids is
///   given that one, and two such uids being equal say only "the same
///   place, the same element", which the rules of content settle better);
/// - colors by RGB, then those left at the same place that a shape bears
///   out to be one color recolored (a shape matched by uid with a cell of
///   the one color where the other puzzle's has the other; or two shapes
///   of the same cells, painted alike with the two). Two colors left at one
///   place that no shape bears out are two colors: each copy added its own;
/// - shapes by equal content (shapeContentKey: several alike pair in list
///   order, those with equal attributes and equal names first);
/// - rod sets by equal rules and name;
/// - problems by uid (decision 0044). A uid that in both puzzles is only
///   the hash of the problem's place and build (io::problemUidIsPlaceMade:
///   what a file without uids is given, the same in any two such files of
///   one build) counts only where the two definitions are the same over
///   the parts matched so far; any other, unless the two problems have no
///   shape in common in any role;
/// - shapes by role (the result, the goal and the parts at the same place
///   of two problems matched by uid: the same shape edited), then by the
///   same place and name. Neither pairs two shapes that each carry a uid of
///   their own, and not the same one: those are two shapes, each made in
///   its puzzle, and only equal content makes them one;
/// - rod sets by role (those of two problems matched by uid: the same rod
///   set, its rules changed), then by the same rules under another name.
///   Never by place: a rod set has no uid, and the rod sets two copies each
///   added stand at the same place;
/// - the problems left by equal definition (problemDefinitionText over the
///   matched shapes), then by the same name and place, unless the two each
///   carry a uid of their own and not the same one, or have one uid that
///   did not count above;
/// - for each matched problem its solutions (by their keys, SolutionKeyer:
///   what the solver tells apart, the merge does), its game, its stored
///   Solver settings and its paused solve; and the notes.
///
/// Only what the user sees is compared (decision 0058's amendment of
/// 2026-12-08): a shape or a problem the same in all of it is paired with
/// its equal before a pair the uids made, and no uid, history, unknown
/// attribute, default stored or not, or Solver setting the dialog does not
/// show makes a difference, an item or a word. The merge's step reconciles
/// them (merge_apply.cpp). What a file holds that this version does not
/// read is MergePlan::unrecognized, kept or left out by file
/// (MergeChoices::keepUnrecognizedA and keepUnrecognizedB).
///
/// So by the defaults a merge loses nothing either puzzle has and changes
/// no part of A: what is paired without a uid or equal content to say so
/// is a part that differs, and A's is kept unless B's is chosen. A
/// problem's saved solutions are the same in both only when a merge would
/// change nothing: the same keys, no copy of B with more of its take-apart
/// (takeApartRank; a merge keeps the fuller copy of a solution both have),
/// and results that rank the same (resultsRank).
///
/// A problem's definition counts as the same in both puzzles when its text
/// is equal and every shape it names is matched with one of equal content:
/// a shape renamed, or shown with another picture, is the same piece. On
/// the sliding grid the hole limit is no part of it (a solve sets it).
///
/// The kinds of puzzle with rules of their own. Sliding: a board (a
/// start/goal shape) is matched only with a board; a board added goes above
/// the pieces, which move down the list, and a start or a goal names its
/// piece by a place among the first 255 (SlideMarks::kMaxMark), so what
/// would put one past it is not offered and says why; a paused sliding
/// search is saved under a name made of the pieces' places (searchNameOf),
/// so a board whose adding would move the pieces of a paused problem of A
/// is left out unless chosen. Stacking: a rod set replaced by one of other
/// rules is A's problems' rules changed. Tilted Square: other trays are a
/// refusal of the whole list, and the board is matched with the board.
/// The Paused solves items say where a sliding or stacking search is (the
/// cache folder of the computer that ran it), under which name, and
/// whether Continue finds it here.
///
/// mergePreview() is the dry run: the choices resolved (what a chosen item
/// needs is pulled in), the names B's parts get where A uses theirs, what of
/// A would be replaced, and the summary line. Nothing here changes a
/// document; the merge itself is Document::applyMerge (merge_apply.cpp), which
/// answers with a MergeOutcome.
///
/// The engine words every subject and detail; a front end works nothing
/// out.

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/base/error.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sl::app {

/// What an item of the list is about.
enum class MergeSection : std::uint8_t {
  Shapes,
  Colors,
  Pictures,
  Problems,
  Solutions,     ///< a matched problem's saved solutions and what its solve left
  Games,         ///< a matched problem's game played by hand
  Notes,
  Settings,      ///< a matched problem's stored Solver settings
  PausedSolves,  ///< a matched problem paused in either puzzle
  RodSets,
  Other,         ///< no longer listed: what a file holds that this version does not read is MergeUnrecognized
};

/// How A and B stand on an item.
enum class MergeStatus : std::uint8_t { OnlyA, OnlyB, Equal, Different };

/// What a merge does with an item.
enum class MergeChoice : std::uint8_t {
  KeepA,     ///< A's stays as it is
  TakeB,     ///< B's replaces A's, in place
  KeepBoth,  ///< B's is added beside A's
  Union,     ///< solutions: A's and those of B that A lacks
  Join,      ///< notes: A's, then B's
  Add,       ///< an item only B has: added
  Skip,      ///< an item only B has: left out
};

/// The saved solutions of a matched problem, by key.
struct MergeSolutionCounts {
  std::uint64_t onlyA = 0;
  std::uint64_t onlyB = 0;
  std::uint64_t common = 0;
  /// The saved solutions of B that no longer fit their pieces
  /// (SolutionKeyer::fits): found before the pieces were changed, whether
  /// A has them or not. A merge takes them as they are.
  std::uint64_t staleB = 0;
  /// The solutions both have (among `common`) of which B's copy holds more
  /// of its take-apart (all of it against its summary or none; its summary
  /// against none): a merge keeps the fuller copy, so with these the list
  /// is not the same in both, whatever the keys say.
  std::uint64_t fullerB = 0;
  bool operator==(const MergeSolutionCounts&) const = default;
};

/// One line of the list: a match, or a part only one puzzle has.
struct MergeItem {
  /// Names the item within its plan (its place in MergePlan::items).
  std::uint32_t key = 0;
  MergeSection section = MergeSection::Other;
  MergeStatus status = MergeStatus::Equal;
  /// The part in A and in B, by the two documents' ids: a shape's, a
  /// color's, a rod set's, a problem's (also for a problem's solutions,
  /// game, settings and paused solve); a picture's PuzzleImage::id. None
  /// for the notes.
  std::optional<Id> a;
  std::optional<Id> b;
  /// The problem item a solutions, game, settings or paused solve item
  /// belongs to.
  std::optional<std::uint32_t> parent;
  std::string subject;  ///< "Shape “Heart”", "Problem “Board 2”", "Color C3"
  std::string detail;   ///< "3 cells differ", "here 3, there 5; 2 in common"
  /// The choices the item allows; empty when there is nothing to choose
  /// (an item only A has, an equal one, one that cannot be taken).
  std::vector<MergeChoice> choices;
  /// The default choice: KeepA where there is none to make.
  MergeChoice choice = MergeChoice::KeepA;
  /// The items this one cannot be taken from B without (their keys): the
  /// shapes a problem names, the colors a shape's cells and a problem's
  /// rules use, the pictures a shape shows, a problem's rod set; only those
  /// that A does not already have the same.
  std::vector<std::uint32_t> needs;
  /// A solutions item of two problems with the same definition: its counts.
  std::optional<MergeSolutionCounts> solutions;
  std::vector<std::string> warnings;
};

/// What mergePreview and Document::applyMerge know of an item beyond what
/// the list shows.
struct MergeItemData {
  /// The part's place in A's list and in B's (kNoPlace: not there); a
  /// problem's for the items that belong to one.
  unsigned int placeA = kNoPlace;
  unsigned int placeB = kNoPlace;
  /// The part's name in each puzzle (a sliding board's: the user's part of
  /// it); a picture's has none.
  std::string nameA;
  std::string nameB;
  /// A shape: its cells differ (not only its attributes). A rod set: its
  /// rules differ (not only its name). A problem: its definition differs
  /// (not only its name or settings). A solutions item: its problems'
  /// definitions differ, so each side's solutions go with their own problem.
  bool contentDiffers = false;
  /// A solutions item: the saved solutions in A and in B. A game: its
  /// count of moves in each (0 where not known).
  std::uint64_t countA = 0;
  std::uint64_t countB = 0;
  /// A shape of A: the problem items of A's problems that name it. A rod
  /// set of A: those of the problems that stand on it.
  std::vector<std::uint32_t> usedBy;
  /// A shape: it is a board (a sliding puzzle's start/goal shape, a tilted
  /// tray's board), in B where only B has it. A sliding board added goes
  /// above the pieces, under the user's part of its name.
  bool board = false;
  /// A sliding piece whose cells differ: the problem items of A's problems
  /// whose starts and goals of it go when B's replaces it (they are placed
  /// as the piece is drawn, and are not the piece as B draws it).
  std::vector<std::uint32_t> unmarks;
  /// A sliding board whose cells differ: when B's replaces it, A's problems
  /// on it keep the starts and goals that still fit at the same cells, and
  /// lose the others.
  bool refits = false;
  /// A problem of B: it has a game, which comes with the problem where it
  /// is added (Add, KeepBoth).
  bool bringsGame = false;
};

/// The saved solutions of a matched problem with the same definition in
/// both puzzles: their keys (SolutionKeyer), each side's sorted, for the
/// union a merge makes.
struct MergeSolutionKeys {
  std::uint32_t item = 0;  ///< the solutions item
  /// What the keys take for one solution: what both problems' solves do,
  /// as their two lists together bear it out (commonSymmetry of their
  /// savedSolutionKeys), so no two solutions that differ, in either list
  /// or one in each, share a key. A merge keys what it takes over by the
  /// same.
  SolutionSymmetry symmetry;
  std::vector<MergeKey> a;
  std::vector<MergeKey> b;
};

/// What a puzzle of a merge holds that this version does not read: the
/// data another program that writes .xmpuzzle files (BurrTools) or a newer
/// version of ShapeLogic put there, which the app keeps and writes back
/// unchanged. A merge keeps A's and leaves out B's by default; the user
/// says otherwise for each puzzle (MergeChoices::keepUnrecognizedA and
/// keepUnrecognizedB). No item of the list is about it.
struct MergeUnrecognized {
  /// Each unknown attribute and each unknown element is one
  /// (io::Unrecognized).
  std::uint32_t pieces = 0;
  /// The pieces as XML in the elements they stand in (io::unrecognizedData):
  /// what the dialog's More info shows. Empty with no pieces.
  std::string text;
  /// B's only: its pieces that A lacks where a merge that keeps them puts
  /// them, each with the item whose choice brings it (a part only B has,
  /// added; the solutions of a matched problem, united or taken), or none
  /// where any merge does (the puzzle's own, a matched shape's or
  /// problem's). A solution both have keeps the copy's own.
  std::vector<std::optional<std::uint32_t>> fresh;
};

/// The list of what differs, and what a merge needs to act on it.
struct MergePlan {
  /// A's revision when the list was made: it is a list of that state only.
  std::uint64_t revisionA = 0;
  /// B's, likewise (B is only read, but its owner may change it).
  std::uint64_t revisionB = 0;
  /// B's file name, as the words name it: "Bob.xmpuzzle".
  std::string otherName;
  /// In the order Colors, Pictures, Shapes, Rod sets, Problems (each
  /// followed by its settings, solutions, game and paused solve), Notes,
  /// Other, so that an item comes after those it needs; within a section
  /// A's parts in A's order, then those only B has in B's.
  std::vector<MergeItem> items;
  /// Why nothing can be merged (the grids or the trays differ); the list is
  /// then empty.
  std::optional<std::string> refusal;
  /// What each puzzle holds that this version does not read.
  MergeUnrecognized unrecognizedA;
  MergeUnrecognized unrecognizedB;

  // ---- for the preview and the apply ----
  /// One for each item, at the same place.
  std::vector<MergeItemData> data;
  /// Where B's matched parts stand in A (a part only B has: kNoPlace).
  MergeMaps maps;
  std::vector<MergeSolutionKeys> solutionKeys;
  /// The names A uses: a part of B added under one of them is renamed.
  std::vector<std::string> shapeNamesA;
  std::vector<std::string> problemNamesA;
  std::vector<std::string> rodSetNamesA;
};

/// The choices made: by item key; an item left out keeps its default.
struct MergeChoices {
  std::map<std::uint32_t, MergeChoice> byItem;
  /// The uids and the histories of the parts both puzzles have reconciled
  /// even when the merge changes nothing the user sees, in a step of their
  /// own (MergeOutcome::changed still false). For a merge written to a new
  /// file (the command line's --out): the file is then what this version
  /// writes. Off for the app's, where a step with nothing in it to see
  /// would be an edit the user did not make.
  bool reconcileAlone = false;
  /// Whether the merged puzzle keeps the unrecognized data A holds (when
  /// not, the merge removes it, in its step) and takes in B's.
  bool keepUnrecognizedA = true;
  bool keepUnrecognizedB = false;
};

/// What a merge with these choices would do: also the dry run.
struct MergePreview {
  /// "Adds 3 shapes, 2 problems and 41 solutions; replaces 1 shape; leaves
  /// 2 differences as they are."
  std::string summary;
  /// The items taken though not chosen, because a chosen one needs them.
  std::vector<std::uint32_t> pulledIn;
  /// "Problem “Board 1” of Bob.xmpuzzle is added as “Board 1 (Bob)”".
  std::vector<std::string> renames;
  /// What of A a TakeB replaces, and what follows from it.
  std::vector<std::string> replaces;
  /// The different items left as A has them.
  std::uint32_t differencesLeft = 0;
  /// Every item's choice once the needs are resolved, by item key.
  std::map<std::uint32_t, MergeChoice> resolved;
  /// The name each part of B added under a name A uses gets, by item key.
  std::map<std::uint32_t, std::string> names;
  /// What the summary counts.
  struct Counts {
    std::uint32_t shapes = 0;
    std::uint32_t colors = 0;
    std::uint32_t pictures = 0;
    std::uint32_t rodSets = 0;
    std::uint32_t problems = 0;
    std::uint64_t solutions = 0;
    /// The solutions both puzzles have that come in B's copy, which holds
    /// more of its take-apart (counted under `added` only).
    std::uint64_t takeAparts = 0;
    std::uint32_t games = 0;
    std::uint32_t notes = 0;
    std::uint32_t settings = 0;
    bool operator==(const Counts&) const = default;
  };
  Counts added;
  Counts replaced;
  /// The merge removes A's unrecognized data; it takes in B's that A lacks.
  bool dropsUnrecognizedA = false;
  bool bringsUnrecognizedB = false;
};

/// What Document::applyMerge did.
struct MergeOutcome {
  /// False when the merge changed nothing the user sees (no undo step, no
  /// revision, unless MergeChoices::reconcileAlone made one for the uids):
  /// B held nothing A lacks, or every choice left A as it is.
  bool changed = false;
  /// The preview's summary of the choices as resolved.
  std::string summary;
  /// What was added and what of A was replaced, counted as it was done
  /// (MergePreview's counts say the same beforehand, but for the solutions
  /// in `notMerged`).
  MergePreview::Counts added;
  MergePreview::Counts replaced;
  /// The shapes and problems added, by their new ids in A, in the order
  /// added.
  std::vector<Id> shapes;
  std::vector<Id> problems;
  /// The solutions the merge brought, by problem of A (its id): their ids
  /// in that problem (Solution::getId), in the list's order. A problem
  /// added whole has all of its solutions here.
  std::map<Id, std::vector<Id>> solutions;
  /// The problems of A whose game played by hand the merge set (a problem
  /// added with its game among them): a front end that holds the games
  /// reads these again (Document::playStates).
  std::vector<Id> games;
  /// Solutions of B that were left out because they could not be told to
  /// fill the same cells over A's shapes (SolutionRebaser: a solution that
  /// no longer fits its pieces, of a problem whose shapes' hotspots differ
  /// between the two puzzles).
  std::uint64_t notMerged = 0;
  /// What the merge did that the list did not say: "Problem “Board 1”: the
  /// solve counted 5 solutions; the merge keeps 7".
  std::vector<std::string> notes;
};

/// The list of what differs between A (`a`, the open document) and B (`b`,
/// the other file opened as a document no window shows), `otherName` B's
/// file name for the words. `pageGames`: A's games as the page holds them,
/// in place of the document's own live ones (Document::playStates), for a
/// caller that has not handed them over; null for the document's.
/// InvalidState while either document is solving (a solve writes its
/// problem): pause first. Two puzzles on different grids, or with different
/// trays, give a plan with a refusal and no items.
[[nodiscard]] Result<MergePlan> mergePlan(
    const Document& a, const Document& b, std::string_view otherName,
    const std::vector<Document::PlayState>* pageGames = nullptr);

/// What a merge of `plan` with `choices` would do, changing nothing.
/// InvalidArgument for a choice of an item the plan does not have, or one
/// the item does not allow; InvalidState for a plan with a refusal.
[[nodiscard]] Result<MergePreview> mergePreview(const MergePlan& plan, const MergeChoices& choices);

/// Whose results a merged problem keeps when both have some: a finished
/// solve's (3) over a paused one's (2) over those of a problem edited since
/// its solve (1); 0 for a problem never solved. The solutions lists of two
/// problems are the same only when neither solve is further than the other.
[[nodiscard]] int resultsRank(const Problem& problem);

/// How much of a take-apart a solution holds: all of it (2), its summary
/// (1), none (0). Of a solution both puzzles have a merge keeps the copy
/// with more.
[[nodiscard]] int takeApartRank(const Solution& solution);

/// The API's and the reports' names of the enums: "shapes", "onlyB",
/// "keepBoth".
[[nodiscard]] std::string_view toString(MergeSection section);
[[nodiscard]] std::string_view toString(MergeStatus status);
[[nodiscard]] std::string_view toString(MergeChoice choice);

}  // namespace sl::app
