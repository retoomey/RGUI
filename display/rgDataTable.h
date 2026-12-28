#pragma once

#include "rgBackend.h"
#include "rgTypes.h"
#include "rgVSlice.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace w2sdl
{

struct DataTableTrendSample
{
  RgTime time;
  RecordEntry record;
  double y1 = 0.0;
  bool hasY1 = false;
  double y2 = 0.0;
  bool hasY2 = false;
  double lat = 0.0;
  double lon = 0.0;
  double htKm = 0.25;
  bool hasGeo = false;
};

struct DataTableTrendSeries
{
  std::string cellId;
  std::string y1Name;
  std::string y1Units;
  std::string y2Name;
  std::string y2Units;
  bool hasY2Axis = false;
  RgTime currentTime;
  std::vector<DataTableTrendSample> samples;
  int totalFrames = 0;
  int loadedFrames = 0;
};

struct DataTableState
{
  bool showTable = true;
  bool fullPaneMode = false;
  bool showMarkers = true;
  bool showLabels = true;
  bool showVectors = true;
  bool showTracks = true;
  bool showForecastTrack = true;
  bool showTrendChart = true;
  bool trendLightTheme = false;
  bool trendShowGrid = true;
  float tableHeightFrac = 0.50f;

  int colorByCol = -2; // -2 = auto (defaultColorCol), -1 = uniform accent, >= 0 = col idx
  int labelByCol = -2; // -2 = auto (idCol), -1 = none, >= 0 = col idx
  int trendY1Col = -2; // -2 = follow effectiveColorCol, >= 0 = col idx
  int trendY2Col = -2; // -2 = auto secondary severity col, -1 = none, >= 0 = col idx

  int selectedRow = -1;
  int hoveredRow = -1;
  bool scrollToSelected = false;
  std::string selectedCellId;

  char filterBuf[128] = {};
  uint64_t boundProductGen = 0;

  int sortCol = -1;
  bool sortAscending = false;
  std::vector<size_t> displayRows;

  // Screen rects for context-menu guard & PNG export
  SliceRect2f lastViewRect;
  SliceRect2f lastTrendViewRect;
  SliceRect2f lastTrendNoToolbarRect;
  SliceRect2f lastTrendPlotRect;

  void resetForProduct(const RgDataTableData& tab, uint64_t productGen);
  int effectiveColorCol(const RgDataTableData& tab) const;
  int effectiveLabelCol(const RgDataTableData& tab) const;
  int effectiveTrendY1Col(const RgDataTableData& tab) const;
  int effectiveTrendY2Col(const RgDataTableData& tab) const;
};

} // namespace w2sdl
