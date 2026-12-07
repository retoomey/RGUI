#pragma once

#include "rgPrefs.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct ImFont;

namespace w2sdl
{

struct GuiFontChoice
{
  std::string label;
  ImFont* font = nullptr;
};

struct DisplayPane;

struct PrefsDialogContext
{
  std::array<SyncGroupPrefs, 10>& syncGroups;
  DisplayPrefs& display;
  StatusTextPrefs& statusText;
  LoopPrefs& loop;
  DataResPrefs& dataRes;
  SnapshotPrefs& snapshot;
  CachePrefs& cache;
  PathPrefs& paths;
  DebugPrefs& debug;
  GuiPrefs& gui;
  ReadoutPrefs& readout;

  const std::vector<GuiFontChoice>& availableFonts;
  const std::vector<DisplayPane>& panes;
  size_t cacheUsed = 0;
  size_t cacheCapacity = 50;
  uint64_t uiLayoutGen = 0;
  std::string currentWorkingDir;
  std::string defaultTempDir = "/tmp";
  bool isWebPlatform = false;

  std::function<void()> onGuiStyleChanged;
  std::function<void(bool)> onApplyTitleBarsToAllPanes;
  std::function<void()> onUnitsChanged;
  std::function<void(int)> onProductCacheSizeChanged;
  std::function<void()> onClearProductCache;
  std::function<void()> onClearColorMaps;
  std::function<void()> onSaveSettings;
  std::function<void()> onVSliceResChanged;
  std::function<void()> onUseActiveWindowAsHome;
  std::function<void()> onApplyHomeToActiveWindow;
  std::function<void(float)> onPollIntervalChanged;
  std::function<void(bool)> onVsyncChanged;
};

class wg_PrefsDialog
{
public:
  enum class PageId : int
  {
    ThemeInterface = 0,
    MapViewport,
    Toolbar,
    CursorReadout,
    StatusText,
    WindowsNav,
    WindowSync,
    Looping,
    Snapshots,
    DataPerformance,
    AdvancedLegacy
  };

  void open();
  void open(PageId page);
  void close() { myOpen = false; }
  bool isOpen() const { return myOpen; }

  void draw(PrefsDialogContext& ctx);

private:
  void drawCategorySidebar(float uiScale);
  void drawActivePage(PrefsDialogContext& ctx, bool filterMatchesLegacy);
  void drawLoopPreview(const LoopPrefs& lp);
  void resetCurrentPageDefaults(PrefsDialogContext& ctx);

  bool myOpen = false;
  bool myFocusRequested = false;
  PageId mySelectedPage = PageId::ThemeInterface;
  int mySelectedGroupIdx = 0;
  bool myShowSnapshotHelp = false;
  uint64_t myLastLayoutGen = 0;
  char myFilterBuf[64] = {};
  bool myEditingDisplayScale = false;
  float myPendingDisplayScale = 1.0f;
};

} // namespace w2sdl
