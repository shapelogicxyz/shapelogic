// SPDX-License-Identifier: GPL-3.0-or-later
// The dispatcher and the run loop of shapelogic_engine (decision 0012).
#include "engine.h"

#include "app_log.h"
#include "convert.h"

#include "shapelogic/app/tray_edits.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/base/search_memory.h"
#include "shapelogic/base/system.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace sl::engine {

// ---- state ------------------------------------------------------------------------------

std::string Settings::defaultSlideFolder() {
  // as the CLI: the variable before the cache folder (the tests give each
  // engine a folder of its own this way; the app sets its folders itself)
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  return defaultSearchFolder(std::getenv("SHAPELOGIC_SLIDE_DIR"), userCacheDirectory(), "sliding");
}

std::string Settings::defaultPanexFolder() {
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  return defaultSearchFolder(std::getenv("SHAPELOGIC_PANEX_DIR"), userCacheDirectory(), "panex");
}

std::uint64_t Settings::searchMemoryBytes() const {
  // the setting, or half the machine's (the GUI's Enable High Memory,
  // which the setting replaced)
  return searchMemoryGB > 0 ? static_cast<std::uint64_t>(searchMemoryGB * 1e9)
                            : memoryBudget(0, true);
}

namespace {

// SHAPELOGIC_TEST_SLIDE_FLUSH_MS: milliseconds, up to a minute; 0 when it is
// not set or not a number in that range.
std::uint32_t testFlushPace() {
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  const char* text = std::getenv("SHAPELOGIC_TEST_SLIDE_FLUSH_MS");
  if (text == nullptr) {
    return 0;
  }
  std::uint32_t ms = 0;
  const std::string_view v(text);
  const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), ms);
  return ec == std::errc() && end == v.data() + v.size() && ms <= 60'000 ? ms : 0;
}

// SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING: 1 turns it on; anything else, or
// nothing, leaves it off.
bool keepNothingAsked() {
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  const char* text = std::getenv("SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING");
  return text != nullptr && std::string_view(text) == "1";
}

}  // namespace

State::State(Output& output, std::ostream& logs, const MethodTable& table)
    : out(output),
      log(logs),
      methods(table),
      memory(std::make_shared<MemoryShare>(settings.searchMemoryBytes())),
      doc(std::in_place, GridKind::Bricks),
      testFlushPaceMs(testFlushPace()),
      testKeepNothing(keepNothingAsked()) {}

bool State::stopExplorerBuild(std::uint64_t handle) {
  const auto it = explorerBuilds.find(handle);
  if (it == explorerBuilds.end()) {
    return false;
  }
  it->second.build->stop();
  stoppedBuilds.push_back(std::move(it->second.build));
  explorerBuilds.erase(it);
  return true;
}

bool State::stopSwapJob(app::Id problem) {
  const auto it = swapJobs.find(problem);
  if (it == swapJobs.end()) {
    return false;
  }
  it->second.search->stop();
  queuedEvents.emplace_back("solution.swapsEnded",
                            Json{{"problem", formatId(IdKind::Problem, problem)},
                                 {"limit", it->second.asked.limit},
                                 {"stopped", true},
                                 {"failure", nullptr},
                                 {"found", nullptr}});
  stoppedSwaps.push_back(std::move(it->second.search));
  swapJobs.erase(it);
  return true;
}

void State::replaceDocument(app::Document d, std::optional<std::filesystem::path> from) {
  // the old document's work ends with it: tell the problems whose work the
  // events were reporting (after the reply, as events of this request)
  for (const auto& [id, w] : watches) {
    const std::string problem = formatId(IdKind::Problem, id);
    if (w.state != SolveState::Idle || w.launched) {
      queuedEvents.emplace_back("solve.state", Json{{"problem", problem}, {"state", "idle"}});
    }
    if (w.analysing) {
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
      const Result<app::AnalyseProgress> a = doc->analyseProgress(id);
      if (a) {
        queuedEvents.emplace_back("solution.analyseEnded",
                                  Json{{"problem", problem},
                                       {"total", a->total},
                                       {"done", a->done},
                                       {"separated", a->separated},
                                       {"stopped", true},
                                       {"failure", a->failure ? Json(*a->failure) : Json(nullptr)}});
      }
    }
    if (w.fitting) {
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
      const Result<app::PlacementFitProgress> f = app::TrayEdits(*doc).fitPlacementsProgress(id);
      if (f) {
        Json ended = placementFitJson(*f);
        ended["problem"] = problem;
        ended["stopped"] = true;
        queuedEvents.emplace_back("tray.fitEnded", std::move(ended));
      }
    }
    // (a try the document started itself is watched from the poll after)
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
    if (w.tilting || app::TrayEdits(*doc).tryingTilts(id)) {
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
      const Result<app::TiltFitProgress> t = app::TrayEdits(*doc).tiltsProgress(id);
      if (t) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
        Json ended = tiltsJson(*doc, id, *t);
        ended["problem"] = problem;
        ended["stopped"] = true;
        queuedEvents.emplace_back("tray.tiltsEnded", std::move(ended));
      }
    }
  }
  // revisions go on from the old document's
  revisionBase_ = revision() + 1;
  playbacks.clear();
  assemblyExplorers.clear();
  movementExplorers.clear();
  // the handles go with the document, the ones still being prepared too
  // (no explore.ready follows): their builds are stopped, not waited for
  while (!explorerBuilds.empty()) {
    (void)stopExplorerBuild(explorerBuilds.begin()->first);
  }
  // the comparisons of the old document's solutions end with it, told
  // (stopped), not waited for
  while (!swapJobs.empty()) {
    (void)stopSwapJob(swapJobs.begin()->first);
  }
  swapsKept.clear();
  pageOrders.clear();
  meshes.clear();
  watches.clear();
  merge.reset();
  doc.reset();
  doc.emplace(std::move(d));
  doc->setSettings(app::DocumentSettings{settings.undoDepth});
  path = std::move(from);
  announced = revision();
}

Json State::sendFrame(const FrameBuilder& frame) {
  if (inNotification) {
    throw std::runtime_error("a notification cannot receive a frame: send the request with an id");
  }
  return frame.describe(out.frame(frame.bytes()));
}

void State::flushEvents() {
  for (auto& [method, params] : queuedEvents) {
    out.notify(method, std::move(params));
  }
  queuedEvents.clear();
}

// ---- the dispatcher ---------------------------------------------------------------------

Engine::Engine(std::ostream& out, std::ostream& log)
    : out_(out), log_(log), state_(out_, log_, methods_) {
  addEngineMethods(methods_);
  addDocumentMethods(methods_);
  addShapeMethods(methods_);
  addColorMethods(methods_);
  addProblemMethods(methods_);
  addSolveMethods(methods_);
  addSolutionMethods(methods_);
  addPlaybackMethods(methods_);
  addExploreMethods(methods_);
  addSlidingMethods(methods_);
  addStackingMethods(methods_);
  addExportMethods(methods_);
  addTrayMethods(methods_);
  addMergeMethods(methods_);
}

namespace {

Json errorReply(const Json& id, const RpcError& e) {
  Json error = Json::object();
  error["code"] = e.code;
  error["message"] = e.message;
  error["data"] = Json{{"errc", e.errc}};
  Json m = Json::object();
  m["jsonrpc"] = "2.0";
  m["id"] = id;
  m["error"] = std::move(error);
  return m;
}

// The envelope of a request, checked; the method and params when it is one.
struct Request {
  Json id;  // null for a notification
  bool notification = false;
  std::string method;
  const Json* params = nullptr;  // into the message, which outlives the call
};

const Json& noParams() {
  static const Json none;
  return none;
}

std::expected<Request, RpcError> readRequest(const Json& m) {
  const auto bad = [](std::string message) {
    return std::unexpected(RpcError{kInvalidRequestCode, "invalid_request", std::move(message)});
  };
  if (m.is_array()) {
    return bad("batches are not supported: send one request per line");
  }
  if (!m.is_object()) {
    return bad("a request is a JSON object");
  }
  Request r;
  const auto jsonrpc = m.find("jsonrpc");
  if (jsonrpc == m.end() || *jsonrpc != "2.0") {
    return bad("\"jsonrpc\" must be \"2.0\"");
  }
  const auto method = m.find("method");
  if (method == m.end() || !method->is_string()) {
    return bad("\"method\" must be a string");
  }
  r.method = method->get<std::string>();
  const auto id = m.find("id");
  if (id == m.end()) {
    r.notification = true;
  } else if (id->is_string() || id->is_number_integer() || id->is_null()) {
    r.id = *id;
  } else {
    return bad("\"id\" must be a string, an integer or null");
  }
  const auto params = m.find("params");
  if (params != m.end()) {
    if (!params->is_object()) {
      return std::unexpected(invalidParams("params must be an object (by name)"));
    }
    r.params = &*params;
  }
  for (const auto& [key, v] : m.items()) {
    if (key != "jsonrpc" && key != "method" && key != "id" && key != "params") {
      return bad("unknown member \"" + key + "\"");
    }
  }
  return r;
}

}  // namespace

void Engine::failedOutside(std::string_view where, const char* what) {
  // once while it repeats: a poll that fails fails again 50 ms later
  std::string line = "shapelogic_engine: ERROR: Internal Error: ";
  line += where;
  line += ": ";
  line += what;
  if (line == lastFailure_) {
    return;
  }
  lastFailure_ = line;
  log_ << line << '\n';
  log_.flush();
}

template <class F>
bool Engine::guarded(std::string_view where, F&& f) {
  try {
    std::forward<F>(f)();
    return true;
  } catch (const std::exception& e) {
    // InternalError (a failed SL_ASSERT) among them
    failedOutside(where, e.what());
    return false;
  }
}

void Engine::handleLine(std::string_view line) {
  if (line.size() > kMaxLine) {
    out_.send(errorReply(nullptr, {kInvalidRequestCode, "invalid_request", "the line is too long"}));
    return;
  }
  if (line.find_first_not_of(" \t\r") == std::string_view::npos) {
    return;
  }
  // the parser copes with any depth (it keeps its own stack); what comes
  // after it recurses, so deep lines are refused, never silently trimmed
  bool tooDeep = false;
  const Json message = Json::parse(
      line,
      [&tooDeep](int depth, Json::parse_event_t, Json&) {
        tooDeep = tooDeep || depth > kMaxDepth;
        return true;
      },
      false);
  if (message.is_discarded()) {
    out_.send(errorReply(nullptr, {kParseErrorCode, "parse_error", "the line is not JSON"}));
    return;
  }
  if (tooDeep) {
    out_.send(errorReply(nullptr, {kInvalidRequestCode, "invalid_request", "nesting too deep"}));
    return;
  }
  const std::expected<Request, RpcError> request = readRequest(message);
  if (!request) {
    // the id when there is one to answer to
    Json id = nullptr;
    if (message.is_object() && message.contains("id") &&
        (message["id"].is_string() || message["id"].is_number_integer())) {
      id = message["id"];
    }
    out_.send(errorReply(id, request.error()));
    return;
  }

  Reply reply = std::unexpected(RpcError{});
  const auto it = methods_.find(request->method);
  if (it == methods_.end()) {
    reply = std::unexpected(
        RpcError{kMethodNotFoundCode, "method_not_found", "no method \"" + request->method + "\""});
  } else {
    state_.inNotification = request->notification;
    try {
      Params params(request->params != nullptr ? *request->params : noParams());
      reply = it->second(state_, params);
    } catch (const InternalError& e) {
      reply = std::unexpected(RpcError{kInternalCode, "internal", e.what()});
    } catch (const std::exception& e) {
      reply = std::unexpected(RpcError{kInternalCode, "internal", e.what()});
    }
    state_.inNotification = false;
  }
  // What follows the handler has no reply to put a failure into: a broken
  // invariant there is logged, and the engine goes on (cleanup item 15.1;
  // it used to end the process, the solves unpaused).
  (void)guarded("the request's log line", [&] {
    logCall(state_, request->method, request->params != nullptr ? *request->params : Json(), reply);
  });

  (void)guarded("the reply", [&] {
    if (request->notification) {
      if (!reply) {
        log_ << "shapelogic_engine: ERROR: Notification Failed: " << request->method << ": "
             << reply.error().message << '\n';
      }
    } else if (reply) {
      Json m = Json::object();
      m["jsonrpc"] = "2.0";
      m["id"] = request->id;
      m["result"] = std::move(*reply);
      out_.send(m);
    } else {
      out_.send(errorReply(request->id, reply.error()));
    }
  });
  (void)guarded("the request's events", [&] {
    state_.flushEvents();
    announceChange(state_);
  });
}

void Engine::poll() {
  state_.flushEvents();
  pollEvents(state_, std::chrono::steady_clock::now(), pollHook_);
}

bool Engine::busy() const {
  // a build or a comparison that was stopped owes no event: the slow poll
  // lets it go
  return state_.document().solving() || !state_.explorerBuilds.empty() ||
         !state_.swapJobs.empty();
}

// ---- the run loop -----------------------------------------------------------------------

namespace {

// A line of the input; one over the limit comes without its text.
struct Line {
  std::string text;
  bool tooLong = false;
};

// The lines the reader thread read, for the main thread. Bounded: the
// reader waits while the main thread is behind. Shared with the reader,
// which may still be blocked on stdin when the engine ends.
class LineQueue {
 public:
  // Waits while the queue is full; drops the line once the queue is stopped.
  void push(Line line) {
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this] {
        return stopped_ || (lines_.size() < Engine::kMaxQueuedLines &&
                            bytes_ < Engine::kMaxQueuedBytes);
      });
      if (stopped_) {
        return;
      }
      bytes_ += line.text.size();
      lines_.push_back(std::move(line));
    }
    cv_.notify_all();
  }
  void close() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      closed_ = true;
    }
    cv_.notify_all();
  }
  // The engine is through: a reader waiting on a full queue goes on.
  void stop() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      stopped_ = true;
    }
    cv_.notify_all();
  }
  // Waits up to `wait` for the reader to be through; whether it is.
  bool waitClosed(std::chrono::milliseconds wait) {
    std::unique_lock<std::mutex> lock(mutex_);
    return cv_.wait_for(lock, wait, [this] { return closed_; });
  }
  // A line, or none after `wait`; `ended` when the input is through.
  std::optional<Line> pop(std::chrono::milliseconds wait, bool& ended) {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait_for(lock, wait, [this] { return !lines_.empty() || closed_; });
    if (lines_.empty()) {
      ended = closed_;
      return std::nullopt;
    }
    Line line = std::move(lines_.front());
    lines_.pop_front();
    bytes_ -= line.text.size();
    lock.unlock();
    cv_.notify_all();
    return line;
  }

 private:
  std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<Line> lines_;
  std::size_t bytes_ = 0;
  bool closed_ = false;
  bool stopped_ = false;
};

// Reads `in` line by line into the queue, keeping at most kMaxLine bytes of
// a line: the rest of a longer one is read and dropped, and the line is
// queued as too long.
void readLines(std::istream& in, LineQueue& queue) {
  std::array<char, 65536> buf{};
  Line line;
  bool pending = false;  // part of a line is in hand (a buffer filled before its newline)
  while (true) {
    in.getline(buf.data(), static_cast<std::streamsize>(buf.size()));
    const auto n = static_cast<std::size_t>(in.gcount());
    if (in.bad()) {
      break;
    }
    const bool full = in.fail() && !in.eof();     // the buffer filled before a newline
    const bool newline = !in.fail() && !in.eof();  // a newline came (counted, not stored)
    const std::size_t stored = newline ? n - 1 : n;
    if (!line.tooLong) {
      if (line.text.size() + stored > Engine::kMaxLine) {
        line.tooLong = true;
        std::string().swap(line.text);
      } else {
        line.text.append(buf.data(), stored);
      }
    }
    pending = pending || stored > 0;
    if (full) {
      in.clear();
      continue;
    }
    if (newline || pending) {
      queue.push(std::move(line));
      line = Line{};
      pending = false;
    }
    if (in.eof()) {
      break;
    }
  }
}

}  // namespace

bool Engine::run(std::istream& in) {
  auto queue = std::make_shared<LineQueue>();
  std::thread reader([queue, &in] {
    readLines(in, *queue);
    queue->close();
  });
  bool ended = false;
  // A reader that is gone (the app crashed or was force-quit: Output::failed)
  // ends the loop as the end of the input does, so the caller lets the
  // document go, which pauses and saves the solves.
  while (!state_.shutdown && !ended && !out_.failed()) {
    // a broken invariant outside a handler (Document::poll's, an event's)
    // is logged and the loop goes on: the solves stay the document's to pause
    const bool clean = guarded("the run loop", [&] {
      const std::chrono::milliseconds wait(busy() ? 50 : 500);
      if (std::optional<Line> line = queue->pop(wait, ended)) {
        if (line->tooLong) {
          out_.send(errorReply(nullptr, {kInvalidRequestCode, "invalid_request", "the line is too long"}));
        } else {
          handleLine(line->text);
        }
      }
      // nothing is told once the input has ended: nobody asks any more
      if (!ended) {
        poll();
      }
    });
    if (clean) {
      // the next failure is told, the same one as before too
      lastFailure_.clear();
    }
  }
  windDown();
  queue->stop();
  if (ended || queue->waitClosed(std::chrono::milliseconds(100))) {
    reader.join();
  } else {
    // still blocked on its input (stdin): the process ends without it
    reader.detach();
  }
  return ended;
}

// The input has ended, or engine.shutdown came: every solve under way is
// paused, and its events are told as it stops, until none is active
// (SLIDE-PAUSE-KEEP-WORK-PLAN D.7). The app's host, which reads the
// output until the engine ends, holds its kill while they tell progress,
// so a sliding search that writes the work of its move for many seconds
// is not ended under it; and a hung one, telling none, still is. Then the
// caller lets the document go, which has nothing left to wait for. With
// nobody reading (Output::failed) nothing is told, and the document's
// end pauses and waits for the solves as before.
void Engine::windDown() {
  app::Document& d = state_.document();
  const auto anyActive = [&d] {
    return std::ranges::any_of(d.problemIds(),
                               [&d](app::Id id) { return isActive(d.solveState(id)); });
  };
  if (out_.failed() || !anyActive()) {
    return;
  }
  for (const app::Id id : d.problemIds()) {
    // (refused only for a run that ended meanwhile: nothing to pause)
    if (isActive(d.solveState(id)) && d.solvePause(id)) {
      logLine(state_, LogLevel::Info, "Pause Requested",
              problemTitle(state_, id) + ", as the engine's input ended");
    }
  }
  while (!out_.failed() && anyActive()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    (void)guarded("the solves' end", [&] { poll(); });
  }
  // the last of them: its end told (the poll that saw it end took it in)
  if (!out_.failed()) {
    (void)guarded("the solves' end", [&] { poll(); });
  }
}

}  // namespace sl::engine
