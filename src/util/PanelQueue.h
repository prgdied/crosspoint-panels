#pragma once
// Local addition: the order in which Panels talks to its server. No hardware in here, so it is tested on a computer.
//  - presses are sent one after the other, none is dropped or merged
//  - of pages that are only looked at, the last one asked for wins
//  - pages fetched ahead of time wait until there is nothing else to do

#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>

namespace panels {

struct Request {
  enum class Kind : uint8_t { Look, Act, Key, Ahead };
  Kind kind = Kind::Look;
  std::string page, act;
  int selected = 0;
  uint32_t at = 0;  // when it was asked, in milliseconds
};

class RequestQueue {
 public:
  static constexpr size_t MOST = 24;
  static constexpr uint32_t PRESS_LASTS = 15000;  // a press that could not be sent by then is not wanted any more

  bool add(Request request) {
    using Kind = Request::Kind;
    if (request.kind == Kind::Look) {
      drop([](const Request& r) { return r.kind == Kind::Look; });
    } else if (request.kind == Kind::Ahead) {
      if (std::any_of(waiting_.begin(), waiting_.end(), [&](const Request& r) { return r.page == request.page; })) return false;
      waiting_.push_back(std::move(request));
      return true;
    }
    if (waiting_.size() >= MOST) return false;
    const auto ahead = std::find_if(waiting_.begin(), waiting_.end(), [](const Request& r) { return r.kind == Kind::Ahead; });
    waiting_.insert(ahead, std::move(request));
    return true;
  }

  bool take(const uint32_t now, Request& out) {
    drop([now](const Request& r) { return isPress(r) && now - r.at > PRESS_LASTS; });
    if (waiting_.empty()) return false;
    out = std::move(waiting_.front());
    waiting_.pop_front();
    return true;
  }

  static bool isPress(const Request& r) { return r.kind == Request::Kind::Act || r.kind == Request::Kind::Key; }
  size_t presses() const { return std::count_if(waiting_.begin(), waiting_.end(), isPress); }
  bool empty() const { return waiting_.empty(); }
  void onlyPresses() {
    drop([](const Request& r) { return !isPress(r); });
  }
  void clear() { waiting_.clear(); }

 private:
  std::deque<Request> waiting_;
  template <typename Test>
  void drop(Test&& test) {
    waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), test), waiting_.end());
  }
};

}  // namespace panels
