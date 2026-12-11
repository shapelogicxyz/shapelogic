// SPDX-License-Identifier: GPL-3.0-or-later
// document.* and edit.* (api/document.json).
#include "convert.h"
#include "engine.h"

#include "shapelogic/io/gzip_file.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace sl::engine {

namespace {

// A rescue copy's base (document.saveRescue's), given only with `dirty`.
std::optional<std::string> readChangeBase(Params& p, bool dirty) {
  std::optional<std::string> base = p.optString("base");
  if (base && !dirty) {
    p.fail("'base' goes only with 'dirty' (a rescue copy reopened)");
  }
  return base;
}

// A rescue copy's first save question, as its record kept it (given only
// with `dirty`).
std::optional<app::FirstSave> readFirstSave(Params& p, bool dirty) {
  std::optional<app::FirstSave> question = p.optChoice("firstSave", firstSaveNames());
  if (question && !dirty) {
    p.fail("'firstSave' goes only with 'dirty' (a rescue copy reopened)");
  }
  return question;
}

// A document opened as a rescue copy (`dirty`): unsaved until saved, and
// compared with the base the copy carried when it is given (one that does
// not fit leaves the changes not known: no error), before any solve; the
// first save asks what the record says it asked (a base carries it too).
void reopened(app::Document& d, bool dirty, const std::optional<std::string>& base,
              std::optional<app::FirstSave> firstSave) {
  if (base) {
    (void)d.adoptChangeBase(*base);
  } else if (dirty) {
    d.markUnsaved();
  }
  if (firstSave) {
    d.setFirstSave(*firstSave);
  }
}

Reply documentNew(State& s, Params& p) {
  const GridKind grid = p.choice("grid", gridNames());
  const bool tilted = p.has("tray");
  const Json none;
  const Json& given = tilted ? p.value("tray") : none;
  SLE_CHECK(p.finish());
  const app::DocumentSettings settings{s.settings.undoDepth};
  if (tilted) {
    // a Tilted Square puzzle: a cube-grid puzzle with a tray (decision 0045)
    if (grid != GridKind::Bricks) {
      return coreError(Errc::InvalidArgument, "a tilted tray is for the bricks grid");
    }
    RpcResult<tilted::Tray> tray = readTraySettings(given, tilted::Tray{});
    if (!tray) {
      return std::unexpected(tray.error());
    }
    SLE_TRY(app::Document doc, app::Document::newTilted(std::move(*tray), settings));
    s.replaceDocument(std::move(doc), std::nullopt);
    return snapshot(s);
  }
  s.replaceDocument(app::Document(grid, settings), std::nullopt);
  return snapshot(s);
}

Reply documentOpen(State& s, Params& p) {
  const std::string path = p.string("path");
  // the file the document stands for: the one read, unless `as` names
  // another or (null) none, as a rescue copy reopens (cleanup item 10.11)
  std::optional<std::filesystem::path> file = std::filesystem::path(path);
  if (p.has("as")) {
    const Json& as = p.value("as");
    if (as.is_null()) {
      file = std::nullopt;
    } else if (as.is_string() && !as.get<std::string>().empty()) {
      file = std::filesystem::path(as.get<std::string>());
    } else {
      p.fail("'as' must be a file's path or null");
    }
  }
  const bool dirty = p.optBoolean("dirty", false);
  const std::optional<std::string> base = readChangeBase(p, dirty);
  const std::optional<app::FirstSave> firstSave = readFirstSave(p, dirty);
  SLE_CHECK(p.finish());
  SLE_TRY(app::Document d,
          app::Document::open(path, app::DocumentSettings{s.settings.undoDepth}));
  reopened(d, dirty, base, firstSave);
  // (a document that stands for another file than the one read, or for
  // none, is never written as it opens: a rescue copy, a backup; one that
  // stands for none is not unsaved by what opening dropped or converted)
  if (!file) {
    d.openedUntitled();
  } else if (*file != std::filesystem::path(path)) {
    d.openedAsCopy();
  }
  s.replaceDocument(std::move(d), std::move(file));
  return openedSnapshot(s);
}

Reply documentOpenBytes(State& s, Params& p) {
  const std::string data = p.string("data");
  const std::optional<std::string> path = p.optString("path");
  const bool dirty = p.optBoolean("dirty", false);
  const std::optional<std::string> base = readChangeBase(p, dirty);
  const std::optional<app::FirstSave> firstSave = readFirstSave(p, dirty);
  SLE_CHECK(p.finish());
  const std::optional<std::string> bytes = base64Decode(data);
  if (!bytes) {
    return coreError(Errc::InvalidArgument, "'data' is not base64");
  }
  if (path && path->empty()) {
    return coreError(Errc::InvalidArgument, "'path' is empty");
  }
  SLE_TRY(app::Document d,
          app::Document::openBytes(*bytes, app::DocumentSettings{s.settings.undoDepth}));
  reopened(d, dirty, base, firstSave);
  // bytes that stand for no file are saved by no save on open, and are not
  // unsaved by what opening them dropped or converted (an example, a file
  // dropped in)
  if (!path) {
    d.openedUntitled();
  }
  s.replaceDocument(std::move(d),
                    path ? std::optional<std::filesystem::path>(*path) : std::nullopt);
  return openedSnapshot(s);
}

Reply documentImport(State& s, Params& p) {
  const app::ImportFormat format = p.choice("format", importFormatNames());
  const std::optional<std::string> path = p.optString("path");
  const std::optional<std::string> data = p.optString("data");
  SLE_CHECK(p.finish());
  if (path.has_value() == data.has_value()) {
    return coreError(Errc::InvalidArgument, "give the file's 'path' or its 'data', one of the two");
  }
  const app::DocumentSettings settings{s.settings.undoDepth};
  Result<app::Document> d = [&]() -> Result<app::Document> {
    if (path) {
      return app::Document::importFile(format, *path, settings);
    }
    const std::optional<std::string> bytes = base64Decode(*data);
    if (!bytes) {
      return fail(Errc::InvalidArgument, "'data' is not base64");
    }
    return app::Document::importBytes(format, *bytes, settings);
  }();
  SLE_CHECK(d);
  // no path: Save must not write over the other program's file
  s.replaceDocument(std::move(*d), std::nullopt);
  return openedSnapshot(s);
}

Reply documentExportPuzzlecad(State& s, Params& p) {
  const std::optional<app::Id> problem = p.optId("problem", IdKind::Problem);
  const std::string name = p.optString("name").value_or("");
  io::PuzzlecadOptions options;
  options.copies = p.optBoolean("copies", false);
  options.tray = p.optBoolean("tray", false);
  options.lip = static_cast<unsigned int>(p.optInteger("lip", 0, 0, kMaxLip));
  std::vector<app::Id> shapes;
  if (p.has("shapes")) {
    shapes = readShapeIds(p, p.value("shapes"));
    // (a list that is none failed first)
    if (problem) {
      p.fail("give 'problem' or 'shapes', not both");
    }
  }
  SLE_CHECK(p.finish());
  for (const app::Id id : shapes) {
    SLE_TRY(const unsigned int index, s.document().shapeIndex(id));
    options.shapes.push_back(index);
  }
  // the name goes into a comment line of the file
  SLE_CHECK(checkFileName(name));
  // the puzzle's file, or the export's when it has none (cb_Export_Scad)
  const std::string source = s.path ? s.path->string() : name;
  SLE_TRY(std::string text, s.document().exportPuzzlecad(problem, source, options));
  return Json{{"text", std::move(text)}};
}

Reply documentConvertGrid(State& s, Params& p) {
  const GridKind grid = p.choice("grid", gridNames());
  SLE_CHECK(p.finish());
  SLE_TRY(app::Document d, s.document().convertGrid(grid));
  // the original kept the file name (cb_Convert): Save writes there
  const std::optional<std::filesystem::path> path = s.path;
  s.replaceDocument(std::move(d), path);
  return snapshot(s);
}

Reply documentSave(State& s, Params& p) {
  const std::optional<std::string> given = p.optString("path");
  const std::optional<std::int64_t> revision =
      p.maybeInteger("revision", 0, std::numeric_limits<std::int64_t>::max());
  SLE_CHECK(p.finish());
  // the save is of the document the caller saw: one opened since (a call
  // ahead of this one) is not its puzzle, and is never written over its
  // file by this save (not_found: that document is gone)
  if (revision && (static_cast<std::uint64_t>(*revision) < s.documentSince() ||
                   static_cast<std::uint64_t>(*revision) > s.revision())) {
    return coreError(Errc::NotFound, "the document is not the one of that revision");
  }
  if (!given && !s.path) {
    return coreError(Errc::InvalidArgument, "the document has no file yet: give a path");
  }
  const std::filesystem::path path = given ? std::filesystem::path(*given) : *s.path;
  SLE_TRY(const app::SaveReport report, s.document().save(path));
  s.path = path;
  // how each problem whose solve runs (or stood at a save point) was
  // written, for the words of whoever saved
  Json solving = Json::array();
  for (const app::SavedSolve& saved : report.solving) {
    solving.push_back(savedSolveJson(saved));
  }
  return Json{{"revision", s.revision()}, {"path", path.string()}, {"solving", std::move(solving)}};
}

Reply documentSaveBytes(State& s, Params& p) {
  SLE_CHECK(p.finish());
  SLE_TRY(const std::string bytes, s.document().saveBytes());
  return Json{{"data", base64Encode(bytes)}};
}

Reply documentSaveRescue(State& s, Params& p) {
  const std::string path = p.string("path");
  const auto revision =
      static_cast<std::uint64_t>(p.integer("revision", 0, std::numeric_limits<std::int64_t>::max()));
  SLE_CHECK(p.finish());
  // the copy is of the document the caller saw: one opened since (a call
  // ahead of this one, or a new engine after a crash) is not its puzzle
  if (revision < s.documentSince() || revision > s.revision()) {
    return coreError(Errc::InvalidState, "the document is not the one of that revision");
  }
  // the bytes and the base the copy carries, of the document as these bytes
  // hold it (a problem whose solve runs as its save copy has it; the base
  // empty when the changes are not known)
  SLE_TRY(app::WrittenBytes written, s.document().writeBytes(true));
  // compressed (cleanup item 4.5: plain XML over about 48 MiB came back
  // from saveBytes in base64 longer than the 64 MiB line the engine reads),
  // at the fast level: the copy is written after every change, on the
  // thread that answers the edits, and level 9 took about as long again as
  // writing the XML
  SLE_CHECK(io::writeFileWhole(path, io::gzipCompress(written.bytes, io::kGzipFast)));
  // the first save's question goes into the copy's record too, for a copy
  // whose base is empty (not known, or past its longest)
  return Json{{"revision", s.revision()},
              {"base", std::move(written.base)},
              {"firstSave", firstSaveJson(s.document().firstSave())}};
}

Reply documentGet(State& s, Params& p) {
  SLE_CHECK(p.finish());
  return snapshot(s);
}

Reply documentChanges(State& s, Params& p) {
  app::ChangeQuery query;
  query.limit = static_cast<unsigned int>(
      p.optInteger("limit", app::kDefaultChangeLimit, 0, app::kMaxChangeLimit));
  SLE_CHECK(p.finish());
  // the folders a paused search is saved in, as the solves are given them
  query.slideFolder = s.settings.slideFolder;
  query.panexFolder = s.settings.panexFolder;
  return unsavedChangesJson(s.document().unsavedChanges(query), s.revision());
}

Reply documentPlayStates(State& s, Params& p) {
  SLE_CHECK(p.finish());
  Json list = Json::array();
  for (app::Document::PlayState& st : s.document().playStates()) {
    Json j{{"problem", formatId(IdKind::Problem, st.problem)},
           {"text", std::move(st.game.text)},
           {"saved", st.saved}};
    // the counts are not known of a v2.3 file's game
    if (st.game.moves >= 0) {
      j["moves"] = st.game.moves;
      j["at"] = st.game.at;
    }
    list.push_back(std::move(j));
  }
  return Json{{"play", std::move(list)}};
}

// a game as the page sends it: {text, moves, at}, or null for none
std::optional<PlayGame> readPlayGame(Params& p) {
  const Json& given = p.value("game");
  if (given.is_null()) {
    return std::nullopt;
  }
  if (!given.is_object()) {
    p.fail("'game' must be {text, moves, at} or null");
    return std::nullopt;
  }
  Params g(given);
  PlayGame game{g.string("text"), g.integer("moves", 0, Problem::kMaxPlayMoves),
                g.integer("at", 0, Problem::kMaxPlayMoves)};
  if (RpcResult<void> e = g.finish(); !e) {
    p.fail("game: " + e.error().message);
    return std::nullopt;
  }
  if (game.text.empty()) {
    p.fail("game: 'text' cannot be empty");
  }
  return game;
}

Reply documentSetPlayState(State& s, Params& p) {
  const app::Id problem = p.id("problem", IdKind::Problem);
  const auto revision =
      static_cast<std::uint64_t>(p.integer("revision", 0, std::numeric_limits<std::int64_t>::max()));
  std::optional<PlayGame> game = readPlayGame(p);
  SLE_CHECK(p.finish());
  // a game sent for the document the page saw: one opened since has a
  // problem of the same id that is not its problem
  if (revision < s.documentSince() || revision > s.revision()) {
    return coreError(Errc::InvalidState, "the document is not the one of that revision");
  }
  // no edit: no revision and no document.changed
  SLE_CHECK(s.document().setPlayState(problem, std::move(game)));
  return Json{{"unsaved", s.document().playUnsaved()}};
}

Reply documentSetNotes(State& s, Params& p) {
  std::string text = p.string("text");
  SLE_CHECK(p.finish());
  SLE_CHECK(s.document().setNotes(text));
  return s.changed();
}

Reply editUndo(State& s, Params& p) {
  SLE_CHECK(p.finish());
  SLE_CHECK(s.document().undo());
  return s.changed();
}

Reply editRedo(State& s, Params& p) {
  SLE_CHECK(p.finish());
  SLE_CHECK(s.document().redo());
  return s.changed();
}

Reply editHistory(State& s, Params& p) {
  SLE_CHECK(p.finish());
  const app::HistoryInfo h = s.document().history();
  return Json{{"undo", h.undo}, {"redo", h.redo}};
}

Reply editBegin(State& s, Params& p) {
  std::string label = p.optString("label").value_or("Edit");
  SLE_CHECK(p.finish());
  SLE_CHECK(s.document().beginGroup(std::move(label)));
  return Json::object();
}

Reply editEnd(State& s, Params& p) {
  SLE_CHECK(p.finish());
  SLE_CHECK(s.document().endGroup());
  return s.changed();
}

}  // namespace

void addDocumentMethods(MethodTable& t) {
  t["document.new"] = documentNew;
  t["document.open"] = documentOpen;
  t["document.openBytes"] = documentOpenBytes;
  t["document.import"] = documentImport;
  t["document.exportPuzzlecad"] = documentExportPuzzlecad;
  t["document.convertGrid"] = documentConvertGrid;
  t["document.save"] = documentSave;
  t["document.saveBytes"] = documentSaveBytes;
  t["document.saveRescue"] = documentSaveRescue;
  t["document.get"] = documentGet;
  t["document.changes"] = documentChanges;
  t["document.playStates"] = documentPlayStates;
  t["document.setPlayState"] = documentSetPlayState;
  t["document.setNotes"] = documentSetNotes;
  t["edit.undo"] = editUndo;
  t["edit.redo"] = editRedo;
  t["edit.history"] = editHistory;
  t["edit.begin"] = editBegin;
  t["edit.end"] = editEnd;
}

}  // namespace sl::engine
