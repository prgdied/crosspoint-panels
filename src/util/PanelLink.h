#pragma once
// Local addition: talks to the panel server in a task of its own, so neither the buttons nor the screen wait for it.
// The task touches the network only, never the SD card or the display.

#include <memory>

#include "util/PanelQueue.h"
#include "util/PanelStore.h"

namespace panels {

struct Answer {
  Request request;
  Result result = Result::Failed;
  std::shared_ptr<const Pack> page;
  std::string reply;
};

class PanelLink {
 public:
  ~PanelLink();
  bool start(const Server& server);
  void setOnline(bool online);  // requests wait while there is no Wi-Fi
  bool send(Request request);
  bool take(Answer& out);
  void forget();                // drops everything that waits
  size_t pressesLeft() const;   // not answered yet
  bool busy() const;
  void finish(uint32_t withinMs);  // sends the last presses, then ends

 private:
  struct Shared;
  std::shared_ptr<Shared> shared_;  // the task holds it too, so it may end later than this
  static void run(void* param);
};

}  // namespace panels
