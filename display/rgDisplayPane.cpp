#include "rgApp.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace w2sdl
{

void wg_App::drawMapLabelsOverlay(ImDrawList* dl, const std::vector<ShapefileOverlay>& shapefiles,
                                  const wg_Camera& cam, ImVec2 imgPos, ImVec2 imgSize,
                                  size_t maxLabelsPerMap)
{
  if (!dl || imgSize.x <= 1.0f || imgSize.y <= 1.0f) return;
  const float aspect = imgSize.x / imgSize.y;

  struct PlacedMapLabel
  {
    float x0, y0, x1, y1;
    float cx, cy;
    const std::string* text;
  };
  std::vector<PlacedMapLabel> placedMapLabels;
  const Mat4d vpMat = cam.viewProjMatrix(aspect);
  const Vec3d eyePos = cam.eyePos();
  const Vec3d viewFrom = (eyePos - cam.refPos()).unit();
  const bool flat = cam.isFlatProjection();

  for (const auto& ov : shapefiles) {
    if (!ov.visible || !ov.showLabels || ov.labelField.empty()) continue;
    const CachedMapLabelSet* lbls = getOrRequestMapLabels(ov.url, ov.labelField);
    if (!lbls || lbls->items.empty()) continue;

    const bool isPoint = (myRenderer.getShapefileType(ov.url) == RgMapShapeType::Point);
    const ImU32 lblCol = IM_COL32(
      static_cast<unsigned int>(std::lround(std::clamp(ov.r, 0.0f, 1.0f) * 255.0f)),
      static_cast<unsigned int>(std::lround(std::clamp(ov.g, 0.0f, 1.0f) * 255.0f)),
      static_cast<unsigned int>(std::lround(std::clamp(ov.b, 0.0f, 1.0f) * 255.0f)),
      static_cast<unsigned int>(std::lround(std::clamp(ov.opacity, 0.1f, 1.0f) * 255.0f)));

    size_t drawnForMap = 0;
    for (const auto& item : lbls->items) {
      if (drawnForMap >= maxLabelsPerMap) break;
      if (flat) {
        if (viewFrom.dot(item.unitDir) <= 0.0) continue;
      } else {
        if ((eyePos - item.ecef).dot(item.unitDir) <= 0.0) continue;
      }

      double ox = 0.0, oy = 0.0, oz = 0.0, ow = 0.0;
      vpMat.transformPoint(item.ecef.x, item.ecef.y, item.ecef.z, 1.0, ox, oy, oz, ow);
      if (ow <= 1e-6) continue;
      const double ndcX = ox / ow;
      const double ndcY = oy / ow;
      const double ndcZ = oz / ow;
      if (ndcZ < -1.0 || ndcZ > 1.0) continue;

      const float sx = imgPos.x + static_cast<float>((ndcX * 0.5 + 0.5) * imgSize.x);
      const float sy = imgPos.y + static_cast<float>((0.5 - ndcY * 0.5) * imgSize.y);
      if (sx < imgPos.x - 40.0f || sx > imgPos.x + imgSize.x + 40.0f ||
          sy < imgPos.y - 20.0f || sy > imgPos.y + imgSize.y + 20.0f) {
        continue;
      }

      const ImVec2 tSz = ImGui::CalcTextSize(item.text.c_str());
      const float px = sx - tSz.x * 0.5f;
      const float py = isPoint ? (sy - tSz.y - 5.0f) : (sy - tSz.y * 0.5f);
      const float rx0 = px - 4.0f;
      const float ry0 = py - 2.0f;
      const float rx1 = px + tSz.x + 4.0f;
      const float ry1 = py + tSz.y + 2.0f;

      bool blocked = false;
      for (const PlacedMapLabel& prev : placedMapLabels) {
        if (rx0 < prev.x1 && rx1 > prev.x0 && ry0 < prev.y1 && ry1 > prev.y0) {
          blocked = true;
          break;
        }
        if (prev.text && *prev.text == item.text) {
          const float dx = sx - prev.cx;
          const float dy = sy - prev.cy;
          if (dx * dx + dy * dy < 110.0f * 110.0f) {
            blocked = true;
            break;
          }
        }
      }
      if (blocked) continue;

      placedMapLabels.push_back({ rx0, ry0, rx1, ry1, sx, sy, &item.text });
      drawOutlinedText(dl, ImVec2(px, py), lblCol, item.text.c_str());
      ++drawnForMap;
    }
  }
}

void wg_App::drawOutlinedText(ImDrawList* dl, const ImVec2& pos, ImU32 color, const char* text)
{
  const unsigned int colA = (color >> IM_COL32_A_SHIFT) & 0xFFu;
  const ImU32 black = IM_COL32(0, 0, 0, (230u * colA) / 255u);
  dl->AddText(ImVec2(pos.x - 1, pos.y), black, text);
  dl->AddText(ImVec2(pos.x + 1, pos.y), black, text);
  dl->AddText(ImVec2(pos.x, pos.y - 1), black, text);
  dl->AddText(ImVec2(pos.x, pos.y + 1), black, text);
  dl->AddText(pos, color, text);
}

void wg_App::drawPaneColorKey(ImDrawList* dl, const ImVec2& minPt, const ImVec2& maxPt,
                              const RgColorMap& cm)
{
  const auto& allBins = cm.bins;
  if (allBins.empty()) return;

  std::vector<const RgColorBin*> bins;
  bins.reserve(allBins.size());
  for (const auto& b : allBins) {
    if (b.u < -90000.0) continue; // skip sentinel MissingData / RangeFolded bins
    bins.push_back(&b);
  }
  if (bins.empty()) {
    for (const auto& b : allBins) bins.push_back(&b);
  }

  const float w = maxPt.x - minPt.x;
  const float h = maxPt.y - minPt.y;
  if (w < 40.0f || h < 8.0f) return;

  dl->AddRectFilled(minPt, maxPt, IM_COL32(0, 0, 0, 255));

  const std::string& unitName = cm.unit;
  float unitW = unitName.empty() ? 0.0f : (ImGui::CalcTextSize(unitName.c_str()).x + 10.0f);
  float barW = std::max(w - unitW, 1.0f);
  float binW = barW / static_cast<float>(bins.size());

  float x = minPt.x;
  for (const RgColorBin* b : bins) {
    ImU32 colL = IM_COL32(b->r, b->g, b->b, 255);
    ImU32 colR = b->isLinear ? IM_COL32(b->r2, b->g2, b->b2, 255) : colL;
    dl->AddRectFilledMultiColor(ImVec2(x, minPt.y), ImVec2(x + binW + 0.5f, maxPt.y),
                                colL, colR, colR, colL);
    x += binW;
  }

  // Labels (skip overlapping labels just like wd_ColorKey.cpp)
  if (barW >= 100.0f) {
    float lx = minPt.x;
    float drawnToX = minPt.x;
    const float textY = minPt.y + (h - ImGui::GetFontSize()) * 0.5f;
    for (const RgColorBin* b : bins) {
      char autoLbl[32];
      const char* lblPtr = b->label.c_str();
      if (b->label.empty()) {
        std::snprintf(autoLbl, sizeof(autoLbl), "%g", b->l);
        lblPtr = autoLbl;
      }
      float lw = ImGui::CalcTextSize(lblPtr).x;
      if (lx >= drawnToX && (lx + lw) < (minPt.x + barW)) {
        drawOutlinedText(dl, ImVec2(lx + 3.0f, textY), IM_COL32(255, 255, 255, 255), lblPtr);
        drawnToX = lx + lw + 8.0f;
      }
      lx += binW;
    }
  }

  if (!unitName.empty()) {
    const float textY = minPt.y + (h - ImGui::GetFontSize()) * 0.5f;
    drawOutlinedText(dl, ImVec2(maxPt.x - unitW + 4.0f, textY),
                     IM_COL32(255, 255, 255, 255), unitName.c_str());
  }

  dl->AddRect(minPt, maxPt, ImGui::GetColorU32(ImGuiCol_Border));
}

float wg_App::calcPaneColorKeyVerticalWidth(const RgColorMap& cm, float stripW) const
{
  const auto& allBins = cm.bins;
  if (allBins.empty()) return stripW + 24.0f;

  std::vector<const RgColorBin*> bins;
  bins.reserve(allBins.size());
  for (const auto& b : allBins) {
    if (b.u < -90000.0) continue;
    bins.push_back(&b);
  }
  if (bins.empty()) {
    for (const auto& b : allBins) bins.push_back(&b);
  }

  float maxLblW = 0.0f;
  for (const RgColorBin* b : bins) {
    char autoLbl[32];
    const char* lblPtr = b->label.c_str();
    if (b->label.empty()) {
      std::snprintf(autoLbl, sizeof(autoLbl), "%g", b->l);
      lblPtr = autoLbl;
    }
    maxLblW = std::max(maxLblW, ImGui::CalcTextSize(lblPtr).x);
  }
  const float unitW = cm.unit.empty() ? 0.0f : ImGui::CalcTextSize(cm.unit.c_str()).x;
  return std::clamp(std::max(3.0f + stripW + maxLblW + 12.0f, unitW + 12.0f),
                    stripW + 24.0f, 160.0f);
}

void wg_App::drawPaneColorKeyVertical(ImDrawList* dl, const ImVec2& minPt, const ImVec2& maxPt,
                                      const RgColorMap& cm, float stripW)
{
  const auto& allBins = cm.bins;
  if (allBins.empty()) return;

  std::vector<const RgColorBin*> bins;
  bins.reserve(allBins.size());
  for (const auto& b : allBins) {
    if (b.u < -90000.0) continue; // skip sentinel MissingData / RangeFolded bins
    bins.push_back(&b);
  }
  if (bins.empty()) {
    for (const auto& b : allBins) bins.push_back(&b);
  }

  const float w = maxPt.x - minPt.x;
  const float h = maxPt.y - minPt.y;
  if (w < 16.0f || h < 32.0f) return;

  dl->AddRectFilled(minPt, maxPt, IM_COL32(10, 12, 16, 255));

  const float fontH = ImGui::GetFontSize();
  const std::string& unitName = cm.unit;
  const float unitH = unitName.empty() ? 0.0f : (fontH + 8.0f);
  if (!unitName.empty()) {
    const float uW = ImGui::CalcTextSize(unitName.c_str()).x;
    const float uX = minPt.x + std::max(2.0f, (w - uW) * 0.5f);
    const float uY = minPt.y + (unitH - fontH) * 0.5f;
    drawOutlinedText(dl, ImVec2(uX, uY), IM_COL32(255, 255, 255, 255), unitName.c_str());
    dl->AddLine(ImVec2(minPt.x, minPt.y + unitH), ImVec2(maxPt.x, minPt.y + unitH),
                ImGui::GetColorU32(ImGuiCol_Border));
  }

  const float barTop = minPt.y + (unitName.empty() ? 4.0f : (unitH + 4.0f));
  const float barBot = maxPt.y - 4.0f;
  const float barH = std::max(barBot - barTop, 1.0f);
  const float stripX0 = minPt.x + 3.0f;
  const float stripX1 = std::min(stripX0 + stripW, maxPt.x - 3.0f);
  const float binH = barH / static_cast<float>(bins.size());

  float yBot = barBot;
  for (const RgColorBin* b : bins) {
    const float yTop = yBot - binH;
    const ImU32 colLow = IM_COL32(b->r, b->g, b->b, 255);
    const ImU32 colHigh = b->isLinear ? IM_COL32(b->r2, b->g2, b->b2, 255) : colLow;
    dl->AddRectFilledMultiColor(ImVec2(stripX0, yTop - 0.5f), ImVec2(stripX1, yBot),
                                colHigh, colHigh, colLow, colLow);
    yBot = yTop;
  }
  dl->AddRect(ImVec2(stripX0, barTop), ImVec2(stripX1, barBot), ImGui::GetColorU32(ImGuiCol_Border));

  // Labels & tick marks to the right of the strip (bottom = low, top = high; skip overlapping)
  if ((maxPt.x - stripX1) >= 18.0f && barH >= fontH) {
    float lastDrawnTopY = barBot + fontH;
    const float labelMaxY = std::max(barTop, barBot - fontH);
    for (size_t bi = 0; bi < bins.size(); ++bi) {
      const RgColorBin* b = bins[bi];
      char autoLbl[32];
      const char* lblPtr = b->label.c_str();
      if (b->label.empty()) {
        std::snprintf(autoLbl, sizeof(autoLbl), "%g", b->l);
        lblPtr = autoLbl;
      }
      const float yMid = barBot - (static_cast<float>(bi) + 0.5f) * binH;
      const float textY = std::clamp(yMid - fontH * 0.5f, barTop, labelMaxY);
      if (textY + fontH + 2.0f <= lastDrawnTopY) {
        dl->AddLine(ImVec2(stripX1, yMid), ImVec2(std::min(stripX1 + 4.0f, maxPt.x), yMid),
                    IM_COL32(220, 225, 235, 220));
        drawOutlinedText(dl, ImVec2(stripX1 + 6.0f, textY),
                         IM_COL32(255, 255, 255, 255), lblPtr);
        lastDrawnTopY = textY;
      }
    }
  }

  dl->AddRect(minPt, maxPt, ImGui::GetColorU32(ImGuiCol_Border));
}

void wg_App::drawDockSpaceAndPanes()
{
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const float toolbarOffset = myShowToolbar ? toolbarHeightPx() : 0.0f;

  ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + toolbarOffset));
  ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, std::max(1.0f, vp->WorkSize.y - toolbarOffset)));
  ImGui::SetNextWindowViewport(vp->ID);

  ImGuiWindowFlags hostFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                               ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                               ImGuiWindowFlags_NoSavedSettings;

  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##wg_dockhost", nullptr, hostFlags);
  ImGui::PopStyleVar();

  const ImVec2 dockSize(vp->WorkSize.x, std::max(1.0f, vp->WorkSize.y - toolbarOffset));

  ImGuiID dockspaceId = ImGui::GetID("WG_DockSpace");
  if (myUiLayoutDirty && !myNeedLayout) {
    relayoutForFontChange(dockspaceId, dockSize);
    myUiLayoutDirty = false;
  }
  ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);

  if (myNeedLayout) {
    rebuildDockLayout(dockspaceId, dockSize);
    myNeedLayout = false;
  }
  ImGui::End();

  int pendingSwapIdx = -1;

  struct PaneReadoutFrame
  {
    size_t paneIdx = 0;
    ImDrawList* dl = nullptr;
    ImVec2 imgPos = ImVec2(0.0f, 0.0f);
    ImVec2 imgSize = ImVec2(0.0f, 0.0f);
    double aspect = 1.0;
    float tableW = 0.0f;
    float vpH = 0.0f;
    const LoadedProduct* tableLoaded = nullptr;
    int tableHeightLayerIdx = 0;
    bool hovered = false;
    bool dragging = false;
    ReadoutPoint3D cursorPt;
    bool hasLocalReadout = false;
    ImVec2 localScreenPt = ImVec2(0.0f, 0.0f);
    ImVec2 localClipMin = ImVec2(0.0f, 0.0f);
    ImVec2 localClipMax = ImVec2(0.0f, 0.0f);
    std::string localPrefix;
    ReadoutPoint3D localPt;
    ProductReadoutSample localSample;
    float statusTextBottomInset = 0.0f;
  };
  std::vector<PaneReadoutFrame> readoutFrames;
  readoutFrames.reserve(myPanes.size());

  struct TitleBarOverlayInfo
  {
    size_t paneIdx = 0;
    ImGuiDockNode* node = nullptr;
    ImGuiWindow* win = nullptr;
    ImRect titleRect;
    ImRect barRect;
  };
  std::vector<TitleBarOverlayInfo> titleBarOverlays;
  titleBarOverlays.reserve(myPanes.size());

  for (size_t i = 0; i < myPanes.size(); ++i) {
    auto& pane = myPanes[i];
    if (!pane.open) continue;
    bool* pOpen = (myPanes.size() > 1) ? &pane.open : nullptr;

    const bool isActive = (static_cast<int>(i) == myActivePaneIdx);
    std::string winTitle = paneWindowTitle(pane);

    ImGuiWindow* existingWin = ImGui::FindWindowByName(winTitle.c_str());
    ImGui::SetNextWindowSize(ImVec2(640.0f, 480.0f), ImGuiCond_FirstUseEver);
    if (myFocusPaneId == pane.id && existingWin != nullptr) {
      ImGui::SetNextWindowFocus();
      myFocusPaneId = -1;
    }

    const bool multiTabbed = (existingWin && existingWin->DockNode && existingWin->DockNode->Windows.Size > 1);
    ImGuiWindowClass winClass;
    winClass.DockingAlwaysTabBar = true;
    winClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoWindowMenuButton | ImGuiDockNodeFlags_NoCloseButton;
    if (!pane.showTitleBar && !multiTabbed) {
      winClass.DockNodeFlagsOverrideSet |= ImGuiDockNodeFlags_NoTabBar;
    }
    ImGui::SetNextWindowClass(&winClass);

    const bool showActiveBorder = isActive && myDisplayPrefs.showActivePaneBorder;
    const ImU32 activeBorderCol = IM_COL32(myDisplayPrefs.activeBorderR,
                                           myDisplayPrefs.activeBorderG,
                                           myDisplayPrefs.activeBorderB, 255);
    const float activeBorderW = std::clamp(myDisplayPrefs.activePaneBorderWidth, 1.0f, 4.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border,
                          showActiveBorder ? activeBorderCol : ImGui::GetColorU32(ImGuiCol_Border));
    if (isActive) {
      ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected,
                            ImGui::GetStyleColorVec4(ImGuiCol_TabSelected));
      ImGui::PushStyleColor(ImGuiCol_TabDimmedSelectedOverline,
                            ImGui::GetStyleColorVec4(ImGuiCol_TabSelectedOverline));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, showActiveBorder ? activeBorderW : 1.0f);

    if (ImGui::Begin(winTitle.c_str(), pOpen,
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                     ImGuiWindowFlags_NoCollapse)) {
      if (!myNeedLayout && myPanes.size() > 1 &&
          (myLayoutMode == LayoutMode::RightC || myLayoutMode == LayoutMode::Right) && i == 1) {
        const int curW = static_cast<int>(std::round(ImGui::GetWindowWidth()));
        if (curW >= 140) {
          myThumbWidthPx = std::clamp(curW, 140, 600);
        }
      }

      const bool winFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
      const bool rightMouseActive = (myRClickPressPaneId != -1) ||
                                    ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
                                    ImGui::IsMouseReleased(ImGuiMouseButton_Right);
      if (!ImGui::IsWindowAppearing() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
            (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
             ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
          myActivePaneIdx = static_cast<int>(i);
          myLastFocusedPaneId = pane.id;
        } else if (winFocused && pane.id != myLastFocusedPaneId && !rightMouseActive) {
          myActivePaneIdx = static_cast<int>(i);
          myLastFocusedPaneId = pane.id;
        } else if (winFocused && rightMouseActive) {
          myLastFocusedPaneId = pane.id;
        }
      }

      if (ImGuiWindow* curWin = ImGui::GetCurrentWindow()) {
        ImGuiDockNode* dockNode = curWin->DockNode;
        if (dockNode && dockNode->VisibleWindow == curWin && dockNode->TabBar &&
            dockNode->HostWindow && !dockNode->IsNoTabBar() && !dockNode->IsHiddenTabBar()) {
          const ImRect barRect = dockNode->TabBar->BarRect;
          const ImRect titleRect(dockNode->Pos.x, dockNode->Pos.y,
                                 dockNode->Pos.x + dockNode->Size.x, barRect.Max.y);
          titleBarOverlays.push_back({ i, dockNode, curWin, titleRect, barRect });
        }
      }

      const ImVec2 winAvail = ImGui::GetContentRegionAvail();
      const ImVec2 winPos = ImGui::GetCursorScreenPos();
      pane.lastContentMin = winPos;
      pane.lastContentMax = ImVec2(winPos.x + winAvail.x, winPos.y + winAvail.y);
      ImDrawList* dl = ImGui::GetWindowDrawList();

      // Determine selected loaded product for colorkey & bottom-right info
      const LoadedProduct* selLoaded = nullptr;
      const ProductLayer* selLayer = nullptr;
      if (pane.selectedProductIdx >= 0 && pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
        selLayer = &pane.products[pane.selectedProductIdx];
        if (selLayer->hasRecord) {
          selLoaded = myData.requestProduct(selLayer->sourceName, selLayer->currentRecord);
        }
      }

      float topOffset = 0.0f;
      std::vector<const RgColorMap*> keyMaps;
      float keyH = 0.0f;
      float bottomKeyH = 0.0f;
      float leftKeyW = 0.0f;
      float rightKeyW = 0.0f;
      float vertStripW = 0.0f;
      std::vector<float> vertKeyWidths;

      if (pane.showColorKey) {
        ImGui::PushFont(nullptr, static_cast<float>(std::clamp(myDisplayPrefs.fontSize, 10, 24)));
        std::vector<size_t> keyIndices;
        for (size_t pi = 0; pi < pane.products.size(); ++pi) {
          if (shouldProductShow(pane, pi)) keyIndices.push_back(pi);
        }
        std::sort(keyIndices.begin(), keyIndices.end(), [&](size_t a, size_t b) {
          return pane.products[a].selectSeq > pane.products[b].selectSeq;
        });
        std::vector<std::string> drawnMapKeys;
        keyH = std::max(static_cast<float>(std::clamp(myDisplayPrefs.colorKeyHeight, 18, 40)),
                        ImGui::GetFontSize() + 8.0f);
        for (size_t pi : keyIndices) {
          const auto& pl = pane.products[pi];
          const RgColorMap* cmPtr = nullptr;
          std::string keyId;
          const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
          if (lp && lp->data.kind == RgProductData::Kind::DataTable) continue;
          if (lp && lp->colorMap) {
            cmPtr = lp->colorMap.get();
            keyId = !lp->colorMapName.empty() ? lp->colorMapName : lp->units;
          }
          if (!cmPtr) continue;
          if (!keyId.empty() &&
              std::find(drawnMapKeys.begin(), drawnMapKeys.end(), keyId) != drawnMapKeys.end()) {
            continue;
          }
          if (!keyId.empty()) drawnMapKeys.push_back(keyId);
          keyMaps.push_back(cmPtr);
        }
        if ((pane.slice.needsVolume() || pane.iso.enabled) &&
            pane.slice.supportStatus == SliceSupportStatus::Supported &&
            pane.slice.volume && pane.slice.volume->colorMap) {
          const auto& vol = *pane.slice.volume;
          const std::string keyId = !vol.colorMapName.empty() ? vol.colorMapName : vol.units;
          if (keyId.empty() ||
              std::find(drawnMapKeys.begin(), drawnMapKeys.end(), keyId) == drawnMapKeys.end()) {
            if (!keyId.empty()) drawnMapKeys.push_back(keyId);
            keyMaps.push_back(vol.colorMap.get());
          }
        }
        if ((pane.show2DTable || pane.slice.showPpiView) && pane.slice.pinProduct) {
          if (const ProductLayer* pinnedLayer = resolvePaneSliceTarget(pane);
              pinnedLayer && pinnedLayer->hasRecord) {
            if (const LoadedProduct* pinnedLp =
                  myData.requestProduct(pinnedLayer->sourceName, pinnedLayer->currentRecord);
                pinnedLp && pinnedLp->colorMap) {
              const std::string keyId = !pinnedLp->colorMapName.empty()
                ? pinnedLp->colorMapName
                : pinnedLp->units;
              if (keyId.empty() ||
                  std::find(drawnMapKeys.begin(), drawnMapKeys.end(), keyId) == drawnMapKeys.end()) {
                if (!keyId.empty()) drawnMapKeys.push_back(keyId);
                keyMaps.push_back(pinnedLp->colorMap.get());
              }
            }
          }
        }
        const int ckPos = std::clamp(myDisplayPrefs.colorKeyPosition, 0, 3);
        if (ckPos == 0) {
          for (const RgColorMap* cmPtr : keyMaps) {
            ImVec2 kMin(winPos.x, winPos.y + topOffset);
            ImVec2 kMax(winPos.x + winAvail.x, winPos.y + topOffset + keyH);
            drawPaneColorKey(dl, kMin, kMax, *cmPtr);
            topOffset += keyH;
          }
        } else if (ckPos == 1) {
          bottomKeyH = static_cast<float>(keyMaps.size()) * keyH;
        } else {
          vertStripW = static_cast<float>(std::clamp(myDisplayPrefs.colorKeyHeight, 18, 40));
          const float maxTotalVertW = std::max(40.0f, winAvail.x * 0.45f);
          float accW = 0.0f;
          for (const RgColorMap* cmPtr : keyMaps) {
            const float kw = std::min(calcPaneColorKeyVerticalWidth(*cmPtr, vertStripW), maxTotalVertW);
            if (!vertKeyWidths.empty() && (accW + kw) > maxTotalVertW) break;
            vertKeyWidths.push_back(kw);
            accW += kw;
          }
          if (ckPos == 2) {
            leftKeyW = accW;
          } else {
            rightKeyW = accW;
          }
        }
        ImGui::PopFont();
      }

      const float loopBarH = pane.showLoopBar ? std::max(28.0f, ImGui::GetFrameHeight() + 8.0f) : 0.0f;
      const float vpLeftX = winPos.x + leftKeyW;
      const float vpW = std::max(winAvail.x - leftKeyW - rightKeyW, 1.0f);
      const float vpH = std::max(winAvail.y - topOffset - bottomKeyH - loopBarH, 1.0f);

      const ProductLayer* tableLayer = nullptr;
      const LoadedProduct* tableLoaded = findPaneTableProduct(pane, &tableLayer);
      const int tableHeightLayerIdx = tableLayer ? tableLayer->heightLayerIdx : 0;

      const ProductLayer* thLayer = nullptr;
      const LoadedProduct* thLoaded = findPaneTimeHeightProduct(pane, &thLayer);
      const bool showThChart = (thLoaded != nullptr && thLayer != nullptr && pane.timeHeight.showChart);

      const ProductLayer* dtLayer = nullptr;
      const LoadedProduct* dtLoaded = findPaneDataTableProduct(pane, &dtLayer);
      const bool showDtView = (dtLoaded != nullptr && dtLayer != nullptr && pane.dataTable.showTable);

      const bool thFullPane = (showThChart && pane.timeHeight.fullPaneMode) ||
                              (showDtView && pane.dataTable.fullPaneMode) ||
                              (pane.iso.enabled && pane.iso.showChartPanel && pane.iso.fullPaneMode);

      const int leftViewCount = (showThChart ? 1 : 0) +
                                (showDtView ? 1 : 0) +
                                (pane.show2DTable ? 1 : 0) +
                                (pane.slice.showVerticalSlice ? 1 : 0) +
                                (pane.slice.showCappiView ? 1 : 0) +
                                ((pane.iso.enabled && pane.iso.showChartPanel) ? 1 : 0) +
                                (pane.slice.showPpiView ? 1 : 0) +
                                (pane.slice.showVolumeDebug ? 1 : 0);
      const bool hasLeftCol = (leftViewCount > 0);
      float leftColW = 0.0f;
      float sepW = 0.0f;
      if (thFullPane) {
        leftColW = vpW;
        sepW = 0.0f;
      } else if (hasLeftCol && vpW >= 260.0f) {
        sepW = 3.0f;
        leftColW = std::floor(std::clamp(vpW * pane.tableSplitFrac, 130.0f, vpW - 130.0f - sepW));
      }
      const float tableW = (pane.show2DTable && !thFullPane && leftColW > 0.0f) ? leftColW : 0.0f;
      const float tableH = (leftViewCount > 0) ? std::max(24.0f, vpH / static_cast<float>(leftViewCount)) : vpH;
      if (!pane.show2DTable) {
        pane.table2D.hasVisibleRange = false;
        pane.table2D.initializedView = false;
        pane.table2D.dragging = false;
        pane.table2D.hasSyncedTarget = false;
        pane.table2D.lastViewRect = SliceRect2f{};
        pane.table2D.lastTableRect = SliceRect2f{};
      }

      const ImVec2 tblMin(vpLeftX, winPos.y + topOffset);
      const ImVec2 tblMax(vpLeftX + leftColW, winPos.y + topOffset + vpH);

      const int glW = thFullPane ? 0 : std::max(static_cast<int>(vpW - leftColW - sepW), 1);
      const int glH = thFullPane ? 0 : std::max(static_cast<int>(vpH), 1);
      if (!thFullPane) {
        pane.fbo.ensureSize(glW, glH);
      }

      ImVec2 imgPos(vpLeftX + leftColW + sepW, winPos.y + topOffset);
      ImVec2 imgSize(static_cast<float>(glW), static_cast<float>(glH));
      bool hovered = false;
      ImGuiIO& io = ImGui::GetIO();
      const double aspect = (!thFullPane && glH > 0)
        ? (static_cast<double>(glW) / static_cast<double>(glH))
        : 1.0;
      auto toNDC = [&](const ImVec2& mp, double& nx, double& ny) {
        nx = ((mp.x - imgPos.x) / std::max(imgSize.x, 1.0f)) * 2.0 - 1.0;
        ny = 1.0 - ((mp.y - imgPos.y) / std::max(imgSize.y, 1.0f)) * 2.0;
      };
      if (!thFullPane) {
        ImGui::SetCursorScreenPos(imgPos);
        ImGui::Image(pane.fbo.imguiTexId(), imgSize, ImVec2(0, 1), ImVec2(1, 0));

        // Border highlight around viewport
        if (showActiveBorder) {
          dl->AddRect(imgPos, ImVec2(imgPos.x + imgSize.x, imgPos.y + imgSize.y),
                      activeBorderCol, 0.0f, 0, activeBorderW);
        }

        hovered = ImGui::IsItemHovered();
      }

      // Mouse interaction inside 3D viewport (processed before drawPaneTable2D so live tracking updates same frame)
      const SliceProbe& probe = sliceProbeForPane(pane);
      const bool sliceSupported = (pane.slice.supportStatus == SliceSupportStatus::Supported);
      const bool canInteractSlice =
        !thFullPane &&
        ((probe.dragOwnerPaneId == pane.id) ||
         (sliceSupported && (pane.slice.showSliceLine ||
                             (probe.mode == VSliceMode::StartLine && pane.slice.showVerticalSlice))));

      bool vsliceHandledDrag = false;
      if (canInteractSlice) {
        vsliceHandledDrag = handleVSlice3DWorldInteraction(
          pane, pane.camera, pane.flatProjection, imgPos, imgSize, aspect, hovered);
      }

      bool isoHandledDrag = false;
      if (!thFullPane && !vsliceHandledDrag &&
          (pane.iso.dragging || (sliceSupported && pane.iso.enabled && pane.iso.showBox))) {
        isoHandledDrag = handleIsoBox3DWorldInteraction(
          pane, pane.camera, pane.flatProjection, imgPos, imgSize, aspect, hovered);
      }

      bool anyCameraDrag = vsliceHandledDrag || isoHandledDrag;
      ReadoutPoint3D cursorPt;
      if (hovered) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
            ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
          myActivePaneIdx = static_cast<int>(i);
        }

        if (std::abs(io.MouseWheel) > 1e-5f) {
          const float wScale = (myDisplayPrefs.invertZoomWheel ? -1.0f : 1.0f) *
                               std::clamp(myDisplayPrefs.zoomWheelSpeed, 0.25f, 3.0f);
          pane.camera.zoomWheel(io.MouseWheel * wScale);
          syncOtherCameras(pane);
          notifyPaneCompassMoving(pane, false, 0.35f);
        }

        bool cameraDragging = false;
        if (!vsliceHandledDrag && !isoHandledDrag && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
          anyCameraDrag = true;
          cameraDragging = true;
          ImVec2 delta = io.MouseDelta;
          if (std::abs(delta.x) > 0.0f || std::abs(delta.y) > 0.0f) {
            if (io.KeyShift) {
              pane.camera.dragOrbit(delta.x, delta.y);
              checkAutoExitFlatOnTilt(pane);
            } else {
              ImVec2 curPos = io.MousePos;
              ImVec2 prevPos(curPos.x - delta.x, curPos.y - delta.y);
              double pnx, pny, cnx, cny;
              toNDC(prevPos, pnx, pny);
              toNDC(curPos, cnx, cny);
              pane.camera.dragPan(pnx, pny, cnx, cny, aspect);
            }
            syncOtherCameras(pane);
          }
        } else if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.0f)) {
          anyCameraDrag = true;
          cameraDragging = true;
          if (myRClickPressPaneId == pane.id) {
            myRClickDragged = true;
          }
          ImVec2 delta = io.MouseDelta;
          if (std::abs(delta.x) > 0.0f || std::abs(delta.y) > 0.0f) {
            pane.camera.dragOrbit(delta.x, delta.y);
            checkAutoExitFlatOnTilt(pane);
            syncOtherCameras(pane);
          }
        } else if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
          anyCameraDrag = true;
          cameraDragging = true;
          ImVec2 delta = io.MouseDelta;
          if (std::abs(delta.y) > 0.0f) {
            pane.camera.zoomDrag(delta.y);
            syncOtherCameras(pane);
          }
        }
        if (cameraDragging) {
          notifyPaneCompassMoving(pane, true);
        }

        // Hover readout & live 2D table tracking
        double nx = 0.0, ny = 0.0;
        toNDC(io.MousePos, nx, ny);
        size_t hitRow = 0, hitCol = 0;
        double hitLat = 0.0, hitLon = 0.0;
        if (!anyCameraDrag && tableLoaded && tableLoaded->data.isValid()) {
          const int hs = std::clamp(myDisplayPrefs.heightScale, 1, 20);
          const bool pickedCell = pickProductCell(pane.camera, nx, ny, aspect, *tableLoaded,
                                                  pane.flatProjection, hitRow, hitCol, hitLat, hitLon,
                                                  tableHeightLayerIdx, hs);
          if (pickedCell && pane.show2DTable &&
              pane.table2D.trackMode == TableTrackMode::Mouse && tableW > 0.0f) {
            size_t tRows = 0, tCols = 0;
            productGridDimensions(tableLoaded->data, tRows, tCols);
            if (tRows > 0 && tCols > 0) {
              const Table2DMetrics tm = computeTable2DMetrics(pane.table2D.fontScale);
              const float tbH = table2DToolbarHeight();
              const float bodyH = std::max(1.0f, tableH - tbH);
              const float lw = std::min(tm.leftHeaderW, tableW * 0.45f);
              const float th = std::min(tm.topHeaderH, bodyH * 0.45f);
              const double dw = std::max(1.0, static_cast<double>(tableW - lw));
              const double dh = std::max(1.0, static_cast<double>(bodyH - th));
              pane.table2D.trackedRow = std::min(hitRow, tRows - 1);
              pane.table2D.trackedCol = std::min(hitCol, tCols - 1);
              pane.table2D.trackedRowF = static_cast<double>(pane.table2D.trackedRow) + 0.5;
              pane.table2D.trackedColF = static_cast<double>(pane.table2D.trackedCol) + 0.5;
              pane.table2D.hasTrackedCell = true;
              pane.table2D.initializedView = true;
              centerTableOnFracCell(pane.table2D, pane.table2D.trackedRowF, pane.table2D.trackedColF,
                                    tRows, tCols, tm, dw, dh);
            }
          }
        }

        if (!anyCameraDrag) {
          const int hs = std::clamp(myDisplayPrefs.heightScale, 1, 20);
          bool hitVSlicePlane = false;
          if (sliceSupported && pane.slice.showWorldVSlice && !pane.flatProjection &&
              probe.mode == VSliceMode::LineFinished) {
            Vec3d rOrg, rDir, vEcef;
            double vLat = 0.0, vLon = 0.0, vHt = 0.0;
            if (pane.camera.screenRay(nx, ny, aspect, rOrg, rDir) &&
                probe.intersectRayWithVSlicePlane(rOrg, rDir, vLat, vLon, vHt, vEcef, hs)) {
              cursorPt.valid = true;
              cursorPt.latDeg = vLat;
              cursorPt.lonDeg = vLon;
              cursorPt.heightKm = vHt;
              cursorPt.ecef = vEcef;
              hitVSlicePlane = true;
            }
          }
          if (!hitVSlicePlane) {
            const LoadedProduct* selShowingLoaded =
              (pane.selectedProductIdx >= 0 &&
               shouldProductShow(pane, static_cast<size_t>(pane.selectedProductIdx)))
                ? selLoaded
                : nullptr;
            const int cursorLayerIdx = selShowingLoaded
              ? (selLayer ? selLayer->heightLayerIdx : 0)
              : tableHeightLayerIdx;
            computePaneCursor3D(pane.camera, nx, ny, aspect,
                                selShowingLoaded ? selShowingLoaded : tableLoaded,
                                pane.flatProjection, cursorPt, cursorLayerIdx, hs);
          }
        }
      }

      dl->PushClipRect(imgPos, ImVec2(imgPos.x + imgSize.x, imgPos.y + imgSize.y), true);

      // Draw TimeHeightGrid profile station anchor markers on the 3D/2D map
      if (!thFullPane && glW > 0 && glH > 0) {
        drawDataTableMapOverlay(pane, dl, imgPos, imgSize, aspect, hovered, anyCameraDrag);
        for (size_t pi = 0; pi < pane.products.size(); ++pi) {
          if (!shouldProductShow(pane, pi)) continue;
          const auto& pl = pane.products[pi];
          const LoadedProduct* lp = myData.getCachedProduct(pl.sourceName, pl.currentRecord);
          if (!lp || lp->data.kind != RgProductData::Kind::TimeHeightGrid ||
              !lp->data.timeHeight || !lp->data.timeHeight->valid()) {
            continue;
          }
          const auto& loc = lp->data.timeHeight->location;
          const Vec3d anchorEcef = latLonHeightToECEF(loc.latDeg, loc.lonDeg,
                                                      pane.flatProjection ? 0.25 : loc.heightKm);
          ImVec2 aPt;
          if (projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, anchorEcef, aPt)) {
            const bool isSel = (static_cast<int>(pi) == pane.selectedProductIdx);
            const ImU32 pinCol = isSel ? IM_COL32(64, 240, 255, 255) : IM_COL32(255, 200, 70, 240);
            const ImU32 bgCol = IM_COL32(0, 0, 0, 220);
            const float r = isSel ? 7.5f : 6.0f;
            const ImVec2 d0(aPt.x, aPt.y - r), d1(aPt.x + r, aPt.y),
                         d2(aPt.x, aPt.y + r), d3(aPt.x - r, aPt.y);
            dl->AddQuadFilled(d0, d1, d2, d3, bgCol);
            dl->AddQuad(d0, d1, d2, d3, pinCol, 2.0f);
            dl->AddCircleFilled(aPt, 2.2f, pinCol, 12);
            char pinLbl[96];
            std::snprintf(pinLbl, sizeof(pinLbl), "%s (%.2f, %.2f)",
                          myData.getShortName(pl.productName).c_str(), loc.latDeg, loc.lonDeg);
            const ImVec2 lblSz = ImGui::CalcTextSize(pinLbl);
            float lx = aPt.x + r + 5.0f;
            if (lx + lblSz.x > imgPos.x + imgSize.x - 4.0f) {
              lx = aPt.x - r - 5.0f - lblSz.x;
            }
            lx = std::clamp(lx, imgPos.x + 4.0f,
                            std::max(imgPos.x + 4.0f, imgPos.x + imgSize.x - lblSz.x - 4.0f));
            drawOutlinedText(dl, ImVec2(lx, aPt.y - lblSz.y * 0.5f), pinCol, pinLbl);
          }
        }
      }

      // Draw VSlice 3D World arrow & handle controls (hidden if product does not support slicing)
      if (!thFullPane && sliceSupported && pane.slice.showSliceLine) {
        drawVSlice3DWorldOverlay(pane, pane.camera, pane.flatProjection, dl, imgPos, imgSize, aspect);
      }

      // Draw Isosurface bounding box drag handles
      if (!thFullPane && sliceSupported && pane.iso.enabled && pane.iso.showBox) {
        drawIsoBox3DWorldOverlay(pane, pane.camera, pane.flatProjection, dl, imgPos, imgSize, aspect);
      }

      // Bottom-right product caption matching bin/wg + Display Status Text preferences
      ImGui::PushFont(nullptr, static_cast<float>(std::clamp(myDisplayPrefs.fontSize, 10, 24)));
      if (pane.showLegend && myLegendPrefs.showLabels) {
        if (const LoadedProduct* legendLp = resolvePaneLegendProduct(pane)) {
          const RgRadialData& rs = *legendLp->data.radial;
          const int texH = static_cast<int>(std::min<size_t>(rs.numGates, 4096));
          const double er = earthRadiusKm();
          const RgLLH& radLoc = rs.radarLocation;
          const Vec3d center = latLonHeightToECEF(
            radLoc.latDeg, radLoc.lonDeg, radLoc.heightKm);
          const Vec3d uz = center.unit();
          const Vec3d ux = Vec3d(0.0, 0.0, 1.0).cross(uz).unit();
          const Vec3d uy = uz.cross(ux);

          const double minR = rs.distToFirstGateM * 0.001;
          const double maxR = minR + static_cast<double>(texH) * rs.gateWidthKm;
          const double elev = degToRad(rs.elevationDeg);
          const double cosE = std::cos(elev);
          const double sinE = std::sin(elev);

          const double clampedGap = std::clamp<double>(myLegendPrefs.gridGapKm, 2.0, 1000.0);
          const int maxInterior = std::min(200, static_cast<int>(std::floor((maxR - 1e-3) / clampedGap)));
          std::vector<double> ringRadiiKm;
          ringRadiiKm.reserve(static_cast<size_t>(maxInterior) + 1);
          for (int ring = 1; ring <= maxInterior; ++ring) {
            ringRadiiKm.push_back(static_cast<double>(ring) * clampedGap);
          }
          if (ringRadiiKm.empty() || (maxR - ringRadiiKm.back()) > 1e-2) {
            ringRadiiKm.push_back(maxR);
          }

          const ImU32 labelCol = IM_COL32(
            myLegendPrefs.colorR, myLegendPrefs.colorG, myLegendPrefs.colorB,
            myLegendPrefs.colorA);

          std::vector<ImVec4> placedRects;
          static constexpr double kCardinalAzDeg[4] = { 0.0, 90.0, 180.0, 270.0 };
          for (double rngKm : ringRadiiKm) {
            char lbl[32];
            const double val = myReadoutPrefs.englishUnits ? (rngKm / 1.852) : rngKm;
            const char* unit = myReadoutPrefs.englishUnits ? "nmi" : "km";
            if (std::abs(val - std::round(val)) < 0.05) {
              std::snprintf(lbl, sizeof(lbl), "%d %s", static_cast<int>(std::lround(val)), unit);
            } else {
              std::snprintf(lbl, sizeof(lbl), "%.1f %s", val, unit);
            }
            const ImVec2 lblSz = ImGui::CalcTextSize(lbl);

            for (double azDeg : kCardinalAzDeg) {
              const double azRad = degToRad(azDeg);
              const Vec3d dirH = uy * std::cos(azRad) + ux * std::sin(azRad);
              const Vec3d surfDir = dirH * cosE + uz * sinE;
              Vec3d p = center + surfDir * rngKm;
              if (pane.flatProjection || p.norm() < er + 0.45) {
                p = p.unit() * (er + 0.45);
              } else {
                p = p + p.unit() * 0.2;
              }

              ImVec2 sPt;
              if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, p, sPt)) {
                continue;
              }
              if (sPt.x < imgPos.x - 80.0f || sPt.x > imgPos.x + imgSize.x + 80.0f ||
                  sPt.y < imgPos.y - 80.0f || sPt.y > imgPos.y + imgSize.y + 80.0f) {
                continue;
              }

              const ImVec2 textPos(sPt.x + 3.0f, sPt.y - lblSz.y * 0.5f);
              const ImVec4 rc(textPos.x - 2.0f, textPos.y - 2.0f,
                              textPos.x + lblSz.x + 2.0f, textPos.y + lblSz.y + 2.0f);
              bool overlaps = false;
              for (const ImVec4& prev : placedRects) {
                if (rc.x < prev.z && rc.z > prev.x && rc.y < prev.w && rc.w > prev.y) {
                  overlaps = true;
                  break;
                }
              }
              if (overlaps) continue;
              placedRects.push_back(rc);
              drawOutlinedText(dl, textPos, labelCol, lbl);
            }
          }
        }
      }
      if (pane.showLatLonGrid && myLatLonGridPrefs.showLabels) {
        int llgLayerIdx = 0;
        if (const LoadedProduct* llgLp = resolvePaneLatLonGridProduct(pane, &llgLayerIdx)) {
          const RgGridData& llg = *llgLp->data.activeGrid(llgLayerIdx);
          std::vector<double> latLines;
          std::vector<double> lonLines;
          computeLatLonGridLines(llg, myLatLonGridPrefs.spacingMode,
                                 myLatLonGridPrefs.divisions, myLatLonGridPrefs.stepDeg,
                                 latLines, lonLines);
          if (latLines.size() >= 2 && lonLines.size() >= 2) {
            const double minLat = latLines.front();
            const double maxLat = latLines.back();
            const double minLon = lonLines.front();
            const double maxLon = lonLines.back();
            const double hs = static_cast<double>(std::clamp(myDisplayPrefs.heightScale, 1, 20));
            const double htKm = pane.flatProjection ? 0.45 : (std::max(0.25, llg.origin.heightKm * hs) + 0.15);

            const double latStepApprox = (latLines.size() >= 2)
              ? std::abs(latLines[1] - latLines[0])
              : 1.0;
            const double lonStepApprox = (lonLines.size() >= 2)
              ? std::abs(lonLines[1] - lonLines[0])
              : 1.0;
            const int latDec = (latStepApprox < 0.1 - 1e-4) ? 2 : ((latStepApprox < 1.0 - 1e-4) ? 1 : 1);
            const int lonDec = (lonStepApprox < 0.1 - 1e-4) ? 2 : ((lonStepApprox < 1.0 - 1e-4) ? 1 : 1);

            auto fmtCoord = [](double deg, bool isLat, int maxDec, char* buf, size_t bufSz) {
              double v = deg;
              if (!isLat) {
                while (v > 180.0) v -= 360.0;
                while (v < -180.0) v += 360.0;
              }
              const char hemi = isLat ? ((v >= 0.0) ? 'N' : 'S') : ((v >= 0.0) ? 'E' : 'W');
              const double mag = std::abs(v);
              if (std::abs(mag - std::round(mag)) < 0.005) {
                std::snprintf(buf, bufSz, "%d%c", static_cast<int>(std::lround(mag)), hemi);
              } else if (maxDec >= 2 && std::abs(mag * 10.0 - std::round(mag * 10.0)) >= 0.05) {
                std::snprintf(buf, bufSz, "%.2f%c", mag, hemi);
              } else {
                std::snprintf(buf, bufSz, "%.1f%c", mag, hemi);
              }
            };

            const ImU32 labelCol = IM_COL32(
              myLatLonGridPrefs.colorR, myLatLonGridPrefs.colorG, myLatLonGridPrefs.colorB,
              myLatLonGridPrefs.colorA);

            std::vector<ImVec4> placedRects;
            auto tryDrawEdgeLabel = [&](double lat, double lon, const char* lbl, float dx, float dy) {
              const Vec3d p = latLonHeightToECEF(lat, lon, htKm);
              ImVec2 sPt;
              if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, p, sPt)) return;
              if (sPt.x < imgPos.x - 80.0f || sPt.x > imgPos.x + imgSize.x + 80.0f ||
                  sPt.y < imgPos.y - 80.0f || sPt.y > imgPos.y + imgSize.y + 80.0f) {
                return;
              }
              const ImVec2 lblSz = ImGui::CalcTextSize(lbl);
              const ImVec2 textPos(sPt.x + dx * lblSz.x + ((dx < -0.5f) ? -4.0f : (dx > -0.1f ? 4.0f : 0.0f)),
                                   sPt.y + dy * lblSz.y + ((dy < -0.5f) ? -3.0f : (dy > -0.1f ? 3.0f : 0.0f)));
              const ImVec4 rc(textPos.x - 2.0f, textPos.y - 2.0f,
                              textPos.x + lblSz.x + 2.0f, textPos.y + lblSz.y + 2.0f);
              for (const ImVec4& prev : placedRects) {
                if (rc.x < prev.z && rc.z > prev.x && rc.y < prev.w && rc.w > prev.y) {
                  return;
                }
              }
              placedRects.push_back(rc);
              drawOutlinedText(dl, textPos, labelCol, lbl);
            };

            for (double lat : latLines) {
              char lbl[32];
              fmtCoord(lat, true, latDec, lbl, sizeof(lbl));
              tryDrawEdgeLabel(lat, minLon, lbl, -1.0f, -0.5f);
              tryDrawEdgeLabel(lat, maxLon, lbl, 0.0f, -0.5f);
            }
            for (double lon : lonLines) {
              char lbl[32];
              fmtCoord(lon, false, lonDec, lbl, sizeof(lbl));
              tryDrawEdgeLabel(minLat, lon, lbl, -0.5f, 0.0f);
              tryDrawEdgeLabel(maxLat, lon, lbl, -0.5f, -1.0f);
            }
          }
        }
      }
      // Shapefile DBF text overlays (decluttered in screen space, top-to-bottom priority)
      std::vector<ShapefileOverlay> labelShps;
      labelShps.reserve(pane.overlays.size());
      for (const auto& ov : pane.overlays) {
        if (ov.kind == MapLayerKind::Shapefile &&
            ov.shapefile.visible && ov.shapefile.showLabels &&
            !ov.shapefile.labelField.empty()) {
          labelShps.push_back(ov.shapefile);
        }
      }
      drawMapLabelsOverlay(dl, labelShps, pane.camera, imgPos, imgSize, 250);
      float statusTextReservedH = 0.0f;
      if (pane.showStatusText) {
        const bool isSnapshotFrame = myPendingSnapshot.active && myPendingSnapshot.paneId == pane.id;
        const std::string& rawPat = (isSnapshotFrame && myStatusTextPrefs.overrideSnapshot &&
                                     !myStatusTextPrefs.snapshotPattern.empty())
                                      ? myStatusTextPrefs.snapshotPattern
                                      : (myStatusTextPrefs.windowPattern.empty()
                                           ? std::string("%s %t %p %e %dt")
                                           : myStatusTextPrefs.windowPattern);
        std::vector<std::string> captionLines;
        if (myStatusTextPrefs.type == 2) {
          std::vector<size_t> visIdx;
          for (size_t pi = 0; pi < pane.products.size(); ++pi) {
            if (shouldProductShow(pane, pi) && pane.products[pi].hasRecord) {
              visIdx.push_back(pi);
            }
          }
          std::sort(visIdx.begin(), visIdx.end(), [&](size_t a, size_t b) {
            return pane.products[a].selectSeq < pane.products[b].selectSeq;
          });
          for (size_t pi : visIdx) {
            const auto& pl = pane.products[pi];
            const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
            std::string line = formatStatusPattern(rawPat, pane, &pl, lp);
            if (!lp && myData.isProductLoading(pl.sourceName, pl.currentRecord)) {
              line = line.empty() ? "Loading..." : (line + " [Loading...]");
            }
            if (!line.empty()) captionLines.push_back(std::move(line));
          }
        } else if (selLayer && selLayer->hasRecord) {
          std::string line = formatStatusPattern(rawPat, pane, selLayer, selLoaded);
          if (!selLoaded && myData.isProductLoading(selLayer->sourceName, selLayer->currentRecord)) {
            line = line.empty() ? "Loading..." : (line + " [Loading...]");
          }
          if (!line.empty()) captionLines.push_back(std::move(line));
        }

        if (!captionLines.empty()) {
          constexpr float kStPadX = 4.0f;
          constexpr float kStPadY = 2.0f;
          constexpr float kStRowGap = 1.0f;
          constexpr float kStCornerPad = 6.0f;
          const unsigned char bgA = static_cast<unsigned char>(
            std::lround(std::clamp(myReadoutPrefs.boxBgOpacity, 0.20f, 1.0f) * 255.0f));
          const ImU32 boxBgCol = IM_COL32(0, 0, 0, bgA);
          const ImU32 textCol = IM_COL32(255, 255, 255, 255);

          float curBottomY = imgPos.y + imgSize.y - kStCornerPad;
          const float rightX = imgPos.x + imgSize.x - kStCornerPad;
          const float minLeftX = imgPos.x + 4.0f;
          float totalH = 0.0f;

          for (size_t li = 0; li < captionLines.size(); ++li) {
            const std::string& line = captionLines[captionLines.size() - 1 - li];
            const ImVec2 cSz = ImGui::CalcTextSize(line.c_str());
            const float boxW = cSz.x + 2.0f * kStPadX;
            const float boxH = cSz.y + 2.0f * kStPadY;
            const float boxX = std::max(minLeftX, rightX - boxW);
            const float boxY = curBottomY - boxH;

            dl->AddRectFilled(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), boxBgCol);
            drawOutlinedText(dl, ImVec2(boxX + kStPadX, boxY + kStPadY), textCol, line.c_str());

            curBottomY = boxY - kStRowGap;
            totalH += boxH + (li > 0 ? kStRowGap : 0.0f);
          }
          statusTextReservedH = totalH + 4.0f;
        }
      }

      // Marker bullseye & optional SRM / Warning Vector overlay
      if (pane.hasMarker) {
        ImVec2 mPt;
        const Vec3d mEcef = latLonHeightToECEF(pane.markerLat, pane.markerLon, 0.25);
        const bool mVis = projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, mEcef, mPt);
        if (pane.hasMarkerVector) {
          ImVec2 ePt;
          const Vec3d eEcef = latLonHeightToECEF(pane.markerVecEndLat, pane.markerVecEndLon, 0.25);
          if (mVis && projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, eEcef, ePt)) {
            dl->AddLine(mPt, ePt, IM_COL32(255, 230, 40, 255), 2.0f);
            dl->AddCircleFilled(ePt, 3.5f, IM_COL32(255, 230, 40, 255), 16);
          }
          if (!pane.markerVectorLabel.empty()) {
            drawOutlinedText(dl, ImVec2(imgPos.x + 8.0f, imgPos.y + 6.0f),
                             IM_COL32(255, 235, 80, 255), pane.markerVectorLabel.c_str());
          }
        }
        if (mVis) {
          dl->AddCircleFilled(mPt, 8.0f, IM_COL32(255, 0, 0, 255), 24);
          dl->AddCircleFilled(mPt, 6.0f, IM_COL32(255, 255, 255, 255), 24);
          dl->AddCircleFilled(mPt, 4.0f, IM_COL32(255, 0, 0, 255), 24);
          dl->AddCircleFilled(mPt, 2.0f, IM_COL32(255, 255, 255, 255), 16);
        }
      }
      ImGui::PopFont();

      dl->PopClipRect();

      // Left-hand VSlice/CAPPI subviews OR 2D Table View + draggable vertical splitter
      ReadoutPoint3D vsHoverWorldPt;
      bool vsHasLocalRo = false;
      ImVec2 vsLocalScreenPt, vsLocalClipMin, vsLocalClipMax;
      std::string vsLocalPrefix;
      ReadoutPoint3D vsLocalPt;
      ProductReadoutSample vsLocalSample;

      pane.slice.lastVSliceViewRect = SliceRect2f{};
      pane.slice.lastVSliceDataRect = SliceRect2f{};
      pane.iso.lastIsoViewRect = SliceRect2f{};
      pane.iso.lastIsoCanvasRect = SliceRect2f{};
      pane.timeHeight.lastViewRect = SliceRect2f{};
      pane.timeHeight.lastChartNoToolbarRect = SliceRect2f{};
      pane.timeHeight.lastDataRect = SliceRect2f{};
      pane.dataTable.lastViewRect = SliceRect2f{};
      pane.dataTable.lastTrendViewRect = SliceRect2f{};
      pane.dataTable.lastTrendNoToolbarRect = SliceRect2f{};
      pane.dataTable.lastTrendPlotRect = SliceRect2f{};
      if (hasLeftCol && leftColW > 0.0f) {
        bool leftActivate = false;
        drawLeftSubViewColumn(pane, tableLoaded, tableHeightLayerIdx, tblMin, tblMax, leftActivate,
                              vsHoverWorldPt, vsHasLocalRo, vsLocalScreenPt,
                              vsLocalClipMin, vsLocalClipMax, vsLocalPrefix,
                              vsLocalPt, vsLocalSample);
        if (leftActivate) {
          myActivePaneIdx = static_cast<int>(i);
        }

        if (!thFullPane && sepW > 0.0f) {
          ImGui::SetCursorScreenPos(ImVec2(tblMax.x, tblMin.y));
          std::string splitId = "##left_split_" + std::to_string(pane.id);
          ImGui::InvisibleButton(splitId.c_str(), ImVec2(sepW, vpH));
          const bool splitHover = ImGui::IsItemHovered();
          const bool splitActive = ImGui::IsItemActive();
          if (splitHover || splitActive) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
          }
          if (splitActive && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            pane.tableSplitFrac = std::clamp((io.MousePos.x - vpLeftX) / vpW, 0.15f, 0.85f);
          }
          if (splitHover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            pane.tableSplitFrac = 0.5f;
          }
          const ImU32 sepCol = (pane.slice.hasAnyLeftSubView() ||
                                (pane.iso.enabled && pane.iso.showChartPanel) ||
                                showThChart || showDtView)
            ? ((splitHover || splitActive) ? IM_COL32(210, 45, 45, 255) : IM_COL32(160, 35, 35, 255))
            : ((splitHover || splitActive) ? IM_COL32(160, 160, 175, 255) : IM_COL32(80, 80, 90, 255));
          dl->AddRectFilled(ImVec2(tblMax.x, tblMin.y), ImVec2(imgPos.x, tblMax.y), sepCol);
        }
      }

      // Pinned 2D Table location / camera target marker (drawn after 2D Table interaction so it updates same frame)
      if (pane.show2DTable && pane.showTableTracker &&
          pane.table2D.trackMode != TableTrackMode::Mouse) {
        const bool isCamTrack = (pane.table2D.trackMode == TableTrackMode::Camera);
        const double targetLat = isCamTrack ? pane.camera.latDeg() : pane.table2D.pinLat;
        const double targetLon = isCamTrack ? pane.camera.lonDeg() : pane.table2D.pinLon;
        const Vec3d pinEcef = productSurfaceECEFAtLatLon(tableLoaded, targetLat,
                                                         targetLon, pane.flatProjection,
                                                         tableHeightLayerIdx,
                                                         std::clamp(myDisplayPrefs.heightScale, 1, 20));
        ImVec2 pPt;
        if (projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, pinEcef, pPt)) {
          dl->PushClipRect(imgPos, ImVec2(imgPos.x + imgSize.x, imgPos.y + imgSize.y), true);
          const unsigned int pinA = static_cast<unsigned int>(
            std::lround(std::clamp(pane.tableTrackerOpacity, 0.1f, 1.0f) * 255.0f));
          const ImU32 outlineCol = IM_COL32(0, 0, 0, pinA);
          const ImU32 pinCol = isCamTrack ? IM_COL32(90, 225, 255, pinA) : IM_COL32(255, 210, 40, pinA);
          const float r = 7.0f;
          const float arm = 11.0f;
          const ImVec2 d0(pPt.x, pPt.y - r), d1(pPt.x + r, pPt.y),
                       d2(pPt.x, pPt.y + r), d3(pPt.x - r, pPt.y);
          dl->AddLine(ImVec2(pPt.x - arm, pPt.y), ImVec2(pPt.x + arm, pPt.y), outlineCol, 3.0f);
          dl->AddLine(ImVec2(pPt.x, pPt.y - arm), ImVec2(pPt.x, pPt.y + arm), outlineCol, 3.0f);
          dl->AddQuad(d0, d1, d2, d3, outlineCol, 3.0f);
          dl->AddLine(ImVec2(pPt.x - arm, pPt.y), ImVec2(pPt.x + arm, pPt.y), pinCol, 1.5f);
          dl->AddLine(ImVec2(pPt.x, pPt.y - arm), ImVec2(pPt.x, pPt.y + arm), pinCol, 1.5f);
          dl->AddQuad(d0, d1, d2, d3, pinCol, 1.6f);
          dl->PopClipRect();
        }
      }

      if (imgSize.x >= 4.0f && imgSize.y >= 4.0f) {
        const ReadoutPoint3D& effCursor = (hovered && cursorPt.valid) ? cursorPt : vsHoverWorldPt;
        readoutFrames.push_back({
          i, dl, imgPos, imgSize, aspect, tableW, tableH, tableLoaded, tableHeightLayerIdx,
          hovered || vsHasLocalRo, anyCameraDrag, effCursor,
          vsHasLocalRo, vsLocalScreenPt, vsLocalClipMin, vsLocalClipMax,
          vsLocalPrefix, vsLocalPt, vsLocalSample, statusTextReservedH
        });
      }

      // Optional Left / Right / Bottom ColorKey bars
      if ((leftKeyW > 0.0f || rightKeyW > 0.0f) && !vertKeyWidths.empty()) {
        ImGui::PushFont(nullptr, static_cast<float>(std::clamp(myDisplayPrefs.fontSize, 10, 24)));
        float kx = (leftKeyW > 0.0f) ? winPos.x : (vpLeftX + vpW);
        for (size_t ki = 0; ki < vertKeyWidths.size(); ++ki) {
          const float kw = vertKeyWidths[ki];
          drawPaneColorKeyVertical(dl,
                                   ImVec2(kx, winPos.y + topOffset),
                                   ImVec2(kx + kw, winPos.y + topOffset + vpH),
                                   *keyMaps[ki], vertStripW);
          kx += kw;
        }
        ImGui::PopFont();
      }
      if (bottomKeyH > 0.0f && !keyMaps.empty()) {
        ImGui::PushFont(nullptr, static_cast<float>(std::clamp(myDisplayPrefs.fontSize, 10, 24)));
        float ky = winPos.y + topOffset + vpH;
        for (const RgColorMap* cmPtr : keyMaps) {
          drawPaneColorKey(dl, ImVec2(winPos.x, ky), ImVec2(winPos.x + winAvail.x, ky + keyH), *cmPtr);
          ky += keyH;
        }
        ImGui::PopFont();
      }

      // Optional Loop Bar
      if (pane.showLoopBar) {
        ImGui::SetCursorScreenPos(ImVec2(winPos.x, winPos.y + topOffset + vpH + bottomKeyH));
        ImGui::BeginChild("##loopbar", ImVec2(winAvail.x, loopBarH), false, ImGuiWindowFlags_NoScrollbar);
        const ImGuiStyle& st = ImGui::GetStyle();
        const float playBtnW = ImGui::CalcTextSize(pane.looping ? "Pause" : "Play").x + st.FramePadding.x * 2.0f;
        if (ImGui::Button(pane.looping ? "Pause##lb" : "Play##lb")) {
          pane.looping = !pane.looping;
        }
        if (selLayer && selLayer->hasRecord) {
          const bool lbIsTHG = selLoaded &&
                               selLoaded->data.kind == RgProductData::Kind::TimeHeightGrid &&
                               selLoaded->data.timeHeight &&
                               selLoaded->data.timeHeight->valid() &&
                               selLoaded->data.timeHeight->numTimes >= 2;
          if (lbIsTHG) {
            const auto& th = *selLoaded->data.timeHeight;
            int curSub = static_cast<int>(th.clampTimeIndex(selLayer->subTimeIdx));
            ImGui::SameLine();
            const float counterW = ImGui::CalcTextSize("999 / 999 (23:59:59)").x;
            const float sliderW = std::max(80.0f, winAvail.x - playBtnW - counterW - st.ItemSpacing.x * 3.0f - 12.0f);
            ImGui::SetNextItemWidth(sliderW);
            if (ImGui::SliderInt("##loopframe", &curSub, 0, static_cast<int>(th.numTimes) - 1)) {
              setLayerSubTimeIndex(pane, pane.selectedProductIdx, curSub,
                                   pane.timeHeight.syncSubTime, true);
            }
            ImGui::SameLine();
            ImGui::Text("%d / %zu (%s)", curSub + 1, th.numTimes,
                        th.formatSubTimeHMS(curSub).c_str());
          } else {
            auto times = myData.getTimesForSubtype(selLayer->sourceName, selLayer->productName, selLayer->subtype);
            if (!times.empty()) {
              int curIdx = 0;
              for (size_t k = 0; k < times.size(); ++k) {
                if (times[k].time == selLayer->currentTime) { curIdx = static_cast<int>(k); break; }
              }
              ImGui::SameLine();
              const float counterW = ImGui::CalcTextSize("999 / 999 (23:59:59)").x;
              const float sliderW = std::max(80.0f, winAvail.x - playBtnW - counterW - st.ItemSpacing.x * 3.0f - 12.0f);
              ImGui::SetNextItemWidth(sliderW);
              if (ImGui::SliderInt("##loopframe", &curIdx, 0, static_cast<int>(times.size()) - 1)) {
                gotoRecord(pane, pane.selectedProductIdx, times[curIdx], NavKind::Time);
              }
              ImGui::SameLine();
              ImGui::Text("%d / %zu (%s)", curIdx + 1, times.size(),
                          wg_DataManager::formatTimeHMS(times[curIdx].time).c_str());
            }
          }
        }
        ImGui::EndChild();
      }

      // Unified right-click context menu linked to whichever pane the mouse is hovering over
      const SliceRect2f& vsDr = pane.slice.lastVSliceDataRect;
      const bool overVSlice2D =
        vsDr.valid() &&
        io.MousePos.x >= vsDr.x0 && io.MousePos.x <= vsDr.x1 &&
        io.MousePos.y >= vsDr.y0 && io.MousePos.y <= vsDr.y1;
      const SliceRect2f& isoDr = pane.iso.lastIsoCanvasRect;
      const bool overIsoChart =
        isoDr.valid() &&
        io.MousePos.x >= isoDr.x0 && io.MousePos.x <= isoDr.x1 &&
        io.MousePos.y >= isoDr.y0 && io.MousePos.y <= isoDr.y1;
      const SliceRect2f& thDr = pane.timeHeight.lastViewRect;
      const bool overTimeHeight =
        thDr.valid() &&
        io.MousePos.x >= thDr.x0 && io.MousePos.x <= thDr.x1 &&
        io.MousePos.y >= thDr.y0 && io.MousePos.y <= thDr.y1;
      const SliceRect2f& dtDr = pane.dataTable.lastViewRect;
      const bool overDataTable =
        dtDr.valid() &&
        io.MousePos.x >= dtDr.x0 && io.MousePos.x <= dtDr.x1 &&
        io.MousePos.y >= dtDr.y0 && io.MousePos.y <= dtDr.y1;
      const SliceRect2f& t2dDr = pane.table2D.lastViewRect;
      const bool overTable2D =
        pane.show2DTable && t2dDr.valid() &&
        io.MousePos.x >= t2dDr.x0 && io.MousePos.x <= t2dDr.x1 &&
        io.MousePos.y >= t2dDr.y0 && io.MousePos.y <= t2dDr.y1;
      const bool paneHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
                               ImGui::IsMouseHoveringRect(pane.lastContentMin, pane.lastContentMax);
      if (paneHovered && !overVSlice2D && !overIsoChart && !overTimeHeight && !overDataTable && !overTable2D && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        myRClickPressPaneId = pane.id;
        myRClickDragged = false;
        myRClickSimTime = effectivePaneSimTime(pane);
        myRClickHasLatLon = false;
        const ImVec2 mp = io.MousePos;
        if (mp.x >= imgPos.x && mp.x <= imgPos.x + imgSize.x &&
            mp.y >= imgPos.y && mp.y <= imgPos.y + imgSize.y) {
          double cnx = 0.0, cny = 0.0;
          toNDC(mp, cnx, cny);
          size_t hr = 0, hc = 0;
          double lat = 0.0, lon = 0.0;
          const LoadedProduct* selShowingLoaded =
            (pane.selectedProductIdx >= 0 &&
             shouldProductShow(pane, static_cast<size_t>(pane.selectedProductIdx)))
              ? selLoaded
              : nullptr;
          const LoadedProduct* pickLoaded = selShowingLoaded ? selShowingLoaded : tableLoaded;
          const int pickLayerIdx = selShowingLoaded
            ? (selLayer ? selLayer->heightLayerIdx : 0)
            : tableHeightLayerIdx;
          const int hs = std::clamp(myDisplayPrefs.heightScale, 1, 20);
          if (pickLoaded && pickLoaded->data.isValid() &&
              pickProductCell(pane.camera, cnx, cny, aspect, *pickLoaded,
                              pane.flatProjection, hr, hc, lat, lon, pickLayerIdx, hs)) {
            myRClickHasLatLon = true;
            myRClickLat = lat;
            myRClickLon = lon;
          } else if (pickLoaded != tableLoaded && tableLoaded && tableLoaded->data.isValid() &&
                     pickProductCell(pane.camera, cnx, cny, aspect, *tableLoaded,
                                     pane.flatProjection, hr, hc, lat, lon, tableHeightLayerIdx, hs)) {
            myRClickHasLatLon = true;
            myRClickLat = lat;
            myRClickLon = lon;
          } else if (pane.camera.screenToLatLon(cnx, cny, aspect, lat, lon)) {
            myRClickHasLatLon = true;
            myRClickLat = lat;
            myRClickLon = lon;
          }
        }
      }
      if (myRClickPressPaneId == pane.id && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        if (!myRClickDragged && paneHovered) {
          myContextPaneId = pane.id;
          myContextHasLatLon = myRClickHasLatLon;
          myContextLat = myRClickLat;
          myContextLon = myRClickLon;
          myContextSimTime = myRClickSimTime;
          std::string ctxId = "##wg_main_context_" + std::to_string(pane.id);
          ImGui::OpenPopup(ctxId.c_str());
        }
        myRClickPressPaneId = -1;
        myRClickDragged = false;
      }

      drawPaneContextMenu(pane, i, pendingSwapIdx);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(isActive ? 3 : 1);
  }

  // Render right-aligned 'A' Auto-Update badge inside each visible Dear ImGui dock title bar
  for (const auto& ov : titleBarOverlays) {
    if (!ov.node || !ov.node->HostWindow) continue;
    DisplayPane& pane = myPanes[ov.paneIdx];
    ImGuiWindow* hostWin = ov.node->HostWindow;

    ImGui::Begin(hostWin->Name);
    const bool prevSkipItems = hostWin->SkipItems;
    hostWin->SkipItems = false;
    if (hostWin->Flags & ImGuiWindowFlags_DockNodeHost) {
      hostWin->DrawList->ChannelsSetCurrent(DOCKING_HOST_DRAW_CHANNEL_FG);
    }
    ImGui::PushClipRect(ov.titleRect.Min, ov.titleRect.Max, false);
    ImGui::PushOverrideID(ov.node->ID);

    const float badgeH = std::max(14.0f, ov.barRect.GetHeight() - 4.0f);
    const ImVec2 aTxtSz = ImGui::CalcTextSize("A");
    const float badgeW = std::max(badgeH, aTxtSz.x + 8.0f);
    const ImVec2 aMax(ov.barRect.Max.x, ov.barRect.Min.y + (ov.barRect.GetHeight() + badgeH) * 0.5f);
    const ImVec2 aMin(aMax.x - badgeW, aMax.y - badgeH);
    const bool fitsInBar = (aMin.x >= ov.barRect.Min.x);

    if (fitsInBar) {
      const ImGuiID badgeId = hostWin->GetID("#AUTOUPDATE_A");
      const ImRect badgeRect(aMin, aMax);
      const bool isClipped = !ImGui::ItemAdd(badgeRect, badgeId);
      bool btnHovered = false;
      bool btnHeld = false;
      const bool btnPressed = ImGui::ButtonBehavior(badgeRect, badgeId, &btnHovered, &btnHeld);
      if (btnPressed) {
        pane.autoUpdate = !pane.autoUpdate;
      }
      if (!isClipped) {
        ImU32 bgCol = 0;
        ImU32 txtCol = 0;
        if (pane.autoUpdate) {
          bgCol = btnHeld ? IM_COL32(20, 155, 45, 255)
                          : (btnHovered ? IM_COL32(55, 225, 85, 255) : IM_COL32(30, 190, 60, 255));
          txtCol = IM_COL32(0, 0, 0, 255);
        } else {
          bgCol = btnHeld ? IM_COL32(75, 75, 82, 255)
                          : (btnHovered ? IM_COL32(130, 130, 138, 255) : IM_COL32(95, 95, 102, 255));
          txtCol = IM_COL32(235, 235, 240, 255);
        }
        const float rounding = std::min(ImGui::GetStyle().FrameRounding, 3.0f);
        hostWin->DrawList->AddRectFilled(aMin, aMax, bgCol, rounding);
        hostWin->DrawList->AddRect(aMin, aMax, IM_COL32(25, 25, 30, 180), rounding);
        hostWin->DrawList->AddText(
          ImVec2(aMin.x + (badgeW - aTxtSz.x) * 0.5f,
                 aMin.y + (badgeH - aTxtSz.y) * 0.5f),
          txtCol, "A");
      }
      if (btnHovered) {
        ImGui::SetTooltip("Auto-Update: %s (click to toggle)", pane.autoUpdate ? "ON" : "OFF");
      }
    }

    ImGuiWindow* hoveredWin = GImGui->HoveredWindow;
    const bool titleHoveredInZOrder = (hoveredWin == hostWin || hoveredWin == ov.win);
    const bool overTitleBar = titleHoveredInZOrder &&
                              !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) &&
                              ImGui::IsMouseHoveringRect(ov.titleRect.Min, ov.titleRect.Max, false);
    const bool overBadge = fitsInBar && ImGui::IsMouseHoveringRect(aMin, aMax, false);
    if (overTitleBar && !overBadge && pane.open) {
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        myActivePaneIdx = static_cast<int>(ov.paneIdx);
        myLastFocusedPaneId = pane.id;
      }
      if (ov.paneIdx != 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        pendingSwapIdx = static_cast<int>(ov.paneIdx);
      }
    }

    ImGui::PopID();
    ImGui::PopClipRect();
    hostWin->SkipItems = prevSkipItems;
    ImGui::End();
  }

  // Two-phase floating readout & sync-group lat/lon/height propagation
  ReadoutPoint3D groupReadout[kNumSyncGroups];
  int hoveredGroupPaneId[kNumSyncGroups];
  for (int g = 0; g < kNumSyncGroups; ++g) hoveredGroupPaneId[g] = -1;

  for (const auto& rf : readoutFrames) {
    if (rf.hovered && !rf.dragging && rf.cursorPt.valid) {
      const int g = myPanes[rf.paneIdx].syncGroup;
      if (g >= 0 && g < kNumSyncGroups && mySyncGroups[g].syncCursor) {
        groupReadout[g] = rf.cursorPt;
        hoveredGroupPaneId[g] = myPanes[rf.paneIdx].id;
      }
    }
  }

  for (const auto& rf : readoutFrames) {
    DisplayPane& pane = myPanes[rf.paneIdx];
    if (!pane.showReadout) continue;

    ReadoutPoint3D targetPt;
    if (rf.hovered && !rf.dragging && rf.cursorPt.valid) {
      targetPt = rf.cursorPt;
    } else if (pane.syncGroup >= 0 && pane.syncGroup < kNumSyncGroups &&
               mySyncGroups[pane.syncGroup].syncCursor &&
               groupReadout[pane.syncGroup].valid &&
               hoveredGroupPaneId[pane.syncGroup] != pane.id) {
      targetPt = groupReadout[pane.syncGroup];
      if (pane.show2DTable && pane.table2D.trackMode == TableTrackMode::Mouse &&
          rf.tableW > 0.0f && rf.tableLoaded && rf.tableLoaded->data.isValid()) {
        size_t hr = 0, hc = 0;
        if (latLonToProductCell(targetPt.latDeg, targetPt.lonDeg, *rf.tableLoaded, hr, hc,
                                rf.tableHeightLayerIdx)) {
          size_t tRows = 0, tCols = 0;
          productGridDimensions(rf.tableLoaded->data, tRows, tCols);
          if (tRows > 0 && tCols > 0) {
            const Table2DMetrics tm = computeTable2DMetrics(pane.table2D.fontScale);
            const float tbH = table2DToolbarHeight();
            const float bodyH = std::max(1.0f, rf.vpH - tbH);
            const float lw = std::min(tm.leftHeaderW, rf.tableW * 0.45f);
            const float th = std::min(tm.topHeaderH, bodyH * 0.45f);
            const double dw = std::max(1.0, static_cast<double>(rf.tableW - lw));
            const double dh = std::max(1.0, static_cast<double>(bodyH - th));
            pane.table2D.trackedRow = std::min(hr, tRows - 1);
            pane.table2D.trackedCol = std::min(hc, tCols - 1);
            pane.table2D.hasTrackedCell = true;
            pane.table2D.initializedView = true;
            centerTableOnCell(pane.table2D, pane.table2D.trackedRow, pane.table2D.trackedCol,
                              tRows, tCols, tm, dw, dh);
          }
        }
      }
    } else {
      continue;
    }

    drawPaneFloatingReadout(pane, rf.dl, rf.imgPos, rf.imgSize, rf.aspect, targetPt,
                            rf.statusTextBottomInset);
    if (rf.hasLocalReadout) {
      drawSingleSampleFloatingReadout(rf.dl, rf.localClipMin, rf.localClipMax,
                                      rf.localScreenPt, rf.localPrefix.c_str(),
                                      rf.localPt, rf.localSample);
    }
  }

  for (size_t i = 0; i < myPanes.size(); ++i) {
    if (!myPanes[i].open) {
      if (myPanes.size() > 1) {
        closePane(i);
      } else {
        myPanes[i].open = true;
      }
      break;
    }
  }

  if (pendingSwapIdx > 0) {
    setMainWindow(static_cast<size_t>(pendingSwapIdx));
  }
}

void wg_App::drawPaneContextMenu(DisplayPane& pane, size_t paneIdx, int& pendingSwapIdx)
{
  std::string ctxId = "##wg_main_context_" + std::to_string(pane.id);
  ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(95, 100, 110, 255));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  if (!ImGui::BeginPopup(ctxId.c_str())) {
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    return;
  }

  ProductLayer* selLayer = nullptr;
  if (pane.selectedProductIdx >= 0 && pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
    selLayer = &pane.products[pane.selectedProductIdx];
  }

  // 1. Set Product
  if (ImGui::BeginMenu("Set Product")) {
    if (pane.products.empty()) {
      ImGui::MenuItem("No Products", nullptr, false, false);
    } else {
    for (size_t pIdx = 0; pIdx < pane.products.size(); ++pIdx) {
      const auto& pl = pane.products[pIdx];
      const bool isSel = (static_cast<int>(pIdx) == pane.selectedProductIdx);
      std::string lbl = pl.sourceName + " " + pl.productName + "##ctx_prod_" + std::to_string(pIdx);
      if (ImGui::MenuItem(lbl.c_str(), nullptr, isSel)) {
        selectProductInPane(pane, static_cast<int>(pIdx));
      }
    }
    }
    ImGui::EndMenu();
  }

  // 2. Set Time (per-hour submenus + Relative)
  if (ImGui::BeginMenu("Set Time")) {
    if (selLayer && selLayer->hasRecord) {
      auto times = myData.getTimesForSubtype(selLayer->sourceName, selLayer->productName, selLayer->subtype);

      struct HourBucket
      {
        std::string hourLabel;
        std::vector<RecordEntry> entries;
      };
      std::vector<HourBucket> buckets;
      for (auto it = times.rbegin(); it != times.rend(); ++it) {
        const std::time_t sec = it->time.getSecondsSinceEpoch();
        std::tm utc{};
        gmtime_r(&sec, &utc);
        char hourBuf[32];
        std::snprintf(hourBuf, sizeof(hourBuf), "%04d-%02d-%02d %02d",
                      utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour);
        if (buckets.empty() || buckets.back().hourLabel != hourBuf) {
          buckets.push_back({ hourBuf, {} });
        }
        buckets.back().entries.push_back(*it);
      }

      for (size_t b = 0; b < buckets.size(); ++b) {
        std::string menuLbl = buckets[b].hourLabel + "##ctx_hr_" + std::to_string(b);
        if (ImGui::BeginMenu(menuLbl.c_str())) {
          for (size_t e = 0; e < buckets[b].entries.size(); ++e) {
            const auto& rec = buckets[b].entries[e];
            const bool isCur = (rec.time == selLayer->currentTime);
            std::string itemLbl = rec.timeStr + "##ctx_tm_" + std::to_string(b) + "_" + std::to_string(e);
            if (ImGui::MenuItem(itemLbl.c_str(), nullptr, isCur)) {
              gotoRecord(pane, pane.selectedProductIdx, rec, NavKind::Time);
            }
          }
          ImGui::EndMenu();
        }
      }
    }

    if (ImGui::BeginMenu("Relative")) {
      const RgTime baseTime = effectivePaneSimTime(pane);
      struct RelOffset { bool isHours; int amount; };
      static constexpr RelOffset kOffsets[] = {
        { true, -1 },
        { false, -30 }, { false, -20 }, { false, -10 }, { false, -5 }, { false, -1 },
        { false, +1 }, { false, +5 }, { false, +10 }, { false, +20 }, { false, +30 },
        { true, +1 },
      };
      for (size_t k = 0; k < sizeof(kOffsets) / sizeof(kOffsets[0]); ++k) {
        const auto& off = kOffsets[k];
        const RgTimeDuration delta = off.isHours
          ? RgTimeDuration::Hours(off.amount)
          : RgTimeDuration::Minutes(off.amount);
        const RgTime targetTime = baseTime + delta;
        const std::string utcStr = wg_DataManager::formatTimeFull(targetTime);
        const char* unitStr = off.isHours ? "hours" : "mins";
        char lbl[128];
        std::snprintf(lbl, sizeof(lbl), "(%+d %s) %s##ctx_rel_%zu",
                      off.amount, unitStr, utcStr.c_str(), k);
        if (ImGui::MenuItem(lbl)) {
          setPaneSimTime(pane, targetTime, true);
        }
      }
      ImGui::EndMenu();
    }

    ImGui::EndMenu();
  }

  // 3. Set Subtype / Set Height Layer
  const LoadedProduct* ctxLoaded = (selLayer && selLayer->hasRecord)
    ? myData.getCachedProduct(selLayer->sourceName, selLayer->currentRecord)
    : nullptr;
  const bool ctxIsLLHG = ctxLoaded &&
                         ctxLoaded->data.kind == RgProductData::Kind::LatLonHeightGrid &&
                         ctxLoaded->data.heightGrid &&
                         !ctxLoaded->data.heightGrid->layers.empty();
  if (ctxIsLLHG) {
    if (ImGui::BeginMenu("Set Height Layer")) {
      const auto& hg = *ctxLoaded->data.heightGrid;
      const int curIdx = static_cast<int>(hg.clampLayer(selLayer->heightLayerIdx));
      for (size_t k = 0; k < hg.layers.size(); ++k) {
        const std::string lbl = hg.formatLayerLabel(static_cast<int>(k), myReadoutPrefs.englishUnits) +
                                " (L" + std::to_string(k + 1) + ")##ctx_hlayer_" + std::to_string(k);
        if (ImGui::MenuItem(lbl.c_str(), nullptr, static_cast<int>(k) == curIdx)) {
          setLayerHeightIndex(pane, pane.selectedProductIdx, static_cast<int>(k), true);
        }
      }
      ImGui::EndMenu();
    }
  } else if (ImGui::BeginMenu("Set Subtype")) {
    bool anySub = false;
    if (selLayer) {
      auto subtypes = myData.getSubtypesForProduct(selLayer->sourceName, selLayer->productName);
      for (size_t sIdx = 0; sIdx < subtypes.size(); ++sIdx) {
        const std::string& sub = subtypes[sIdx];
        if (sub.empty() || sub == "default") continue;
        anySub = true;
        const bool isCur = (sub == selLayer->subtype);
        std::string lbl = sub + "##ctx_sub_" + std::to_string(sIdx);
        if (ImGui::MenuItem(lbl.c_str(), nullptr, isCur)) {
          auto times = myData.getTimesForSubtype(selLayer->sourceName, selLayer->productName, sub);
          if (!times.empty()) {
            const RecordEntry* best = &times.back();
            if (selLayer->hasRecord) {
              double bestDiff = std::abs((best->time - selLayer->currentTime).seconds());
              for (const auto& rec : times) {
                const double diff = std::abs((rec.time - selLayer->currentTime).seconds());
                if (diff < bestDiff) {
                  bestDiff = diff;
                  best = &rec;
                }
              }
            }
            gotoRecord(pane, pane.selectedProductIdx, *best, NavKind::SubMatch);
          }
        }
      }
    }
    if (!anySub) {
      ImGui::MenuItem("No Subtypes", nullptr, false, false);
    }
    ImGui::EndMenu();
  }

  ImGui::Separator();

  // 4. Conditional Swap with Main Window (only for non-main panes)
  if (paneIdx != 0) {
    if (ImGui::MenuItem("Swap with Main Window")) {
      pendingSwapIdx = static_cast<int>(paneIdx);
    }
  }

  // 5. Per-pane toggle checkboxes
  ImGui::MenuItem("Auto Update", nullptr, &pane.autoUpdate);
  ImGui::MenuItem("Loop", nullptr, &pane.looping);
  ImGui::MenuItem("Show Color Key", nullptr, &pane.showColorKey);
  ImGui::MenuItem("Show Title Bar", nullptr, &pane.showTitleBar);
  ImGui::MenuItem("Show Compass", nullptr, &pane.showCompass);
  bool showRo = pane.showReadout;
  if (ImGui::MenuItem("Show Readout", nullptr, &showRo)) {
    setPaneShowReadout(pane, showRo);
  }

  // 6. Set Group
  if (ImGui::BeginMenu("Set Group")) {
    if (ImGui::MenuItem("No Sync Group", nullptr, pane.syncGroup == -1)) {
      setPaneSyncGroup(pane, -1);
    }
    for (int g = 0; g < kNumSyncGroups; ++g) {
      char glbl[32];
      std::snprintf(glbl, sizeof(glbl), "Sync Group '%c'", static_cast<char>('A' + g));
      if (ImGui::MenuItem(glbl, nullptr, pane.syncGroup == g)) {
        setPaneSyncGroup(pane, g);
      }
    }
    ImGui::EndMenu();
  }

  ImGui::Separator();

  // 7. Rename & Snapshot
  if (ImGui::MenuItem("Rename...")) {
    myShowRenameModal = true;
    myRenamePaneId = pane.id;
    std::snprintf(myRenameBuf, sizeof(myRenameBuf), "%s", pane.title.c_str());
  }
  if (ImGui::MenuItem("Take Snapshot...")) {
    myShowSnapshotModal = true;
    mySnapshotPaneId = pane.id;
    mySnapshotError.clear();
    const std::string defPath = calcDefaultSnapshotPath(pane);
    std::snprintf(mySnapshotPathBuf, sizeof(mySnapshotPathBuf), "%s", defPath.c_str());
  }

  ImGui::Separator();

  // 8. 2D Table Pin & Marker actions
  const bool haveCtxLoc = (myContextPaneId == pane.id && myContextHasLatLon);
  if (ImGui::MenuItem("Pin 2D Table Location Here", nullptr, false, haveCtxLoc)) {
    pane.table2D.trackMode = TableTrackMode::Location;
    pane.table2D.hasPinLocation = true;
    pane.table2D.pinLat = std::clamp(myContextLat, -90.0, 90.0);
    pane.table2D.pinLon = std::clamp(myContextLon, -180.0, 180.0);
    pane.show2DTable = true;
    pane.showTableTracker = true;
  }
  if (ImGui::MenuItem("Pin 2D Table to Camera", nullptr,
                      pane.table2D.trackMode == TableTrackMode::Camera)) {
    pane.table2D.trackMode = TableTrackMode::Camera;
    pane.show2DTable = true;
    pane.showTableTracker = true;
  }
  if (ImGui::MenuItem("Pin 2D Table to Mouse", nullptr,
                      pane.table2D.trackMode == TableTrackMode::Mouse)) {
    pane.table2D.trackMode = TableTrackMode::Mouse;
  }

  ImGui::Separator();

  if (ImGui::MenuItem("Place Marker Here", nullptr, false, haveCtxLoc)) {
    pane.hasMarker = true;
    pane.markerLat = myContextLat;
    pane.markerLon = myContextLon;
    pane.markerTime = myContextSimTime;
    pane.hasMarkerVector = false;
    pane.markerVectorLabel.clear();
  }

  auto applyMarkerVector = [&](const char* prefix) {
    if (!pane.hasMarker || !haveCtxLoc) return;
    double lat1 = pane.markerLat, lon1 = pane.markerLon;
    RgTime t1 = pane.markerTime;
    double lat2 = myContextLat, lon2 = myContextLon;
    RgTime t2 = myContextSimTime;
    if (t2 < t1) {
      std::swap(lat1, lat2);
      std::swap(lon1, lon2);
      std::swap(t1, t2);
    }
    double distMeters = 0.0, azDeg = 0.0;
    computeSphericalDistAz(lat1, lon1, lat2, lon2, distMeters, azDeg);
    const double dtSec = std::abs((t2 - t1).seconds());
    char buf[128];
    if (dtSec > 0.5) {
      const double mps = distMeters / dtSec;
      const double kts = mps * 1.9438444924;
      std::snprintf(buf, sizeof(buf), "%s: %.0f deg @ %.1f kts (%.1f m/s)", prefix, azDeg, kts, mps);
    } else {
      std::snprintf(buf, sizeof(buf), "%s: %.1f km @ %.0f deg (dt=0s)",
                    prefix, distMeters / 1000.0, azDeg);
    }
    pane.hasMarkerVector = true;
    pane.markerVecEndLat = myContextLat;
    pane.markerVecEndLon = myContextLon;
    pane.markerVectorLabel = buf;
  };

  if (ImGui::MenuItem("Set SRM from Marker", nullptr, false, pane.hasMarker && haveCtxLoc)) {
    applyMarkerVector("SRM");
    double lat1 = pane.markerLat, lon1 = pane.markerLon;
    RgTime t1 = pane.markerTime;
    double lat2 = myContextLat, lon2 = myContextLon;
    RgTime t2 = myContextSimTime;
    if (t2 < t1) {
      std::swap(lat1, lat2);
      std::swap(lon1, lon2);
      std::swap(t1, t2);
    }
    double distMeters = 0.0, azDeg = 0.0;
    computeSphericalDistAz(lat1, lon1, lat2, lon2, distMeters, azDeg);
    const double dtSec = std::abs((t2 - t1).seconds());
    if (dtSec > 0.5) {
      const double mps = distMeters / dtSec;
      sliceProbeForPane(pane).setStormMotion(static_cast<float>(azDeg),
                                             static_cast<float>(mps),
                                             true,
                                             myReadoutPrefs.englishUnits);
    }
  }
  if (ImGui::MenuItem("Set Warning Vector from Marker", nullptr, false, pane.hasMarker && haveCtxLoc)) {
    applyMarkerVector("Warning Vector");
  }
  if (ImGui::MenuItem("Clear Marker", nullptr, false, pane.hasMarker)) {
    pane.hasMarker = false;
    pane.hasMarkerVector = false;
    pane.markerVectorLabel.clear();
  }

  ImGui::Separator();

  // 9. Delete this Window...
  if (ImGui::MenuItem("Delete this Window...", nullptr, false, myPanes.size() > 1)) {
    myShowDeletePaneConfirm = true;
    myDeletePaneId = pane.id;
  }

  ImGui::EndPopup();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}

} // namespace w2sdl
