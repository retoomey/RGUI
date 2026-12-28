#include "rgDataTable.h"
#include "rgApp.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace w2sdl
{

namespace
{

constexpr size_t kMaxHistoryFrames = 24;

std::string dtLower(const std::string& s)
{
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  return out;
}

bool rowMatchesFilter(const RgDataTableData& tab, size_t row, const std::string& filterLow)
{
  if (filterLow.empty()) return true;
  for (const auto& col : tab.columns) {
    const std::string val = dtLower(col.asString(row));
    if (val.find(filterLow) != std::string::npos) {
      return true;
    }
  }
  return false;
}

RgColor severityRampColor(double t)
{
  static constexpr struct { double pos; uint8_t r, g, b; } kStops[] = {
    { 0.00,  70, 145, 225 }, // Steel Blue
    { 0.25,  42, 200, 118 }, // Emerald
    { 0.50, 240, 220,  55 }, // Yellow
    { 0.72, 248, 138,  32 }, // Orange
    { 0.88, 228,  46,  46 }, // Red
    { 1.00, 215,  60, 215 }, // Magenta
  };
  const double tc = std::clamp(t, 0.0, 1.0);
  for (size_t i = 1; i < sizeof(kStops) / sizeof(kStops[0]); ++i) {
    if (tc <= kStops[i].pos) {
      const double span = std::max(1e-6, kStops[i].pos - kStops[i - 1].pos);
      const double f = (tc - kStops[i - 1].pos) / span;
      return RgColor(
        static_cast<uint8_t>(std::lround(kStops[i - 1].r + f * (kStops[i].r - kStops[i - 1].r))),
        static_cast<uint8_t>(std::lround(kStops[i - 1].g + f * (kStops[i].g - kStops[i - 1].g))),
        static_cast<uint8_t>(std::lround(kStops[i - 1].b + f * (kStops[i].b - kStops[i - 1].b))),
        255);
    }
  }
  const auto& last = kStops[sizeof(kStops) / sizeof(kStops[0]) - 1];
  return RgColor(last.r, last.g, last.b, 255);
}

RgColor markerColorForRow(const LoadedProduct& loaded,
                          const RgDataTableData& tab,
                          int colorCol,
                          size_t row,
                          bool hasRange,
                          double minVal,
                          double maxVal)
{
  if (colorCol < 0 || static_cast<size_t>(colorCol) >= tab.columns.size()) {
    return RgColor(64, 224, 255, 255);
  }
  bool ok = false;
  const double val = tab.columns[static_cast<size_t>(colorCol)].asDouble(row, ok);
  if (!ok) {
    return RgColor(145, 155, 170, 255);
  }
  if (loaded.colorMap && colorCol == tab.defaultColorCol) {
    int nonSentinelBins = 0;
    for (const auto& b : loaded.colorMap->bins) {
      if (b.u > -90000.0) ++nonSentinelBins;
    }
    if (nonSentinelBins >= 2) {
      return loaded.colorForRawValue(val);
    }
  }
  if (!hasRange || maxVal <= minVal + 1e-9) {
    return severityRampColor(0.5);
  }
  return severityRampColor((val - minVal) / (maxVal - minVal));
}

std::string csvEscape(const std::string& field)
{
  bool needQuote = false;
  for (char c : field) {
    if (c == ',' || c == '"' || c == '\n' || c == '\r') {
      needQuote = true;
      break;
    }
  }
  if (!needQuote) return field;
  std::string out;
  out.reserve(field.size() + 4);
  out.push_back('"');
  for (char c : field) {
    if (c == '"') out.push_back('"');
    out.push_back(c);
  }
  out.push_back('"');
  return out;
}

bool rectsOverlap(const ImVec2& aMin, const ImVec2& aMax,
                  const ImVec2& bMin, const ImVec2& bMax)
{
  return !(aMax.x < bMin.x || aMin.x > bMax.x || aMax.y < bMin.y || aMin.y > bMax.y);
}

void drawDashedLine2D(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1,
                      ImU32 col, float thickness, float dashLen = 4.0f, float gapLen = 4.0f)
{
  const float dx = p1.x - p0.x;
  const float dy = p1.y - p0.y;
  const float len = std::hypot(dx, dy);
  if (len < 1e-3f) return;
  const float ux = dx / len;
  const float uy = dy / len;
  const float period = dashLen + gapLen;
  float s = 0.0f;
  while (s < len) {
    const float e = std::min(s + dashLen, len);
    dl->AddLine(ImVec2(p0.x + ux * s, p0.y + uy * s),
                ImVec2(p0.x + ux * e, p0.y + uy * e),
                col, thickness);
    s += period;
  }
}

void rebuildDisplayRows(DataTableState& st, const RgDataTableData& tab)
{
  const std::string filterLow = dtLower(st.filterBuf);
  st.displayRows.clear();
  st.displayRows.reserve(tab.numRows);
  for (size_t r = 0; r < tab.numRows; ++r) {
    if (rowMatchesFilter(tab, r, filterLow)) {
      st.displayRows.push_back(r);
    }
  }

  if (st.sortCol >= 0 && static_cast<size_t>(st.sortCol) < tab.columns.size()) {
    const auto& col = tab.columns[static_cast<size_t>(st.sortCol)];
    const bool asc = st.sortAscending;
    std::stable_sort(st.displayRows.begin(), st.displayRows.end(),
                     [&](size_t a, size_t b) {
      if (col.isNumeric()) {
        bool okA = false, okB = false;
        const double va = col.asDouble(a, okA);
        const double vb = col.asDouble(b, okB);
        if (okA != okB) return okA;
        if (!okA) return false;
        return asc ? (va < vb) : (va > vb);
      }
      const std::string sa = dtLower(col.asString(a));
      const std::string sb = dtLower(col.asString(b));
      return asc ? (sa < sb) : (sa > sb);
    });
  }
}

int findRowByCellId(const RgDataTableData& tab, const std::string& cellId)
{
  if (tab.idCol < 0 || cellId.empty()) return -1;
  const auto& idCol = tab.columns[static_cast<size_t>(tab.idCol)];
  const size_t n = std::min(tab.numRows, idCol.size());
  for (size_t r = 0; r < n; ++r) {
    if (idCol.asString(r) == cellId) {
      return static_cast<int>(r);
    }
  }
  return -1;
}

void computeNiceAxisRange(bool hasData, double mn, double mx,
                          double& outMin, double& outMax, double& outStep)
{
  if (!hasData) {
    outMin = 0.0; outMax = 1.0; outStep = 0.5;
    return;
  }
  double span = mx - mn;
  if (span < 1e-6) {
    const double pad = std::max(1.0, std::fabs(mn) * 0.15);
    mn -= pad;
    mx += pad;
    span = mx - mn;
  } else {
    const double pad = span * 0.12;
    mn -= pad;
    mx += pad;
    span = mx - mn;
  }
  const double rawStep = span / 4.0;
  const double pow10 = std::pow(10.0, std::floor(std::log10(std::max(1e-9, rawStep))));
  const double norm = rawStep / pow10;
  double mult = 1.0;
  if (norm > 5.0) mult = 10.0;
  else if (norm > 2.0) mult = 5.0;
  else if (norm > 1.0) mult = 2.0;
  outStep = mult * pow10;
  outMin = std::floor(mn / outStep) * outStep;
  outMax = std::ceil(mx / outStep) * outStep;
  if (outMax <= outMin + 1e-9) outMax = outMin + outStep;
}

std::vector<RecordEntry> selectHistoryWindow(const std::vector<RecordEntry>& allTimes,
                                             const RgTime& currentTime)
{
  if (allTimes.size() <= kMaxHistoryFrames) {
    return allTimes;
  }
  size_t curIdx = allTimes.size() - 1;
  for (size_t i = 0; i < allTimes.size(); ++i) {
    if (allTimes[i].time <= currentTime) {
      curIdx = i;
    } else {
      break;
    }
  }
  size_t start = (curIdx + 1 > kMaxHistoryFrames) ? (curIdx + 1 - kMaxHistoryFrames) : 0;
  if (start + kMaxHistoryFrames > allTimes.size()) {
    start = allTimes.size() - kMaxHistoryFrames;
  }
  return std::vector<RecordEntry>(allTimes.begin() + static_cast<ptrdiff_t>(start),
                                  allTimes.begin() + static_cast<ptrdiff_t>(start + kMaxHistoryFrames));
}

} // namespace

void DataTableState::resetForProduct(const RgDataTableData& tab, uint64_t productGen)
{
  boundProductGen = productGen;
  if (colorByCol >= static_cast<int>(tab.columns.size())) colorByCol = -2;
  if (labelByCol >= static_cast<int>(tab.columns.size())) labelByCol = -2;
  if (trendY1Col >= static_cast<int>(tab.columns.size())) trendY1Col = -2;
  if (trendY2Col >= static_cast<int>(tab.columns.size())) trendY2Col = -2;
  if (sortCol >= static_cast<int>(tab.columns.size())) sortCol = -1;

  // Keep selectedCellId stable across time stepping
  if (!selectedCellId.empty() && tab.idCol >= 0) {
    selectedRow = findRowByCellId(tab, selectedCellId);
  } else if (selectedRow >= static_cast<int>(tab.numRows)) {
    selectedRow = -1;
  }

  // Auto-select peak severity cell on first load so tracks & trend chart appear immediately
  if (selectedRow < 0 && selectedCellId.empty() && tab.numRows > 0) {
    int bestRow = 0;
    const int cCol = effectiveColorCol(tab);
    if (cCol >= 0) {
      bool found = false;
      double bestVal = 0.0;
      for (size_t r = 0; r < tab.numRows; ++r) {
        bool ok = false;
        const double v = tab.columns[static_cast<size_t>(cCol)].asDouble(r, ok);
        if (ok && (!found || v > bestVal)) {
          found = true;
          bestVal = v;
          bestRow = static_cast<int>(r);
        }
      }
    }
    selectedRow = bestRow;
    if (tab.idCol >= 0) {
      selectedCellId = tab.columns[static_cast<size_t>(tab.idCol)].asString(static_cast<size_t>(bestRow));
    }
  }

  if (hoveredRow >= static_cast<int>(tab.numRows)) hoveredRow = -1;
  rebuildDisplayRows(*this, tab);
}

int DataTableState::effectiveColorCol(const RgDataTableData& tab) const
{
  if (colorByCol == -1) return -1;
  if (colorByCol >= 0 && static_cast<size_t>(colorByCol) < tab.columns.size() &&
      tab.columns[static_cast<size_t>(colorByCol)].isNumeric()) {
    return colorByCol;
  }
  return tab.defaultColorCol;
}

int DataTableState::effectiveLabelCol(const RgDataTableData& tab) const
{
  if (labelByCol == -1) return -1;
  if (labelByCol >= 0 && static_cast<size_t>(labelByCol) < tab.columns.size()) {
    return labelByCol;
  }
  return tab.idCol;
}

int DataTableState::effectiveTrendY1Col(const RgDataTableData& tab) const
{
  if (trendY1Col >= 0 && static_cast<size_t>(trendY1Col) < tab.columns.size() &&
      tab.columns[static_cast<size_t>(trendY1Col)].isNumeric()) {
    return trendY1Col;
  }
  const int cc = effectiveColorCol(tab);
  if (cc >= 0) return cc;
  return tab.defaultColorCol;
}

int DataTableState::effectiveTrendY2Col(const RgDataTableData& tab) const
{
  if (trendY2Col == -1) return -1;
  const int y1 = effectiveTrendY1Col(tab);
  if (trendY2Col >= 0 && static_cast<size_t>(trendY2Col) < tab.columns.size() &&
      tab.columns[static_cast<size_t>(trendY2Col)].isNumeric()) {
    return (trendY2Col == y1) ? -1 : trendY2Col;
  }
  // Auto-pick a distinct secondary storm severity column
  static const char* kPrefs[] = {
    "mesh", "vil", "poh", "posh", "height", "maxrefl", "maxshear", "motionspeed"
  };
  for (const char* name : kPrefs) {
    for (size_t i = 0; i < tab.columns.size(); ++i) {
      if (static_cast<int>(i) == y1 || !tab.columns[i].isNumeric()) continue;
      if (dtLower(tab.columns[i].name) == name) {
        return static_cast<int>(i);
      }
    }
  }
  for (size_t i = 0; i < tab.columns.size(); ++i) {
    const int idx = static_cast<int>(i);
    if (idx == y1 || idx == tab.latCol || idx == tab.lonCol ||
        idx == tab.dirCol || idx == tab.uCol || idx == tab.vCol ||
        !tab.columns[i].isNumeric()) {
      continue;
    }
    return idx;
  }
  return -1;
}

const LoadedProduct* wg_App::findPaneDataTableProduct(const DisplayPane& pane,
                                                      const ProductLayer** outLayer)
{
  if (outLayer) *outLayer = nullptr;

  auto tryLayer = [&](size_t idx) -> const LoadedProduct* {
    if (idx >= pane.products.size()) return nullptr;
    if (!shouldProductShow(pane, idx)) return nullptr;
    const auto& pl = pane.products[idx];
    const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
    if (lp && lp->data.kind == RgProductData::Kind::DataTable &&
        lp->data.dataTable && lp->data.dataTable->valid()) {
      if (outLayer) *outLayer = &pl;
      return lp;
    }
    return nullptr;
  };

  if (pane.selectedProductIdx >= 0) {
    if (const LoadedProduct* lp = tryLayer(static_cast<size_t>(pane.selectedProductIdx))) {
      return lp;
    }
  }

  std::vector<size_t> showingIdx;
  showingIdx.reserve(pane.products.size());
  for (size_t i = 0; i < pane.products.size(); ++i) {
    if (shouldProductShow(pane, i)) showingIdx.push_back(i);
  }
  std::sort(showingIdx.begin(), showingIdx.end(), [&](size_t a, size_t b) {
    return pane.products[a].selectSeq > pane.products[b].selectSeq;
  });
  for (size_t idx : showingIdx) {
    if (const LoadedProduct* lp = tryLayer(idx)) {
      return lp;
    }
  }
  return nullptr;
}

bool wg_App::buildDataTableCellTrend(const DisplayPane& pane,
                                     const LoadedProduct& loaded,
                                     const ProductLayer& layer,
                                     DataTableTrendSeries& outSeries)
{
  outSeries = DataTableTrendSeries{};
  if (!loaded.data.dataTable || !loaded.data.dataTable->valid()) return false;

  const RgDataTableData& curTab = *loaded.data.dataTable;
  const DataTableState& st = pane.dataTable;

  std::string cellId = st.selectedCellId;
  if (cellId.empty() && curTab.idCol >= 0 && st.selectedRow >= 0 &&
      static_cast<size_t>(st.selectedRow) < curTab.numRows) {
    cellId = curTab.columns[static_cast<size_t>(curTab.idCol)].asString(static_cast<size_t>(st.selectedRow));
  }
  if (cellId.empty() || curTab.idCol < 0) {
    return false;
  }

  const int y1Col = st.effectiveTrendY1Col(curTab);
  const int y2Col = st.effectiveTrendY2Col(curTab);
  if (y1Col < 0) return false;

  outSeries.cellId = cellId;
  outSeries.y1Name = curTab.columns[static_cast<size_t>(y1Col)].name;
  outSeries.y1Units = curTab.columns[static_cast<size_t>(y1Col)].units;
  outSeries.hasY2Axis = (y2Col >= 0 && y2Col != y1Col);
  if (outSeries.hasY2Axis) {
    outSeries.y2Name = curTab.columns[static_cast<size_t>(y2Col)].name;
    outSeries.y2Units = curTab.columns[static_cast<size_t>(y2Col)].units;
  }
  outSeries.currentTime = layer.currentTime;

  const auto allTimes = myData.getTimesForSubtype(layer.sourceName, layer.productName, layer.subtype);
  const auto window = selectHistoryWindow(allTimes, layer.currentTime);
  outSeries.totalFrames = static_cast<int>(window.size());

  for (const auto& rec : window) {
    const LoadedProduct* frameLp = myData.requestProduct(layer.sourceName, rec);
    if (!frameLp || frameLp->data.kind != RgProductData::Kind::DataTable || !frameLp->data.dataTable) {
      continue;
    }
    ++outSeries.loadedFrames;
    const RgDataTableData& ftab = *frameLp->data.dataTable;
    const int rIdx = findRowByCellId(ftab, cellId);
    if (rIdx < 0) continue;

    DataTableTrendSample s;
    s.time = (ftab.time.getSecondsSinceEpoch() > 0) ? ftab.time : rec.time;
    s.record = rec;

    if (static_cast<size_t>(y1Col) < ftab.columns.size()) {
      s.y1 = ftab.columns[static_cast<size_t>(y1Col)].asDouble(static_cast<size_t>(rIdx), s.hasY1);
    }
    if (outSeries.hasY2Axis && static_cast<size_t>(y2Col) < ftab.columns.size()) {
      s.y2 = ftab.columns[static_cast<size_t>(y2Col)].asDouble(static_cast<size_t>(rIdx), s.hasY2);
    }
    s.hasGeo = ftab.rowLatLonHeight(static_cast<size_t>(rIdx), s.lat, s.lon, s.htKm);
    outSeries.samples.push_back(std::move(s));
  }

  return !outSeries.samples.empty();
}

bool wg_App::exportDataTableCsv(const DisplayPane& pane,
                                const LoadedProduct& loaded,
                                const ProductLayer& layer)
{
  if (!loaded.data.dataTable || !loaded.data.dataTable->valid()) {
    myStatusMessage = "No valid DataTable to export.";
    myStatusIsError = true;
    myStatusMessageTimer = 3.0f;
    return false;
  }

  const RgDataTableData& tab = *loaded.data.dataTable;
  std::ostringstream csv;
  for (size_t c = 0; c < tab.columns.size(); ++c) {
    if (c > 0) csv << ',';
    std::string hdr = tab.columns[c].name;
    if (!tab.columns[c].units.empty()) {
      hdr += " (" + tab.columns[c].units + ")";
    }
    csv << csvEscape(hdr);
  }
  csv << '\n';

  if (pane.dataTable.boundProductGen == loaded.generationId && !pane.dataTable.displayRows.empty()) {
    for (size_t r : pane.dataTable.displayRows) {
      if (r >= tab.numRows) continue;
      for (size_t c = 0; c < tab.columns.size(); ++c) {
        if (c > 0) csv << ',';
        csv << csvEscape(tab.columns[c].asString(r));
      }
      csv << '\n';
    }
  } else {
    for (size_t r = 0; r < tab.numRows; ++r) {
      for (size_t c = 0; c < tab.columns.size(); ++c) {
        if (c > 0) csv << ',';
        csv << csvEscape(tab.columns[c].asString(r));
      }
      csv << '\n';
    }
  }

  std::string prodStr = layer.sourceName + "_" + layer.productName;
  std::string timeStr = wg_DataManager::formatTimeFile(
    tab.time.getSecondsSinceEpoch() > 0 ? tab.time : layer.currentTime);
  const std::string outPath = myPlatform.resolveNextSnapshotPath(
    mySnapshotPrefs.directory, "datatable-%p-%t-%c.csv",
    pane.title.empty() ? "win" : pane.title, timeStr, prodStr, "datatable");

  const bool ok = myPlatform.saveTextFile(outPath, csv.str(), "text/csv;charset=utf-8");
  if (ok) {
    myStatusMessage = "Exported DataTable CSV to " + outPath;
    myStatusIsError = false;
  } else {
    myStatusMessage = "Failed to export CSV to " + outPath;
    myStatusIsError = true;
  }
  myStatusMessageTimer = 3.5f;
  return ok;
}

void wg_App::drawDataTableMapOverlay(DisplayPane& pane,
                                     ImDrawList* dl,
                                     const ImVec2& imgPos,
                                     const ImVec2& imgSize,
                                     double aspect,
                                     bool mapHovered,
                                     bool anyCameraDrag)
{
  DataTableState& st = pane.dataTable;
  if (!st.showMarkers && !st.showTracks && !st.showForecastTrack) {
    st.hoveredRow = -1;
    return;
  }

  const ProductLayer* activeLayer = nullptr;
  const LoadedProduct* activeLoaded = findPaneDataTableProduct(pane, &activeLayer);
  if (!activeLoaded || !activeLayer || !activeLoaded->data.dataTable) {
    st.hoveredRow = -1;
    return;
  }

  const RgDataTableData& tab = *activeLoaded->data.dataTable;
  if (!tab.hasGeo() || tab.numRows == 0) {
    st.hoveredRow = -1;
    return;
  }

  if (st.boundProductGen != activeLoaded->generationId) {
    st.resetForProduct(tab, activeLoaded->generationId);
  }

  const int colorCol = st.effectiveColorCol(tab);
  const int labelCol = st.effectiveLabelCol(tab);
  double minVal = 0.0, maxVal = 1.0;
  const bool hasRange = (colorCol >= 0) && tab.columnMinMax(colorCol, minVal, maxVal);

  struct ProjectedMarker
  {
    size_t row = 0;
    ImVec2 pt;
    double lat = 0.0;
    double lon = 0.0;
    RgColor col;
    std::string cellId;
    bool selected = false;
    bool hovered = false;
  };
  std::vector<ProjectedMarker> markers;
  markers.reserve(tab.numRows);
  std::unordered_map<std::string, RgColor> cellColorMap;

  const ImGuiIO& io = ImGui::GetIO();
  int bestHoverRow = -1;
  float bestHoverDist2 = 14.0f * 14.0f;

  for (size_t r = 0; r < tab.numRows; ++r) {
    double lat = 0.0, lon = 0.0, htKm = 0.25;
    if (!tab.rowLatLonHeight(r, lat, lon, htKm)) continue;
    const Vec3d ecef = latLonHeightToECEF(lat, lon, pane.flatProjection ? 0.35 : htKm);
    ImVec2 pt;
    if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, ecef, pt)) continue;

    if (st.showMarkers && mapHovered && !anyCameraDrag) {
      const float dx = io.MousePos.x - pt.x;
      const float dy = io.MousePos.y - pt.y;
      const float d2 = dx * dx + dy * dy;
      if (d2 < bestHoverDist2) {
        bestHoverDist2 = d2;
        bestHoverRow = static_cast<int>(r);
      }
    }

    const RgColor col = markerColorForRow(*activeLoaded, tab, colorCol, r, hasRange, minVal, maxVal);
    std::string cid;
    if (tab.idCol >= 0) {
      cid = tab.columns[static_cast<size_t>(tab.idCol)].asString(r);
      cellColorMap[cid] = col;
    }
    markers.push_back({ r, pt, lat, lon, col, std::move(cid),
                        (static_cast<int>(r) == st.selectedRow), false });
  }

  st.hoveredRow = bestHoverRow;
  for (auto& m : markers) {
    if (static_cast<int>(m.row) == bestHoverRow) m.hovered = true;
  }

  // Clean left-click release selects marker & persists cell ID
  if (st.showMarkers && mapHovered && !anyCameraDrag && bestHoverRow >= 0 &&
      ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    const float dragDx = io.MousePos.x - io.MouseClickedPos[ImGuiMouseButton_Left].x;
    const float dragDy = io.MousePos.y - io.MouseClickedPos[ImGuiMouseButton_Left].y;
    if (dragDx * dragDx + dragDy * dragDy < 16.0f) {
      st.selectedRow = bestHoverRow;
      if (tab.idCol >= 0) {
        st.selectedCellId = tab.columns[static_cast<size_t>(tab.idCol)].asString(static_cast<size_t>(bestHoverRow));
      }
      st.scrollToSelected = true;
    }
  }

  // 0. Multi-frame Past Storm Tracks (rec.time <= currentTime)
  if (st.showTracks && tab.idCol >= 0) {
    const auto allTimes = myData.getTimesForSubtype(
      activeLayer->sourceName, activeLayer->productName, activeLayer->subtype);
    const auto window = selectHistoryWindow(allTimes, activeLayer->currentTime);

    struct TrackPt { RgTime time; ImVec2 pt; };
    std::unordered_map<std::string, std::vector<TrackPt>> tracks;

    for (const auto& rec : window) {
      if (rec.time > activeLayer->currentTime) continue;
      const LoadedProduct* frameLp = myData.requestProduct(activeLayer->sourceName, rec);
      if (!frameLp || frameLp->data.kind != RgProductData::Kind::DataTable || !frameLp->data.dataTable) {
        continue;
      }
      const RgDataTableData& ftab = *frameLp->data.dataTable;
      if (ftab.idCol < 0 || !ftab.hasGeo()) continue;
      const auto& idCol = ftab.columns[static_cast<size_t>(ftab.idCol)];
      const RgTime ptTime = (ftab.time.getSecondsSinceEpoch() > 0) ? ftab.time : rec.time;

      for (size_t r = 0; r < ftab.numRows; ++r) {
        const std::string cid = idCol.asString(r);
        if (cellColorMap.find(cid) == cellColorMap.end()) continue;
        double lat = 0.0, lon = 0.0, htKm = 0.25;
        if (!ftab.rowLatLonHeight(r, lat, lon, htKm)) continue;
        const Vec3d ecef = latLonHeightToECEF(lat, lon, pane.flatProjection ? 0.32 : htKm);
        ImVec2 pt;
        if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, ecef, pt)) continue;
        tracks[cid].push_back({ ptTime, pt });
      }
    }

    auto drawTrack = [&](const std::string& cid, const std::vector<TrackPt>& pts, bool isSel) {
      if (pts.size() < 2) return;
      const auto cit = cellColorMap.find(cid);
      const RgColor c = (cit != cellColorMap.end()) ? cit->second : RgColor(64, 224, 255, 255);
      const ImU32 lineCol = isSel
        ? IM_COL32(255, 230, 80, 245)
        : IM_COL32(c.r, c.g, c.b, 165);
      const ImU32 bgCol = isSel ? IM_COL32(0, 0, 0, 225) : IM_COL32(0, 0, 0, 145);
      const float lw = isSel ? 2.8f : 1.5f;

      for (size_t k = 1; k < pts.size(); ++k) {
        dl->AddLine(pts[k - 1].pt, pts[k].pt, bgCol, lw + 1.8f);
        dl->AddLine(pts[k - 1].pt, pts[k].pt, lineCol, lw);
      }
      for (size_t k = 0; k + 1 < pts.size(); ++k) {
        const float dr = isSel ? 3.8f : 2.3f;
        dl->AddCircleFilled(pts[k].pt, dr + 1.0f, bgCol, 12);
        dl->AddCircleFilled(pts[k].pt, dr, lineCol, 12);
      }
      if (isSel) {
        const std::string tLbl = pts.front().time.formatUTC("%H:%MZ");
        drawOutlinedText(dl, ImVec2(pts.front().pt.x - 18.0f, pts.front().pt.y + 6.0f),
                         IM_COL32(255, 235, 130, 240), tLbl.c_str());
      }
    };

    for (const auto& kv : tracks) {
      if (kv.first != st.selectedCellId) drawTrack(kv.first, kv.second, false);
    }
    if (!st.selectedCellId.empty()) {
      auto sit = tracks.find(st.selectedCellId);
      if (sit != tracks.end()) drawTrack(sit->first, sit->second, true);
    }
  }

  // 1. Selected cell dashed 60-minute Forecast Track (+15/+30/+45/+60m)
  if (st.showForecastTrack && st.selectedRow >= 0 && static_cast<size_t>(st.selectedRow) < tab.numRows) {
    const size_t sr = static_cast<size_t>(st.selectedRow);
    double lat = 0.0, lon = 0.0, htKm = 0.25;
    double eastKmHr = 0.0, northKmHr = 0.0;
    if (tab.rowLatLonHeight(sr, lat, lon, htKm) && tab.rowMotionKmPerHr(sr, eastKmHr, northKmHr)) {
      const double cosLat = std::max(0.2, std::cos(lat * 3.14159265358979323846 / 180.0));
      const double zKm = pane.flatProjection ? 0.35 : htKm;
      const ImU32 fcstCol = IM_COL32(110, 245, 255, 240);
      ImVec2 prevPt;
      bool hasPrev = projectECEFToScreen(pane.camera, aspect, imgPos, imgSize,
                                         latLonHeightToECEF(lat, lon, zKm), prevPt);
      for (int mins : { 15, 30, 45, 60 }) {
        const double hrs = static_cast<double>(mins) / 60.0;
        const double fLat = lat + (northKmHr * hrs) / 111.2;
        const double fLon = lon + (eastKmHr * hrs) / (111.2 * cosLat);
        ImVec2 fPt;
        if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize,
                                 latLonHeightToECEF(fLat, fLon, zKm), fPt)) {
          hasPrev = false;
          continue;
        }
        if (hasPrev) {
          drawDashedLine2D(dl, prevPt, fPt, IM_COL32(0, 0, 0, 210), 3.4f, 6.0f, 4.0f);
          drawDashedLine2D(dl, prevPt, fPt, fcstCol, 1.9f, 6.0f, 4.0f);
        }
        dl->AddCircleFilled(fPt, 4.2f, IM_COL32(0, 0, 0, 220), 12);
        dl->AddCircleFilled(fPt, 2.8f, fcstCol, 12);
        if (mins == 30 || mins == 60) {
          char ml[16];
          std::snprintf(ml, sizeof(ml), "+%dm", mins);
          drawOutlinedText(dl, ImVec2(fPt.x + 5.0f, fPt.y - ImGui::GetFontSize() * 0.5f),
                           fcstCol, ml);
        }
        prevPt = fPt;
        hasPrev = true;
      }
    }
  }

  // 2. Motion vector arrows (30-min)
  if (st.showVectors) {
    for (const auto& m : markers) {
      double eastKmHr = 0.0, northKmHr = 0.0;
      if (!tab.rowMotionKmPerHr(m.row, eastKmHr, northKmHr)) continue;
      const double eastKm = eastKmHr * 0.5;
      const double northKm = northKmHr * 0.5;
      const double dLat = northKm / 111.2;
      const double cosLat = std::max(0.2, std::cos(m.lat * 3.14159265358979323846 / 180.0));
      const double dLon = eastKm / (111.2 * cosLat);
      double endHtKm = 0.35;
      if (!pane.flatProjection) {
        double tmpLat = 0.0, tmpLon = 0.0;
        tab.rowLatLonHeight(m.row, tmpLat, tmpLon, endHtKm);
      }
      ImVec2 ePt;
      if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize,
                               latLonHeightToECEF(m.lat + dLat, m.lon + dLon, endHtKm), ePt)) {
        continue;
      }

      const float vx = ePt.x - m.pt.x;
      const float vy = ePt.y - m.pt.y;
      const float vLen = std::hypot(vx, vy);
      if (vLen < 6.0f) continue;

      const ImU32 vecCol = (m.selected || m.hovered)
        ? IM_COL32(255, 240, 120, 255)
        : IM_COL32(m.col.r, m.col.g, m.col.b, 225);
      dl->AddLine(m.pt, ePt, IM_COL32(0, 0, 0, 200), 3.2f);
      dl->AddLine(m.pt, ePt, vecCol, (m.selected || m.hovered) ? 2.2f : 1.6f);

      const float ux = vx / vLen;
      const float uy = vy / vLen;
      const float ah = 7.0f;
      const float aw = 4.0f;
      const ImVec2 pL(ePt.x - ux * ah - uy * aw, ePt.y - uy * ah + ux * aw);
      const ImVec2 pR(ePt.x - ux * ah + uy * aw, ePt.y - uy * ah - ux * aw);
      dl->AddTriangleFilled(ePt, pL, pR, vecCol);
    }
  }

  // 3. Circle markers
  if (st.showMarkers) {
    auto drawMarker = [&](const ProjectedMarker& m) {
      const float r = m.selected ? 8.5f : (m.hovered ? 7.5f : 6.0f);
      if (m.selected || m.hovered) {
        const ImU32 ringCol = m.selected ? IM_COL32(255, 230, 75, 255) : IM_COL32(255, 255, 255, 240);
        dl->AddCircle(m.pt, r + 3.0f, IM_COL32(0, 0, 0, 220), 20, 3.5f);
        dl->AddCircle(m.pt, r + 3.0f, ringCol, 20, 2.0f);
      }
      dl->AddCircleFilled(m.pt, r + 1.4f, IM_COL32(0, 0, 0, 230), 20);
      dl->AddCircleFilled(m.pt, r, IM_COL32(m.col.r, m.col.g, m.col.b, 255), 20);
    };
    for (const auto& m : markers) {
      if (!m.selected && !m.hovered) drawMarker(m);
    }
    for (const auto& m : markers) {
      if (m.selected || m.hovered) drawMarker(m);
    }
  }

  // 4. Collision-culled text labels
  if (st.showMarkers && st.showLabels && labelCol >= 0) {
    std::vector<const ProjectedMarker*> order;
    order.reserve(markers.size());
    for (const auto& m : markers) order.push_back(&m);
    std::stable_sort(order.begin(), order.end(), [](const ProjectedMarker* a, const ProjectedMarker* b) {
      const int pa = (a->selected ? 2 : 0) + (a->hovered ? 1 : 0);
      const int pb = (b->selected ? 2 : 0) + (b->hovered ? 1 : 0);
      return pa > pb;
    });

    std::vector<std::pair<ImVec2, ImVec2>> placed;
    placed.reserve(order.size());
    const float fH = ImGui::GetFontSize();

    for (const ProjectedMarker* m : order) {
      std::string lbl = tab.columns[static_cast<size_t>(labelCol)].asString(m->row);
      if (lbl.empty()) continue;
      if (colorCol >= 0 && colorCol != labelCol) {
        const std::string valStr = tab.columns[static_cast<size_t>(colorCol)].asString(m->row);
        if (!valStr.empty() && valStr != "---") {
          lbl += " (" + valStr + ")";
        }
      }
      const ImVec2 sz = ImGui::CalcTextSize(lbl.c_str());
      float lx = m->pt.x + 10.0f;
      if (lx + sz.x > imgPos.x + imgSize.x - 4.0f) {
        lx = m->pt.x - 10.0f - sz.x;
      }
      lx = std::clamp(lx, imgPos.x + 4.0f,
                      std::max(imgPos.x + 4.0f, imgPos.x + imgSize.x - sz.x - 4.0f));
      const float ly = std::clamp(m->pt.y - fH * 0.5f,
                                  imgPos.y + 4.0f,
                                  std::max(imgPos.y + 4.0f, imgPos.y + imgSize.y - sz.y - 4.0f));
      const ImVec2 rMin(lx - 2.0f, ly - 1.0f);
      const ImVec2 rMax(lx + sz.x + 2.0f, ly + sz.y + 1.0f);

      bool collides = false;
      if (!m->selected && !m->hovered) {
        for (const auto& box : placed) {
          if (rectsOverlap(rMin, rMax, box.first, box.second)) {
            collides = true;
            break;
          }
        }
      }
      if (collides) continue;

      const ImU32 txtCol = (m->selected || m->hovered)
        ? IM_COL32(255, 245, 160, 255)
        : IM_COL32(240, 245, 255, 255);
      drawOutlinedText(dl, ImVec2(lx, ly), txtCol, lbl.c_str());
      placed.push_back({ rMin, rMax });
    }
  }

  // 5. Hover tooltip for map marker
  if (st.showMarkers && bestHoverRow >= 0 && mapHovered && !anyCameraDrag) {
    ImGui::BeginTooltip();
    const size_t hr = static_cast<size_t>(bestHoverRow);
    const std::string title = (tab.idCol >= 0)
      ? (myData.getShortName(activeLayer->productName) + "  " +
         tab.columns[static_cast<size_t>(tab.idCol)].asString(hr))
      : myData.getShortName(activeLayer->productName);
    ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "%s", title.c_str());
    ImGui::Separator();
    for (size_t c = 0; c < tab.columns.size(); ++c) {
      const auto& col = tab.columns[c];
      if (!col.units.empty()) {
        ImGui::Text("%s: %s %s", col.name.c_str(), col.asString(hr).c_str(), col.units.c_str());
      } else {
        ImGui::Text("%s: %s", col.name.c_str(), col.asString(hr).c_str());
      }
    }
    ImGui::EndTooltip();
  }
}

void wg_App::drawDataTableSubView(DisplayPane& pane,
                                  const LoadedProduct& loaded,
                                  const ProductLayer& layer,
                                  const ImVec2& vMin,
                                  const ImVec2& vMax,
                                  bool& wantActivatePane)
{
  wantActivatePane = false;
  if (!loaded.data.dataTable || !loaded.data.dataTable->valid()) return;

  DataTableState& st = pane.dataTable;
  const RgDataTableData& tab = *loaded.data.dataTable;
  st.lastViewRect = SliceRect2f{ vMin.x, vMin.y, vMax.x, vMax.y };

  if (st.boundProductGen != loaded.generationId) {
    st.resetForProduct(tab, loaded.generationId);
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float vw = std::max(1.0f, vMax.x - vMin.x);
  const float vh = std::max(1.0f, vMax.y - vMin.y);

  const float sepH = 4.0f;
  const bool showTrend = st.showTrendChart && (vh >= 220.0f);
  const float tableH = showTrend
    ? std::floor(std::clamp(vh * st.tableHeightFrac, 96.0f, vh - 110.0f - sepH))
    : vh;
  const float trendH = showTrend ? std::max(80.0f, vh - tableH - sepH) : 0.0f;

  // Locate layer index in pane for click-to-scrub navigation
  int layerIdx = -1;
  for (size_t i = 0; i < pane.products.size(); ++i) {
    if (&pane.products[i] == &layer) {
      layerIdx = static_cast<int>(i);
      break;
    }
  }

  dl->PushClipRect(vMin, vMax, true);
  dl->AddRectFilled(vMin, vMax, IM_COL32(14, 17, 23, 255));
  dl->PopClipRect();

  ImGui::PushID(pane.id);
  ImGui::PushID("dt_view");

  // --- Top: Table panel ---
  ImGui::SetCursorScreenPos(vMin);
  if (ImGui::BeginChild("##dt_child", ImVec2(vw, tableH), true, ImGuiWindowFlags_NoScrollbar)) {
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
         ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
      wantActivatePane = true;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f, 3.0f));

    auto toggleChip = [&](const char* lbl, const char* idSuffix, bool& flag, const char* tip) {
      const bool wasOn = flag;
      if (wasOn) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.48f, 0.78f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.56f, 0.88f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
      } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.20f, 0.26f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.29f, 0.36f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.84f, 0.89f, 0.95f, 1.0f));
      }
      char btnLbl[64];
      std::snprintf(btnLbl, sizeof(btnLbl), "%s##%s", lbl, idSuffix);
      if (ImGui::SmallButton(btnLbl)) {
        flag = !flag;
        wantActivatePane = true;
      }
      if (ImGui::IsItemHovered() && tip && *tip) {
        ImGui::SetTooltip("%s", tip);
      }
      ImGui::PopStyleColor(3);
    };

    toggleChip(st.fullPaneMode ? "Split" : "Full", "dt_full", st.fullPaneMode,
               "Toggle between split Map+Table view and full-pane view.");
    ImGui::SameLine();
    toggleChip("Markers", "dt_markers", st.showMarkers, "Show geo-markers on the map.");
    ImGui::SameLine();
    toggleChip("Labels", "dt_labels", st.showLabels, "Show collision-culled labels on the map.");
    ImGui::SameLine();
    toggleChip("Tracks", "dt_tracks", st.showTracks, "Show multi-frame past storm tracks on the map.");
    ImGui::SameLine();
    toggleChip("Fcst", "dt_fcst", st.showForecastTrack, "Show dashed 60-min forecast track for selected cell.");
    ImGui::SameLine();
    toggleChip("Vec", "dt_vectors", st.showVectors, "Show 30-min motion vector arrows.");
    ImGui::SameLine();
    toggleChip("Trend", "dt_trend", st.showTrendChart, "Show 1D attribute-vs-time trend chart below the table.");
    ImGui::SameLine();
    if (ImGui::SmallButton("Center##dt_ctr")) {
      double lat = 0.0, lon = 0.0, ht = 0.0;
      if (st.selectedRow >= 0 && static_cast<size_t>(st.selectedRow) < tab.numRows &&
          tab.rowLatLonHeight(static_cast<size_t>(st.selectedRow), lat, lon, ht)) {
        pane.camera.goToLocation(lon, lat, 260.0, 0.0, 0.0);
        syncOtherCameras(pane);
      } else {
        ProductLayer tmpLayer = layer;
        centerCameraOnProduct(pane, tmpLayer);
        syncOtherCameras(pane);
      }
      wantActivatePane = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Export...##dt_exp")) {
      ImGui::OpenPopup("##dt_export_menu");
    }
    if (ImGui::BeginPopup("##dt_export_menu")) {
      if (ImGui::MenuItem("Table Data (CSV)")) {
        exportDataTableCsv(pane, loaded, layer);
      }
      ImGui::Separator();
      const bool canTrendPng = showTrend && st.lastTrendNoToolbarRect.valid();
      const bool canTrendPy = !st.selectedCellId.empty() || st.selectedRow >= 0;
      if (ImGui::MenuItem("Trend Screenshot (PNG)...", nullptr, false, canTrendPng)) {
        openDataTableTrendPngExportModal(pane);
      }
      if (ImGui::MenuItem("Trend Python / Matplotlib (.py)...", nullptr, false, canTrendPy)) {
        openDataTableTrendPythonExportModal(pane);
      }
      ImGui::EndPopup();
    }

    // Toolbar row 2: Filter, Color By, Label By, count
    ImGui::SetNextItemWidth(std::clamp(vw * 0.24f, 80.0f, 160.0f));
    if (ImGui::InputTextWithHint("##dt_filter", "Filter rows...", st.filterBuf, sizeof(st.filterBuf))) {
      rebuildDisplayRows(st, tab);
    }

    const int effColorCol = st.effectiveColorCol(tab);
    const int effLabelCol = st.effectiveLabelCol(tab);

    if (vw >= 340.0f) {
      ImGui::SameLine();
      const char* colorPreview = (st.colorByCol == -2)
        ? (effColorCol >= 0 ? tab.columns[static_cast<size_t>(effColorCol)].name.c_str() : "Auto")
        : ((st.colorByCol == -1) ? "None"
                                 : tab.columns[static_cast<size_t>(st.colorByCol)].name.c_str());
      ImGui::SetNextItemWidth(std::clamp(vw * 0.20f, 74.0f, 125.0f));
      if (ImGui::BeginCombo("##dt_color", colorPreview)) {
        if (ImGui::Selectable("Auto##dtc", st.colorByCol == -2)) st.colorByCol = -2;
        if (ImGui::Selectable("None (Uniform)##dtc", st.colorByCol == -1)) st.colorByCol = -1;
        for (size_t c = 0; c < tab.columns.size(); ++c) {
          if (!tab.columns[c].isNumeric()) continue;
          const bool sel = (st.colorByCol == static_cast<int>(c));
          if (ImGui::Selectable(tab.columns[c].name.c_str(), sel)) {
            st.colorByCol = static_cast<int>(c);
          }
        }
        ImGui::EndCombo();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Color markers, tracks & table swatches by numeric column.");
    }

    if (vw >= 460.0f) {
      ImGui::SameLine();
      const char* labelPreview = (st.labelByCol == -2)
        ? (effLabelCol >= 0 ? tab.columns[static_cast<size_t>(effLabelCol)].name.c_str() : "Auto")
        : ((st.labelByCol == -1) ? "None"
                                 : tab.columns[static_cast<size_t>(st.labelByCol)].name.c_str());
      ImGui::SetNextItemWidth(std::clamp(vw * 0.18f, 68.0f, 115.0f));
      if (ImGui::BeginCombo("##dt_label", labelPreview)) {
        if (ImGui::Selectable("Auto##dtl", st.labelByCol == -2)) st.labelByCol = -2;
        if (ImGui::Selectable("None##dtl", st.labelByCol == -1)) st.labelByCol = -1;
        for (size_t c = 0; c < tab.columns.size(); ++c) {
          const bool sel = (st.labelByCol == static_cast<int>(c));
          if (ImGui::Selectable(tab.columns[c].name.c_str(), sel)) {
            st.labelByCol = static_cast<int>(c);
          }
        }
        ImGui::EndCombo();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Choose column used for map marker labels.");
    }

    ImGui::SameLine();
    ImGui::TextDisabled("%zu/%zu", st.displayRows.size(), tab.numRows);
    ImGui::PopStyleVar(2);

    ImGui::Separator();

    double minVal = 0.0, maxVal = 1.0;
    const bool hasRange = (effColorCol >= 0) && tab.columnMinMax(effColorCol, minVal, maxVal);

    const ImGuiTableFlags tblFlags =
      ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX |
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
      ImGuiTableFlags_SizingFixedFit;

    const int nCols = static_cast<int>(tab.columns.size());
    if (nCols > 0 && ImGui::BeginTable("##dt_grid", nCols, tblFlags)) {
      ImGui::TableSetupScrollFreeze(1, 1);
      for (int c = 0; c < nCols; ++c) {
        const auto& col = tab.columns[static_cast<size_t>(c)];
        std::string hdr = col.name;
        if (!col.units.empty()) hdr += " (" + col.units + ")";
        ImGuiTableColumnFlags cf = ImGuiTableColumnFlags_None;
        if (c == 0) cf |= ImGuiTableColumnFlags_DefaultSort;
        ImGui::TableSetupColumn(hdr.c_str(), cf, 0.0f, static_cast<ImGuiID>(c));
      }
      ImGui::TableHeadersRow();

      if (ImGuiTableSortSpecs* sortSpecs = ImGui::TableGetSortSpecs()) {
        if (sortSpecs->SpecsDirty) {
          if (sortSpecs->SpecsCount > 0) {
            st.sortCol = static_cast<int>(sortSpecs->Specs[0].ColumnUserID);
            st.sortAscending = (sortSpecs->Specs[0].SortDirection == ImGuiSortDirection_Ascending);
          } else {
            st.sortCol = -1;
          }
          rebuildDisplayRows(st, tab);
          sortSpecs->SpecsDirty = false;
        }
      }

      if (st.displayRows.empty() && tab.numRows > 0 && st.filterBuf[0] == '\0') {
        rebuildDisplayRows(st, tab);
      }

      for (size_t rowIdx : st.displayRows) {
        const bool isSel = (static_cast<int>(rowIdx) == st.selectedRow);
        const bool isHov = (static_cast<int>(rowIdx) == st.hoveredRow);
        ImGui::TableNextRow();
        if (isHov && !isSel) {
          ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(55, 85, 115, 120));
        }

        const RgColor sw = markerColorForRow(loaded, tab, effColorCol, rowIdx, hasRange, minVal, maxVal);
        ImGui::PushID(static_cast<int>(rowIdx));
        for (int c = 0; c < nCols; ++c) {
          ImGui::TableSetColumnIndex(c);
          const std::string cellStr = tab.columns[static_cast<size_t>(c)].asString(rowIdx);
          if (c == 0) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float fH = ImGui::GetFontSize();
            ImDrawList* tdl = ImGui::GetWindowDrawList();
            tdl->AddCircleFilled(ImVec2(p.x + 5.0f, p.y + fH * 0.5f), 4.2f,
                                 IM_COL32(sw.r, sw.g, sw.b, 255), 14);
            tdl->AddCircle(ImVec2(p.x + 5.0f, p.y + fH * 0.5f), 4.2f,
                           IM_COL32(0, 0, 0, 200), 14, 1.0f);
            ImGui::SetCursorScreenPos(ImVec2(p.x + 14.0f, p.y));
            if (ImGui::Selectable(cellStr.c_str(), isSel,
                                  ImGuiSelectableFlags_SpanAllColumns |
                                  ImGuiSelectableFlags_AllowDoubleClick)) {
              st.selectedRow = static_cast<int>(rowIdx);
              if (tab.idCol >= 0) {
                st.selectedCellId = tab.columns[static_cast<size_t>(tab.idCol)].asString(rowIdx);
              }
              wantActivatePane = true;
              if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                double lat = 0.0, lon = 0.0, ht = 0.0;
                if (tab.rowLatLonHeight(rowIdx, lat, lon, ht)) {
                  pane.camera.goToLocation(lon, lat, 260.0, 0.0, 0.0);
                  syncOtherCameras(pane);
                }
              }
            }
            if (isSel && st.scrollToSelected) {
              ImGui::SetScrollHereY(0.5f);
              st.scrollToSelected = false;
            }
          } else {
            ImGui::TextUnformatted(cellStr.c_str());
          }
        }
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
  }
  ImGui::EndChild();

  // --- Draggable horizontal splitter + Bottom Dual-Axis 1D Trend Chart ---
  if (showTrend) {
    const float splitY = vMin.y + tableH;
    ImGui::SetCursorScreenPos(ImVec2(vMin.x, splitY));
    ImGui::InvisibleButton("##dt_hsplit", ImVec2(vw, sepH));
    const bool sHov = ImGui::IsItemHovered();
    const bool sAct = ImGui::IsItemActive();
    if (sHov || sAct) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (sAct && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
      st.tableHeightFrac = std::clamp((ImGui::GetIO().MousePos.y - vMin.y) / vh, 0.25f, 0.78f);
    }
    dl->AddRectFilled(ImVec2(vMin.x, splitY), ImVec2(vMax.x, splitY + sepH),
                      (sHov || sAct) ? IM_COL32(70, 150, 225, 255) : IM_COL32(55, 65, 82, 255));

    const ImVec2 tMin(vMin.x, splitY + sepH);
    const ImVec2 tMax(vMax.x, tMin.y + trendH);
    const float fh = ImGui::GetFontSize();
    const float barH = std::max(24.0f, fh + 10.0f);
    const bool light = st.trendLightTheme;

    const ImU32 bgCol = light ? IM_COL32(250, 251, 253, 255) : IM_COL32(10, 13, 18, 255);
    const ImU32 plotBg = light ? IM_COL32(244, 246, 250, 255) : IM_COL32(12, 16, 22, 255);
    const ImU32 barBg = light ? IM_COL32(236, 240, 246, 255) : IM_COL32(18, 23, 31, 255);
    const ImU32 fgCol = light ? IM_COL32(24, 30, 40, 255) : IM_COL32(226, 234, 246, 255);
    const ImU32 mutedCol = light ? IM_COL32(82, 92, 108, 255) : IM_COL32(150, 166, 188, 255);
    const ImU32 borderCol = light ? IM_COL32(110, 120, 136, 255) : IM_COL32(95, 112, 136, 220);
    const ImU32 gridCol = light ? IM_COL32(95, 108, 128, 110) : IM_COL32(190, 210, 235, 72);
    const ImU32 c1 = light ? IM_COL32(2, 120, 192, 255) : IM_COL32(56, 189, 248, 255);
    const ImU32 c2 = light ? IM_COL32(205, 118, 6, 255) : IM_COL32(251, 191, 36, 255);
    const ImU32 curCol = light ? IM_COL32(215, 38, 38, 235) : IM_COL32(248, 113, 113, 235);

    DataTableTrendSeries series;
    const bool haveSeries = buildDataTableCellTrend(pane, loaded, layer, series);

    const float leftMargin = 48.0f;
    const float rightMargin = (haveSeries && series.hasY2Axis) ? 48.0f : 16.0f;
    const float topMargin = barH + 10.0f;
    const float bottomMargin = fh + 14.0f;
    const ImVec2 pMin(tMin.x + leftMargin, tMin.y + topMargin);
    const ImVec2 pMax(std::max(pMin.x + 16.0f, tMax.x - rightMargin),
                      std::max(pMin.y + 16.0f, tMax.y - bottomMargin));
    const ImVec2 pSize(pMax.x - pMin.x, pMax.y - pMin.y);

    // Precompute rects BEFORE toolbar Export... popup
    st.lastTrendViewRect = SliceRect2f{ tMin.x, tMin.y, tMax.x, tMax.y };
    st.lastTrendNoToolbarRect = SliceRect2f{ tMin.x, tMin.y + barH, tMax.x, tMax.y };
    st.lastTrendPlotRect = SliceRect2f{ pMin.x, pMin.y, pMax.x, pMax.y };

    dl->PushClipRect(tMin, tMax, true);
    dl->AddRectFilled(tMin, tMax, bgCol);
    dl->AddRectFilled(tMin, ImVec2(tMax.x, tMin.y + barH), barBg);
    dl->AddLine(ImVec2(tMin.x, tMin.y + barH), ImVec2(tMax.x, tMin.y + barH), borderCol, 1.0f);

    // Trend Toolbar
    ImGui::SetCursorScreenPos(ImVec2(tMin.x + 6.0f, tMin.y + 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));

    if (!st.selectedCellId.empty()) {
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(light ? ImVec4(0.05f, 0.35f, 0.65f, 1.0f) : ImVec4(0.45f, 0.85f, 1.0f, 1.0f),
                         "Cell %s", st.selectedCellId.c_str());
    } else {
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("Trend");
    }

    const int effY1 = st.effectiveTrendY1Col(tab);
    const int effY2 = st.effectiveTrendY2Col(tab);

    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::clamp(vw * 0.17f, 68.0f, 112.0f));
    const char* y1Prev = (effY1 >= 0) ? tab.columns[static_cast<size_t>(effY1)].name.c_str() : "Y1";
    if (ImGui::BeginCombo("##tr_y1", y1Prev)) {
      for (size_t c = 0; c < tab.columns.size(); ++c) {
        if (!tab.columns[c].isNumeric()) continue;
        if (ImGui::Selectable(tab.columns[c].name.c_str(), effY1 == static_cast<int>(c))) {
          st.trendY1Col = static_cast<int>(c);
        }
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Primary Y1 attribute (left axis).");

    if (vw >= 340.0f) {
      ImGui::SameLine();
      ImGui::SetNextItemWidth(std::clamp(vw * 0.17f, 68.0f, 112.0f));
      const char* y2Prev = (effY2 >= 0) ? tab.columns[static_cast<size_t>(effY2)].name.c_str() : "Y2: None";
      if (ImGui::BeginCombo("##tr_y2", y2Prev)) {
        if (ImGui::Selectable("None##try2", effY2 < 0)) st.trendY2Col = -1;
        for (size_t c = 0; c < tab.columns.size(); ++c) {
          if (!tab.columns[c].isNumeric() || static_cast<int>(c) == effY1) continue;
          if (ImGui::Selectable(tab.columns[c].name.c_str(), effY2 == static_cast<int>(c))) {
            st.trendY2Col = static_cast<int>(c);
          }
        }
        ImGui::EndCombo();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Secondary Y2 attribute (right axis).");
    }

    auto trChip = [&](const char* lbl, const char* idSuffix, bool& flag) {
      const bool wasOn = flag;
      if (wasOn) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.48f, 0.78f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
      } else {
        ImGui::PushStyleColor(ImGuiCol_Button, light ? ImVec4(0.84f, 0.87f, 0.92f, 1.0f)
                                                     : ImVec4(0.16f, 0.20f, 0.26f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, light ? ImVec4(0.12f, 0.16f, 0.22f, 1.0f)
                                                   : ImVec4(0.84f, 0.89f, 0.95f, 1.0f));
      }
      char b[64];
      std::snprintf(b, sizeof(b), "%s##%s", lbl, idSuffix);
      if (ImGui::SmallButton(b)) { flag = !flag; wantActivatePane = true; }
      ImGui::PopStyleColor(2);
    };

    ImGui::SameLine();
    trChip(st.trendLightTheme ? "Light" : "Dark", "tr_theme", st.trendLightTheme);
    ImGui::SameLine();
    trChip("Grid", "tr_grid", st.trendShowGrid);
    ImGui::SameLine();
    if (ImGui::SmallButton("Export...##tr_exp")) {
      ImGui::OpenPopup("##tr_export_menu");
    }
    if (ImGui::BeginPopup("##tr_export_menu")) {
      if (ImGui::MenuItem("Trend Screenshot (PNG)...", nullptr, false, st.lastTrendNoToolbarRect.valid())) {
        openDataTableTrendPngExportModal(pane);
      }
      if (ImGui::MenuItem("Python / Matplotlib (.py)...", nullptr, false, haveSeries)) {
        openDataTableTrendPythonExportModal(pane);
      }
      ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);

    // Plot area background & border
    dl->AddRectFilled(pMin, pMax, plotBg);
    dl->AddRect(pMin, pMax, borderCol, 0.0f, 0, 1.0f);

    if (!haveSeries) {
      const char* msg = (tab.idCol < 0)
        ? "No ID column detected for cell trend tracking."
        : "Select a storm row or map marker to plot its time trend.";
      const ImVec2 msz = ImGui::CalcTextSize(msg);
      dl->AddText(ImVec2(pMin.x + std::max(4.0f, (pSize.x - msz.x) * 0.5f),
                         pMin.y + std::max(4.0f, (pSize.y - msz.y) * 0.5f)),
                  mutedCol, msg);
    } else {
      double tMinSec = static_cast<double>(series.samples.front().time.epochSec);
      double tMaxSec = static_cast<double>(series.samples.back().time.epochSec);
      if (tMaxSec <= tMinSec + 1.0) { tMinSec -= 300.0; tMaxSec += 300.0; }
      const double tSpan = tMaxSec - tMinSec;

      bool hasY1 = false, hasY2 = false;
      double y1Lo = 0.0, y1Hi = 0.0, y2Lo = 0.0, y2Hi = 0.0;
      for (const auto& s : series.samples) {
        if (s.hasY1) {
          if (!hasY1) { y1Lo = y1Hi = s.y1; hasY1 = true; }
          else { y1Lo = std::min(y1Lo, s.y1); y1Hi = std::max(y1Hi, s.y1); }
        }
        if (series.hasY2Axis && s.hasY2) {
          if (!hasY2) { y2Lo = y2Hi = s.y2; hasY2 = true; }
          else { y2Lo = std::min(y2Lo, s.y2); y2Hi = std::max(y2Hi, s.y2); }
        }
      }
      double y1Min = 0.0, y1Max = 1.0, y1Step = 0.5;
      double y2Min = 0.0, y2Max = 1.0, y2Step = 0.5;
      computeNiceAxisRange(hasY1, y1Lo, y1Hi, y1Min, y1Max, y1Step);
      computeNiceAxisRange(hasY2, y2Lo, y2Hi, y2Min, y2Max, y2Step);

      auto toX = [&](double epochSec) -> float {
        return pMin.x + static_cast<float>((epochSec - tMinSec) / tSpan) * pSize.x;
      };
      auto toY1 = [&](double val) -> float {
        return pMax.y - static_cast<float>((val - y1Min) / (y1Max - y1Min)) * pSize.y;
      };
      auto toY2 = [&](double val) -> float {
        return pMax.y - static_cast<float>((val - y2Min) / (y2Max - y2Min)) * pSize.y;
      };

      // Gridlines & Y1 ticks
      float lastY1Drawn = pMax.y + 20.0f;
      for (double v = y1Min; v <= y1Max + y1Step * 0.01; v += y1Step) {
        const float y = toY1(v);
        if (y < pMin.y - 1.0f || y > pMax.y + 1.0f) continue;
        if (st.trendShowGrid && y > pMin.y + 2.0f && y < pMax.y - 2.0f) {
          drawDashedLine2D(dl, ImVec2(pMin.x, y), ImVec2(pMax.x, y), gridCol, 1.0f);
        }
        dl->AddLine(ImVec2(pMin.x - 4.0f, y), ImVec2(pMin.x, y), c1, 1.0f);
        char lbl[24];
        std::snprintf(lbl, sizeof(lbl), (y1Step < 0.99) ? "%.1f" : "%.0f", v);
        const ImVec2 sz = ImGui::CalcTextSize(lbl);
        const float ly = std::clamp(y - sz.y * 0.5f, pMin.y, std::max(pMin.y, pMax.y - sz.y));
        if (ly + sz.y <= lastY1Drawn - 2.0f) {
          dl->AddText(ImVec2(pMin.x - sz.x - 6.0f, ly), c1, lbl);
          lastY1Drawn = ly;
        }
      }

      // Y2 ticks
      if (series.hasY2Axis && hasY2) {
        float lastY2Drawn = pMax.y + 20.0f;
        for (double v = y2Min; v <= y2Max + y2Step * 0.01; v += y2Step) {
          const float y = toY2(v);
          if (y < pMin.y - 1.0f || y > pMax.y + 1.0f) continue;
          dl->AddLine(ImVec2(pMax.x, y), ImVec2(pMax.x + 4.0f, y), c2, 1.0f);
          char lbl[24];
          std::snprintf(lbl, sizeof(lbl), (y2Step < 0.99) ? "%.1f" : "%.0f", v);
          const ImVec2 sz = ImGui::CalcTextSize(lbl);
          const float ly = std::clamp(y - sz.y * 0.5f, pMin.y, std::max(pMin.y, pMax.y - sz.y));
          if (ly + sz.y <= lastY2Drawn - 2.0f) {
            dl->AddText(ImVec2(pMax.x + 6.0f, ly), c2, lbl);
            lastY2Drawn = ly;
          }
        }
      }

      // X-axis sample time ticks
      float drawnX = pMin.x - 10.0f;
      for (const auto& s : series.samples) {
        const float x = toX(static_cast<double>(s.time.epochSec));
        if (st.trendShowGrid && x > pMin.x + 2.0f && x < pMax.x - 2.0f) {
          drawDashedLine2D(dl, ImVec2(x, pMin.y), ImVec2(x, pMax.y), gridCol, 1.0f);
        }
        dl->AddLine(ImVec2(x, pMax.y), ImVec2(x, pMax.y + 4.0f), borderCol, 1.0f);
        const std::string tLbl = s.time.formatUTC("%H:%M");
        const float lw = ImGui::CalcTextSize(tLbl.c_str()).x;
        const float lx = std::clamp(x - lw * 0.5f, pMin.x, std::max(pMin.x, pMax.x - lw));
        if (lx >= drawnX + 8.0f) {
          dl->AddText(ImVec2(lx, pMax.y + 5.0f), fgCol, tLbl.c_str());
          drawnX = lx + lw;
        }
      }

      // Current scan vertical marker
      if (series.currentTime.getSecondsSinceEpoch() > 0) {
        const float cx = toX(static_cast<double>(series.currentTime.epochSec));
        if (cx >= pMin.x - 1.0f && cx <= pMax.x + 1.0f) {
          drawDashedLine2D(dl, ImVec2(cx, pMin.y), ImVec2(cx, pMax.y), curCol, 1.5f, 4.0f, 3.0f);
        }
      }

      // Y2 dashed polyline + square markers
      if (series.hasY2Axis && hasY2) {
        bool havePrev = false;
        ImVec2 prev;
        for (const auto& s : series.samples) {
          if (!s.hasY2) { havePrev = false; continue; }
          const ImVec2 pt(toX(static_cast<double>(s.time.epochSec)), toY2(s.y2));
          if (havePrev) drawDashedLine2D(dl, prev, pt, c2, 1.8f, 6.0f, 3.0f);
          prev = pt;
          havePrev = true;
        }
        for (const auto& s : series.samples) {
          if (!s.hasY2) continue;
          const ImVec2 pt(toX(static_cast<double>(s.time.epochSec)), toY2(s.y2));
          const bool isCur = (s.time == series.currentTime);
          const float r = isCur ? 4.2f : 3.0f;
          dl->AddRectFilled(ImVec2(pt.x - r, pt.y - r), ImVec2(pt.x + r, pt.y + r), c2);
          if (isCur) dl->AddRect(ImVec2(pt.x - r - 1.5f, pt.y - r - 1.5f),
                                 ImVec2(pt.x + r + 1.5f, pt.y + r + 1.5f), curCol, 0.0f, 0, 1.5f);
        }
      }

      // Y1 solid polyline + circle markers
      {
        bool havePrev = false;
        ImVec2 prev;
        for (const auto& s : series.samples) {
          if (!s.hasY1) { havePrev = false; continue; }
          const ImVec2 pt(toX(static_cast<double>(s.time.epochSec)), toY1(s.y1));
          if (havePrev) dl->AddLine(prev, pt, c1, 2.2f);
          prev = pt;
          havePrev = true;
        }
        for (const auto& s : series.samples) {
          if (!s.hasY1) continue;
          const ImVec2 pt(toX(static_cast<double>(s.time.epochSec)), toY1(s.y1));
          const bool isCur = (s.time == series.currentTime);
          const float r = isCur ? 4.8f : 3.4f;
          dl->AddCircleFilled(pt, r + 1.0f, bgCol, 14);
          dl->AddCircleFilled(pt, r, c1, 14);
          if (isCur) dl->AddCircle(pt, r + 2.0f, curCol, 16, 1.5f);
        }
      }

      // Click-to-scrub & hover readout
      ImGui::SetCursorScreenPos(pMin);
      ImGui::InvisibleButton("##dt_trend_hit", pSize);
      const bool pHov = ImGui::IsItemHovered();
      const ImGuiIO& io = ImGui::GetIO();

      // Compact top-right inline legend inside plot (hidden when hover readout is active so they never collide)
      if (!pHov) {
        std::string l1 = series.y1Name + (series.y1Units.empty() ? "" : " (" + series.y1Units + ")");
        std::string l2 = series.hasY2Axis
          ? (series.y2Name + (series.y2Units.empty() ? "" : " (" + series.y2Units + ")"))
          : std::string();
        const float lw1 = ImGui::CalcTextSize(l1.c_str()).x;
        const float lw2 = l2.empty() ? 0.0f : ImGui::CalcTextSize(l2.c_str()).x;
        const float boxW = lw1 + (l2.empty() ? 0.0f : lw2 + 22.0f) + 22.0f;
        const float lx0 = std::max(pMin.x + 4.0f, pMax.x - boxW - 4.0f);
        const float ly0 = pMin.y + 4.0f;
        const ImU32 pillBg = light ? IM_COL32(255, 255, 255, 220) : IM_COL32(14, 18, 24, 220);
        dl->AddRectFilled(ImVec2(lx0, ly0), ImVec2(lx0 + boxW, ly0 + fh + 6.0f), pillBg, 3.0f);
        dl->AddRect(ImVec2(lx0, ly0), ImVec2(lx0 + boxW, ly0 + fh + 6.0f), borderCol, 3.0f);
        float tx = lx0 + 6.0f;
        dl->AddCircleFilled(ImVec2(tx + 4.0f, ly0 + (fh + 6.0f) * 0.5f), 3.2f, c1, 12);
        tx += 11.0f;
        dl->AddText(ImVec2(tx, ly0 + 3.0f), c1, l1.c_str());
        if (!l2.empty()) {
          tx += lw1 + 10.0f;
          dl->AddRectFilled(ImVec2(tx, ly0 + (fh + 6.0f) * 0.5f - 3.0f),
                            ImVec2(tx + 6.0f, ly0 + (fh + 6.0f) * 0.5f + 3.0f), c2);
          tx += 10.0f;
          dl->AddText(ImVec2(tx, ly0 + 3.0f), c2, l2.c_str());
        }
      }

      if (pHov) {
        size_t nearestIdx = 0;
        float bestDx = 1e9f;
        for (size_t i = 0; i < series.samples.size(); ++i) {
          const float sx = toX(static_cast<double>(series.samples[i].time.epochSec));
          const float dx = std::fabs(io.MousePos.x - sx);
          if (dx < bestDx) { bestDx = dx; nearestIdx = i; }
        }
        const auto& ns = series.samples[nearestIdx];
        const float sx = toX(static_cast<double>(ns.time.epochSec));
        drawDashedLine2D(dl, ImVec2(sx, pMin.y), ImVec2(sx, pMax.y), mutedCol, 1.0f, 3.0f, 3.0f);

        char ro[180];
        if (series.hasY2Axis && ns.hasY2 && ns.hasY1) {
          std::snprintf(ro, sizeof(ro), "%sZ | %s: %.1f %s | %s: %.1f %s",
                        ns.time.formatUTC("%H:%M").c_str(),
                        series.y1Name.c_str(), ns.y1, series.y1Units.c_str(),
                        series.y2Name.c_str(), ns.y2, series.y2Units.c_str());
        } else if (ns.hasY1) {
          std::snprintf(ro, sizeof(ro), "%sZ | %s: %.1f %s",
                        ns.time.formatUTC("%H:%M").c_str(),
                        series.y1Name.c_str(), ns.y1, series.y1Units.c_str());
        } else {
          std::snprintf(ro, sizeof(ro), "%sZ | click to scrub scan", ns.time.formatUTC("%H:%M").c_str());
        }
        const ImVec2 rsz = ImGui::CalcTextSize(ro);
        const ImU32 pillBg = light ? IM_COL32(255, 255, 255, 232) : IM_COL32(14, 18, 24, 232);
        dl->AddRectFilled(ImVec2(pMin.x + 5.0f, pMin.y + 4.0f),
                          ImVec2(pMin.x + rsz.x + 15.0f, pMin.y + rsz.y + 10.0f), pillBg, 3.0f);
        dl->AddRect(ImVec2(pMin.x + 5.0f, pMin.y + 4.0f),
                    ImVec2(pMin.x + rsz.x + 15.0f, pMin.y + rsz.y + 10.0f), borderCol, 3.0f);
        dl->AddText(ImVec2(pMin.x + 10.0f, pMin.y + 7.0f), fgCol, ro);

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && layerIdx >= 0) {
          wantActivatePane = true;
          gotoRecord(pane, layerIdx, ns.record, NavKind::Time);
        }
      }

      if (ImGui::BeginPopupContextItem("##dt_trend_ctx")) {
        ImGui::MenuItem("Paper Light Theme", nullptr, &st.trendLightTheme);
        ImGui::MenuItem("Show Gridlines", nullptr, &st.trendShowGrid);
        ImGui::Separator();
        if (ImGui::MenuItem("Export Trend Screenshot (PNG)...", nullptr, false,
                            st.lastTrendNoToolbarRect.valid())) {
          openDataTableTrendPngExportModal(pane);
        }
        if (ImGui::MenuItem("Export Trend to Python / Matplotlib (.py)...")) {
          openDataTableTrendPythonExportModal(pane);
        }
        ImGui::EndPopup();
      }
    }

    dl->PopClipRect();
  }

  ImGui::PopID();
  ImGui::PopID();
}

} // namespace w2sdl
