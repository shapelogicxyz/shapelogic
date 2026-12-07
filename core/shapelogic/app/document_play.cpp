// SPDX-License-Identifier: GPL-3.0-or-later
// The Play tab's games held by the document (decision 0039, amended): the
// live game of each problem as the page last handed it, beside the
// problems and outside the undo history, and the file's games it is
// compared with (playUnsaved). The writers are given the live games
// (liveGames), so a Problem is never written beside a run.
#include "shapelogic/app/document.h"

#include "shapelogic/app/document_internal.h"
#include "shapelogic/base/fnv1a.h"
#include "shapelogic/model/problem.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sl::app {

namespace {

// a game's line breaks as a file read back gives them: an XML reader
// turns CR LF and a lone CR into LF, so a text kept with CR would differ
// from the same game read back from the file it was saved in
void lineBreaksAsRead(std::string& text) {
  if (text.find('\r') == std::string::npos) {
    return;
  }
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); i++) {
    if (text[i] != '\r') {
      out.push_back(text[i]);
    } else if (i + 1 >= text.size() || text[i + 1] != '\n') {
      out.push_back('\n');
    }
  }
  text = std::move(out);
}

// a game's text as the file's games keep it: its hash, never the text
std::uint64_t textHash(std::string_view text) {
  Fnv1a h;
  for (const char c : text) {
    h.u8(static_cast<std::uint8_t>(c));
  }
  return h.value();
}

}  // namespace

void Document::takeFilePlay() {
  play_.clear();
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    const PlayGame& game = puzzle_->getProblem(i).getPlayState();
    if (!game.text.empty()) {
      play_[ids_.problems[i]] = game;
    }
  }
  filePlayFromLive();
}

void Document::filePlayFromLive() {
  std::map<Id, FileGame> file;
  for (const Id id : ids_.problems) {
    const auto it = play_.find(id);
    if (it != play_.end()) {
      file[id] = FileGame{textHash(it->second.text), it->second.moves};
    }
  }
  playFile_ = std::move(file);
}

io::PlayGames Document::liveGames() const {
  io::PlayGames games(ids_.problems.size(), nullptr);
  for (unsigned int i = 0; i < ids_.problems.size(); i++) {
    const auto it = play_.find(ids_.problems[i]);
    if (it != play_.end()) {
      games[i] = &it->second;
    }
  }
  return games;
}

std::map<Id, LiveGame> Document::liveGameDigests() const {
  std::map<Id, LiveGame> games;
  for (const Id id : ids_.problems) {
    const auto it = play_.find(id);
    if (it != play_.end()) {
      games[id] = LiveGame{textHash(it->second.text), it->second.moves, it->second.at};
    }
  }
  return games;
}

bool Document::playSaved(Id problem) const {
  const auto live = play_.find(problem);
  if (!playFile_) {
    // the file's games not known: a live game is not the file's
    return live == play_.end();
  }
  const auto file = playFile_->find(problem);
  if (live == play_.end() || file == playFile_->end()) {
    return live == play_.end() && file == playFile_->end();
  }
  return file->second == FileGame{textHash(live->second.text), live->second.moves};
}

std::vector<Document::PlayState> Document::playStates() const {
  std::vector<PlayState> out;
  for (const Id id : ids_.problems) {
    const auto it = play_.find(id);
    if (it != play_.end()) {
      out.push_back(PlayState{id, it->second, playSaved(id)});
    }
  }
  return out;
}

Result<bool> Document::setPlayState(Id problem, std::optional<PlayGame> game) {
  if (Result<unsigned int> index = problemIndex(problem); !index) {
    return std::unexpected(index.error());
  }
  if (game) {
    lineBreaksAsRead(game->text);
    if (game->text.empty()) {
      return fail(Errc::InvalidArgument, "a game needs its text");
    }
    if (game->text.size() > Problem::kMaxPlayStateBytes) {
      return fail(Errc::InvalidArgument, "the game is too long to keep with the puzzle");
    }
    if (Result<void> r = checkText(game->text, false, "a game"); !r) {
      return std::unexpected(r.error());
    }
    if ((game->moves < 0) != (game->at < 0) || game->moves < -1 || game->at < -1) {
      return fail(Errc::InvalidArgument, "a game's counts are both known or both not");
    }
    if (game->moves > Problem::kMaxPlayMoves || game->at > game->moves) {
      return fail(Errc::InvalidArgument, "a game shows at most its own moves");
    }
  }
  // the map is the document's, touched on its owner's thread alone: a run
  // holds its problem, never play_
  const auto it = play_.find(problem);
  if (!game) {
    if (it == play_.end()) {
      return false;
    }
    play_.erase(it);
    playSends_++;
    return true;
  }
  if (it != play_.end() && it->second == *game) {
    return false;
  }
  play_[problem] = std::move(*game);
  playSends_++;
  return true;
}

bool Document::playUnsaved() const {
  for (const Id id : ids_.problems) {
    if (!playSaved(id)) {
      return true;
    }
  }
  return false;
}

}  // namespace sl::app
