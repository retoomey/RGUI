#pragma once

#include "rgDataManager.h"
#include "rgTypes.h"
#include "rgVSlice.h"

#include <cstdint>
#include <vector>

namespace w2sdl
{

struct TimeHeightState
{
  bool showChart = true;
  bool fullPaneMode = false;
  bool linearInterp = false;
  bool lightTheme = false;
  bool showGrid = true;
  bool relativeTimeAxis = false;
  bool maskTimeGaps = true;
  bool showSubTimeLine = true;
  bool syncSubTime = true;

  bool hasViewBounds = false;
  double viewTMin = 0.0;
  double viewTMax = 1.0;
  double viewHMin = 0.0;
  double viewHMax = 15.0;
  uint64_t boundProductGen = 0;
  bool draggingPan = false;

  int texW = 0;
  int texH = 0;
  std::vector<uint8_t> rgba;
  uint64_t rasterGen = 0;

  // Cache keys for dirty checking
  uint64_t lastProductGen = 0;
  int lastTexW = 0;
  int lastTexH = 0;
  double lastTMin = 0.0;
  double lastTMax = 0.0;
  double lastHMin = 0.0;
  double lastHMax = 0.0;
  bool lastLinear = false;
  bool lastMaskGaps = true;
  bool lastLightTheme = false;

  // Screen rects for hit-testing / context-menu guard / PNG export
  SliceRect2f lastViewRect;
  SliceRect2f lastChartNoToolbarRect;
  SliceRect2f lastDataRect;

  void fullDataBounds(const RgTimeHeightData& th,
                      double& outTMin, double& outTMax,
                      double& outHMin, double& outHMax) const;
  void resetView(const RgTimeHeightData& th);
  void ensureViewBounds(const RgTimeHeightData& th, uint64_t productGen);
  void clampViewBounds(const RgTimeHeightData& th);
  bool rasterizeIfNeeded(const LoadedProduct& loaded, int targetW, int targetH);
};

} // namespace w2sdl
