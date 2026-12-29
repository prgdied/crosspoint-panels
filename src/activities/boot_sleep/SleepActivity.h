#pragma once
#include <string>

#include "activities/Activity.h"

class Bitmap;
class HalFile;

class SleepActivity final : public Activity {
 public:
  explicit SleepActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool fromTimeout = false)
      : Activity("Sleep", renderer, mappedInput), fromTimeout(fromTimeout) {}
  void onEnter() override;
  bool showPanel(bool withTime = true) const;  // the picture from the panel server with the time in it
  void showNextPicture() const;         // "Change while asleep": only the picture, no messages
  static bool panelWithTime;            // false: the battery is too low to keep the time going
  static bool panelFirst;               // asleep from Panels: its picture, whatever the setting says
  static int panelPicture;              // which file it is (panels::Picture)
  static uint32_t panelChangeAt;        // UTC when another file takes its place, 0 = not planned
  static int panelMinute;               // the panel clock on the screen, minutes since midnight; -1 = none
  static bool pictureShown;             // the screen shows one of the "Sleep pictures"
  static bool (*wakeRequested)();       // the power button was pressed again while falling asleep

 private:
  void renderDefaultSleepScreen() const;
  void renderCustomSleepScreen() const;
  bool renderCustomSleepBmp(const std::string& path) const;
  void renderCoverSleepScreen() const;
  void renderBitmapSleepScreen(const Bitmap& bitmap, bool preserveBackground = false) const;
  bool renderSleepOverlayFile(HalFile& file, const char* pathForLog) const;
  bool renderTransparentOverlayPng(const std::string& path) const;
  bool renderSleepOverlayPath(const std::string& path) const;
  void renderLastScreenSleepScreen() const;
  void renderTransparentCustomSleepScreen() const;
  void renderBlankSleepScreen() const;

  bool fromTimeout = false;
  // Cover + Transparent: the cover under the overlay, and the same cover while its gray planes are redrawn.
  mutable const Bitmap* overlayCover = nullptr;
  mutable const Bitmap* overlayGrayCover = nullptr;
};
