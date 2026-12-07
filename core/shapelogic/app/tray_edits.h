// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// A Tilted Square puzzle's tray commands of a document (decision 0045),
/// the trying of every placement of its tray and of its other tilts
/// (decision 0056), apart from document.h
/// (cleanup item 21.6): only their engine methods and their tests include
/// this header. What every command does on a tilted puzzle (the board kept
/// as it is, a piece kept on whole cells) and the tray's queries
/// (Document::tilted, fitsTray, trayLayout, trayPlacements, otherTilts)
/// stay in the Document, which the generic commands and the queries read.

#include "shapelogic/app/document.h"
#include "shapelogic/app/placement_fit.h"
#include "shapelogic/app/tilt_fit.h"
#include "shapelogic/base/error.h"
#include "shapelogic/model/tilted_tray.h"
#include "shapelogic/solve/solve_session.h"

#include <array>
#include <vector>

namespace sl::app {

/// The tray of a Tilted Square puzzle and the counting of its boards. Each
/// is refused (Unsupported) without a tray. Made where it is used, on a
/// document that outlives it: `TrayEdits(doc).setTray(...)`.
class TrayEdits {
 public:
  /// The commands of `doc`.
  explicit TrayEdits(Document& doc) : d_(doc) {}

  /// Sets the tray's settings (tray.set): the board is made again, every
  /// piece is given the new size and moved by whole cells to the place
  /// nearest its old one where all its cells are whole (a piece with no
  /// such place stays, centered on its old place, and fitsTray() tells).
  /// With the best placement the shift is worked out; a custom one is put
  /// in its canonical form. The solutions go. One undo step; refused
  /// while anything is solved, when the tray is not valid(), and when a
  /// piece is larger than the new board (InvalidArgument, naming it).
  Result<void> setTray(tilted::Tray tray);
  /// Makes the tray's squares `squares` ({x, y}, each inside the tray)
  /// walls, or open again (tray.setWalls); the rest as setTray(). Returns
  /// how many squares changed; none, no step.
  Result<unsigned int> setTrayWalls(const std::vector<std::array<unsigned int, 2>>& squares,
                                    bool wall);

  /// Counts the assemblies of a problem's pieces on every board of
  /// Document::trayPlacements() (tray.fitPlacements), on a thread of its
  /// own and on a copy of the shapes and the problem: the document is not
  /// changed. `options` are the solve's (the pieces turned over or not,
  /// the threads). Refused (InvalidState) while the problem is being
  /// solved, analysed or tried already, and in a group of edits;
  /// InvalidArgument when the problem has no pieces. While it lasts the
  /// document is frozen as while solving (decision 0011), so what it counts
  /// stays what the document holds. Returns the number of boards.
  Result<unsigned int> fitPlacementsStart(Id problem, const SolveOptions& options);
  /// Asks a fit to stop; what it counted is kept. Does not wait.
  Result<void> fitPlacementsStop(Id problem);
  /// Where it stands: running; or, once Document::poll() has seen it end,
  /// how the last one ended (inactive, kept until the next one starts or
  /// the tray, a piece or the problem changes, or its solve is reset);
  /// inactive with no boards when there is none.
  [[nodiscard]] Result<PlacementFitProgress> fitPlacementsProgress(Id problem) const;
  /// A fit of the problem exists: running, or ended and not yet seen by
  /// Document::poll().
  [[nodiscard]] bool fittingPlacements(Id problem) const;

  /// Tries a problem's pieces at the other tilts of the tray (tray.tiltsStart,
  /// decision 0056; TiltFit), on a thread of its own and on a copy of the
  /// shapes and the problem. What Document::poll() starts by itself when a
  /// tilted problem's solve ends finished, started by hand: for a problem
  /// solved with that turned off, or a try that was stopped. The tilts the
  /// problem holds a finished result of are kept and the others tried (all
  /// of them when every one is finished); each tilt's result goes into the
  /// problem as the tilt ends (Document::poll()), and they are dropped with
  /// the problem's solutions. `options` are the solve's (the pieces turned
  /// over or not, the threads, how many assemblies are kept to show).
  /// Refused as fitPlacementsStart() is; while it lasts the document is
  /// frozen as while solving (decision 0011). One undo step, "Try other
  /// tilts P1", as a take-apart's: undo takes the results out and gives
  /// back those they replaced. Returns the number of tilts to try.
  Result<unsigned int> tiltsStart(Id problem, const SolveOptions& options,
                                  const TiltLimits& limits = {});
  /// Asks a try of the other tilts to stop; the tilts finished are kept,
  /// the one under way keeps what it found, not finished. Does not wait.
  Result<void> tiltsStop(Id problem);
  /// Where it stands: running; or, with none, every tilt as the problem
  /// holds it (Document::otherTilts) and how the last try ended (kept until
  /// the next one starts).
  [[nodiscard]] Result<TiltFitProgress> tiltsProgress(Id problem) const;
  /// A try of the problem's other tilts exists: running, or ended and its
  /// last result not yet taken in by Document::poll().
  [[nodiscard]] bool tryingTilts(Id problem) const;

 private:
  /// The common end of setTray() and setTrayWalls().
  Result<void> applyTray(tilted::Tray next, const char* label);

  Document& d_;
};

}  // namespace sl::app
