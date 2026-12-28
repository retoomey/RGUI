#include "rgTimeHeight.h"
#include "rgApp.h"

#include "util/sokol_imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace w2sdl
{

namespace
{

double chooseNiceTimeStepSec(double spanSec, int targetTicks)
{
  static constexpr double kSteps[] = {
    10.0, 30.0, 60.0, 120.0, 300.0, 600.0, 900.0, 1200.0, 1800.0,
    3600.0, 7200.0, 10800.0, 14400.0, 21600.0, 43200.0, 86400.0
  };
  const double raw = std::max(1.0, spanSec / std::max(1, targetTicks));
  for (double s : kSteps) {
    if (s >= raw * 0.85) return s;
  }
  return kSteps[sizeof(kSteps) / sizeof(kSteps[0]) - 1];
}

double chooseNiceHeightStep(double spanDisp, int targetTicks)
{
  static constexpr double kSteps[] = {
    0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 2.5, 5.0, 10.0, 20.0, 25.0, 50.0
  };
  const double raw = std::max(0.05, spanDisp / std::max(1, targetTicks));
  for (double s : kSteps) {
    if (s >= raw * 0.85) return s;
  }
  return kSteps[sizeof(kSteps) / sizeof(kSteps[0]) - 1];
}

void drawDashedLine(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1,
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

void formatTimeTick(const RgTime& baseTime, double offsetSec, bool relative,
                    bool showSeconds, char* buf, size_t bufSize)
{
  if (relative) {
    const double totalMin = offsetSec / 60.0;
    if (showSeconds && std::fabs(offsetSec - std::round(offsetSec / 60.0) * 60.0) > 1.0) {
      const long long s = static_cast<long long>(std::llround(offsetSec));
      const char* sign = (s >= 0) ? "+" : "-";
      const long long absS = (s >= 0) ? s : -s;
      std::snprintf(buf, bufSize, "%s%lld:%02lld", sign, absS / 60, absS % 60);
    } else {
      const long long m = static_cast<long long>(std::llround(totalMin));
      std::snprintf(buf, bufSize, "%+lldm", m);
    }
    return;
  }
  const RgTime t(baseTime.epochSec + static_cast<int64_t>(std::llround(offsetSec)));
  const std::string fmt = showSeconds ? t.formatUTC("%H:%M:%S") : t.formatUTC("%H:%M");
  std::snprintf(buf, bufSize, "%s", fmt.c_str());
}

} // namespace

void TimeHeightState::fullDataBounds(const RgTimeHeightData& th,
                                     double& outTMin, double& outTMax,
                                     double& outHMin, double& outHMax) const
{
  if (!th.valid()) {
    outTMin = 0.0; outTMax = 1.0;
    outHMin = 0.0; outHMax = 15.0;
    return;
  }
  const double medDt = th.medianTimeStepSec();
  const double padT = (th.numTimes == 1) ? 150.0 : (0.5 * medDt);
  outTMin = static_cast<double>(th.timeOffsetsSec.front()) - padT;
  outTMax = static_cast<double>(th.timeOffsetsSec.back()) + padT;
  if (outTMax <= outTMin + 1.0) outTMax = outTMin + 60.0;

  double padH = 0.25;
  if (th.numHeights > 1) {
    const double dh0 = static_cast<double>(th.heightsKm[1] - th.heightsKm[0]);
    const double dh1 = static_cast<double>(th.heightsKm[th.numHeights - 1] - th.heightsKm[th.numHeights - 2]);
    padH = 0.5 * std::max(0.05, std::max(dh0, dh1));
  }
  outHMin = std::max(0.0, static_cast<double>(th.heightsKm.front()) - padH);
  outHMax = static_cast<double>(th.heightsKm.back()) + padH;
  if (outHMax <= outHMin + 0.1) outHMax = outHMin + 1.0;
}

void TimeHeightState::resetView(const RgTimeHeightData& th)
{
  fullDataBounds(th, viewTMin, viewTMax, viewHMin, viewHMax);
  hasViewBounds = true;
}

void TimeHeightState::ensureViewBounds(const RgTimeHeightData& th, uint64_t productGen)
{
  if (!hasViewBounds || boundProductGen != productGen) {
    resetView(th);
    boundProductGen = productGen;
  } else {
    clampViewBounds(th);
  }
}

void TimeHeightState::clampViewBounds(const RgTimeHeightData& th)
{
  double fullTMin = 0.0, fullTMax = 1.0, fullHMin = 0.0, fullHMax = 15.0;
  fullDataBounds(th, fullTMin, fullTMax, fullHMin, fullHMax);
  const double fullSpanT = std::max(60.0, fullTMax - fullTMin);
  const double fullSpanH = std::max(0.25, fullHMax - fullHMin);

  double spanT = std::clamp(viewTMax - viewTMin, std::min(60.0, fullSpanT), fullSpanT);
  double spanH = std::clamp(viewHMax - viewHMin, std::min(0.25, fullSpanH), fullSpanH);

  if (viewTMin < fullTMin) { viewTMin = fullTMin; }
  if (viewTMin + spanT > fullTMax) { viewTMin = fullTMax - spanT; }
  viewTMax = viewTMin + spanT;

  if (viewHMin < fullHMin) { viewHMin = fullHMin; }
  if (viewHMin + spanH > fullHMax) { viewHMin = fullHMax - spanH; }
  viewHMax = viewHMin + spanH;
}

bool TimeHeightState::rasterizeIfNeeded(const LoadedProduct& loaded, int targetW, int targetH)
{
  if (loaded.data.kind != RgProductData::Kind::TimeHeightGrid ||
      !loaded.data.timeHeight || !loaded.data.timeHeight->valid()) {
    return false;
  }
  const int w = std::clamp(targetW, 64, 960);
  const int h = std::clamp(targetH, 64, 640);

  const bool dirty =
    (lastProductGen != loaded.generationId) ||
    (lastTexW != w) || (lastTexH != h) ||
    (std::fabs(lastTMin - viewTMin) > 1e-4) ||
    (std::fabs(lastTMax - viewTMax) > 1e-4) ||
    (std::fabs(lastHMin - viewHMin) > 1e-5) ||
    (std::fabs(lastHMax - viewHMax) > 1e-5) ||
    (lastLinear != linearInterp) ||
    (lastMaskGaps != maskTimeGaps) ||
    (lastLightTheme != lightTheme) ||
    rgba.empty();

  if (!dirty) return false;

  const RgTimeHeightData& th = *loaded.data.timeHeight;
  const double gapSec = maskTimeGaps ? std::max(60.0, th.medianTimeStepSec() * 2.5) : 0.0;
  const uint8_t bgR = lightTheme ? 244 : 12;
  const uint8_t bgG = lightTheme ? 246 : 16;
  const uint8_t bgB = lightTheme ? 250 : 22;

  texW = w;
  texH = h;
  rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

  const double spanT = std::max(1.0, viewTMax - viewTMin);
  const double spanH = std::max(0.01, viewHMax - viewHMin);
  const double invW = 1.0 / static_cast<double>(w);
  const double invH = 1.0 / static_cast<double>(h);

  for (int py = 0; py < h; ++py) {
    const double fracY = (static_cast<double>(py) + 0.5) * invH;
    const double hKm = viewHMax - fracY * spanH;
    uint8_t* rowPtr = rgba.data() + static_cast<size_t>(py) * static_cast<size_t>(w) * 4;
    for (int px = 0; px < w; ++px) {
      const double fracX = (static_cast<double>(px) + 0.5) * invW;
      const double tSec = viewTMin + fracX * spanT;
      const double val = linearInterp
        ? th.sampleLinear(tSec, hKm, gapSec)
        : th.sampleNearest(tSec, hKm, gapSec);
      uint8_t* p = rowPtr + static_cast<size_t>(px) * 4;
      if (RgConstants::isGood(val) || RgConstants::isRangeFolded(val)) {
        const RgColor c = loaded.colorForRawValue(val);
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
        p[3] = 255;
      } else {
        p[0] = bgR;
        p[1] = bgG;
        p[2] = bgB;
        p[3] = 255;
      }
    }
  }

  lastProductGen = loaded.generationId;
  lastTexW = w;
  lastTexH = h;
  lastTMin = viewTMin;
  lastTMax = viewTMax;
  lastHMin = viewHMin;
  lastHMax = viewHMax;
  lastLinear = linearInterp;
  lastMaskGaps = maskTimeGaps;
  lastLightTheme = lightTheme;
  ++rasterGen;
  return true;
}

const LoadedProduct* wg_App::findPaneTimeHeightProduct(const DisplayPane& pane,
                                                       const ProductLayer** outLayer,
                                                       int* outLayerIdx)
{
  if (outLayer) *outLayer = nullptr;
  if (outLayerIdx) *outLayerIdx = -1;

  auto tryLayer = [&](size_t idx) -> const LoadedProduct* {
    if (idx >= pane.products.size()) return nullptr;
    if (!shouldProductShow(pane, idx)) return nullptr;
    const auto& pl = pane.products[idx];
    const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
    if (lp && lp->data.kind == RgProductData::Kind::TimeHeightGrid &&
        lp->data.timeHeight && lp->data.timeHeight->valid()) {
      if (outLayer) *outLayer = &pl;
      if (outLayerIdx) *outLayerIdx = static_cast<int>(idx);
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

void wg_App::drawTimeHeightSubView(DisplayPane& pane,
                                   const LoadedProduct& loaded,
                                   ProductLayer& layer,
                                   int layerIdx,
                                   const ImVec2& vMin,
                                   const ImVec2& vMax,
                                   bool& wantActivatePane)
{
  wantActivatePane = false;
  if (!loaded.data.timeHeight || !loaded.data.timeHeight->valid()) return;

  syncLayerSubTimeToLoaded(layer, &loaded);
  if (layer.pendingSyncSubTimeOnLoad) {
    layer.pendingSyncSubTimeOnLoad = false;
    setLayerSubTimeIndex(pane, layerIdx, layer.subTimeIdx, pane.timeHeight.syncSubTime, true);
  }
  TimeHeightState& st = pane.timeHeight;
  const RgTimeHeightData& th = *loaded.data.timeHeight;
  const bool light = st.lightTheme;
  const bool eng = myReadoutPrefs.englishUnits;
  const double htScale = eng ? 3.280839895013123 : 1.0;
  const char* htUnit = eng ? "kft" : "km";

  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImGuiIO& io = ImGui::GetIO();
  const float vw = std::max(1.0f, vMax.x - vMin.x);
  const float fh = ImGui::GetFontSize();

  st.lastViewRect = SliceRect2f{ vMin.x, vMin.y, vMax.x, vMax.y };
  st.ensureViewBounds(th, loaded.generationId);

  // Theme colors
  const ImU32 outerBg = light ? IM_COL32(250, 251, 253, 255) : IM_COL32(10, 13, 18, 255);
  const ImU32 plotBg = light ? IM_COL32(244, 246, 250, 255) : IM_COL32(12, 16, 22, 255);
  const ImU32 toolbarBg = light ? IM_COL32(236, 240, 246, 255) : IM_COL32(18, 23, 31, 255);
  const ImU32 textCol = light ? IM_COL32(24, 30, 40, 255) : IM_COL32(226, 234, 246, 255);
  const ImU32 mutedCol = light ? IM_COL32(82, 92, 108, 255) : IM_COL32(150, 166, 188, 255);
  const ImU32 borderCol = light ? IM_COL32(110, 120, 136, 255) : IM_COL32(110, 128, 154, 220);
  const ImU32 gridCol = light ? IM_COL32(95, 108, 128, 110) : IM_COL32(190, 210, 235, 78);

  dl->PushClipRect(vMin, vMax, true);
  dl->AddRectFilled(vMin, vMax, outerBg);

  // 1. Precompute layout rects (so toolbar Export... knows current-frame rect validity)
  const float barH = std::max(24.0f, fh + 10.0f);
  constexpr float kTickLen = 5.0f;
  const double dispHMin = st.viewHMin * htScale;
  const double dispHMax = st.viewHMax * htScale;
  const double dispHSpan = std::max(0.1, dispHMax - dispHMin);
  const double spanT = std::max(1.0, st.viewTMax - st.viewTMin);

  char maxYBuf[32];
  std::snprintf(maxYBuf, sizeof(maxYBuf), "%.1f", dispHMax);
  const float leftMargin = std::clamp(ImGui::CalcTextSize(maxYBuf).x + kTickLen + 14.0f, 38.0f, vw * 0.25f);
  const float topMargin = barH + 10.0f;
  const float bottomMargin = fh * 2.0f + 16.0f;
  const float rightMargin = 12.0f;

  const ImVec2 dMin(vMin.x + leftMargin, vMin.y + topMargin);
  const ImVec2 dMax(std::max(dMin.x + 16.0f, vMax.x - rightMargin),
                    std::max(dMin.y + 16.0f, vMax.y - bottomMargin));
  const ImVec2 dSize(dMax.x - dMin.x, dMax.y - dMin.y);

  st.lastViewRect = SliceRect2f{ vMin.x, vMin.y, vMax.x, vMax.y };
  st.lastChartNoToolbarRect = SliceRect2f{ vMin.x, vMin.y + barH, vMax.x, vMax.y };
  st.lastDataRect = SliceRect2f{ dMin.x, dMin.y, dMax.x, dMax.y };

  // 2. Compact Top Toolbar
  dl->AddRectFilled(vMin, ImVec2(vMax.x, vMin.y + barH), toolbarBg);
  dl->AddLine(ImVec2(vMin.x, vMin.y + barH), ImVec2(vMax.x, vMin.y + barH), borderCol, 1.0f);

  std::string shortProd = myData.getShortName(layer.productName);
  char titleBuf[160];
  std::snprintf(titleBuf, sizeof(titleBuf), "%s  (%.2f, %.2f)",
                shortProd.c_str(), th.location.latDeg, th.location.lonDeg);

  ImGui::PushID(pane.id);
  ImGui::PushID("thg_bar");
  ImGui::SetCursorScreenPos(ImVec2(vMin.x + 6.0f, vMin.y + 3.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 2.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f, 2.0f));

  auto toggleChip = [&](const char* lbl, const char* idSuffix, bool& flag, const char* tip) {
    const bool wasOn = flag;
    if (wasOn) {
      ImGui::PushStyleColor(ImGuiCol_Button, light ? ImVec4(0.18f, 0.44f, 0.78f, 0.92f)
                                                   : ImVec4(0.16f, 0.48f, 0.78f, 0.92f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, light ? ImVec4(0.24f, 0.50f, 0.84f, 0.96f)
                                                          : ImVec4(0.22f, 0.56f, 0.88f, 0.96f));
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    } else {
      ImGui::PushStyleColor(ImGuiCol_Button, light ? ImVec4(0.84f, 0.87f, 0.92f, 1.0f)
                                                   : ImVec4(0.15f, 0.19f, 0.25f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, light ? ImVec4(0.76f, 0.81f, 0.88f, 1.0f)
                                                          : ImVec4(0.22f, 0.27f, 0.34f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_Text, light ? ImVec4(0.12f, 0.16f, 0.22f, 1.0f)
                                                 : ImVec4(0.86f, 0.90f, 0.96f, 1.0f));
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

  auto actionChip = [&](const char* lbl, const char* tip) -> bool {
    ImGui::PushStyleColor(ImGuiCol_Button, light ? ImVec4(0.84f, 0.87f, 0.92f, 1.0f)
                                                 : ImVec4(0.15f, 0.19f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, light ? ImVec4(0.76f, 0.81f, 0.88f, 1.0f)
                                                        : ImVec4(0.22f, 0.27f, 0.34f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, light ? ImVec4(0.12f, 0.16f, 0.22f, 1.0f)
                                               : ImVec4(0.86f, 0.90f, 0.96f, 1.0f));
    const bool clicked = ImGui::SmallButton(lbl);
    if (ImGui::IsItemHovered() && tip && *tip) {
      ImGui::SetTooltip("%s", tip);
    }
    ImGui::PopStyleColor(3);
    if (clicked) wantActivatePane = true;
    return clicked;
  };

  toggleChip(st.fullPaneMode ? "Split" : "Full", "thg_full", st.fullPaneMode,
             "Toggle between split Map+Chart view and full-pane chart.");
  ImGui::SameLine();
  toggleChip(st.linearInterp ? "Linear" : "Cell", "thg_interp", st.linearInterp,
             "Switch between nearest-cell Voronoi blocks and bilinear interpolation.");
  ImGui::SameLine();
  toggleChip(st.lightTheme ? "Light" : "Dark", "thg_theme", st.lightTheme,
             "Switch between Dark and Paper Light chart themes.");
  ImGui::SameLine();
  toggleChip("Grid", "thg_grid", st.showGrid, "Toggle dashed time/height gridlines.");
  if (vw >= 340.0f) {
    ImGui::SameLine();
    toggleChip(st.relativeTimeAxis ? "Rel" : "UTC", "thg_rel", st.relativeTimeAxis,
               "Toggle between UTC clock times and relative +minutes from base time.");
    ImGui::SameLine();
    toggleChip("Gap", "thg_gap", st.maskTimeGaps,
               "Mask large time gaps (outages) instead of stretching adjacent columns.");
  }
  if (vw >= 410.0f) {
    ImGui::SameLine();
    if (actionChip("Reset", "Reset zoom to full Time-Height domain (or double-click chart).")) {
      st.resetView(th);
    }
    ImGui::SameLine();
    if (actionChip("Center", "Center the 3D/2D map on this profile's station location.")) {
      pane.camera.goToLocation(th.location.lonDeg, th.location.latDeg, 400.0, 0.0, 0.0);
      syncOtherCameras(pane);
    }
  }
  if (vw >= 460.0f) {
    ImGui::SameLine();
    toggleChip("Sub", "thg_subline", st.showSubTimeLine,
               "Show vertical cursor line for the active Subtime.");
    ImGui::SameLine();
    toggleChip("Sync", "thg_sync", st.syncSubTime,
               "Sync display Simtime and other products when moving Subtime.");
  }
  ImGui::SameLine();
  if (actionChip("Export...", "Export Time-Height screenshot (PNG) or Python/Matplotlib script (.py).")) {
    ImGui::OpenPopup("##thg_export_menu");
  }
  if (ImGui::BeginPopup("##thg_export_menu")) {
    const bool canExportPng = st.lastChartNoToolbarRect.valid();
    if (ImGui::MenuItem("Chart Screenshot (PNG)...", nullptr, false, canExportPng)) {
      openTimeHeightPngExportModal(pane);
    }
    if (ImGui::MenuItem("Python / Matplotlib Figure (.py)...")) {
      openTimeHeightPythonExportModal(pane);
    }
    ImGui::EndPopup();
  }

  // Right-aligned title if room
  const float usedW = ImGui::GetItemRectMax().x - vMin.x;
  const ImVec2 titleSz = ImGui::CalcTextSize(titleBuf);
  if (usedW + titleSz.x + 18.0f < vw) {
    dl->AddText(ImVec2(vMax.x - titleSz.x - 8.0f, vMin.y + (barH - fh) * 0.5f),
                mutedCol, titleBuf);
  }
  ImGui::PopStyleVar(2);
  ImGui::PopID();

  // Rasterize heatmap texture for current viewport & zoom
  st.rasterizeIfNeeded(loaded, static_cast<int>(std::ceil(dSize.x)),
                       static_cast<int>(std::ceil(dSize.y)));

  dl->AddRectFilled(dMin, dMax, plotBg);
  if (pane.timeHeightGpu.texView.id != SG_INVALID_ID) {
    ImGui::SetCursorScreenPos(dMin);
    ImGui::Image(
      static_cast<ImTextureID>(simgui_imtextureid_with_sampler(
        pane.timeHeightGpu.texView, myRenderer.nearestClampSampler())),
      dSize, ImVec2(0, 0), ImVec2(1, 1));
  }

  // 3. Axes, Ticks & Optional Dashed Gridlines
  const int targetXTicks = std::clamp(static_cast<int>(dSize.x / 78.0f), 2, 10);
  const int targetYTicks = std::clamp(static_cast<int>(dSize.y / 40.0f), 2, 10);
  const double stepT = chooseNiceTimeStepSec(spanT, targetXTicks);
  const double stepHDisp = chooseNiceHeightStep(dispHSpan, targetYTicks);
  const bool showSeconds = (stepT < 60.0);

  if (st.showGrid) {
    dl->PushClipRect(dMin, dMax, true);
    const double firstT = std::ceil(st.viewTMin / stepT) * stepT;
    for (double t = firstT; t <= st.viewTMax; t += stepT) {
      const float fx = static_cast<float>((t - st.viewTMin) / spanT);
      const float x = dMin.x + fx * dSize.x;
      if (x > dMin.x + 1.0f && x < dMax.x - 1.0f) {
        drawDashedLine(dl, ImVec2(x, dMin.y), ImVec2(x, dMax.y), gridCol, 1.0f);
      }
    }
    const double firstH = std::ceil(dispHMin / stepHDisp) * stepHDisp;
    for (double hd = firstH; hd <= dispHMax; hd += stepHDisp) {
      const float fy = static_cast<float>((dispHMax - hd) / dispHSpan);
      const float y = dMin.y + fy * dSize.y;
      if (y > dMin.y + 1.0f && y < dMax.y - 1.0f) {
        drawDashedLine(dl, ImVec2(dMin.x, y), ImVec2(dMax.x, y), gridCol, 1.0f);
      }
    }
    dl->PopClipRect();
  }

  // X-axis ticks & labels
  float drawnToX = dMin.x - 10.0f;
  const double firstT = std::ceil(st.viewTMin / stepT) * stepT;
  for (double t = firstT; t <= st.viewTMax + 1e-3; t += stepT) {
    const float fx = static_cast<float>((t - st.viewTMin) / spanT);
    if (fx < 0.0f || fx > 1.0f) continue;
    const float x = dMin.x + fx * dSize.x;
    dl->AddLine(ImVec2(x, dMax.y), ImVec2(x, dMax.y + kTickLen), borderCol, 1.0f);
    char lbl[32];
    formatTimeTick(th.baseTime, t, st.relativeTimeAxis, showSeconds, lbl, sizeof(lbl));
    const float lw = ImGui::CalcTextSize(lbl).x;
    const float lx = std::clamp(x - lw * 0.5f, dMin.x, std::max(dMin.x, dMax.x - lw));
    if (lx >= drawnToX + 8.0f) {
      dl->AddText(ImVec2(lx, dMax.y + kTickLen + 1.0f), textCol, lbl);
      drawnToX = lx + lw;
    }
  }

  // Y-axis ticks & labels
  float drawnAboveY = dMax.y + 20.0f;
  const double firstH = std::ceil(dispHMin / stepHDisp) * stepHDisp;
  for (double hd = firstH; hd <= dispHMax + 1e-4; hd += stepHDisp) {
    const float fy = static_cast<float>((dispHMax - hd) / dispHSpan);
    if (fy < 0.0f || fy > 1.0f) continue;
    const float y = dMin.y + fy * dSize.y;
    dl->AddLine(ImVec2(dMin.x - kTickLen, y), ImVec2(dMin.x, y), borderCol, 1.0f);
    char lbl[24];
    if (stepHDisp < 0.99) {
      std::snprintf(lbl, sizeof(lbl), "%.1f", hd);
    } else {
      std::snprintf(lbl, sizeof(lbl), "%.0f", hd);
    }
    const float lw = ImGui::CalcTextSize(lbl).x;
    const float ly = std::clamp(y - fh * 0.5f, dMin.y, std::max(dMin.y, dMax.y - fh));
    if (ly + fh <= drawnAboveY - 2.0f) {
      dl->AddText(ImVec2(dMin.x - kTickLen - lw - 4.0f, ly), textCol, lbl);
      drawnAboveY = ly;
    }
  }

  // Footer axis caption
  const float footerY = vMax.y - fh - 3.0f;
  char leftFooter[64];
  std::snprintf(leftFooter, sizeof(leftFooter), "Ht (%s)  |  %zux%zu",
                htUnit, th.numTimes, th.numHeights);
  dl->AddText(ImVec2(vMin.x + 6.0f, footerY), mutedCol, leftFooter);

  char rightFooter[96];
  if (st.relativeTimeAxis) {
    std::snprintf(rightFooter, sizeof(rightFooter), "Base: %s UTC",
                  th.baseTime.formatUTC("%Y-%m-%d %H:%M").c_str());
  } else {
    std::snprintf(rightFooter, sizeof(rightFooter), "%s UTC",
                  th.baseTime.formatUTC("%Y-%m-%d").c_str());
  }
  const float rfW = ImGui::CalcTextSize(rightFooter).x;
  if (vMin.x + ImGui::CalcTextSize(leftFooter).x + 18.0f + rfW < vMax.x - 6.0f) {
    dl->AddText(ImVec2(dMax.x - rfW, footerY), mutedCol, rightFooter);
  }

  dl->AddRect(dMin, dMax, borderCol, 0.0f, 0, 1.0f);

  // Active subtime vertical cursor line & bottom time tag pill
  if (st.showSubTimeLine) {
    const size_t subIdx = th.clampTimeIndex(layer.subTimeIdx);
    const double subOffSec = static_cast<double>(th.timeOffsetsSec[subIdx]);
    if (subOffSec >= st.viewTMin && subOffSec <= st.viewTMax) {
      const float sx = dMin.x + static_cast<float>((subOffSec - st.viewTMin) / spanT) * dSize.x;
      const ImU32 curCol = light ? IM_COL32(215, 38, 45, 230) : IM_COL32(255, 205, 64, 235);
      const ImU32 curBackCol = light ? IM_COL32(255, 255, 255, 165) : IM_COL32(0, 0, 0, 175);
      dl->PushClipRect(dMin, dMax, true);
      dl->AddLine(ImVec2(sx, dMin.y), ImVec2(sx, dMax.y), curBackCol, 3.4f);
      drawDashedLine(dl, ImVec2(sx, dMin.y), ImVec2(sx, dMax.y), curCol, 1.8f, 5.0f, 3.0f);
      dl->AddTriangleFilled(ImVec2(sx - 5.0f, dMin.y),
                            ImVec2(sx + 5.0f, dMin.y),
                            ImVec2(sx, dMin.y + 6.0f),
                            curCol);
      char tagBuf[32];
      if (st.relativeTimeAxis) {
        formatTimeTick(th.baseTime, subOffSec, true, (th.medianTimeStepSec() < 60.0), tagBuf, sizeof(tagBuf));
      } else {
        const RgTime subT = th.timeAt(static_cast<int>(subIdx));
        std::snprintf(tagBuf, sizeof(tagBuf), "%sZ",
                      subT.formatUTC(th.medianTimeStepSec() < 60.0 ? "%H:%M:%S" : "%H:%M").c_str());
      }
      const ImVec2 tagSz = ImGui::CalcTextSize(tagBuf);
      const float tPadX = 4.0f, tPadY = 2.0f;
      const float tagW = tagSz.x + tPadX * 2.0f;
      const float tagH = tagSz.y + tPadY * 2.0f;
      const float tagX = std::clamp(sx - tagW * 0.5f, dMin.x + 4.0f, std::max(dMin.x + 4.0f, dMax.x - tagW - 4.0f));
      const float tagY = std::max(dMin.y + 4.0f, dMax.y - tagH - 4.0f);
      const ImU32 tagBg = light ? IM_COL32(255, 255, 255, 232) : IM_COL32(14, 18, 24, 232);
      dl->AddRectFilled(ImVec2(tagX, tagY), ImVec2(tagX + tagW, tagY + tagH), tagBg, 2.0f);
      dl->AddRect(ImVec2(tagX, tagY), ImVec2(tagX + tagW, tagY + tagH), curCol, 2.0f, 0, 1.0f);
      dl->AddText(ImVec2(tagX + tPadX, tagY + tPadY), curCol, tagBuf);
      dl->PopClipRect();
    }
  }

  // 4. Interaction: Zoom, Pan, Double-Click Reset, Context Menu, Hover Crosshair
  ImGui::SetCursorScreenPos(dMin);
  std::string hitId = "##thg_canvas_hit_" + std::to_string(pane.id);
  ImGui::InvisibleButton(hitId.c_str(), dSize);
  const bool hov = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();

  if (hov && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
              ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
    wantActivatePane = true;
  }
  if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    st.resetView(th);
  }
  if (hov && std::fabs(io.MouseWheel) > 1e-5f) {
    const double fx = std::clamp(static_cast<double>(io.MousePos.x - dMin.x) / std::max(1.0, static_cast<double>(dSize.x)), 0.0, 1.0);
    const double fy = std::clamp(static_cast<double>(io.MousePos.y - dMin.y) / std::max(1.0, static_cast<double>(dSize.y)), 0.0, 1.0);
    const double anchorT = st.viewTMin + fx * spanT;
    const double anchorH = st.viewHMax - fy * (st.viewHMax - st.viewHMin);
    const double factor = (io.MouseWheel > 0.0f) ? 0.8 : 1.25;
    const bool zoomT = !io.KeyShift;
    const bool zoomH = !io.KeyCtrl;
    if (zoomT) {
      const double newSpanT = spanT * factor;
      st.viewTMin = anchorT - fx * newSpanT;
      st.viewTMax = st.viewTMin + newSpanT;
    }
    if (zoomH) {
      const double curSpanH = std::max(0.05, st.viewHMax - st.viewHMin);
      const double newSpanH = curSpanH * factor;
      st.viewHMax = anchorH + fy * newSpanH;
      st.viewHMin = st.viewHMax - newSpanH;
    }
    st.clampViewBounds(th);
  }

  const bool wasDraggingPan = st.draggingPan;
  if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
    st.draggingPan = true;
    const double dT = -static_cast<double>(io.MouseDelta.x) / std::max(1.0, static_cast<double>(dSize.x)) * spanT;
    const double dH = static_cast<double>(io.MouseDelta.y) / std::max(1.0, static_cast<double>(dSize.y)) * (st.viewHMax - st.viewHMin);
    st.viewTMin += dT;
    st.viewTMax += dT;
    st.viewHMin += dH;
    st.viewHMax += dH;
    st.clampViewBounds(th);
  } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    st.draggingPan = false;
  }

  if (hov && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !wasDraggingPan &&
      io.MousePos.x >= dMin.x && io.MousePos.x <= dMax.x &&
      io.MousePos.y >= dMin.y && io.MousePos.y <= dMax.y) {
    const double fx = std::clamp(static_cast<double>(io.MousePos.x - dMin.x) / std::max(1.0, static_cast<double>(dSize.x)), 0.0, 1.0);
    const double tSec = st.viewTMin + fx * spanT;
    const RgTime clickedUtc(th.baseTime.epochSec + static_cast<int64_t>(std::llround(tSec)));
    const int clickedIdx = th.nearestTimeIndexForTime(clickedUtc);
    setLayerSubTimeIndex(pane, layerIdx, clickedIdx, st.syncSubTime, true);
    wantActivatePane = true;
  }

  // Right-click context menu on plot
  std::string ctxId = "##thg_ctx_" + std::to_string(pane.id);
  if (ImGui::BeginPopupContextItem(ctxId.c_str())) {
    if (ImGui::MenuItem("Reset Zoom")) st.resetView(th);
    ImGui::Separator();
    ImGui::MenuItem("Linear Interpolation", nullptr, &st.linearInterp);
    ImGui::MenuItem("Paper Light Theme", nullptr, &st.lightTheme);
    ImGui::MenuItem("Show Gridlines", nullptr, &st.showGrid);
    ImGui::MenuItem("Show Subtime Cursor", nullptr, &st.showSubTimeLine);
    ImGui::MenuItem("Sync Subtime to Products", nullptr, &st.syncSubTime);
    ImGui::MenuItem("Mask Time Gaps", nullptr, &st.maskTimeGaps);
    ImGui::MenuItem("Relative Time Axis", nullptr, &st.relativeTimeAxis);
    ImGui::MenuItem("Full-Pane Chart", nullptr, &st.fullPaneMode);
    ImGui::Separator();
    if (ImGui::MenuItem("Center Map on Station")) {
      pane.camera.goToLocation(th.location.lonDeg, th.location.latDeg, 400.0, 0.0, 0.0);
      syncOtherCameras(pane);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Export Chart Screenshot (PNG)...", nullptr, false,
                        st.lastChartNoToolbarRect.valid())) {
      openTimeHeightPngExportModal(pane);
    }
    if (ImGui::MenuItem("Export to Python / Matplotlib (.py)...")) {
      openTimeHeightPythonExportModal(pane);
    }
    ImGui::EndPopup();
  }

  // Hover crosshair & readout pill
  if (hov && !st.draggingPan &&
      io.MousePos.x >= dMin.x && io.MousePos.x <= dMax.x &&
      io.MousePos.y >= dMin.y && io.MousePos.y <= dMax.y) {
    const double fx = (io.MousePos.x - dMin.x) / std::max(1.0f, dSize.x);
    const double fy = (io.MousePos.y - dMin.y) / std::max(1.0f, dSize.y);
    const double tSec = st.viewTMin + fx * spanT;
    const double hKm = st.viewHMax - fy * (st.viewHMax - st.viewHMin);
    const double gapSec = st.maskTimeGaps ? std::max(60.0, th.medianTimeStepSec() * 2.5) : 0.0;

    size_t ti = 0, hi = 0;
    const double val = st.linearInterp
      ? th.sampleLinear(tSec, hKm, gapSec, &ti, &hi)
      : th.sampleNearest(tSec, hKm, gapSec, &ti, &hi);

    const ImU32 xhairCol = light ? IM_COL32(25, 35, 50, 145) : IM_COL32(240, 245, 255, 145);
    dl->PushClipRect(dMin, dMax, true);
    drawDashedLine(dl, ImVec2(io.MousePos.x, dMin.y), ImVec2(io.MousePos.x, dMax.y), xhairCol, 1.0f, 3.0f, 3.0f);
    drawDashedLine(dl, ImVec2(dMin.x, io.MousePos.y), ImVec2(dMax.x, io.MousePos.y), xhairCol, 1.0f, 3.0f, 3.0f);

    const RgTime curUtc(th.baseTime.epochSec + static_cast<int64_t>(std::llround(tSec)));
    const double relMin = tSec / 60.0;
    char valPart[48];
    bool hasSwatch = false;
    RgColor swCol(0, 0, 0, 255);
    if (RgConstants::isGood(val)) {
      const double dispVal = loaded.toColorMapValue(val);
      std::snprintf(valPart, sizeof(valPart), "%.1f %s", dispVal, loaded.units.c_str());
      swCol = loaded.colorForRawValue(val);
      hasSwatch = true;
    } else if (RgConstants::isRangeFolded(val)) {
      std::snprintf(valPart, sizeof(valPart), "Range Folded");
      swCol = loaded.colorForRawValue(val);
      hasSwatch = true;
    } else {
      std::snprintf(valPart, sizeof(valPart), "Missing");
    }

    char roBuf[160];
    std::snprintf(roBuf, sizeof(roBuf), "%sZ (%+.0fm) | %.2f %s | %s [%zu,%zu]",
                  curUtc.formatUTC("%H:%M:%S").c_str(),
                  relMin, hKm * htScale, htUnit, valPart, ti, hi);
    const ImVec2 roSz = ImGui::CalcTextSize(roBuf);
    const float swW = hasSwatch ? 13.0f : 0.0f;
    const float padX = 6.0f, padY = 3.0f;
    const float pillW = roSz.x + swW + padX * 2.0f;
    const float pillH = roSz.y + padY * 2.0f;
    const float pillX = dMin.x + 6.0f;
    const float pillY = dMin.y + 6.0f;
    const ImU32 pillBg = light ? IM_COL32(255, 255, 255, 228) : IM_COL32(14, 18, 24, 228);
    dl->AddRectFilled(ImVec2(pillX, pillY), ImVec2(pillX + pillW, pillY + pillH), pillBg, 3.0f);
    dl->AddRect(ImVec2(pillX, pillY), ImVec2(pillX + pillW, pillY + pillH), borderCol, 3.0f);
    float tx = pillX + padX;
    if (hasSwatch) {
      const float sy = pillY + (pillH - 9.0f) * 0.5f;
      dl->AddRectFilled(ImVec2(tx, sy), ImVec2(tx + 9.0f, sy + 9.0f),
                        IM_COL32(swCol.r, swCol.g, swCol.b, 255));
      dl->AddRect(ImVec2(tx, sy), ImVec2(tx + 9.0f, sy + 9.0f), IM_COL32(0, 0, 0, 200));
      tx += swW;
    }
    dl->AddText(ImVec2(tx, pillY + padY), textCol, roBuf);
    dl->PopClipRect();
  }

  dl->PopClipRect();
  ImGui::PopID();
}

} // namespace w2sdl
