#include "rgApp.h"

#include "util/sokol_imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace w2sdl
{

namespace
{

void drawSlicePlaceholder(ImDrawList* dl,
                          const ImVec2& vMin,
                          const ImVec2& vMax,
                          const char* title,
                          const std::string& message,
                          const char* hitId,
                          bool& outWantActivate)
{
  outWantActivate = false;
  const float vw = std::max(1.0f, vMax.x - vMin.x);
  const float vh = std::max(1.0f, vMax.y - vMin.y);

  dl->PushClipRect(vMin, vMax, true);
  dl->AddRectFilled(vMin, vMax, IM_COL32(8, 10, 14, 255));
  dl->AddRect(vMin, vMax, IM_COL32(70, 78, 92, 255));
  dl->AddText(ImVec2(vMin.x + 8.0f, vMin.y + 6.0f), IM_COL32(210, 215, 225, 255), title);

  const char* msg = message.empty() ? "No volumetric product selected" : message.c_str();
  const float wrapW = std::max(60.0f, vw - 24.0f);
  ImFont* font = ImGui::GetFont();
  const float fSize = ImGui::GetFontSize();
  const ImVec2 msgSz = font
    ? font->CalcTextSizeA(fSize, FLT_MAX, wrapW, msg)
    : ImGui::CalcTextSize(msg);
  const ImVec2 msgPos(vMin.x + std::max(12.0f, (vw - msgSz.x) * 0.5f),
                      vMin.y + std::max(fSize + 14.0f, (vh - msgSz.y) * 0.5f));
  if (font) {
    dl->AddText(font, fSize, msgPos, IM_COL32(155, 165, 180, 255), msg, nullptr, wrapW);
  } else {
    dl->AddText(msgPos, IM_COL32(155, 165, 180, 255), msg);
  }
  dl->PopClipRect();

  ImGui::SetCursorScreenPos(vMin);
  ImGui::InvisibleButton(hitId, ImVec2(vw, vh));
  if (ImGui::IsItemHovered() &&
      (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
       ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
    outWantActivate = true;
  }
}

void drawSliceLegendFrame(
  ImDrawList* dl,
  const ImVec2& viewMin,
  const ImVec2& viewMax,
  const char* title,
  double horizLenKm,
  double vertLenKm,
  bool vertIsHeight,
  double curHeightKm,
  double maxHeightKm,
  bool englishUnits,
  double startLat,
  double startLon,
  double endLat,
  double endLon,
  const char* idPrefix,
  bool& draggingHeightBar,
  double& inOutHeightKm,
  bool& outHeightChanged,
  bool& outHeightReleased,
  bool& outWantActivate,
  ImVec2& outDataMin,
  ImVec2& outDataMax)
{
  outHeightChanged = false;
  outHeightReleased = false;
  outWantActivate = false;

  const float vw = std::max(1.0f, viewMax.x - viewMin.x);
  const float vh = std::max(1.0f, viewMax.y - viewMin.y);
  dl->PushClipRect(viewMin, viewMax, true);
  dl->AddRectFilled(viewMin, viewMax, IM_COL32(0, 0, 0, 255));

  const float fh = ImGui::GetFontSize();
  const double horizDisp = englishUnits ? (horizLenKm / 1.852) : horizLenKm;
  const double vertDisp = vertIsHeight
                            ? (englishUnits ? (vertLenKm * 3.280839895013123) : vertLenKm)
                            : (englishUnits ? (vertLenKm / 1.852) : vertLenKm);
  const double hDisp = englishUnits ? (curHeightKm * 3.280839895013123) : curHeightKm;
  const double hMaxDisp = englishUnits ? (maxHeightKm * 3.280839895013123) : maxHeightKm;

  const char* horizUnit = englishUnits ? "Nmi" : "Km";
  const char* vertUnit = vertIsHeight ? (englishUnits ? "Kft" : "Km") : (englishUnits ? "Nmi" : "Km");
  const char* htUnit = englishUnits ? "Kft" : "Km";

  constexpr int kNumTicks = 4;
  constexpr float kTickLen = 5.0f;

  char vLabels[kNumTicks + 1][24];
  float maxLeftW = 24.0f;
  for (int i = 0; i <= kNumTicks; ++i) {
    const double val = (vertDisp * static_cast<double>(i)) / static_cast<double>(kNumTicks);
    if (vertDisp > 5.0) {
      std::snprintf(vLabels[i], sizeof(vLabels[i]), "%d", static_cast<int>(val));
    } else {
      std::snprintf(vLabels[i], sizeof(vLabels[i]), "%.2f", val);
    }
    maxLeftW = std::max(maxLeftW, ImGui::CalcTextSize(vLabels[i]).x + kTickLen + 5.0f);
  }

  const float topMargin = fh + 4.0f;
  const float bottomMargin = 2.0f * (fh + 2.0f) + 6.0f;
  const float rightMargin = 26.0f;

  outDataMin = ImVec2(viewMin.x + std::min(maxLeftW, vw * 0.35f), viewMin.y + topMargin);
  outDataMax = ImVec2(std::max(outDataMin.x + 12.0f, viewMax.x - rightMargin),
                      std::max(outDataMin.y + 12.0f, viewMax.y - bottomMargin));

  const float dw = outDataMax.x - outDataMin.x;
  const float dh = outDataMax.y - outDataMin.y;

  // Title (top-left) and Ht caption (top-right)
  char htBuf[64];
  std::snprintf(htBuf, sizeof(htBuf), "Ht: %.2f of %.2f %s", hDisp, hMaxDisp, htUnit);
  const ImVec2 htSz = ImGui::CalcTextSize(htBuf);
  const float maxTitleX = outDataMax.x - htSz.x - 10.0f;
  dl->PushClipRect(ImVec2(outDataMin.x, viewMin.y), ImVec2(std::max(outDataMin.x + 20.0f, maxTitleX), outDataMin.y), true);
  dl->AddText(ImVec2(outDataMin.x + 4.0f, viewMin.y + 2.0f), IM_COL32(255, 255, 255, 255), title);
  dl->PopClipRect();
  if (outDataMin.x + 30.0f + htSz.x < outDataMax.x) {
    dl->AddText(ImVec2(outDataMax.x - htSz.x - 2.0f, viewMin.y + 2.0f),
                IM_COL32(255, 255, 255, 255), htBuf);
  }

  // Horizontal ticks & labels
  for (int i = 0; i <= kNumTicks; ++i) {
    const float tx = outDataMin.x + (dw - 1.0f) * (static_cast<float>(i) / static_cast<float>(kNumTicks));
    dl->AddLine(ImVec2(tx, outDataMax.y - kTickLen), ImVec2(tx, outDataMax.y + kTickLen),
                IM_COL32(255, 255, 255, 255), 1.0f);
    const double val = (horizDisp * static_cast<double>(i)) / static_cast<double>(kNumTicks);
    char hLbl[24];
    if (horizDisp > 5.0) {
      std::snprintf(hLbl, sizeof(hLbl), "%d", static_cast<int>(val));
    } else {
      std::snprintf(hLbl, sizeof(hLbl), "%.2f", val);
    }
    const float lw = ImGui::CalcTextSize(hLbl).x;
    const float lx = std::clamp(tx - lw * 0.5f, outDataMin.x, outDataMax.x - lw);
    dl->AddText(ImVec2(lx, outDataMax.y + kTickLen + 1.0f), IM_COL32(255, 255, 255, 255), hLbl);
  }

  // Vertical ticks & labels (0 at bottom, max at top)
  for (int i = 0; i <= kNumTicks; ++i) {
    const float ty = outDataMax.y - (dh - 1.0f) * (static_cast<float>(i) / static_cast<float>(kNumTicks));
    dl->AddLine(ImVec2(outDataMin.x - kTickLen, ty), ImVec2(outDataMin.x, ty),
                IM_COL32(255, 255, 255, 255), 1.0f);
    const float lw = ImGui::CalcTextSize(vLabels[i]).x;
    const float ly = std::clamp(ty - fh * 0.5f, outDataMin.y, outDataMax.y - fh);
    dl->AddText(ImVec2(outDataMin.x - kTickLen - lw - 2.0f, ly),
                IM_COL32(255, 255, 255, 255), vLabels[i]);
  }

  // Bottom footer: units (left) and lat/lon span (right)
  char unitBuf[32];
  std::snprintf(unitBuf, sizeof(unitBuf), "%s/%s", vertUnit, horizUnit);
  const float footerY = viewMax.y - fh - 2.0f;
  dl->AddText(ImVec2(viewMin.x + 4.0f, footerY), IM_COL32(255, 255, 255, 255), unitBuf);
  char llBuf[64];
  std::snprintf(llBuf, sizeof(llBuf), "%5.2f/%6.2f to %5.2f/%6.2f",
                startLat, startLon, endLat, endLon);
  const float llW = ImGui::CalcTextSize(llBuf).x;
  if (viewMin.x + ImGui::CalcTextSize(unitBuf).x + 14.0f + llW < outDataMax.x) {
    dl->AddText(ImVec2(outDataMax.x - llW - 2.0f, footerY), IM_COL32(255, 255, 255, 255), llBuf);
  }

  // Right-side interactive height bar
  const ImVec2 barMin(outDataMax.x + 5.0f, outDataMin.y);
  const ImVec2 barMax(std::max(barMin.x + 6.0f, viewMax.x - 5.0f), outDataMax.y);
  const ImVec2 barSize(barMax.x - barMin.x, barMax.y - barMin.y);

  ImGui::SetCursorScreenPos(barMin);
  std::string barBtnId = std::string("##hbar_") + idPrefix;
  ImGui::InvisibleButton(barBtnId.c_str(), barSize);
  const bool barHovered = ImGui::IsItemHovered();
  const ImGuiIO& io = ImGui::GetIO();

  if (barHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    outWantActivate = true;
    draggingHeightBar = true;
  }
  if (draggingHeightBar) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      const double frac = std::clamp(static_cast<double>(barMax.y - io.MousePos.y) /
                                     std::max(1.0, static_cast<double>(barSize.y)),
                                     0.0, 1.0);
      const double cand = std::clamp(frac * maxHeightKm, 0.1, maxHeightKm);
      if (std::abs(cand - inOutHeightKm) > 1e-4) {
        inOutHeightKm = cand;
        outHeightChanged = true;
      }
    } else {
      draggingHeightBar = false;
      outHeightReleased = true;
    }
  }

  const double frac = (maxHeightKm > 1e-6)
                        ? std::clamp(curHeightKm / maxHeightKm, 0.0, 1.0)
                        : 0.0;
  const float fillY = barMax.y - static_cast<float>(frac) * barSize.y;
  dl->AddRectFilled(ImVec2(barMin.x, fillY), barMax, IM_COL32(0, 0, 255, 255));
  dl->AddRect(barMin, barMax, IM_COL32(255, 255, 255, 255));

  (void)vw;
  (void)vh;
  dl->PopClipRect();
}

void drawBoxHandle(ImDrawList* dl, const ImVec2& center, bool isCircle, bool hilite, float alphaScale)
{
  const float r = hilite ? (8.0f * 1.4f) : 8.0f;
  const unsigned int aFill = static_cast<unsigned int>(
    std::lround((hilite ? 48.0f : 160.0f) * alphaScale));
  const unsigned int aOuter = static_cast<unsigned int>(
    std::lround((hilite ? 160.0f : 255.0f) * alphaScale));
  const unsigned int aInner = static_cast<unsigned int>(std::lround(255.0f * alphaScale));
  const ImU32 fillCol = IM_COL32(0, 0, 255, aFill);
  const ImU32 borderOuter = IM_COL32(255, 0, 0, aOuter);
  const ImU32 borderInner = IM_COL32(0, 255, 255, aInner);

  if (isCircle) {
    dl->AddCircleFilled(center, r, fillCol, 20);
    dl->AddCircle(center, r, borderOuter, 20, 1.5f);
    dl->AddCircle(center, std::max(1.0f, r - 1.5f), borderInner, 20, 1.0f);
  } else {
    dl->AddRectFilled(ImVec2(center.x - r + 1, center.y - r + 1),
                      ImVec2(center.x + r - 1, center.y + r - 1), fillCol);
    dl->AddRect(ImVec2(center.x - r, center.y - r),
                ImVec2(center.x + r, center.y + r), borderOuter, 0.0f, 0, 1.5f);
    dl->AddRect(ImVec2(center.x - r + 1.5f, center.y - r + 1.5f),
                ImVec2(center.x + r - 1.5f, center.y + r - 1.5f), borderInner, 0.0f, 0, 1.0f);
  }
}

void drawSliceLoadingBadge(ImDrawList* dl, const ImVec2& dataMin, const ImVec2& dataMax,
                           const char* text)
{
  if (!text || !*text) return;
  const float w = dataMax.x - dataMin.x;
  const float h = dataMax.y - dataMin.y;
  if (w < 40.0f || h < 24.0f) return;

  const ImVec2 txtSz = ImGui::CalcTextSize(text);
  const float padX = 8.0f;
  const float padY = 4.0f;
  const float boxW = txtSz.x + padX * 2.0f;
  const float boxH = txtSz.y + padY * 2.0f;
  const ImVec2 bMax(dataMax.x - 6.0f, dataMin.y + 6.0f + boxH);
  const ImVec2 bMin(std::max(dataMin.x + 6.0f, bMax.x - boxW), dataMin.y + 6.0f);

  dl->PushClipRect(dataMin, dataMax, true);
  dl->AddRectFilled(bMin, bMax, IM_COL32(16, 24, 36, 210), 4.0f);
  dl->AddRect(bMin, bMax, IM_COL32(90, 150, 230, 220), 4.0f);
  dl->AddText(ImVec2(bMin.x + padX, bMin.y + padY), IM_COL32(230, 240, 255, 255), text);
  dl->PopClipRect();
}

void drawVSliceInstructions(ImDrawList* dl, const ImVec2& dataMin, const ImVec2& dataMax)
{
  static const char* kLines[] = {
    "Drag a line in the world view. Afterwards:",
    "",
    "Drag blue boxes to interact.",
    "World View:",
    "  -Drag box with shift-key to pan as well",
    "Ortho View (this window):",
    "  -Left button: Pan forward/back",
    "  -Left with shift: Pan left/right",
    "  -Middle button: Zoom in/out",
    "  -Middle with shift: Adjust slice height"
  };
  dl->PushClipRect(dataMin, dataMax, true);
  const float lineH = ImGui::GetFontSize() + 4.0f;
  float y = dataMin.y + 8.0f;
  const float x = dataMin.x + 6.0f;
  for (const char* line : kLines) {
    if (*line != '\0') {
      dl->AddText(ImVec2(x, y), IM_COL32(255, 255, 255, 255), line);
    }
    y += lineH;
  }
  dl->PopClipRect();
}

} // namespace

void wg_App::drawVSlice3DWorldOverlay(const DisplayPane& pane,
                                      const wg_Camera& cam, bool flatMode,
                                      ImDrawList* dl, const ImVec2& imgPos,
                                      const ImVec2& imgSize, double aspect)
{
  const SliceProbe& probe = sliceProbeForPane(pane);
  if (probe.mode != VSliceMode::LineFinished && !probe.draggingNewLine) return;
  if (probe.vsliceWidthKm() < 0.05) return;

  Vec3d pts[5];
  probe.getVSliceControlPoints(pts, flatMode);

  ImVec2 sPts[5];
  bool vis[5];
  for (int k = 0; k < 5; ++k) {
    vis[k] = projectECEFToScreen(cam, aspect, imgPos, imgSize, pts[k], sPts[k]);
  }

  const float lineOp = std::clamp(pane.slice.worldVSliceOpacity, 0.1f, 1.0f);
  const unsigned int lineA = static_cast<unsigned int>(std::lround(lineOp * 255.0f));
  const ImU32 lineCol = IM_COL32(255, 255, 255, lineA);

  // Draw curved surface arrow along Start -> End (skip when depth-tested 3D curtain draws its own ground border)
  const bool worldCurtainDrawsGroundLine =
    (!flatMode && pane.slice.showWorldVSlice && pane.slice.vsliceGpu.valid);
  if (!worldCurtainDrawsGroundLine) {
    constexpr int kSegs = 10;
    const double dLon = [&]() {
      double d = probe.endLon - probe.startLon;
      while (d > 180.0) d -= 360.0;
      while (d < -180.0) d += 360.0;
      return d;
    }();
    const double dLat = probe.endLat - probe.startLat;
    for (int s = 0; s < kSegs; ++s) {
      const double t0 = static_cast<double>(s) / kSegs;
      const double t1 = static_cast<double>(s + 1) / kSegs;
      const Vec3d e0 = latLonHeightToECEF(probe.startLat + dLat * t0, probe.startLon + dLon * t0, 0.35);
      const Vec3d e1 = latLonHeightToECEF(probe.startLat + dLat * t1, probe.startLon + dLon * t1, 0.35);
      ImVec2 p0, p1;
      if (projectECEFToScreen(cam, aspect, imgPos, imgSize, e0, p0) &&
          projectECEFToScreen(cam, aspect, imgPos, imgSize, e1, p1)) {
        dl->AddLine(p0, p1, lineCol, 2.0f);
      }
    }
  }

  // Arrowhead past End control
  if (vis[0] && vis[4]) {
    const double dx = sPts[4].x - sPts[0].x;
    const double dy = sPts[4].y - sPts[0].y;
    const double len = std::hypot(dx, dy);
    if (len > 4.0) {
      const double ux = dx / len;
      const double uy = dy / len;
      const double px = -uy;
      const double py = ux;
      const ImVec2 tip(sPts[4].x + static_cast<float>(ux * 14.0),
                       sPts[4].y + static_cast<float>(uy * 14.0));
      const ImVec2 w1(sPts[4].x + static_cast<float>(ux * 2.0 + px * 6.0),
                      sPts[4].y + static_cast<float>(uy * 2.0 + py * 6.0));
      const ImVec2 w2(sPts[4].x + static_cast<float>(ux * 2.0 - px * 6.0),
                      sPts[4].y + static_cast<float>(uy * 2.0 - py * 6.0));
      dl->AddLine(sPts[4], tip, lineCol, 2.0f);
      dl->AddTriangleFilled(tip, w1, w2, lineCol);
    }
  }

  for (int k = 0; k < 5; ++k) {
    if (!vis[k]) continue;
    const bool hilite = ((probe.dragOwnerPaneId == pane.id && static_cast<int>(probe.activeHandle) == k) ||
                         (probe.hoveredPaneId == pane.id && static_cast<int>(probe.hoveredHandle) == k));
    drawBoxHandle(dl, sPts[k], k == 2, hilite, lineOp);
  }
}

bool wg_App::handleVSlice3DWorldInteraction(DisplayPane& pane,
                                           const wg_Camera& cam, bool flatMode,
                                           const ImVec2& imgPos, const ImVec2& imgSize,
                                           double aspect, bool hovered)
{
  SliceProbe& probe = sliceProbeForPane(pane);
  PaneSliceState& ps = pane.slice;
  ImGuiIO& io = ImGui::GetIO();
  auto toNDC = [&](const ImVec2& mp, double& nx, double& ny) {
    nx = ((mp.x - imgPos.x) / std::max(imgSize.x, 1.0f)) * 2.0 - 1.0;
    ny = 1.0 - ((mp.y - imgPos.y) / std::max(imgSize.y, 1.0f)) * 2.0;
  };

  if (hovered) {
    probe.hoveredPaneId = pane.id;
    probe.hoveredHandle = VSliceControlHandle::None;
    if (probe.mode == VSliceMode::LineFinished && !probe.draggingNewLine && ps.showSliceLine) {
      Vec3d pts[5];
      probe.getVSliceControlPoints(pts, flatMode);
      for (int k = 0; k < 5; ++k) {
        ImVec2 sp;
        if (projectECEFToScreen(cam, aspect, imgPos, imgSize, pts[k], sp)) {
          if (std::abs(io.MousePos.x - sp.x) <= 10.0f &&
              std::abs(io.MousePos.y - sp.y) <= 10.0f) {
            probe.hoveredHandle = static_cast<VSliceControlHandle>(k);
            break;
          }
        }
      }
    }
  } else if (probe.hoveredPaneId == pane.id) {
    probe.hoveredPaneId = -1;
    probe.hoveredHandle = VSliceControlHandle::None;
  }

  if (probe.dragOwnerPaneId == pane.id && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    if (probe.draggingNewLine || probe.activeHandle != VSliceControlHandle::None) {
      probe.draggingNewLine = false;
      probe.activeHandle = VSliceControlHandle::None;
      probe.dragOwnerPaneId = -1;
      ps.vsliceBuf.sampling = false;
      if (probe.vsliceWidthKm() >= 0.5) {
        probe.mode = VSliceMode::LineFinished;
        probe.touchVSliceGeom();
        ps.vsliceBuf.meshDirty = true;
        ps.startRefinement(probe, false, 400, 240);
      } else {
        probe.mode = VSliceMode::StartLine;
        probe.touchVSliceGeom();
        ps.vsliceBuf.meshDirty = true;
      }
      return true;
    }
    probe.dragOwnerPaneId = -1;
  }

  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    double nx = 0.0, ny = 0.0, lat = 0.0, lon = 0.0;
    toNDC(io.MousePos, nx, ny);
    if (probe.mode == VSliceMode::StartLine && (ps.showVerticalSlice || ps.showSliceLine)) {
      if (cam.screenToLatLon(nx, ny, aspect, lat, lon)) {
        probe.beginNewLine(lat, lon, pane.id);
        ps.vsliceBuf.meshDirty = true;
        return true;
      }
    } else if (ps.showSliceLine &&
               probe.hoveredPaneId == pane.id &&
               probe.hoveredHandle != VSliceControlHandle::None) {
      probe.activeHandle = probe.hoveredHandle;
      probe.dragOwnerPaneId = pane.id;
      return true;
    }
  }

  if (probe.dragOwnerPaneId == pane.id && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
    if (probe.draggingNewLine || probe.activeHandle != VSliceControlHandle::None) {
      double nx = 0.0, ny = 0.0, lat = 0.0, lon = 0.0;
      toNDC(io.MousePos, nx, ny);
      if (cam.screenToLatLon(nx, ny, aspect, lat, lon)) {
        probe.moveVSliceHandle(probe.activeHandle, lat, lon);
        ps.vsliceBuf.meshDirty = true;
        ps.generateSampleNow(probe, false);
        ps.lastVSliceGeomGen = probe.vsliceGeomGen;
      }
      return !io.KeyShift;
    }
  }

  return false;
}

void wg_App::drawIsoBox3DWorldOverlay(const DisplayPane& pane,
                                      const wg_Camera& cam, bool flatMode,
                                      ImDrawList* dl, const ImVec2& imgPos,
                                      const ImVec2& imgSize, double aspect)
{
  const IsoBoxState& iso = pane.iso;
  if (!iso.boxInitialized) return;

  Vec3d pts[5];
  iso.getControlPoints(pts, flatMode);
  for (int k = 0; k < 5; ++k) {
    ImVec2 sp;
    if (!projectECEFToScreen(cam, aspect, imgPos, imgSize, pts[k], sp)) continue;
    const bool hilite = (static_cast<int>(iso.activeHandle) == k && iso.dragging) ||
                        (static_cast<int>(iso.hoveredHandle) == k);
    drawBoxHandle(dl, sp, k == 4, hilite, 0.90f);
  }
}

bool wg_App::handleIsoBox3DWorldInteraction(DisplayPane& pane,
                                            const wg_Camera& cam, bool flatMode,
                                            const ImVec2& imgPos, const ImVec2& imgSize,
                                            double aspect, bool hovered)
{
  IsoBoxState& iso = pane.iso;
  if (!iso.boxInitialized) return false;

  ImGuiIO& io = ImGui::GetIO();
  auto toNDC = [&](const ImVec2& mp, double& nx, double& ny) {
    nx = ((mp.x - imgPos.x) / std::max(imgSize.x, 1.0f)) * 2.0 - 1.0;
    ny = 1.0 - ((mp.y - imgPos.y) / std::max(imgSize.y, 1.0f)) * 2.0;
  };

  if (hovered && !iso.dragging) {
    iso.hoveredHandle = IsoBoxHandle::None;
    Vec3d pts[5];
    iso.getControlPoints(pts, flatMode);
    for (int k = 0; k < 5; ++k) {
      ImVec2 sp;
      if (projectECEFToScreen(cam, aspect, imgPos, imgSize, pts[k], sp)) {
        if (std::abs(io.MousePos.x - sp.x) <= 10.0f &&
            std::abs(io.MousePos.y - sp.y) <= 10.0f) {
          iso.hoveredHandle = static_cast<IsoBoxHandle>(k);
          break;
        }
      }
    }
  } else if (!hovered && !iso.dragging) {
    iso.hoveredHandle = IsoBoxHandle::None;
  }

  if (iso.dragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    iso.dragging = false;
    iso.activeHandle = IsoBoxHandle::None;
    iso.markGridDirty();
    return true;
  }

  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
      iso.hoveredHandle != IsoBoxHandle::None) {
    double nx = 0.0, ny = 0.0, lat = 0.0, lon = 0.0;
    toNDC(io.MousePos, nx, ny);
    if (cam.screenToLatLon(nx, ny, aspect, lat, lon)) {
      iso.beginHandleDrag(iso.hoveredHandle, lat, lon);
      return true;
    }
  }

  if (iso.dragging && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
    double nx = 0.0, ny = 0.0, lat = 0.0, lon = 0.0;
    toNDC(io.MousePos, nx, ny);
    if (cam.screenToLatLon(nx, ny, aspect, lat, lon)) {
      iso.moveHandle(iso.activeHandle, lat, lon);
      if (pane.slice.volume) {
        const int hs = std::clamp(myDisplayPrefs.heightScale, 1, 20);
        iso.sampleScalarGrid(*pane.slice.volume, true);
        for (int s = 0; s < kMaxIsoSurfaces; ++s) {
          if (iso.slots[s].enabled) {
            iso.extractSlotMesh(s);
            iso.projectSlotMesh(s, flatMode, hs);
            if (iso.showChartPanel) {
              iso.projectSlotChartMesh(s);
            }
          }
        }
        if (iso.showChartPanel) {
          iso.rebuildFloorComposite(*pane.slice.volume);
        }
        iso.rebuildBoxWireframe(flatMode, hs);
      }
    }
    return !io.KeyShift;
  }

  return false;
}

void wg_App::drawLeftSubViewColumn(DisplayPane& pane,
                                   const LoadedProduct* tableLoaded,
                                   int tableHeightLayerIdx,
                                   const ImVec2& minPt, const ImVec2& maxPt,
                                   bool& wantActivatePane,
                                   ReadoutPoint3D& outHoverWorldPt,
                                   bool& outHasLocalReadout,
                                   ImVec2& outLocalScreenPt,
                                   ImVec2& outLocalClipMin,
                                   ImVec2& outLocalClipMax,
                                   std::string& outLocalPrefix,
                                   ReadoutPoint3D& outLocalPt,
                                   ProductReadoutSample& outLocalSample)
{
  wantActivatePane = false;
  outHoverWorldPt = ReadoutPoint3D{};
  outHasLocalReadout = false;

  SliceProbe& probe = sliceProbeForPane(pane);
  PaneSliceState& ps = pane.slice;

  enum SubViewKind { SubTimeHeight, SubDataTable, SubVSlice, SubCAPPI, SubIso, SubPPI, SubTable2D, SubDebug };
  std::vector<SubViewKind> views;
  const ProductLayer* thLayer = nullptr;
  int thLayerIdx = -1;
  const LoadedProduct* thLoaded = findPaneTimeHeightProduct(pane, &thLayer, &thLayerIdx);
  if (thLoaded && thLayer && thLayerIdx >= 0 && pane.timeHeight.showChart) views.push_back(SubTimeHeight);
  const ProductLayer* dtLayer = nullptr;
  const LoadedProduct* dtLoaded = findPaneDataTableProduct(pane, &dtLayer);
  if (dtLoaded && dtLayer && pane.dataTable.showTable) views.push_back(SubDataTable);
  if (ps.showVerticalSlice) views.push_back(SubVSlice);
  if (ps.showCappiView)     views.push_back(SubCAPPI);
  if (pane.iso.enabled && pane.iso.showChartPanel) views.push_back(SubIso);
  if (ps.showPpiView)       views.push_back(SubPPI);
  if (pane.show2DTable)     views.push_back(SubTable2D);
  if (ps.showVolumeDebug)   views.push_back(SubDebug);
  if (views.empty()) return;

  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImGuiIO& io = ImGui::GetIO();
  const float totalW = std::max(1.0f, maxPt.x - minPt.x);
  const float totalH = std::max(1.0f, maxPt.y - minPt.y);
  const float sepH = 2.0f;
  const float nViews = static_cast<float>(views.size());
  const float eachH = std::max(24.0f, (totalH - sepH * (nViews - 1.0f)) / nViews);

  const bool sliceSupported = (ps.supportStatus == SliceSupportStatus::Supported);
  const std::string dispProd = ps.activeDisplayProductName(probe, myReadoutPrefs.englishUnits);
  const std::string shortDisp = dispProd.empty() ? std::string() : myData.getShortName(dispProd);

  for (size_t vi = 0; vi < views.size(); ++vi) {
    const float y0 = minPt.y + static_cast<float>(vi) * (eachH + sepH);
    const float y1 = (vi + 1 == views.size()) ? maxPt.y : (y0 + eachH);
    const ImVec2 vMin(minPt.x, y0);
    const ImVec2 vMax(minPt.x + totalW, y1);

    if (vi > 0) {
      dl->AddRectFilled(ImVec2(minPt.x, y0 - sepH), ImVec2(maxPt.x, y0), IM_COL32(200, 30, 30, 255));
    }

    switch (views[vi]) {
      case SubTimeHeight: {
        if (thLoaded && thLayerIdx >= 0 && thLayerIdx < static_cast<int>(pane.products.size())) {
          bool thAct = false;
          drawTimeHeightSubView(pane, *thLoaded, pane.products[thLayerIdx], thLayerIdx, vMin, vMax, thAct);
          if (thAct) wantActivatePane = true;
        }
        break;
      }

      case SubDataTable: {
        if (dtLoaded && dtLayer) {
          bool dtAct = false;
          drawDataTableSubView(pane, *dtLoaded, *dtLayer, vMin, vMax, dtAct);
          if (dtAct) wantActivatePane = true;
        }
        break;
      }

      case SubVSlice: {
        std::string title = shortDisp.empty()
          ? std::string("Vertical Slice")
          : ("Vertical Slice - " + shortDisp);
        if (ps.pinProduct) title += " [Pinned]";
        if (!sliceSupported) {
          bool act = false;
          drawSlicePlaceholder(dl, vMin, vMax, title.c_str(), ps.statusDetail,
                               "##vslice_placeholder", act);
          if (act) wantActivatePane = true;
          break;
        }

        ImVec2 dMin, dMax;
        bool hChanged = false, hReleased = false, wantAct = false;
        const bool activeLine = (probe.mode == VSliceMode::LineFinished || probe.draggingNewLine);
        drawSliceLegendFrame(dl, vMin, vMax, title.c_str(),
                             activeLine ? probe.vsliceWidthKm() : 100.0,
                             probe.vsliceHeightKm, true,
                             probe.vsliceHeightKm, probe.maxHeightKm,
                             myReadoutPrefs.englishUnits,
                             probe.startLat, probe.startLon, probe.endLat, probe.endLon,
                             "vs",
                             probe.draggingVSliceHeight, probe.vsliceHeightKm,
                             hChanged, hReleased, wantAct, dMin, dMax);
        ps.lastVSliceViewRect = SliceRect2f{ vMin.x, vMin.y, vMax.x, vMax.y };
        ps.lastVSliceDataRect = SliceRect2f{ dMin.x, dMin.y, dMax.x, dMax.y };
        if (wantAct) wantActivatePane = true;
        if (hChanged) {
          probe.touchVSliceGeom();
          ps.vsliceBuf.meshDirty = true;
          ps.generateSampleNow(probe, false);
          ps.lastVSliceGeomGen = probe.vsliceGeomGen;
          myDataResPrefs.vsliceLastHeightKm = static_cast<float>(probe.vsliceHeightKm);
        }
        if (hReleased) {
          ps.startRefinement(probe, false, 400, 240);
        }

        const ImVec2 dSize(std::max(1.0f, dMax.x - dMin.x), std::max(1.0f, dMax.y - dMin.y));
        if (!activeLine) {
          drawVSliceInstructions(dl, dMin, dMax);
        } else {
          if (ps.vsliceGpu.texView.id != SG_INVALID_ID) {
            ImGui::SetCursorScreenPos(dMin);
            ImGui::Image(
              static_cast<ImTextureID>(simgui_imtextureid_with_sampler(
                ps.vsliceGpu.texView, myRenderer.nearestClampSampler())),
              dSize, ImVec2(0, 0), ImVec2(1, 1));
          }

          ImGui::SetCursorScreenPos(dMin);
          ImGui::InvisibleButton("##vslice_2d_hit", dSize);
          const bool rawHov = ImGui::IsItemHovered();
          const bool itemActive = ImGui::IsItemActive();
          if (ImGui::BeginPopupContextItem("##vslice_2d_ctx")) {
            const bool canExportData = (ps.supportStatus == SliceSupportStatus::Supported &&
                                        ps.volume && ps.volume->volume != nullptr);
            const bool canCapturePng = canExportData && ps.lastVSliceViewRect.valid();
            if (ImGui::MenuItem("Export VSlice Screenshot (PNG)...", nullptr, false, canCapturePng)) {
              openVSlicePngExportModal(pane);
            }
            if (ImGui::MenuItem("Export Python / Matplotlib Figure (.py)...", nullptr, false, canExportData)) {
              openVSlicePythonExportModal(pane);
            }
            ImGui::EndPopup();
          }
          const bool hov = rawHov && !ImGui::IsPopupOpen("##vslice_2d_ctx");
          if (hov && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                      ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
            wantActivatePane = true;
          }

          if (hov && std::abs(io.MouseWheel) > 1e-5f) {
            probe.zoomVSliceOrtho(-io.MouseWheel * 12.0, io.KeyShift);
            ps.vsliceBuf.meshDirty = true;
            ps.generateSampleNow(probe, false);
            ps.vsliceBuf.needRefine = true;
            ps.lastVSliceGeomGen = probe.vsliceGeomGen;
          }

          if (itemActive && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            probe.draggingOrthoPan = true;
            if (std::abs(io.MouseDelta.x) > 0.0f || std::abs(io.MouseDelta.y) > 0.0f) {
              probe.panVSliceOrtho(io.MouseDelta.x, io.MouseDelta.y,
                                   static_cast<int>(dSize.x), static_cast<int>(dSize.y), io.KeyShift);
              ps.vsliceBuf.meshDirty = true;
              ps.generateSampleNow(probe, false);
              ps.lastVSliceGeomGen = probe.vsliceGeomGen;
            }
          } else if (probe.draggingOrthoPan && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            probe.draggingOrthoPan = false;
            ps.startRefinement(probe, false, 400, 240);
          }

          if (itemActive && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
            probe.draggingOrthoZoom = true;
            if (std::abs(io.MouseDelta.y) > 0.0f) {
              probe.zoomVSliceOrtho(io.MouseDelta.y, io.KeyShift);
              ps.vsliceBuf.meshDirty = true;
              ps.generateSampleNow(probe, false);
              ps.lastVSliceGeomGen = probe.vsliceGeomGen;
            }
          } else if (probe.draggingOrthoZoom && ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) {
            probe.draggingOrthoZoom = false;
            ps.startRefinement(probe, false, 400, 240);
          }

          if (hov && !probe.draggingOrthoPan && !probe.draggingOrthoZoom) {
            const double px = static_cast<double>(io.MousePos.x - dMin.x) / std::max(1.0, static_cast<double>(dSize.x));
            const double py = 1.0 - static_cast<double>(io.MousePos.y - dMin.y) / std::max(1.0, static_cast<double>(dSize.y));
            double lat = 0.0, lon = 0.0, hKm = 0.0;
            if (probe.percentToVSliceLocation(px, py, lat, lon, hKm)) {
              outHoverWorldPt.valid = true;
              outHoverWorldPt.latDeg = lat;
              outHoverWorldPt.lonDeg = lon;
              outHoverWorldPt.heightKm = hKm;
              outHoverWorldPt.ecef = latLonHeightToECEF(lat, lon, hKm);

              ProductReadoutSample samp;
              if (ps.volume && ps.volume->sampleReadout(lat, lon, hKm, probe.interpolate, dispProd, myData, samp)) {
                outHasLocalReadout = true;
                outLocalScreenPt = io.MousePos;
                outLocalClipMin = dMin;
                outLocalClipMax = dMax;
                outLocalPrefix = "VS:";
                outLocalPt = outHoverWorldPt;
                outLocalSample = samp;
              }
            }
          }

          if (ps.showLayerOverlay) {
            if (const ProductLayer* target = resolvePaneSliceTarget(pane); target && target->hasRecord) {
            if (const LoadedProduct* lp = myData.getCachedProduct(target->sourceName, target->currentRecord)) {
              if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
                const size_t k = lp->data.heightGrid->clampLayer(target->heightLayerIdx);
                const double layerHKm = static_cast<double>(lp->data.heightGrid->heightsKm[k]);
                if (probe.vsliceHeightKm > 1e-6 && layerHKm >= 0.0 && layerHKm <= probe.vsliceHeightKm) {
                  const float frac = static_cast<float>(layerHKm / probe.vsliceHeightKm);
                  const float y = dMax.y - frac * (dMax.y - dMin.y);
                  dl->PushClipRect(dMin, dMax, true);
                  const ImU32 cutCol = IM_COL32(64, 240, 255, 225);
                  constexpr float kDash = 8.0f;
                  constexpr float kGap = 5.0f;
                  for (float x = dMin.x; x < dMax.x; x += kDash + kGap) {
                    dl->AddLine(ImVec2(x, y), ImVec2(std::min(x + kDash, dMax.x), y), cutCol, 1.5f);
                  }
                  const std::string lbl = lp->data.heightGrid->formatLayerLabel(k, myReadoutPrefs.englishUnits);
                  const ImVec2 lblSz = ImGui::CalcTextSize(lbl.c_str());
                  const float padX = 5.0f, padY = 2.0f;
                  const float pillW = lblSz.x + padX * 2.0f;
                  const float pillH = lblSz.y + padY * 2.0f;
                  const float pillX = std::max(dMin.x + 2.0f, dMax.x - pillW - 4.0f);
                  const float pillY = std::clamp(y - pillH * 0.5f, dMin.y + 2.0f,
                                                 std::max(dMin.y + 2.0f, dMax.y - pillH - 2.0f));
                  dl->AddRectFilled(ImVec2(pillX, pillY), ImVec2(pillX + pillW, pillY + pillH),
                                    IM_COL32(12, 24, 34, 215), 3.0f);
                  dl->AddRect(ImVec2(pillX, pillY), ImVec2(pillX + pillW, pillY + pillH),
                              cutCol, 3.0f);
                  dl->AddText(ImVec2(pillX + padX, pillY + padY), IM_COL32(180, 248, 255, 255), lbl.c_str());
                  dl->PopClipRect();
                }
              } else if (lp->data.kind == RgProductData::Kind::Radial && lp->data.radial &&
                         probe.vsliceHeightKm > 1e-6) {
                const RgRadialData& rs = *lp->data.radial;
                const double minR = rs.distToFirstGateM * 0.001;
                const double maxR = minR + static_cast<double>(rs.numGates) * rs.gateWidthKm;
                const double maxH = probe.vsliceHeightKm;
                constexpr int kSamples = 96;
                bool valid[kSamples + 1];
                double rawH[kSamples + 1];
                for (int i = 0; i <= kSamples; ++i) {
                  const double u = static_cast<double>(i) / static_cast<double>(kSamples);
                  double lat = 0.0, lon = 0.0, dummyH = 0.0;
                  if (probe.percentToVSliceLocation(u, 0.0, lat, lon, dummyH)) {
                    valid[i] = evaluateRadialTiltHeightKm(rs.radarLocation, rs.elevationDeg,
                                                          minR, maxR, lat, lon, rawH[i]);
                  } else {
                    valid[i] = false;
                  }
                }

                const ImU32 cutCol = IM_COL32(64, 240, 255, 225);
                constexpr float kDash = 8.0f;
                constexpr float kGap = 5.0f;
                constexpr float kPeriod = kDash + kGap;
                float dashDist = 0.0f;
                bool hasPrev = false;
                double prevU1 = 0.0, prevH1 = 0.0;
                bool drewAny = false;
                ImVec2 anchorPt(dMin.x, dMax.y);

                dl->PushClipRect(dMin, dMax, true);
                for (int i = 0; i < kSamples; ++i) {
                  if (!valid[i] || !valid[i + 1]) continue;
                  double u0 = static_cast<double>(i) / static_cast<double>(kSamples);
                  double u1 = static_cast<double>(i + 1) / static_cast<double>(kSamples);
                  double h0 = rawH[i];
                  double h1 = rawH[i + 1];
                  if ((h0 < 0.0 && h1 < 0.0) || (h0 > maxH && h1 > maxH)) continue;
                  const double dh = h1 - h0;
                  if (std::abs(dh) > 1e-12) {
                    if (h0 < 0.0) { const double t = (0.0 - h0) / dh; u0 += t * (u1 - u0); h0 = 0.0; }
                    else if (h0 > maxH) { const double t = (maxH - h0) / dh; u0 += t * (u1 - u0); h0 = maxH; }
                    const double dh2 = h1 - h0;
                    if (std::abs(dh2) > 1e-12) {
                      if (h1 < 0.0) { const double t = (0.0 - h0) / dh2; u1 = u0 + t * (u1 - u0); h1 = 0.0; }
                      else if (h1 > maxH) { const double t = (maxH - h0) / dh2; u1 = u0 + t * (u1 - u0); h1 = maxH; }
                    }
                  }
                  if (h0 < -1e-6 || h0 > maxH + 1e-6 || h1 < -1e-6 || h1 > maxH + 1e-6) continue;

                  const bool continuous = hasPrev && std::abs(u0 - prevU1) < 1e-6 &&
                                          std::abs(h0 - prevH1) < 1e-6;
                  if (!continuous) dashDist = 0.0f;
                  prevU1 = u1;
                  prevH1 = h1;
                  hasPrev = true;

                  const ImVec2 p0(dMin.x + static_cast<float>(u0) * (dMax.x - dMin.x),
                                  dMax.y - static_cast<float>(h0 / maxH) * (dMax.y - dMin.y));
                  const ImVec2 p1(dMin.x + static_cast<float>(u1) * (dMax.x - dMin.x),
                                  dMax.y - static_cast<float>(h1 / maxH) * (dMax.y - dMin.y));
                  const float segLen = std::hypot(p1.x - p0.x, p1.y - p0.y);
                  if (segLen > 1e-3f) {
                    const float dx = (p1.x - p0.x) / segLen;
                    const float dy = (p1.y - p0.y) / segLen;
                    float s = 0.0f;
                    while (s < segLen) {
                      const float ph = std::fmod(dashDist + s, kPeriod);
                      if (ph < kDash) {
                        const float step = std::min(kDash - ph, segLen - s);
                        dl->AddLine(ImVec2(p0.x + dx * s, p0.y + dy * s),
                                    ImVec2(p0.x + dx * (s + step), p0.y + dy * (s + step)),
                                    cutCol, 1.5f);
                        s += step;
                      } else {
                        const float step = std::min(kPeriod - ph, segLen - s);
                        s += step;
                      }
                    }
                    dashDist += segLen;
                  }

                  if (!drewAny || p1.x >= anchorPt.x) {
                    anchorPt = p1;
                    drewAny = true;
                  }
                }

                if (drewAny) {
                  const double el = rs.elevationDeg;
                  char lbl[32];
                  if (std::abs(el * 10.0 - std::round(el * 10.0)) < 0.05) {
                    std::snprintf(lbl, sizeof(lbl), "%.1f deg", el);
                  } else {
                    std::snprintf(lbl, sizeof(lbl), "%.2f deg", el);
                  }
                  const ImVec2 lblSz = ImGui::CalcTextSize(lbl);
                  const float padX = 5.0f, padY = 2.0f;
                  const float pillW = lblSz.x + padX * 2.0f;
                  const float pillH = lblSz.y + padY * 2.0f;
                  const float pillX = std::clamp(anchorPt.x - pillW - 4.0f,
                                                 dMin.x + 4.0f,
                                                 std::max(dMin.x + 4.0f, dMax.x - pillW - 4.0f));
                  const float pillY = std::clamp(anchorPt.y - pillH * 0.5f,
                                                 dMin.y + 2.0f,
                                                 std::max(dMin.y + 2.0f, dMax.y - pillH - 2.0f));
                  dl->AddRectFilled(ImVec2(pillX, pillY), ImVec2(pillX + pillW, pillY + pillH),
                                    IM_COL32(12, 24, 34, 215), 3.0f);
                  dl->AddRect(ImVec2(pillX, pillY), ImVec2(pillX + pillW, pillY + pillH),
                              cutCol, 3.0f);
                  dl->AddText(ImVec2(pillX + padX, pillY + padY), IM_COL32(180, 248, 255, 255), lbl);
                }
                dl->PopClipRect();
              }
            }
          }
          }

          float bc[4];
          ps.getBorderColor(false, bc);
          dl->AddRect(dMin, dMax, IM_COL32(static_cast<int>(bc[0] * 255),
                                           static_cast<int>(bc[1] * 255),
                                           static_cast<int>(bc[2] * 255), 255));
        }
        if (ps.volumeLoading) {
          drawSliceLoadingBadge(dl, dMin, dMax, "Loading volume...");
        }
        break;
      }

      case SubCAPPI: {
        std::string title = shortDisp.empty()
          ? std::string("CAPPI")
          : ("CAPPI - " + shortDisp);
        if (ps.pinProduct) title += " [Pinned]";
        if (!sliceSupported) {
          bool act = false;
          drawSlicePlaceholder(dl, vMin, vMax, title.c_str(), ps.statusDetail,
                               "##cappi_placeholder", act);
          if (act) wantActivatePane = true;
          break;
        }

        ps.cappiCamera.goToLocation(pane.camera.lonDeg(), pane.camera.latDeg(),
                                    pane.camera.heightKm(), 0.0, 0.0);
        ImVec2 dMin, dMax;
        bool hChanged = false, hReleased = false, wantAct = false;
        drawSliceLegendFrame(dl, vMin, vMax, title.c_str(),
                             ps.cappiWidthKm(), ps.cappiLatDistKm(), false,
                             probe.cappiHeightKm, probe.maxHeightKm,
                             myReadoutPrefs.englishUnits,
                             ps.cappiMaxLat, ps.cappiMinLon,
                             ps.cappiMinLat, ps.cappiMaxLon,
                             "cap",
                             probe.draggingCAPPIHeight, probe.cappiHeightKm,
                             hChanged, hReleased, wantAct, dMin, dMax);
        if (wantAct) wantActivatePane = true;

        const int gw = std::max(1, static_cast<int>(dMax.x - dMin.x));
        const int gh = std::max(1, static_cast<int>(dMax.y - dMin.y));
        const ImVec2 dSize(static_cast<float>(gw), static_cast<float>(gh));
        const double aspect = static_cast<double>(gw) / static_cast<double>(gh);
        ps.cappiFbo.ensureSize(gw, gh);
        ps.updateCAPPIBoundsFromCamera(probe, ps.cappiCamera, aspect, gw, gh);

        if (hChanged) {
          probe.touchCappiGeom();
          ps.cappiBuf.meshDirty = true;
          ps.generateSampleNow(probe, true);
          ps.lastCappiGeomGen = probe.cappiGeomGen;
          myDataResPrefs.cappiLastHeightKm = static_cast<float>(probe.cappiHeightKm);
        }
        if (hReleased) {
          ps.startRefinement(probe, true, gw, gh);
        }

        ImGui::SetCursorScreenPos(dMin);
        ImGui::Image(ps.cappiFbo.imguiTexId(), dSize, ImVec2(0, 1), ImVec2(1, 0));

        if (ps.showSliceLine) {
          dl->PushClipRect(dMin, dMax, true);
          drawVSlice3DWorldOverlay(pane, ps.cappiCamera, true, dl, dMin, dSize, aspect);
          dl->PopClipRect();
        }

        ImGui::SetCursorScreenPos(dMin);
        ImGui::InvisibleButton("##cappi_2d_hit", dSize);
        const bool hov = ImGui::IsItemHovered();
        if (hov && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                    ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
          wantActivatePane = true;
        }

        auto syncCamBack = [&]() {
          pane.camera.setLatLon(ps.cappiCamera.latDeg(), ps.cappiCamera.lonDeg());
          pane.camera.setHeightKm(ps.cappiCamera.heightKm());
          syncOtherCameras(pane);
        };

        bool camDragged = false;
        if (hov && std::abs(io.MouseWheel) > 1e-5f) {
          const float wScale = (myDisplayPrefs.invertZoomWheel ? -1.0f : 1.0f) *
                               std::clamp(myDisplayPrefs.zoomWheelSpeed, 0.25f, 3.0f);
          ps.cappiCamera.zoomWheel(io.MouseWheel * wScale);
          syncCamBack();
          camDragged = true;
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
          camDragged = true;
          if (std::abs(io.MouseDelta.x) > 0.0f || std::abs(io.MouseDelta.y) > 0.0f) {
            auto toNDC = [&](const ImVec2& mp, double& nx, double& ny) {
              nx = ((mp.x - dMin.x) / std::max(dSize.x, 1.0f)) * 2.0 - 1.0;
              ny = 1.0 - ((mp.y - dMin.y) / std::max(dSize.y, 1.0f)) * 2.0;
            };
            const ImVec2 curPos = io.MousePos;
            const ImVec2 prevPos(curPos.x - io.MouseDelta.x, curPos.y - io.MouseDelta.y);
            double pnx, pny, cnx, cny;
            toNDC(prevPos, pnx, pny);
            toNDC(curPos, cnx, cny);
            ps.cappiCamera.dragPan(pnx, pny, cnx, cny, aspect);
            syncCamBack();
          }
        } else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
          camDragged = true;
          if (std::abs(io.MouseDelta.y) > 0.0f) {
            ps.cappiCamera.zoomDrag(io.MouseDelta.y);
            syncCamBack();
          }
        }

        if (hov && !camDragged) {
          const double nx = ((io.MousePos.x - dMin.x) / std::max(dSize.x, 1.0f)) * 2.0 - 1.0;
          const double ny = 1.0 - ((io.MousePos.y - dMin.y) / std::max(dSize.y, 1.0f)) * 2.0;
          double lat = 0.0, lon = 0.0;
          if (ps.cappiCamera.screenToLatLon(nx, ny, aspect, lat, lon)) {
            outHoverWorldPt.valid = true;
            outHoverWorldPt.latDeg = lat;
            outHoverWorldPt.lonDeg = lon;
            outHoverWorldPt.heightKm = probe.cappiHeightKm;
            outHoverWorldPt.ecef = latLonHeightToECEF(lat, lon, probe.cappiHeightKm);

            ProductReadoutSample samp;
            if (ps.volume && ps.volume->sampleReadout(lat, lon, probe.cappiHeightKm, probe.interpolate, dispProd, myData, samp)) {
              outHasLocalReadout = true;
              outLocalScreenPt = io.MousePos;
              outLocalClipMin = dMin;
              outLocalClipMax = dMax;
              outLocalPrefix = "CAP:";
              outLocalPt = outHoverWorldPt;
              outLocalSample = samp;
            }
          }
        }

        float bc[4];
        ps.getBorderColor(true, bc);
        dl->AddRect(dMin, dMax, IM_COL32(static_cast<int>(bc[0] * 255),
                                         static_cast<int>(bc[1] * 255),
                                         static_cast<int>(bc[2] * 255), 255));
        if (ps.volumeLoading) {
          drawSliceLoadingBadge(dl, dMin, dMax, "Loading volume...");
        }
        break;
      }

      case SubIso: {
        IsoBoxState& iso = pane.iso;
        std::string title = shortDisp.empty()
          ? std::string("3D Isosurface")
          : ("3D Isosurface - " + shortDisp);
        if (ps.pinProduct) title += " [Pinned]";
        if (!sliceSupported) {
          bool act = false;
          drawSlicePlaceholder(dl, vMin, vMax, title.c_str(), ps.statusDetail,
                               "##iso_placeholder", act);
          if (act) wantActivatePane = true;
          break;
        }

        const float titleH = std::max(18.0f, ImGui::GetTextLineHeight() + 6.0f);
        const float barH = std::max(24.0f, ImGui::GetFrameHeight() + 4.0f);
        const ImVec2 tMax(vMax.x, std::min(vMax.y, vMin.y + titleH));
        dl->AddRectFilled(vMin, tMax, IM_COL32(20, 26, 36, 255));
        dl->AddText(ImVec2(vMin.x + 6.0f, vMin.y + 3.0f), IM_COL32(225, 235, 250, 255), title.c_str());

        const ImVec2 bMin(vMin.x, tMax.y);
        const ImVec2 bMax(vMax.x, std::min(vMax.y, bMin.y + barH));
        dl->AddRectFilled(bMin, bMax, IM_COL32(26, 32, 42, 255));

        const ImVec2 dMin(vMin.x, bMax.y);
        const ImVec2 dMax(vMax.x, vMax.y);
        iso.lastIsoViewRect = SliceRect2f{ vMin.x, vMin.y, vMax.x, vMax.y };
        iso.lastIsoCanvasRect = SliceRect2f{ dMin.x, dMin.y, dMax.x, dMax.y };

        ImGui::PushID("iso_chart_bar");
        ImGui::SetCursorScreenPos(ImVec2(bMin.x + 4.0f, bMin.y + 2.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 2.0f));
        auto presetBtn = [&](const char* lbl, float yaw, float pitch, float dist) {
          if (ImGui::SmallButton(lbl)) {
            iso.resetChartCamera(yaw, pitch, dist);
          }
          ImGui::SameLine();
        };
        auto toggleChip = [&](const char* lbl, bool& flag) {
          const bool wasOn = flag;
          if (wasOn) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.45f, 0.72f, 1.0f));
          }
          if (ImGui::SmallButton(lbl)) {
            flag = !flag;
            if (&flag == &iso.chartShowFloorMap && flag) iso.floorDirty = true;
          }
          if (wasOn) {
            ImGui::PopStyleColor();
          }
          ImGui::SameLine();
        };
        toggleChip(iso.fullPaneMode ? "Split" : "Full", iso.fullPaneMode);
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip(iso.fullPaneMode
                              ? "Return to split view alongside the 3D globe"
                              : "Expand the 3D isosurface chart across the full pane");
        }
        presetBtn("3D", -35.0f, 28.0f, 2.9f);
        presetBtn("Top", 0.0f, 84.0f, 3.1f);
        presetBtn("S", 0.0f, 8.0f, 2.9f);
        presetBtn("W", -90.0f, 8.0f, 2.9f);
        presetBtn("N", 180.0f, 8.0f, 2.9f);
        presetBtn("E", 90.0f, 8.0f, 2.9f);
        toggleChip("Floor", iso.chartShowFloorMap);
        if (ImGui::IsItemHovered()) {
          if (iso.floorMode == IsoFloorMode::Auto) {
            ImGui::SetTooltip("Floor Map (Auto: %s) — right-click to change projection",
                              IsoBoxState::floorModeLabel(iso.effectiveFloorMode()));
          } else {
            ImGui::SetTooltip("Floor Map (%s) — right-click to change projection",
                              IsoBoxState::floorModeLabel(iso.floorMode));
          }
        }
        if (ImGui::BeginPopupContextItem("##iso_chart_floor_ctx", ImGuiPopupFlags_MouseButtonRight)) {
          auto floorItem = [&](const char* lbl, IsoFloorMode mode) {
            if (ImGui::Selectable(lbl, iso.floorMode == mode)) {
              iso.floorMode = mode;
              iso.floorDirty = true;
            }
          };
          floorItem(iso.isDivergingProduct ? "Auto (Max |v|)" : "Auto (Max)", IsoFloorMode::Auto);
          floorItem("Max (Composite)", IsoFloorMode::Max);
          floorItem("Min (Negative)", IsoFloorMode::Min);
          floorItem("Max |v| (Signed)", IsoFloorMode::MaxAbs);
          floorItem("Base (Lowest)", IsoFloorMode::Base);
          ImGui::EndPopup();
        }
        toggleChip("Grid", iso.chartShowGrid);
        toggleChip("Light", iso.chartLightTheme);
        ImGui::BeginDisabled(ps.volume == nullptr);
        if (ImGui::SmallButton("Shell") && ps.volume) {
          iso.applyAutoShellPreset(*ps.volume);
        }
        if (ps.volume && ImGui::BeginPopupContextItem("##iso_chart_shell_ctx", ImGuiPopupFlags_MouseButtonRight)) {
          if (ImGui::Selectable("Auto (Smart)")) iso.applyAutoShellPreset(*ps.volume, IsoAutoPolarity::Auto);
          if (ImGui::Selectable("Positive (+)")) iso.applyAutoShellPreset(*ps.volume, IsoAutoPolarity::Positive);
          if (ImGui::Selectable("Negative (-)")) iso.applyAutoShellPreset(*ps.volume, IsoAutoPolarity::Negative);
          if (ImGui::Selectable("Bipolar (+/-)")) iso.applyAutoShellPreset(*ps.volume, IsoAutoPolarity::Bipolar);
          ImGui::EndPopup();
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ImGui::SetTooltip("Auto-configure 3 nested shells (right-click for polarity override)");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Export...")) {
          ImGui::OpenPopup("##iso_chart_export_menu");
        }
        if (ImGui::BeginPopup("##iso_chart_export_menu")) {
          bool anyIsoTris = false;
          for (int k = 0; k < kMaxIsoSurfaces; ++k) {
            if (iso.slots[k].enabled && iso.slots[k].mesh.indices.size() >= 3) {
              anyIsoTris = true;
              break;
            }
          }
          const bool canExportPng = iso.lastIsoCanvasRect.valid();
          const bool canExportPy = (ps.volume != nullptr && anyIsoTris);
          if (ImGui::MenuItem("Chart Screenshot (PNG)...", nullptr, false, canExportPng)) {
            openIsoPngExportModal(pane);
          }
          if (ImGui::MenuItem("Python / Matplotlib 3D Figure (.py)...", nullptr, false, canExportPy)) {
            openIsoPythonExportModal(pane);
          }
          ImGui::EndPopup();
        }
        ImGui::NewLine();
        ImGui::PopStyleVar(2);
        ImGui::PopID();

        const int gw = std::max(1, static_cast<int>(dMax.x - dMin.x));
        const int gh = std::max(1, static_cast<int>(dMax.y - dMin.y));
        const ImVec2 dSize(static_cast<float>(gw), static_cast<float>(gh));
        pane.isoChartFbo.ensureSize(gw, gh);

        ImGui::SetCursorScreenPos(dMin);
        ImGui::Image(pane.isoChartFbo.imguiTexId(), dSize, ImVec2(0, 1), ImVec2(1, 0));

        ImGui::SetCursorScreenPos(dMin);
        ImGui::InvisibleButton("##iso_chart_hit", dSize,
                               ImGuiButtonFlags_MouseButtonLeft |
                               ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
        if (ImGui::BeginPopupContextItem("##iso_chart_ctx", ImGuiPopupFlags_MouseButtonRight)) {
          bool anyIsoTris = false;
          for (int k = 0; k < kMaxIsoSurfaces; ++k) {
            if (iso.slots[k].enabled && iso.slots[k].mesh.indices.size() >= 3) {
              anyIsoTris = true;
              break;
            }
          }
          if (ImGui::MenuItem("Export Chart Screenshot (PNG)...", nullptr, false, iso.lastIsoCanvasRect.valid())) {
            openIsoPngExportModal(pane);
          }
          if (ImGui::MenuItem("Export to Python / Matplotlib (.py)...", nullptr, false,
                              ps.volume != nullptr && anyIsoTris)) {
            openIsoPythonExportModal(pane);
          }
          ImGui::Separator();
          if (ImGui::MenuItem("Reset 3D View")) {
            iso.resetChartCamera();
          }
          if (ImGui::MenuItem("Auto Shell", nullptr, false, ps.volume != nullptr) && ps.volume) {
            iso.applyAutoShellPreset(*ps.volume);
          }
          if (ImGui::BeginMenu("Floor Mode")) {
            auto floorMenuItem = [&](const char* lbl, IsoFloorMode mode) {
              if (ImGui::MenuItem(lbl, nullptr, iso.floorMode == mode)) {
                iso.floorMode = mode;
                iso.floorDirty = true;
              }
            };
            floorMenuItem(iso.isDivergingProduct ? "Auto (Max |v|)" : "Auto (Max)", IsoFloorMode::Auto);
            floorMenuItem("Max (Composite)", IsoFloorMode::Max);
            floorMenuItem("Min (Negative)", IsoFloorMode::Min);
            floorMenuItem("Max |v| (Signed)", IsoFloorMode::MaxAbs);
            floorMenuItem("Base (Lowest)", IsoFloorMode::Base);
            ImGui::EndMenu();
          }
          if (ImGui::MenuItem("Full-Pane Chart", nullptr, &iso.fullPaneMode)) {
          }
          if (ImGui::MenuItem("Paper Light Theme", nullptr, iso.chartLightTheme)) {
            iso.chartLightTheme = !iso.chartLightTheme;
          }
          ImGui::EndPopup();
        }
        const bool hov = ImGui::IsItemHovered();
        const bool act = ImGui::IsItemActive();
        if (hov && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                    ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
                    ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
          wantActivatePane = true;
        }
        if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          iso.resetChartCamera();
        }
        if (hov && std::abs(io.MouseWheel) > 1e-5f) {
          iso.chartDist = std::clamp(iso.chartDist * std::pow(0.90f, io.MouseWheel), 1.2f, 10.0f);
        }
        if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
          iso.chartYawDeg += io.MouseDelta.x * 0.45f;
          iso.chartPitchDeg = std::clamp(iso.chartPitchDeg + io.MouseDelta.y * 0.45f, -85.0f, 85.0f);
          while (iso.chartYawDeg > 180.0f) iso.chartYawDeg -= 360.0f;
          while (iso.chartYawDeg < -180.0f) iso.chartYawDeg += 360.0f;
        } else if (act && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 2.0f) ||
                           ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f))) {
          const float panScale = iso.chartDist * 0.0018f;
          iso.chartPanX -= io.MouseDelta.x * panScale;
          iso.chartPanY += io.MouseDelta.y * panScale;
        }

        // Projected 3D chart overlays (axes, altitude ticks, N marker, legend pill)
        const IsoChartCameraFrame frame = iso.buildChartCamera(gw, gh);
        const bool light = iso.chartLightTheme;
        const ImU32 textCol = light ? IM_COL32(28, 34, 44, 240) : IM_COL32(215, 228, 242, 235);
        const ImU32 subTextCol = light ? IM_COL32(75, 85, 100, 230) : IM_COL32(155, 175, 198, 220);
        const ImU32 northCol = light ? IM_COL32(180, 40, 40, 245) : IM_COL32(255, 120, 100, 245);

        dl->PushClipRect(dMin, dMax, true);

        // Pick leftmost vertical cube edge for clean altitude ticks
        const double hScale = myReadoutPrefs.englishUnits ? 3.280839895013123 : 1.0;
        const char* hUnit = myReadoutPrefs.englishUnits ? "Kft" : "km";
        const double dScale = myReadoutPrefs.englishUnits ? (1.0 / 1.852) : 1.0;
        const char* dUnit = myReadoutPrefs.englishUnits ? "nmi" : "km";

        const Vec3d cornersXY[4] = {
          { -frame.hx, -frame.hy, 0.0 },
          {  frame.hx, -frame.hy, 0.0 },
          {  frame.hx,  frame.hy, 0.0 },
          { -frame.hx,  frame.hy, 0.0 }
        };
        int bestEdge = 0;
        float bestEdgeX = 1e9f;
        for (int c = 0; c < 4; ++c) {
          float sx = 0.0f, sy = 0.0f;
          if (frame.projectPoint(cornersXY[c], dMin.x, dMin.y, dSize.x, dSize.y, sx, sy)) {
            if (sx < bestEdgeX) {
              bestEdgeX = sx;
              bestEdge = c;
            }
          }
        }
        float topTickX = 0.0f, topTickY = 0.0f;
        bool hasTopTick = false;
        const ImU32 haloCol = light ? IM_COL32(250, 252, 255, 220) : IM_COL32(10, 14, 22, 220);
        auto drawChartLabel = [&](float lx, float ly, ImU32 col, const char* txt) {
          dl->AddText(ImVec2(lx - 1.0f, ly), haloCol, txt);
          dl->AddText(ImVec2(lx + 1.0f, ly), haloCol, txt);
          dl->AddText(ImVec2(lx, ly - 1.0f), haloCol, txt);
          dl->AddText(ImVec2(lx, ly + 1.0f), haloCol, txt);
          dl->AddText(ImVec2(lx, ly), col, txt);
        };
        float botTickY = 0.0f, topTickY2 = 0.0f;
        const bool hasVertSpan =
          frame.projectPoint(cornersXY[bestEdge], dMin.x, dMin.y, dSize.x, dSize.y, topTickX, botTickY) &&
          frame.projectPoint(Vec3d(cornersXY[bestEdge].x, cornersXY[bestEdge].y, static_cast<double>(frame.hz)),
                             dMin.x, dMin.y, dSize.x, dSize.y, topTickX, topTickY2);
        const float vertSpanPx = hasVertSpan ? std::abs(botTickY - topTickY2) : 0.0f;
        const float lineH = ImGui::GetTextLineHeight();
        const bool drawAllTicks = (vertSpanPx >= lineH * 4.5f);
        const bool drawEndTicks = (vertSpanPx >= lineH * 1.6f);

        for (int t = 0; t <= 4; ++t) {
          if (t > 0 && t < 4 && !drawAllTicks) continue;
          if (!drawEndTicks && t != 4) continue;
          const double f = static_cast<double>(t) / 4.0;
          const Vec3d p(cornersXY[bestEdge].x, cornersXY[bestEdge].y, f * static_cast<double>(frame.hz));
          float sx = 0.0f, sy = 0.0f;
          if (frame.projectPoint(p, dMin.x, dMin.y, dSize.x, dSize.y, sx, sy)) {
            char lbl[32];
            const double val = (frame.loHKm + f * (frame.hiHKm - frame.loHKm)) * hScale;
            std::snprintf(lbl, sizeof(lbl), "%.1f", val);
            const ImVec2 sz = ImGui::CalcTextSize(lbl);
            dl->AddLine(ImVec2(sx - 4.0f, sy), ImVec2(sx, sy), subTextCol, 1.0f);
            drawChartLabel(sx - sz.x - 6.0f, sy - sz.y * 0.5f, textCol, lbl);
            if (t == 4) {
              topTickX = sx - sz.x * 0.5f - 6.0f;
              topTickY = sy - sz.y * 0.5f;
              hasTopTick = true;
            }
          }
        }
        if (hasTopTick) {
          const ImVec2 sz = ImGui::CalcTextSize(hUnit);
          drawChartLabel(topTickX - sz.x * 0.5f, topTickY - sz.y - 3.0f, subTextCol, hUnit);
        }

        // Front X & Y span labels
        {
          const double xEdgeY = (frame.eye.y >= 0.0) ? frame.hy : -frame.hy;
          const double yEdgeX = (frame.eye.x >= 0.0) ? frame.hx : -frame.hx;
          float ewX = -1000.0f, ewY = -1000.0f;
          float sx = 0.0f, sy = 0.0f;
          if (frame.projectPoint(Vec3d(0.0, xEdgeY * 1.24, 0.0), dMin.x, dMin.y, dSize.x, dSize.y, sx, sy)) {
            char lbl[48];
            std::snprintf(lbl, sizeof(lbl), "E-W: %.0f %s", frame.widthKm * dScale, dUnit);
            const ImVec2 sz = ImGui::CalcTextSize(lbl);
            drawChartLabel(sx - sz.x * 0.5f, sy - sz.y * 0.5f, subTextCol, lbl);
            ewX = sx; ewY = sy;
          }
          if (frame.projectPoint(Vec3d(yEdgeX * 1.26, 0.0, 0.0), dMin.x, dMin.y, dSize.x, dSize.y, sx, sy)) {
            char lbl[48];
            std::snprintf(lbl, sizeof(lbl), "N-S: %.0f %s", frame.depthKm * dScale, dUnit);
            const ImVec2 sz = ImGui::CalcTextSize(lbl);
            drawChartLabel(sx - sz.x * 0.5f, sy - sz.y * 0.5f, subTextCol, lbl);
          }
          // Floor North indicator (skip if it would overlap the E-W label)
          if (frame.projectPoint(Vec3d(0.0, static_cast<double>(frame.hy) * 1.18, 0.0),
                                 dMin.x, dMin.y, dSize.x, dSize.y, sx, sy)) {
            if (std::hypot(sx - ewX, sy - ewY) > 36.0f) {
              const ImVec2 sz = ImGui::CalcTextSize("N");
              drawChartLabel(sx - sz.x * 0.5f, sy - sz.y * 0.5f, northCol, "N");
            }
          }
        }

        // Top-right corner legend pill
        {
          const std::string units = (ps.volume && !ps.volume->units.empty()) ? ps.volume->units : "";
          std::vector<int> activeSlots;
          bool anyBelow = false;
          for (int s = kMaxIsoSurfaces - 1; s >= 0; --s) {
            if (iso.slots[s].enabled) {
              activeSlots.push_back(s);
              if (iso.slots[s].belowThreshold) anyBelow = true;
            }
          }
          auto formatSlotLabel = [&](int s, char* buf, size_t bufSz) {
            const char* pfx = iso.slots[s].belowThreshold ? "<= " : (anyBelow ? ">= " : "");
            if (!units.empty()) {
              std::snprintf(buf, bufSz, "%s%.1f %s (%.0f%%)",
                            pfx, iso.slots[s].isoValue, units.c_str(), iso.slots[s].opacity * 100.0f);
            } else {
              std::snprintf(buf, bufSz, "%s%.1f (%.0f%%)",
                            pfx, iso.slots[s].isoValue, iso.slots[s].opacity * 100.0f);
            }
          };
          const float legendLineH = ImGui::GetTextLineHeight() + 3.0f;
          const float pad = 6.0f;
          const float swatch = 10.0f;
          float maxRowW = 0.0f;
          char hdr[32];
          std::snprintf(hdr, sizeof(hdr), "Z: %.1fx", iso.chartZScale);
          maxRowW = std::max(maxRowW, ImGui::CalcTextSize(hdr).x);
          for (int s : activeSlots) {
            char lbl[64];
            formatSlotLabel(s, lbl, sizeof(lbl));
            maxRowW = std::max(maxRowW, swatch + 5.0f + ImGui::CalcTextSize(lbl).x);
          }
          const float pillW = maxRowW + pad * 2.0f;
          const float pillH = pad * 2.0f + static_cast<float>(activeSlots.size() + 1) * legendLineH;
          const ImVec2 p0(dMax.x - pillW - 8.0f, dMin.y + 8.0f);
          const ImVec2 p1(dMax.x - 8.0f, dMin.y + 8.0f + pillH);
          const ImU32 pillBg = light ? IM_COL32(255, 255, 255, 215) : IM_COL32(14, 20, 30, 205);
          const ImU32 pillBd = light ? IM_COL32(160, 170, 185, 220) : IM_COL32(90, 120, 155, 190);
          dl->AddRectFilled(p0, p1, pillBg, 4.0f);
          dl->AddRect(p0, p1, pillBd, 4.0f);
          dl->AddText(ImVec2(p0.x + pad, p0.y + pad), subTextCol, hdr);
          for (size_t ri = 0; ri < activeSlots.size(); ++ri) {
            const int s = activeSlots[ri];
            const float ry = p0.y + pad + static_cast<float>(ri + 1) * legendLineH;
            const ImU32 swCol = IM_COL32(static_cast<int>(iso.slots[s].color[0] * 255.0f),
                                         static_cast<int>(iso.slots[s].color[1] * 255.0f),
                                         static_cast<int>(iso.slots[s].color[2] * 255.0f), 255);
            dl->AddRectFilled(ImVec2(p0.x + pad, ry + 2.0f),
                              ImVec2(p0.x + pad + swatch, ry + 2.0f + swatch), swCol, 2.0f);
            dl->AddRect(ImVec2(p0.x + pad, ry + 2.0f),
                        ImVec2(p0.x + pad + swatch, ry + 2.0f + swatch), pillBd, 2.0f);
            char lbl[64];
            formatSlotLabel(s, lbl, sizeof(lbl));
            dl->AddText(ImVec2(p0.x + pad + swatch + 5.0f, ry), textCol, lbl);
          }
        }

        dl->PopClipRect();
        dl->AddRect(dMin, dMax, light ? IM_COL32(140, 150, 165, 255) : IM_COL32(75, 110, 150, 255));
        if (ps.volumeLoading) {
          drawSliceLoadingBadge(dl, dMin, dMax, "Loading volume...");
        }
        break;
      }

      case SubPPI: {
        ps.ppiCamera.goToLocation(pane.camera.lonDeg(), pane.camera.latDeg(),
                                  pane.camera.heightKm(), 0.0, 0.0);
        const int pw = std::max(1, static_cast<int>(vMax.x - vMin.x));
        const int ph = std::max(1, static_cast<int>(vMax.y - vMin.y));
        const ImVec2 pSize(static_cast<float>(pw), static_cast<float>(ph));
        const double aspect = static_cast<double>(pw) / static_cast<double>(ph);
        ps.ppiFbo.ensureSize(pw, ph);

        ImGui::SetCursorScreenPos(vMin);
        ImGui::Image(ps.ppiFbo.imguiTexId(), pSize, ImVec2(0, 1), ImVec2(1, 0));

        ImGui::SetCursorScreenPos(vMin);
        ImGui::InvisibleButton("##ppi_2d_hit", pSize);
        const bool hov = ImGui::IsItemHovered();
        if (hov && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                    ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
          wantActivatePane = true;
        }

        const bool canInt = (probe.dragOwnerPaneId == pane.id) ||
                            (sliceSupported && (ps.showSliceLine || (probe.mode == VSliceMode::StartLine && ps.showVerticalSlice)));
        const bool handled = canInt
          ? handleVSlice3DWorldInteraction(pane, ps.ppiCamera, true, vMin, pSize, aspect, hov)
          : false;
        if (!handled) {
          auto syncCamBack = [&]() {
            pane.camera.setLatLon(ps.ppiCamera.latDeg(), ps.ppiCamera.lonDeg());
            pane.camera.setHeightKm(ps.ppiCamera.heightKm());
            syncOtherCameras(pane);
          };
          if (hov && std::abs(io.MouseWheel) > 1e-5f) {
            const float wScale = (myDisplayPrefs.invertZoomWheel ? -1.0f : 1.0f) *
                                 std::clamp(myDisplayPrefs.zoomWheelSpeed, 0.25f, 3.0f);
            ps.ppiCamera.zoomWheel(io.MouseWheel * wScale);
            syncCamBack();
          }
          if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            const ImVec2 curPos = io.MousePos;
            const ImVec2 prevPos(curPos.x - io.MouseDelta.x, curPos.y - io.MouseDelta.y);
            auto toNDC = [&](const ImVec2& mp, double& nx, double& ny) {
              nx = ((mp.x - vMin.x) / std::max(pSize.x, 1.0f)) * 2.0 - 1.0;
              ny = 1.0 - ((mp.y - vMin.y) / std::max(pSize.y, 1.0f)) * 2.0;
            };
            double pnx, pny, cnx, cny;
            toNDC(prevPos, pnx, pny);
            toNDC(curPos, cnx, cny);
            ps.ppiCamera.dragPan(pnx, pny, cnx, cny, aspect);
            syncCamBack();
          } else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
            ps.ppiCamera.zoomDrag(io.MouseDelta.y);
            syncCamBack();
          }
        }

        dl->PushClipRect(vMin, vMax, true);
        if (sliceSupported && ps.showSliceLine) {
          drawVSlice3DWorldOverlay(pane, ps.ppiCamera, true, dl, vMin, pSize, aspect);
        }
        std::string ppiLbl = "PPI";
        const ProductLayer* ppiTarget = resolvePaneSliceTarget(pane);
        if (ps.pinProduct) {
          if (ppiTarget) {
            ppiLbl = "PPI - " + myData.getShortName(ppiTarget->productName) + " [Pinned]";
          } else if (!ps.pinnedProductName.empty()) {
            ppiLbl = "PPI - " + myData.getShortName(ps.pinnedProductName) + " [Missing]";
          } else {
            ppiLbl = "PPI [Pinned]";
          }
        } else if (ppiTarget) {
          ppiLbl = "PPI - " + myData.getShortName(ppiTarget->productName);
        }
        drawOutlinedText(dl, ImVec2(vMin.x + 4.0f, vMin.y + 3.0f),
                         IM_COL32(255, 255, 255, 255), ppiLbl.c_str());
        dl->PopClipRect();
        break;
      }

      case SubTable2D: {
        bool tblAct = false;
        drawPaneTable2D(pane, tableLoaded, tableHeightLayerIdx, vMin, vMax, tblAct);
        if (tblAct) wantActivatePane = true;
        break;
      }

      case SubDebug: {
        ImGui::SetCursorScreenPos(vMin);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.03f, 0.04f, 0.06f, 1.0f));
        if (ImGui::BeginChild("##vslice_debug_view", ImVec2(vMax.x - vMin.x, vMax.y - vMin.y), true)) {
          if (ImGui::IsWindowHovered() &&
              (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
               ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
            wantActivatePane = true;
          }
          const char* bindMode = ps.pinProduct ? "Pinned" : "Following Selected";
          ImGui::Text("Slice Probe: %s (%s) | Mode: %s%s",
                      dispProd.empty() ? "(None)" : dispProd.c_str(),
                      bindMode,
                      probe.mode == VSliceMode::LineFinished ? "LINE_FINISHED" : "START_LINE",
                      ps.volumeLoading ? " | Loading volume..." : "");
          if (!sliceSupported) {
            ImGui::TextDisabled("%s", ps.statusDetail.c_str());
          } else {
            ImGui::Text("VSlice: %.2f km (H=%.2f/%.2f km) | CAPPI H=%.2f km | Tex %dx%d / %dx%d",
                        probe.vsliceWidthKm(), probe.vsliceHeightKm, probe.maxHeightKm,
                        probe.cappiHeightKm,
                        ps.vsliceBuf.texW, ps.vsliceBuf.texH,
                        ps.cappiBuf.texW, ps.cappiBuf.texH);
            ImGui::Text("Volume Cache: %zu / %zu", myVolumeCache.size(), myVolumeCache.capacity());
            ImGui::Separator();
            if (ps.volume) {
              ImGui::Text("Current volume records: %zu", ps.volume->debugRecordLines.size());
              for (const auto& line : ps.volume->debugRecordLines) {
                ImGui::TextUnformatted(line.c_str());
              }
            }
          }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        break;
      }
    }
  }
}

} // namespace w2sdl
