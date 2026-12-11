// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The open report's words and its rule (the file repairs plan, stage B):
/// what each repair made while a file opened says to the user, and when a
/// file is saved at once as it opens. The report itself is io::LoadReport,
/// filled by the reader and finished by the Document's constructor
/// (Document::openReport).

#include "shapelogic/io/puzzle_file.h"

#include <string>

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

}  // namespace sl::app
