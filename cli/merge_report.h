// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What shapelogic_cli --merge prints: the list of what differs between two
/// puzzles (app::mergePlan), what the merge does with each item, and the
/// dry run's summary (app::mergePreview), as text or as JSON. Every subject,
/// detail, warning and summary is the core's, printed as it words them.

#include "shapelogic/app/merge.h"

#include <string>
#include <string_view>

namespace sl::cli {

/// A JSON string: quotes, backslashes and control characters escaped (UTF-8
/// passes as it is). The --swaps report's too.
[[nodiscard]] std::string jsonString(std::string_view text);

/// The report as text: a header naming the two files, then by section each
/// item with its status, its subject and detail, the choice the merge makes
/// (after the needs) and the others it allows, and its warnings; then what
/// was pulled in, the renames, what is replaced, and the summary line.
/// A line for each file that holds unrecognized data
/// (app::MergeUnrecognized): how many pieces, and whether the merge keeps
/// them (`choices`); with `showUnrecognized` the data itself below it.
/// `nameA`: the open puzzle's file name.
[[nodiscard]] std::string mergeReportText(const app::MergePlan& plan,
                                          const app::MergePreview& preview,
                                          std::string_view nameA,
                                          const app::MergeChoices& choices,
                                          bool showUnrecognized);

/// The same as one JSON object, in the engine's API's fields and names
/// (api/merge.json; its revisions are the open document's own):
/// {"plan": MergePlan, "preview": MergePreview}, and "outcome" (MergeOutcome
/// without its revision) when the merge was made (`outcome` not null).
/// `preview` may be null (a plan with a refusal has none).
[[nodiscard]] std::string mergeReportJson(const app::MergePlan& plan,
                                          const app::MergePreview* preview,
                                          const app::MergeOutcome* outcome);

}  // namespace sl::cli
