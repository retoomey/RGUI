#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace w2sdl
{

struct AboutRuntimeStats
{
  size_t paneCount = 0;
  size_t sourceCount = 0;
  size_t connectedSourceCount = 0;
  size_t activeProductLayers = 0;
  size_t cachedProducts = 0;
  size_t cacheCapacity = 48;
  const char* layoutName = "Right Side";
  std::string configLocation = "(unset)";
};

class wg_AboutDialog
{
public:
  wg_AboutDialog();

  void open();
  void recordFrame(double dtSec);
  void draw(const AboutRuntimeStats& stats);

private:
  struct RadarCell
  {
    float x = 0.0f;           // normalized [-1, 1] inside radar scope
    float y = 0.0f;           // normalized [-1, 1] inside radar scope (+y is South in screen coords)
    float radiusNorm = 0.16f;
    float peakDbz = 60.0f;
    float vx = 0.015f;
    float vy = -0.012f;
    float phosphorGlow = 0.7f;
    bool hasHook = false;
    bool userSpawned = false;
  };

  struct PingRing
  {
    float x = 0.0f;
    float y = 0.0f;
    float radiusPx = 4.0f;
    float alpha = 1.0f;
  };

  struct SysInfo
  {
    bool queried = false;
    std::string glVendor = "Unknown";
    std::string glRenderer = "Unknown";
    std::string glVersion = "Unknown";
    std::string glslVersion = "Unknown";
    std::string sdlVersion = "Unknown";
    std::string configLocation = "(unset)";
  };

  void resetAnimation();
  void seedDefaultStorms();
  void spawnStormNorm(float nx, float ny, float peakDbz, bool userSpawned);
  void querySysInfoIfNeeded();

  void drawRadarBanner();
  void drawOverviewTab();
  void drawPerformanceTab(const AboutRuntimeStats& stats);
  void drawSystemTab();

  static constexpr size_t kFrameHistorySize = 120;
  static constexpr size_t kMaxRadarCells = 16;

  bool myRequestOpen = false;
  bool myIsOpen = false;
  bool myPaused = false;
  bool myHoveringCredits = false;
  float mySpeedScale = 1.0f;

  double myAnimTimeSec = 0.0;
  double myAppUptimeSec = 0.0;
  double mySweepAngleRad = 0.65;
  double myPrevSweepAngleRad = 0.65;
  float myCreditsScrollPx = 0.0f;
  float myCopyFeedbackSec = 0.0f;
  uint32_t mySpawnSeq = 0;

  uint64_t myTotalFrames = 0;
  std::array<float, kFrameHistorySize> myFrameMsHistory{};
  size_t myFrameHistoryCursor = 0;
  size_t myFrameHistoryCount = 0;
  float mySmoothedFps = 60.0f;

  std::vector<RadarCell> myCells;
  std::vector<PingRing> myPings;
  SysInfo mySysInfo;
};

} // namespace w2sdl
