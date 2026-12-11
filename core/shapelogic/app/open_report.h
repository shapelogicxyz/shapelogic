// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The open report's words and its rule (the file repairs plan, stage B):
/// what each repair made while a file opened says to the user, and when a
/// file is saved at once as it opens. The report itself is io::LoadReport,
/// filled by the reader and finished by the Document's constructor
/// (Document::openReport).

#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/io/puzzle_file.h"

#include <string>
#include <vector>

namespace sl::app {

/// What a repair says, with its count: "3 problems given a uid", "Opened
/// without its tray: a shape does not fit it (Save removes the tray from the
/// file)". A sentence without its full stop, as the list of changes words
/// an entry of no part (unsaved_changes.h); a loss says what Save does.
[[nodiscard]] std::string repairText(const io::Repair& repair);

/// Whether a file with this report is saved at once as it opens
/// (Document::saveOnOpen, which adds that the document stands for the file
/// it read): one this build or an older ShapeLogic wrote, whose repairs are
/// all cleanups, at least one. A loss shows the unsaved mark instead, a
/// conversion is a BurrTools file's, and a BurrTools file or a newer
/// version's is written only by a Save the user makes.
[[nodiscard]] bool savesOnOpen(const io::LoadReport& report);

/// What a BurrTools file's entry of the list of changes says
/// (FileOrigin::BurrTools): the next save writes ShapeLogic's format over
/// it.
[[nodiscard]] std::string burrToolsText();

/// What of the report leaves the file's document unsaved as it opens (the
/// plan's stage C; Document::dirty), each an entry of the list of changes
/// (ChangeKind::Opened): a BurrTools file (burrToolsText), then each loss
/// (something the file holds that a save removes from it) and each
/// conversion, in the report's order, by repairText. Empty for a file whose
/// repairs are cleanups alone (it is saved as it opens instead:
/// savesOnOpen) and for one with none.
[[nodiscard]] std::vector<OpenedChange> openedChanges(const io::LoadReport& report);

/// The question the first save of a file with this report asks (FirstSave):
/// BurrTools for a BurrTools file, Newer for a newer version's, None for
/// any other.
[[nodiscard]] FirstSave firstSaveOf(const io::LoadReport& report);

}  // namespace sl::app
