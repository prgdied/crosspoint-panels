#pragma once
// Local addition: Home > Panels. Shows the pages of a panel server and tells it which item was pressed. What the pages
// are about is the server's business.
// Three things run side by side and never wait for each other: loop() reads the buttons, PanelLink talks to the server,
// and render() paints whatever is newest once the slow screen is ready for it.

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "activities/Activity.h"
#include "util/PanelLink.h"

class PanelsActivity final : public Activity {
 public:
  // afterSleep: a sleep picture is still on the screen, so the first paint cleans it away.
  PanelsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string startPage = "home",
                 const bool afterSleep = false)
      : Activity("Panels", renderer, mappedInput), wanted(std::move(startPage)), cleanNext(afterSleep) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return joining || link.busy(); }

  static std::string lastPage;  // the one on the screen, for waking up on it again

 private:
  using Page = std::shared_ptr<const panels::Pack>;
  struct View {  // everything render() needs
    Page page;
    int selected = 0;
    std::string message;  // instead of a page
    std::string note;     // small, over the page
    uint32_t layout = 0;  // counts up when the items are other ones or in other places
  };

  void joinWifi();
  void joinAny();
  void chooseWifi();
  void tendWifi();
  void answers();
  void show(const Page& page, bool keepSelection);
  void go(const std::string& id);
  void press(const std::string& act, bool key);
  void remoteKeys(const Page& page);
  void move(int by);
  void setNote(const std::string& text);
  void say(const std::string& text);
  void fetchAhead(const panels::Pack& from);

  panels::Server server;
  panels::PanelLink link;
  std::map<std::string, Page> pages;  // the newest of each
  std::mutex viewMutex;               // held for moments only; loop() writes the view, render() copies it
  View view;
  std::string wanted;                 // the page to be on; the view may still show another one
  bool online = false;                // the server has answered
  bool joining = false, joinedFast = false, wifiGivenUp = false;
  unsigned long joinUntil = 0;
  unsigned long pressedAt = 0;        // the oldest press without an answer, 0 = none
  unsigned long checkAt = 0;          // look at this page again, 0 = no need
  unsigned long lastInput = 0;
  std::atomic<int> fastPaints{0};
  std::atomic<bool> cleanNext;
  std::atomic<uint32_t> paintedLayout{0};  // the one that can be seen
  bool radioAwake = false;
  int heldKey = -1;                   // repeats while its button is down
  unsigned long repeatAt = 0;
};
