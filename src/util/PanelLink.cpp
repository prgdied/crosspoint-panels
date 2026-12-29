#include "PanelLink.h"

#include <Arduino.h>
#include <Logging.h>

#include <atomic>
#include <mutex>

namespace panels {
namespace {
constexpr uint32_t ANSWER_MS = 8000;
}

struct PanelLink::Shared {
  Server server;
  std::mutex mutex;  // queue, answers, current
  RequestQueue queue;
  std::deque<Answer> answers;
  Request current;
  bool working = false;
  std::atomic<bool> online{false}, ending{false}, stop{false}, ended{false};
  std::atomic<TaskHandle_t> task{nullptr};
};

PanelLink::~PanelLink() {
  if (shared_) shared_->ending = shared_->stop = true;
}

bool PanelLink::start(const Server& server) {
  shared_ = std::make_shared<Shared>();
  shared_->server = server;
  auto* const own = new std::shared_ptr<Shared>(shared_);
  TaskHandle_t task = nullptr;
  if (xTaskCreatePinnedToCore(&PanelLink::run, "panel-link", 20480, own, 2, &task, 0) != pdPASS) {
    LOG_ERR("PNL", "No memory for the network task");
    delete own;
    shared_.reset();
    return false;
  }
  return true;
}

void PanelLink::run(void* param) {
  {
    const std::shared_ptr<Shared> s = std::move(*static_cast<std::shared_ptr<Shared>*>(param));
    delete static_cast<std::shared_ptr<Shared>*>(param);
    uint32_t began = 0;
    const auto stopped = [&s, &began] { return s->stop.load() || millis() - began > ANSWER_MS; };
    while (!s->stop) {
      Answer answer;
      bool have = false;
      if (s->online) {
        std::lock_guard<std::mutex> hold(s->mutex);
        if (s->ending) s->queue.onlyPresses();
        have = s->working = s->queue.take(millis(), answer.request);
        if (have) s->current = answer.request;
      }
      if (!have) {
        if (s->ending) break;
        delay(5);
        continue;
      }
      const Request& r = answer.request;
      began = millis();
      if (r.kind == Request::Kind::Key) {
        answer.result = press(s->server, r.act, answer.reply, stopped);
      } else {
        auto pack = std::make_shared<Pack>();
        answer.result = fetchPage(s->server, r.page, r.act, r.selected, *pack, stopped);
        // Looking twice does no harm; pressing twice might.
        if (answer.result == Result::Failed && r.act.empty() && !s->stop) {
          began = millis();
          answer.result = fetchPage(s->server, r.page, r.act, r.selected, *pack, stopped);
        }
        if (answer.result == Result::Ok) answer.page = std::move(pack);
      }
      std::lock_guard<std::mutex> hold(s->mutex);
      s->working = false;
      s->answers.push_back(std::move(answer));
    }
    s->ended = true;
  }
  vTaskDelete(nullptr);
}

void PanelLink::setOnline(const bool online) {
  if (shared_) shared_->online = online;
}

bool PanelLink::send(Request request) {
  if (!shared_) return false;
  request.at = millis();
  std::lock_guard<std::mutex> hold(shared_->mutex);
  return shared_->queue.add(std::move(request));
}

bool PanelLink::take(Answer& out) {
  if (!shared_) return false;
  std::lock_guard<std::mutex> hold(shared_->mutex);
  if (shared_->answers.empty()) return false;
  out = std::move(shared_->answers.front());
  shared_->answers.pop_front();
  return true;
}

void PanelLink::forget() {
  if (!shared_) return;
  std::lock_guard<std::mutex> hold(shared_->mutex);
  shared_->queue.clear();
}

size_t PanelLink::pressesLeft() const {
  if (!shared_) return 0;
  std::lock_guard<std::mutex> hold(shared_->mutex);
  return shared_->queue.presses() + (shared_->working && RequestQueue::isPress(shared_->current) ? 1 : 0);
}

bool PanelLink::busy() const {
  if (!shared_) return false;
  std::lock_guard<std::mutex> hold(shared_->mutex);
  return shared_->working || (shared_->online && !shared_->queue.empty());
}

void PanelLink::finish(const uint32_t withinMs) {
  if (!shared_) return;
  shared_->ending = true;
  const uint32_t from = millis();
  // A page on its way is not worth waiting for, a press is.
  while (!shared_->ended && pressesLeft() > 0 && shared_->online && millis() - from < withinMs) delay(5);
  shared_->stop = true;
  const uint32_t stopping = millis();
  while (!shared_->ended && millis() - stopping < 700) delay(5);
}

}  // namespace panels
