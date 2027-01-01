#include "rgApp.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace w2sdl
{

namespace
{

bool eqIgnoreCase(const std::string& a, const char* b)
{
  if (!b) return false;
  const size_t n = std::strlen(b);
  if (a.size() != n) return false;
  for (size_t i = 0; i < n; ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

std::string pickDefaultLabelField(const std::vector<std::string>& fields)
{
  if (fields.empty()) return {};
  static const char* kPreferred[] = {
    "CITY_NAME", "COUNTYNAME", "CNTY_NAME", "RADAR_ID", "SITE_NAME",
    "NAME", "STATE", "STATE_NAME", "WFO", "CWA", "STREETNAME"
  };
  for (const char* pref : kPreferred) {
    for (const std::string& f : fields) {
      if (eqIgnoreCase(f, pref)) return f;
    }
  }
  return fields.front();
}

template <typename SeedFn, typename JumpFn>
void drawTableTrackModeControls(DisplayPane& pane, float propAvail, float ctrlW,
                              float textScale, SeedFn&& seedPinFn,
                              JumpFn&& jumpToPinFn)
{
  static const char* kTrackModes[] = {
    "Pin Tracking Location",
    "Pin to Camera",
    "Pin to Mouse"
  };

  auto modeToCombo = [](TableTrackMode m) -> int {
    if (m == TableTrackMode::Location) return 0;
    if (m == TableTrackMode::Camera) return 1;
    return 2;
  };
  auto comboToMode = [](int c) -> TableTrackMode {
    if (c == 0) return TableTrackMode::Location;
    if (c == 1) return TableTrackMode::Camera;
    return TableTrackMode::Mouse;
  };

  int comboIdx = modeToCombo(pane.table2D.trackMode);
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::Combo("Tracking##table2d_mode", &comboIdx, kTrackModes, 3)) {
    const TableTrackMode nextMode = comboToMode(comboIdx);
    if (nextMode == TableTrackMode::Location && !pane.table2D.hasPinLocation) {
      seedPinFn();
    }
    pane.table2D.trackMode = nextMode;
  }

  if (pane.table2D.trackMode == TableTrackMode::Location) {
    const ImGuiStyle& st = ImGui::GetStyle();
    auto sameLineIfFits = [&](float nextItemW) {
      const float curRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
      const float maxRight = ImGui::GetWindowContentRegionMax().x;
      if (curRight + st.ItemSpacing.x + nextItemW <= maxRight) {
        ImGui::SameLine();
      }
    };
    const float coordW = std::min(140.0f * textScale, std::max(80.0f, propAvail * 0.34f));
    double lat = pane.table2D.pinLat;
    double lon = pane.table2D.pinLon;
    ImGui::SetNextItemWidth(coordW);
    if (ImGui::InputDouble("Lat##table2d_lat", &lat, 0.01, 0.1, "%.4f")) {
      pane.table2D.pinLat = std::clamp(lat, -90.0, 90.0);
      pane.table2D.hasPinLocation = true;
    }
    sameLineIfFits(coordW + st.ItemInnerSpacing.x + ImGui::CalcTextSize("Lon").x);
    ImGui::SetNextItemWidth(coordW);
    if (ImGui::InputDouble("Lon##table2d_lon", &lon, 0.01, 0.1, "%.4f")) {
      pane.table2D.pinLon = std::clamp(lon, -180.0, 180.0);
      pane.table2D.hasPinLocation = true;
    }
    const float jumpBtnW = ImGui::CalcTextSize("Jump").x + st.FramePadding.x * 2.0f;
    sameLineIfFits(jumpBtnW);
    if (ImGui::Button("Jump##table2d_jump")) {
      jumpToPinFn();
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Center the map camera on the pinned 2D Table location.");
    }
  } else if (pane.table2D.trackMode == TableTrackMode::Camera) {
    ImGui::Text("Camera: %.4f, %.4f", pane.camera.latDeg(), pane.camera.lonDeg());
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("Synced with the map camera. Pan the map or drag/scroll the table.");
    ImGui::PopStyleColor();
  } else {
    ImGui::BeginDisabled(!pane.show2DTable);
    if (ImGui::Button("Re-center on Camera##table2d")) {
      pane.table2D.initializedView = false;
    }
    ImGui::EndDisabled();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("Tracks the mouse cursor. Right-click the map to pin a location.");
    ImGui::PopStyleColor();
  }
}

} // namespace

void wg_App::drawControlPanel()
{
  if (!ImGui::Begin("Control Panel", &myShowControlPanel)) {
    ImGui::End();
    return;
  }

  if (mySuppressControlHeightCaptureFrames > 0) {
    --mySuppressControlHeightCaptureFrames;
  } else if (!myNeedLayout && !myUiLayoutDirty) {
    const int curH = static_cast<int>(std::round(ImGui::GetWindowHeight()));
    if (curH >= 160) {
      myControlHeightPx = std::clamp(curH, 160, 900);
    }
  }

  DisplayPane* pane = activePane();

  // Left vertical tab strip: Products, Features, Sources, Camera
  const float railW = std::min(myUiMetrics.tabRailW,
                               std::max(72.0f, ImGui::GetContentRegionAvail().x * 0.28f));
  ImGui::BeginChild("##tab_rail", ImVec2(railW, 0.0f), true);
  const char* tabNames[] = { "Products", "Features", "Sources", "Camera" };
  for (int t = 0; t < 4; ++t) {
    bool selected = (myControlTab == t);
    ImGui::PushStyleColor(ImGuiCol_Button,
                          ImGui::GetStyleColorVec4(selected ? ImGuiCol_TabSelected : ImGuiCol_Tab));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          ImGui::GetStyleColorVec4(ImGuiCol_TabHovered));
    if (ImGui::Button(tabNames[t], ImVec2(-1.0f, myUiMetrics.tabBtnH))) {
      myControlTab = t;
    }
    ImGui::PopStyleColor(2);
  }
  ImGui::EndChild();

  ImGui::SameLine();
  ImGui::BeginChild("##tab_content", ImVec2(0.0f, 0.0f), false);
  if (myControlTab != 0) myProdTableFocusedRow = -1;
  if (myControlTab != 1) {
    myViewTableFocusedRow = -1;
    myOverlayItemTableFocusedRow = -1;
    myOverlayTableFocusedRow = -1;
  }
  if (myControlTab != 3) myCameraViewTableFocusedRow = -1;
  switch (myControlTab) {
    case 0:
      drawProductsTab(pane);
      break;
    case 1:
      drawFeaturesTab(pane);
      break;
    case 2:
      drawSourcesTab(pane);
      break;
    case 3:
      drawCameraTab(pane);
      break;
  }
  ImGui::EndChild();

  ImGui::End();
}

void wg_App::drawProductsTab(DisplayPane* pane)
{
  if (!pane) {
    ImGui::TextDisabled("No active display pane.");
    return;
  }

  ProductLayer* selLayer = nullptr;
  const LoadedProduct* selLoaded = nullptr;
  if (pane->selectedProductIdx >= 0 && pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
    selLayer = &pane->products[pane->selectedProductIdx];
    if (selLayer->hasRecord) {
      selLoaded = myData.requestProduct(selLayer->sourceName, selLayer->currentRecord);
    }
  }

  // Top status bar matching bin/wg: [1999 05/04 02:07:09 UTC] 01.45 [VCP 11]
  const bool selIsLLHG = selLoaded &&
                         selLoaded->data.kind == RgProductData::Kind::LatLonHeightGrid &&
                         selLoaded->data.heightGrid &&
                         !selLoaded->data.heightGrid->layers.empty();
  const bool selIsTHG = selLoaded &&
                        selLoaded->data.kind == RgProductData::Kind::TimeHeightGrid &&
                        selLoaded->data.timeHeight &&
                        selLoaded->data.timeHeight->valid();
  if (selIsTHG && selLayer) {
    syncLayerSubTimeToLoaded(*selLayer, selLoaded);
    if (selLayer->pendingSyncSubTimeOnLoad) {
      selLayer->pendingSyncSubTimeOnLoad = false;
      setLayerSubTimeIndex(*pane, pane->selectedProductIdx, selLayer->subTimeIdx,
                           pane->timeHeight.syncSubTime, true);
    }
  }
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(myUiMetrics.statusBarPadX, myUiMetrics.statusBarPadY));
  ImGui::BeginChild("##ctrl_status", ImVec2(0.0f, myUiMetrics.statusBarH), true, ImGuiWindowFlags_NoScrollbar);
  if (selLayer && selLayer->hasRecord) {
    std::string status = "[" + wg_DataManager::formatTimeFull(selLayer->currentTime) + "]";
    if (selIsLLHG) {
      const auto& hg = *selLoaded->data.heightGrid;
      const size_t k = hg.clampLayer(selLayer->heightLayerIdx);
      status += " " + hg.formatLayerLabel(static_cast<int>(k), myReadoutPrefs.englishUnits);
      status += " [Layer " + std::to_string(k + 1) + "/" + std::to_string(hg.layers.size()) + "]";
    } else if (selIsTHG) {
      const auto& th = *selLoaded->data.timeHeight;
      const size_t k = th.clampTimeIndex(selLayer->subTimeIdx);
      if (!selLayer->subtype.empty()) {
        status += " " + selLayer->subtype;
      }
      status += " | Sub: " + th.formatSubTimeHMS(static_cast<int>(k)) + "Z";
      status += " [" + std::to_string(k + 1) + "/" + std::to_string(th.numTimes) + "]";
    } else if (!selLayer->subtype.empty()) {
      status += " " + selLayer->subtype;
    }
    if (selLoaded) {
      if (!selLoaded->vcp.empty()) {
        status += " [VCP " + selLoaded->vcp + "]";
      }
    } else if (myData.isProductLoading(selLayer->sourceName, selLayer->currentRecord)) {
      status += " [Loading...]";
    }
    ImGui::TextUnformatted(status.c_str());
  } else {
    ImGui::TextDisabled("No product selected");
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();

  const float availW = ImGui::GetContentRegionAvail().x;
  const float actionsW = std::min(myUiMetrics.prodActionsW, std::max(72.0f, availW * 0.24f));
  const float listW = std::min(myUiMetrics.prodListW, std::max(110.0f, availW * 0.30f));

  // Left: Hide/Only/Delete + Opacity
  ImGui::BeginChild("##ctrl_actions", ImVec2(actionsW, 0.0f), false);
  if (selLayer) {
    bool hidden = !selLayer->visible;
    if (ImGui::Checkbox("Hide", &hidden)) selLayer->visible = !hidden;
    bool onlyVal = selLayer->only;
    if (ImGui::Checkbox("Only", &onlyVal)) {
      setProductOnly(*pane, pane->selectedProductIdx, onlyVal);
    }
    if (ImGui::Button("Delete", ImVec2(-1.0f, 0.0f))) {
      const int oldIdx = pane->selectedProductIdx;
      if (isPaneToolsPinnedTo(*pane, pane->products[oldIdx])) {
        unpinPaneToolsProduct(*pane);
      }
      pane->products.erase(pane->products.begin() + oldIdx);
      const int nextIdx = pane->products.empty()
        ? -1
        : std::min(oldIdx, static_cast<int>(pane->products.size()) - 1);
      selectProductInPane(*pane, nextIdx);
      ImGui::EndChild();
      return;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##opacity", &selLayer->opacity, 0.1f, 1.0f, "Op %.2f");
    if (selLoaded && selLoaded->data.kind == RgProductData::Kind::TimeHeightGrid) {
      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Checkbox("Chart##thg_cp", &pane->timeHeight.showChart);
      if (pane->timeHeight.showChart) {
        ImGui::Checkbox("Full##thg_cp", &pane->timeHeight.fullPaneMode);
        ImGui::Checkbox("Cursor##thg_cp", &pane->timeHeight.showSubTimeLine);
        ImGui::Checkbox("Sync Sub##thg_cp", &pane->timeHeight.syncSubTime);
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("When enabled, moving the Subtime bar or clicking the chart syncs Simtime and other products to the selected subtime.");
        }
      }
      if (ImGui::Button("Center##thg_cp", ImVec2(-1.0f, 0.0f))) {
        centerCameraOnProduct(*pane, *selLayer);
        syncOtherCameras(*pane);
      }
      if (ImGui::Button("Export...##thg_cp", ImVec2(-1.0f, 0.0f))) {
        ImGui::OpenPopup("##thg_cp_export_menu");
      }
      if (ImGui::BeginPopup("##thg_cp_export_menu")) {
        const bool canExportPng = pane->timeHeight.lastChartNoToolbarRect.valid();
        if (ImGui::MenuItem("Chart Screenshot (PNG)...", nullptr, false, canExportPng)) {
          openTimeHeightPngExportModal(*pane);
        }
        if (ImGui::MenuItem("Python / Matplotlib Figure (.py)...")) {
          openTimeHeightPythonExportModal(*pane);
        }
        ImGui::EndPopup();
      }
    }
    if (selLoaded && selLoaded->data.kind == RgProductData::Kind::DataTable) {
      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Checkbox("Table##dt_cp", &pane->dataTable.showTable);
      if (pane->dataTable.showTable) {
        ImGui::Checkbox("Full##dt_cp", &pane->dataTable.fullPaneMode);
        ImGui::Checkbox("Tracks##dt_cp", &pane->dataTable.showTracks);
        ImGui::Checkbox("Trend##dt_cp", &pane->dataTable.showTrendChart);
      }
      if (ImGui::Button("Center##dt_cp", ImVec2(-1.0f, 0.0f))) {
        centerCameraOnProduct(*pane, *selLayer);
        syncOtherCameras(*pane);
      }
      if (ImGui::Button("CSV##dt_cp", ImVec2(-1.0f, 0.0f))) {
        exportDataTableCsv(*pane, *selLoaded, *selLayer);
      }
    }
  }
  ImGui::EndChild();

  ImGui::SameLine();

  // Center: Source | Product list
  ImGui::BeginChild("##ctrl_list", ImVec2(listW, 0.0f), true);
  if (ImGui::BeginTable("##prod_table", 2,
                        ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                        ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 0.48f);
    ImGui::TableSetupColumn("Product", ImGuiTableColumnFlags_WidthStretch, 0.52f);
    ImGui::TableHeadersRow();

    int focusedRow = -1;
    for (size_t i = 0; i < pane->products.size(); ++i) {
      const auto& pl = pane->products[i];
      const bool isSel = (static_cast<int>(i) == pane->selectedProductIdx);
      std::string shortProd = myData.getShortName(pl.productName);
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(pl.sourceName.c_str(), isSel, ImGuiSelectableFlags_SpanAllColumns)) {
        selectProductInPane(*pane, static_cast<int>(i));
      }
      if (isSel) ImGui::SetItemDefaultFocus();
      if (ImGui::IsItemFocused()) focusedRow = static_cast<int>(i);
      ImGui::TableSetColumnIndex(1);
      const bool isPinned = isPaneToolsPinnedTo(*pane, pl);
      if (isPinned) {
        std::string pinnedLbl = shortProd + " [Pin]";
        ImGui::TextUnformatted(pinnedLbl.c_str());
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("Tools are pinned to this product");
        }
      } else {
        ImGui::TextUnformatted(shortProd.c_str());
      }
      ImGui::PopID();
    }
    if (focusedRow >= 0 &&
        myProdTableFocusedPaneId == pane->id &&
        myProdTableFocusedRow >= 0 &&
        focusedRow != myProdTableFocusedRow &&
        focusedRow != pane->selectedProductIdx) {
      selectProductInPane(*pane, focusedRow);
    }
    myProdTableFocusedRow = focusedRow;
    myProdTableFocusedPaneId = (focusedRow >= 0) ? pane->id : -1;
    ImGui::EndTable();
  }
  ImGui::EndChild();

  if (pane->selectedProductIdx >= 0 && pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
    selLayer = &pane->products[pane->selectedProductIdx];
  } else {
    selLayer = nullptr;
  }

  ImGui::SameLine();

  // Right: Time/Elevation 4x4 Matrix
  ImGui::BeginChild("##ctrl_matrix", ImVec2(0.0f, 0.0f), false);
  if (selLayer && selLayer->hasRecord) {
    NavInfo nav = myData.computeNavInfo(selLayer->sourceName, selLayer->productName,
                                        selLayer->subtype, selLayer->currentTime);
    const RgTime paneSimTime = effectivePaneSimTime(*pane);
    const bool engUnits = myReadoutPrefs.englishUnits;
    const ImGuiStyle& st = ImGui::GetStyle();

    const RgHeightGridData* hgPtr = (selIsLLHG && selLoaded) ? selLoaded->data.heightGrid.get() : nullptr;
    int hgCount = 0;
    int hgCur = 0;
    int hgStride = 1;
    bool hgHasUp = false;
    bool hgHasDown = false;
    int hgUpIdx = 0;
    int hgDownIdx = 0;

    if (hgPtr) {
      hgCount = static_cast<int>(hgPtr->layers.size());
      hgCur = static_cast<int>(hgPtr->clampLayer(selLayer->heightLayerIdx));
      hgStride = std::max(1, selLayer->heightLayerStride);
      hgHasUp = (hgCur + 1 < hgCount);
      hgHasDown = (hgCur > 0);
      hgUpIdx = hgHasUp ? std::min(hgCount - 1, hgCur + hgStride) : -1;
      hgDownIdx = hgHasDown ? std::max(0, hgCur - hgStride) : -1;

      const float rowW = ImGui::GetContentRegionAvail().x;
      const float stepLabelW = ImGui::CalcTextSize("Step").x + st.ItemInnerSpacing.x;
      const float stepComboW = std::max(54.0f * myUiMetrics.textScale, ImGui::CalcTextSize("5x").x + 28.0f * myUiMetrics.textScale);
      const float layerLabelW = ImGui::CalcTextSize("Layer").x + st.ItemInnerSpacing.x;
      const float sliderW = std::max(80.0f, rowW - layerLabelW - stepLabelW - stepComboW - st.ItemSpacing.x * 2.0f);

      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Layer");
      ImGui::SameLine(0.0f, st.ItemInnerSpacing.x);
      char layerFmt[64];
      std::snprintf(layerFmt, sizeof(layerFmt), "%d/%d (%s)",
                    hgCur + 1, hgCount, hgPtr->formatLayerLabel(hgCur, engUnits).c_str());
      int editIdx = hgCur;
      ImGui::SetNextItemWidth(sliderW);
      if (ImGui::SliderInt("##llhg_layer", &editIdx, 0, std::max(0, hgCount - 1), layerFmt)) {
        setLayerHeightIndex(*pane, pane->selectedProductIdx, editIdx, true);
        hgCur = static_cast<int>(hgPtr->clampLayer(selLayer->heightLayerIdx));
        hgHasUp = (hgCur + 1 < hgCount);
        hgHasDown = (hgCur > 0);
        hgUpIdx = hgHasUp ? std::min(hgCount - 1, hgCur + hgStride) : -1;
        hgDownIdx = hgHasDown ? std::max(0, hgCur - hgStride) : -1;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Drag or Ctrl+Click to jump to a 3D height layer");
      }

      ImGui::SameLine();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Step");
      ImGui::SameLine(0.0f, st.ItemInnerSpacing.x);
      static const int kStrideVals[] = { 1, 2, 3, 5 };
      static const char* kStrideLabels[] = { "1x", "2x", "3x", "5x" };
      int strideChoice = 0;
      for (int si = 0; si < 4; ++si) {
        if (hgStride == kStrideVals[si]) { strideChoice = si; break; }
      }
      ImGui::SetNextItemWidth(stepComboW);
      if (ImGui::Combo("##llhg_step", &strideChoice, kStrideLabels, 4)) {
        selLayer->heightLayerStride = kStrideVals[strideChoice];
        hgStride = selLayer->heightLayerStride;
        hgUpIdx = hgHasUp ? std::min(hgCount - 1, hgCur + hgStride) : -1;
        hgDownIdx = hgHasDown ? std::max(0, hgCur - hgStride) : -1;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Subsample step when navigating height layers with Up/Down controls or shortcuts");
      }
    }

    const RgTimeHeightData* thPtr = (selIsTHG && selLoaded) ? selLoaded->data.timeHeight.get() : nullptr;
    int thCur = 0;
    int pendingFileDir = 0;
    if (thPtr) {
      const int thCount = static_cast<int>(thPtr->numTimes);
      thCur = static_cast<int>(thPtr->clampTimeIndex(selLayer->subTimeIdx));
      int thStride = std::max(1, selLayer->subTimeStride);

      const float rowW = ImGui::GetContentRegionAvail().x;
      const float stepLabelW = ImGui::CalcTextSize("Step").x + st.ItemInnerSpacing.x;
      const float stepComboW = std::max(54.0f * myUiMetrics.textScale, ImGui::CalcTextSize("5x").x + 28.0f * myUiMetrics.textScale);
      const float subLabelW = ImGui::CalcTextSize("Subtime").x + st.ItemInnerSpacing.x;
      const float fileBtnW = std::max(28.0f * myUiMetrics.textScale, ImGui::GetFrameHeight() + 6.0f);
      const float sliderW = std::max(70.0f, rowW - subLabelW - fileBtnW * 2.0f - stepLabelW - stepComboW - st.ItemSpacing.x * 4.0f);

      int pendingSubIdx = -1;

      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Subtime");
      ImGui::SameLine(0.0f, st.ItemInnerSpacing.x);

      ImGui::BeginDisabled(!nav.prevTime.valid);
      if (ImGui::Button("|<##thg_file_prev", ImVec2(fileBtnW, 0.0f))) {
        pendingFileDir = -1;
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (nav.prevTime.valid) {
          ImGui::SetTooltip("Jump to previous TimeHeightGrid file: %s",
                            wg_DataManager::formatTimeFull(nav.prevTime.entry.time).c_str());
        } else {
          ImGui::SetTooltip("Previous TimeHeightGrid file (None)");
        }
      }

      ImGui::SameLine();
      char subFmt[96];
      std::snprintf(subFmt, sizeof(subFmt), "%d/%d (%s)",
                    thCur + 1, thCount,
                    thPtr->formatSubTimeLabel(thCur, pane->timeHeight.relativeTimeAxis).c_str());
      int editIdx = thCur;
      ImGui::SetNextItemWidth(sliderW);
      if (ImGui::SliderInt("##thg_subtime", &editIdx, 0, std::max(0, thCount - 1), subFmt)) {
        pendingSubIdx = editIdx;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Drag or Ctrl+Click to choose a subtime inside this TimeHeightGrid file");
      }

      ImGui::SameLine();
      ImGui::BeginDisabled(!nav.nextTime.valid);
      if (ImGui::Button(">|##thg_file_next", ImVec2(fileBtnW, 0.0f))) {
        pendingFileDir = 1;
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (nav.nextTime.valid) {
          ImGui::SetTooltip("Jump to next TimeHeightGrid file: %s",
                            wg_DataManager::formatTimeFull(nav.nextTime.entry.time).c_str());
        } else {
          ImGui::SetTooltip("Next TimeHeightGrid file (None)");
        }
      }

      ImGui::SameLine();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Step");
      ImGui::SameLine(0.0f, st.ItemInnerSpacing.x);
      static const int kThStrideVals[] = { 1, 2, 3, 5 };
      static const char* kThStrideLabels[] = { "1x", "2x", "3x", "5x" };
      int strideChoice = 0;
      for (int si = 0; si < 4; ++si) {
        if (thStride == kThStrideVals[si]) { strideChoice = si; break; }
      }
      ImGui::SetNextItemWidth(stepComboW);
      if (ImGui::Combo("##thg_step", &strideChoice, kThStrideLabels, 4)) {
        selLayer->subTimeStride = kThStrideVals[strideChoice];
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Subsample step when clicking Prev/Next or pressing [ / ]");
      }

      if (pendingSubIdx >= 0) {
        setLayerSubTimeIndex(*pane, pane->selectedProductIdx, pendingSubIdx,
                             pane->timeHeight.syncSubTime, true);
        thCur = static_cast<int>(thPtr->clampTimeIndex(selLayer->subTimeIdx));
      } else if (pendingFileDir < 0 && nav.prevTime.valid) {
        gotoTimeHeightFile(*pane, pane->selectedProductIdx, nav.prevTime.entry,
                           SubTimeSnapMode::Nearest, nav.prevTime.entry.time);
        nav = myData.computeNavInfo(selLayer->sourceName, selLayer->productName,
                                    selLayer->subtype, selLayer->currentTime);
      } else if (pendingFileDir > 0 && nav.nextTime.valid) {
        gotoTimeHeightFile(*pane, pane->selectedProductIdx, nav.nextTime.entry,
                           SubTimeSnapMode::Nearest, nav.nextTime.entry.time);
        nav = myData.computeNavInfo(selLayer->sourceName, selLayer->productName,
                                    selLayer->subtype, selLayer->currentTime);
      }
    }

    const TimeHeightStepInfo thStep = thPtr ? computeTimeHeightStepInfo(*selLayer, nav) : TimeHeightStepInfo{};

    const float availH = ImGui::GetContentRegionAvail().y;
    const float fitBtnH = std::floor((availH - st.CellPadding.y * 8.0f) / 4.0f);
    const float btnH = std::max(myUiMetrics.frameH, std::min(myUiMetrics.navBtnH, fitBtnH));
    const ImVec2 btnSz(-1.0f, btnH);
    const float navIconSz = (myUiMetrics.textScale >= 1.95f && (btnH - 6.0f) >= 32.0f)
      ? 32.0f : 16.0f;

    auto drawGreenBtn = [&](const char* id, IconId icon, const char* label,
                            bool enabled, bool isOld, const ImVec2& sz,
                            const char* tooltip) -> bool {
      if (enabled) {
        ImVec4 col = isOld ? ImVec4(0.65f, 0.65f, 0.25f, 1.0f) : ImVec4(0.28f, 0.68f, 0.30f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, col);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(col.x + 0.1f, col.y + 0.1f, col.z + 0.1f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                              ImVec4(std::max(0.0f, col.x - 0.08f),
                                     std::max(0.0f, col.y - 0.08f),
                                     std::max(0.0f, col.z - 0.08f), 1.0f));
      }
      bool clicked = drawNavIconButton(id, myIcons, icon, label, sz, enabled, navIconSz, tooltip, true);
      if (enabled) ImGui::PopStyleColor(3);
      return clicked;
    };

    auto formatLatestSubTip = [](const NavResult& res, const char* noneTip) -> std::string {
      if (!res.valid) return noneTip;
      return wg_DataManager::formatTimeFull(res.entry.time) + " " + res.entry.subtype +
             (res.isOld ? " is in a previous volume" : " is in the current volume");
    };

    auto gotoLatestAndHeight = [&](int targetIdx) {
      if (!hgPtr || targetIdx < 0 || targetIdx >= hgCount) return;
      const double targetKm = static_cast<double>(hgPtr->heightsKm[static_cast<size_t>(targetIdx)]);
      selLayer->heightLayerIdx = targetIdx;
      selLayer->targetHeightKm = targetKm;
      selLayer->hasTargetHeightKm = true;
      if (nav.latestTime.valid) {
        gotoRecord(*pane, pane->selectedProductIdx, nav.latestTime.entry, NavKind::Time);
      }
      if (pane->selectedProductIdx >= 0 && pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
        setLayerHeightIndex(*pane, pane->selectedProductIdx, targetIdx, true);
      }
    };

    if (ImGui::BeginTable("##nav_4x4", 4, ImGuiTableFlags_SizingStretchSame)) {
      // Row 1: [ ] | [nextSubtype] | [ ] | [latestNextSubtype]
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(1);
      if (hgPtr) {
        std::string nextSubText = hgHasUp ? hgPtr->formatLayerLabel(hgUpIdx, engUnits) : "None";
        std::string nextSubTip = hgHasUp
          ? ("Higher height layer: " + nextSubText + " (L" + std::to_string(hgUpIdx + 1) + "/" + std::to_string(hgCount) +
             ", step " + std::to_string(hgStride) + "x)")
          : "Higher height layer (None)";
        if (drawNavIconButton("##ns", myIcons, IconId::NavUp, nextSubText.c_str(), btnSz,
                              hgHasUp, navIconSz, nextSubTip.c_str()) && hgHasUp) {
          setLayerHeightIndex(*pane, pane->selectedProductIdx, hgUpIdx, true);
        }
      } else {
        std::string nextSubText = nav.nextSubtype.valid ? nav.nextSubtype.entry.subtype : "None";
        std::string nextSubTip = nav.nextSubtype.valid
          ? ("Higher elevation: " + wg_DataManager::formatTimeFull(nav.nextSubtype.entry.time) +
             " " + nav.nextSubtype.entry.subtype)
          : "Higher elevation (None)";
        if (drawNavIconButton("##ns", myIcons, IconId::NavUp, nextSubText.c_str(), btnSz,
                              nav.nextSubtype.valid, navIconSz, nextSubTip.c_str()) &&
            nav.nextSubtype.valid) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.nextSubtype.entry, NavKind::SubUp);
        }
      }

      ImGui::TableSetColumnIndex(3);
      if (hgPtr) {
        const bool lOk = hgHasUp && selLayer->hasRecord;
        std::string lNextText = lOk ? hgPtr->formatLayerLabel(hgUpIdx, engUnits) : "None";
        std::string lNextTip = lOk
          ? ("Latest time at " + lNextText + " (L" + std::to_string(hgUpIdx + 1) + "/" + std::to_string(hgCount) + ")")
          : "Latest higher height layer (None)";
        if (drawGreenBtn("##lns", IconId::ProdNavLatest, lNextText.c_str(),
                         lOk, false, btnSz, lNextTip.c_str()) && lOk) {
          gotoLatestAndHeight(hgUpIdx);
        }
      } else {
        std::string lNextText = nav.latestNextSubtype.valid ? nav.latestNextSubtype.entry.subtype : "None";
        std::string lNextTip = formatLatestSubTip(nav.latestNextSubtype, "Latest higher elevation (None)");
        IconId lNextIcon = (nav.latestNextSubtype.valid && nav.latestNextSubtype.isOld)
          ? IconId::ProdNavLatestOld : IconId::ProdNavLatest;
        if (drawGreenBtn("##lns", lNextIcon, lNextText.c_str(),
                         nav.latestNextSubtype.valid, nav.latestNextSubtype.isOld,
                         btnSz, lNextTip.c_str())) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.latestNextSubtype.entry, NavKind::SubUpLatest);
        }
      }

      // Row 2: [prevTime] | [Sync / Synced] | [nextTime] | [latestTime]
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      if (thStep.active) {
        std::string prevTText = thStep.canPrev ? wg_DataManager::formatTimeHMS(thStep.prevDisplayTime) : "None";
        std::string prevTTip;
        if (!thStep.canPrev) {
          prevTTip = "Previous time (None)";
        } else if (thStep.prevIsFileRollover) {
          prevTTip = "Previous file: " + wg_DataManager::formatTimeFull(thStep.prevDisplayTime);
        } else {
          prevTTip = "Previous subtime (-" + std::to_string(thStep.stride) + "x): " +
                     wg_DataManager::formatTimeFull(thStep.prevDisplayTime);
        }
        if (drawNavIconButton("##pt", myIcons, IconId::ProdNavLeft, prevTText.c_str(), btnSz,
                              thStep.canPrev, navIconSz, prevTTip.c_str()) &&
            thStep.canPrev) {
          stepSelectedLayerTime(*pane, -1);
        }
      } else {
        std::string prevTText = nav.prevTime.valid ? wg_DataManager::formatTimeHMS(nav.prevTime.entry.time) : "None";
        std::string prevTTip = nav.prevTime.valid
          ? ("Previous time: " + wg_DataManager::formatTimeFull(nav.prevTime.entry.time))
          : "Previous time (None)";
        if (drawNavIconButton("##pt", myIcons, IconId::ProdNavLeft, prevTText.c_str(), btnSz,
                              nav.prevTime.valid, navIconSz, prevTTip.c_str()) &&
            nav.prevTime.valid) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.prevTime.entry, NavKind::Time);
        }
      }

      ImGui::TableSetColumnIndex(1);
      const RgTime layerSyncTime = thStep.active ? thStep.curSubTime : selLayer->currentTime;
      const bool canSync = (layerSyncTime != paneSimTime);
      std::string curTText = canSync
        ? wg_DataManager::formatTimeHMS(layerSyncTime)
        : std::string("Synced");
      std::string syncTip = canSync
        ? ((thStep.active ? "Sync display Simtime to subtime " : "Sync display Simtime to ") +
           wg_DataManager::formatTimeFull(layerSyncTime))
        : "Synced to display Simtime";
      ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_TitleBgActive));
      if (drawNavIconButton("##ct", myIcons, IconId::ProdNavSync, curTText.c_str(), btnSz,
                            canSync, navIconSz, syncTip.c_str()) &&
          canSync) {
        syncPaneToSelectedLayer(*pane);
      }
      ImGui::PopStyleColor();

      ImGui::TableSetColumnIndex(2);
      if (thStep.active) {
        std::string nextTText = thStep.canNext ? wg_DataManager::formatTimeHMS(thStep.nextDisplayTime) : "None";
        std::string nextTTip;
        if (!thStep.canNext) {
          nextTTip = "Next time (None)";
        } else if (thStep.nextIsFileRollover) {
          nextTTip = "Next file: " + wg_DataManager::formatTimeFull(thStep.nextDisplayTime);
        } else {
          nextTTip = "Next subtime (+" + std::to_string(thStep.stride) + "x): " +
                     wg_DataManager::formatTimeFull(thStep.nextDisplayTime);
        }
        if (drawNavIconButton("##nt", myIcons, IconId::ProdNavRight, nextTText.c_str(), btnSz,
                              thStep.canNext, navIconSz, nextTTip.c_str(), true) &&
            thStep.canNext) {
          stepSelectedLayerTime(*pane, 1);
        }
      } else {
        std::string nextTText = nav.nextTime.valid ? wg_DataManager::formatTimeHMS(nav.nextTime.entry.time) : "None";
        std::string nextTTip = nav.nextTime.valid
          ? ("Next time: " + wg_DataManager::formatTimeFull(nav.nextTime.entry.time))
          : "Next time (None)";
        if (drawNavIconButton("##nt", myIcons, IconId::ProdNavRight, nextTText.c_str(), btnSz,
                              nav.nextTime.valid, navIconSz, nextTTip.c_str(), true) &&
            nav.nextTime.valid) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.nextTime.entry, NavKind::Time);
        }
      }

      ImGui::TableSetColumnIndex(3);
      if (thStep.active) {
        std::string latTText = thStep.canLatest ? wg_DataManager::formatTimeHMS(thStep.latestDisplayTime) : "None";
        std::string latTTip = thStep.canLatest
          ? ("Latest time: " + wg_DataManager::formatTimeFull(thStep.latestDisplayTime))
          : "Already at latest time";
        if (drawGreenBtn("##lt", IconId::ProdNavLatest, latTText.c_str(),
                         thStep.canLatest, false, btnSz, latTTip.c_str())) {
          stepSelectedLayerTime(*pane, 999);
        }
      } else {
        std::string latTText = nav.latestTime.valid ? wg_DataManager::formatTimeHMS(nav.latestTime.entry.time) : "None";
        std::string latTTip = nav.latestTime.valid
          ? ("Latest time: " + wg_DataManager::formatTimeFull(nav.latestTime.entry.time))
          : "Already at latest time";
        if (drawGreenBtn("##lt", IconId::ProdNavLatest, latTText.c_str(),
                         nav.latestTime.valid, false, btnSz, latTTip.c_str())) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.latestTime.entry, NavKind::Time);
        }
      }

      // Row 3: [JumpTo] | [prevSubtype] | [ ] | [latestPrevSubtype]
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      if (ImGui::Button("JumpTo", btnSz)) {
        jumpToProductCenter(*pane, pane->selectedProductIdx);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Center camera on DataType");
      }

      ImGui::TableSetColumnIndex(1);
      if (hgPtr) {
        std::string prevSubText = hgHasDown ? hgPtr->formatLayerLabel(hgDownIdx, engUnits) : "None";
        std::string prevSubTip = hgHasDown
          ? ("Lower height layer: " + prevSubText + " (L" + std::to_string(hgDownIdx + 1) + "/" + std::to_string(hgCount) +
             ", step " + std::to_string(hgStride) + "x)")
          : "Lower height layer (None)";
        if (drawNavIconButton("##ps", myIcons, IconId::NavDown, prevSubText.c_str(), btnSz,
                              hgHasDown, navIconSz, prevSubTip.c_str()) && hgHasDown) {
          setLayerHeightIndex(*pane, pane->selectedProductIdx, hgDownIdx, true);
        }
      } else {
        std::string prevSubText = nav.prevSubtype.valid ? nav.prevSubtype.entry.subtype : "None";
        std::string prevSubTip = nav.prevSubtype.valid
          ? ("Lower elevation: " + wg_DataManager::formatTimeFull(nav.prevSubtype.entry.time) +
             " " + nav.prevSubtype.entry.subtype)
          : "Lower elevation (None)";
        if (drawNavIconButton("##ps", myIcons, IconId::NavDown, prevSubText.c_str(), btnSz,
                              nav.prevSubtype.valid, navIconSz, prevSubTip.c_str()) &&
            nav.prevSubtype.valid) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.prevSubtype.entry, NavKind::SubDown);
        }
      }

      ImGui::TableSetColumnIndex(3);
      if (hgPtr) {
        const bool lOk = hgHasDown && selLayer->hasRecord;
        std::string lPrevText = lOk ? hgPtr->formatLayerLabel(hgDownIdx, engUnits) : "None";
        std::string lPrevTip = lOk
          ? ("Latest time at " + lPrevText + " (L" + std::to_string(hgDownIdx + 1) + "/" + std::to_string(hgCount) + ")")
          : "Latest lower height layer (None)";
        if (drawGreenBtn("##lps", IconId::ProdNavLatest, lPrevText.c_str(),
                         lOk, false, btnSz, lPrevTip.c_str()) && lOk) {
          gotoLatestAndHeight(hgDownIdx);
        }
      } else {
        std::string lPrevText = nav.latestPrevSubtype.valid ? nav.latestPrevSubtype.entry.subtype : "None";
        std::string lPrevTip = formatLatestSubTip(nav.latestPrevSubtype, "Latest lower elevation (None)");
        IconId lPrevIcon = (nav.latestPrevSubtype.valid && nav.latestPrevSubtype.isOld)
          ? IconId::ProdNavLatestOld : IconId::ProdNavLatest;
        if (drawGreenBtn("##lps", lPrevIcon, lPrevText.c_str(),
                         nav.latestPrevSubtype.valid, nav.latestPrevSubtype.isOld,
                         btnSz, lPrevTip.c_str())) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.latestPrevSubtype.entry, NavKind::SubDownLatest);
        }
      }

      // Row 4: [Loop] | [baseSubtype] | [ ] | [latestBaseSubtype]
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      const bool isLooping = pane->looping;
      if (isLooping) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
      }
      if (drawNavIconButton("##prod_loop", myIcons, IconId::Loop, "Loop", btnSz, true, navIconSz,
                            isLooping ? "Pause loop (Space)" : "Play loop (Space)")) {
        pane->looping = !pane->looping;
      }
      if (isLooping) {
        ImGui::GetWindowDrawList()->AddRect(
          ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
          ImGui::GetColorU32(ImGuiCol_CheckMark), st.FrameRounding);
        ImGui::PopStyleColor();
      }

      ImGui::TableSetColumnIndex(1);
      if (hgPtr) {
        const bool hasBase = (hgCount > 0);
        std::string baseSubText = hasBase ? hgPtr->formatLayerLabel(0, engUnits) : "None";
        std::string baseSubTip = hasBase
          ? ("Lowest height layer: " + baseSubText + " (L1/" + std::to_string(hgCount) + ")")
          : "Lowest height layer (None)";
        if (drawNavIconButton("##bs", myIcons, IconId::NavBase, baseSubText.c_str(), btnSz,
                              hasBase, navIconSz, baseSubTip.c_str()) && hasBase) {
          setLayerHeightIndex(*pane, pane->selectedProductIdx, 0, true);
        }
      } else {
        std::string baseSubText = nav.baseSubtype.valid ? nav.baseSubtype.entry.subtype : "None";
        std::string baseSubTip = nav.baseSubtype.valid
          ? ("Lowest elevation: " + wg_DataManager::formatTimeFull(nav.baseSubtype.entry.time) +
             " " + nav.baseSubtype.entry.subtype)
          : "Lowest elevation (None)";
        if (drawNavIconButton("##bs", myIcons, IconId::NavBase, baseSubText.c_str(), btnSz,
                              nav.baseSubtype.valid, navIconSz, baseSubTip.c_str()) &&
            nav.baseSubtype.valid) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.baseSubtype.entry, NavKind::SubBase);
        }
      }

      ImGui::TableSetColumnIndex(3);
      if (hgPtr) {
        const bool lOk = (hgCount > 0) && selLayer->hasRecord;
        std::string lBaseText = lOk ? hgPtr->formatLayerLabel(0, engUnits) : "None";
        std::string lBaseTip = lOk
          ? ("Latest time at " + lBaseText + " (L1/" + std::to_string(hgCount) + ")")
          : "Latest lowest height layer (None)";
        if (drawGreenBtn("##lbs", IconId::ProdNavLatest, lBaseText.c_str(),
                         lOk, false, btnSz, lBaseTip.c_str()) && lOk) {
          gotoLatestAndHeight(0);
        }
      } else {
        std::string lBaseText = nav.latestBaseSubtype.valid ? nav.latestBaseSubtype.entry.subtype : "None";
        std::string lBaseTip = formatLatestSubTip(nav.latestBaseSubtype, "Latest lowest elevation (None)");
        IconId lBaseIcon = (nav.latestBaseSubtype.valid && nav.latestBaseSubtype.isOld)
          ? IconId::ProdNavLatestOld : IconId::ProdNavLatest;
        if (drawGreenBtn("##lbs", lBaseIcon, lBaseText.c_str(),
                         nav.latestBaseSubtype.valid, nav.latestBaseSubtype.isOld,
                         btnSz, lBaseTip.c_str())) {
          gotoRecord(*pane, pane->selectedProductIdx, nav.latestBaseSubtype.entry, NavKind::SubBaseLatest);
        }
      }

      ImGui::EndTable();
    }
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("Select a product to navigate times and elevations.");
    ImGui::PopStyleColor();
  }
  ImGui::EndChild();
}

void wg_App::drawCameraTab(DisplayPane* pane)
{
  if (!pane) {
    ImGui::TextDisabled("No active display pane.");
    return;
  }

  const ImGuiStyle& st = ImGui::GetStyle();
  const float availW = ImGui::GetContentRegionAvail().x;
  const float availH = ImGui::GetContentRegionAvail().y;
  const bool splitCols = (availW >= 580.0f * myUiMetrics.textScale);
  const float leftW = splitCols
    ? std::clamp(availW * 0.44f, 260.0f * myUiMetrics.textScale, 500.0f * myUiMetrics.textScale)
    : 0.0f;
  const float leftH = splitCols
    ? 0.0f
    : std::min(availH * 0.55f, 180.0f * myUiMetrics.textScale);

  auto btnW = [&](const char* lbl) -> float {
    return ImGui::CalcTextSize(lbl).x + st.FramePadding.x * 2.0f;
  };
  auto drawHoverTip = [](const char* tip) {
    if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
      ImGui::SetTooltip("%s", tip);
    }
  };

  ImGui::BeginChild("##camera_wrap", ImVec2(leftW, leftH), true);
  ImGui::Text("Camera (%s)", pane->title.c_str());
  const char* hintTxt = "Sliders: drag or Ctrl+Click to type";
  const float hintW = ImGui::CalcTextSize(hintTxt).x;
  const float hdrCurRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
  const float hdrMaxRight = ImGui::GetWindowContentRegionMax().x;
  if (hdrCurRight + st.ItemSpacing.x + hintW <= hdrMaxRight) {
    ImGui::SameLine(hdrMaxRight - hintW);
    ImGui::TextDisabled("%s", hintTxt);
  }
  ImGui::Separator();

  double lon = 0.0, lat = 0.0, htKm = 0.0, rotRad = 0.0, tiltRad = 0.0;
  pane->camera.getCamera(lon, lat, htKm, rotRad, tiltRad);
  double rotDeg = radToDeg(rotRad);
  double tiltDeg = radToDeg(tiltRad);

  const float camAvailW = ImGui::GetContentRegionAvail().x;
  const float maxLabelW = std::max({
    ImGui::CalcTextSize("Lat (deg)").x,
    ImGui::CalcTextSize("Lon (deg)").x,
    ImGui::CalcTextSize("Height (km)").x,
    ImGui::CalcTextSize("Rotate (deg)").x,
    ImGui::CalcTextSize("Tilt (deg)").x
  });
  const float maxSliderW = std::max(myUiMetrics.camInputW * 2.0f, 320.0f * myUiMetrics.textScale);
  const float minSliderW = std::ceil(std::max(
    96.0f * myUiMetrics.textScale,
    ImGui::CalcTextSize("-180.0000").x + st.FramePadding.x * 2.0f + 16.0f));
  const float minCoordInputW = std::ceil(std::max(
    136.0f * myUiMetrics.textScale,
    ImGui::CalcTextSize("-180.0000").x +
    st.FramePadding.x * 2.0f +
    (myUiMetrics.frameH + st.ItemInnerSpacing.x) * 2.0f + 10.0f));
  const float minControlW = std::max(minSliderW, minCoordInputW);
  const float twoColCellOverhead = st.CellPadding.x * 4.0f + st.ItemInnerSpacing.x * 2.0f + 8.0f;
  const bool fitsTwoCols = (camAvailW >= 2.0f * (minControlW + maxLabelW) + twoColCellOverhead);
  const int cols = fitsTwoCols ? 2 : 1;

  bool changed = false;
  bool rotOrTiltChanged = false;
  bool sliderActive = false;
  if (ImGui::BeginTable("##cam_grid", cols, ImGuiTableFlags_SizingStretchSame)) {
    auto cellItemW = [&]() -> float {
      return std::min(maxSliderW,
                      std::max(minControlW, ImGui::GetContentRegionAvail().x - maxLabelW - st.ItemInnerSpacing.x));
    };

    const double latMin = -89.4;
    const double latMax = 89.4;
    const double htMin = 1.0;
    const double htMax = earthRadiusKm() * 3.0;
    const double rotMin = 0.0;
    const double rotMax = 360.0;
    const double tiltMin = 0.0;
    const double tiltMax = 87.0;
    const ImGuiSliderFlags baseFlags = ImGuiSliderFlags_NoRoundToFormat;

    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::SetNextItemWidth(cellItemW());
    if (ImGui::InputDouble("Lat (deg)##cam_lat", &lat, 0.1, 1.0, "%.4f")) {
      lat = std::clamp(lat, latMin, latMax);
      changed = true;
    }
    drawHoverTip("Camera target latitude (-89.4 to 89.4 deg).\nType a value or use -/+ (Ctrl+click for 1.0 deg step).");

    if (cols == 2) {
      ImGui::TableSetColumnIndex(1);
    } else {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
    }
    ImGui::SetNextItemWidth(cellItemW());
    if (ImGui::InputDouble("Lon (deg)##cam_lon", &lon, 0.1, 1.0, "%.4f")) {
      lon = std::fmod(lon, 360.0);
      while (lon <= -180.0) lon += 360.0;
      while (lon > 180.0) lon -= 360.0;
      changed = true;
    }
    drawHoverTip("Camera target longitude (-180 to 180 deg).\nType a value or use -/+ (Ctrl+click for 1.0 deg step).");

    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::SetNextItemWidth(cellItemW());
    if (ImGui::SliderScalar("Height (km)##cam_ht", ImGuiDataType_Double, &htKm, &htMin, &htMax, "%.1f",
                            baseFlags | ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {
      htKm = std::clamp(htKm, htMin, htMax);
      changed = true;
    }
    sliderActive |= ImGui::IsItemActive();
    drawHoverTip("Camera height above Earth (logarithmic scale, km).\nDrag to adjust or Ctrl+Click to type.");

    if (cols == 2) {
      ImGui::TableSetColumnIndex(1);
    } else {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
    }
    ImGui::SetNextItemWidth(cellItemW());
    if (ImGui::SliderScalar("Rotate (deg)##cam_rot", ImGuiDataType_Double, &rotDeg, &rotMin, &rotMax, "%.1f",
                            baseFlags)) {
      rotDeg = std::fmod(rotDeg, 360.0);
      if (rotDeg < 0.0) rotDeg += 360.0;
      rotRad = degToRad(rotDeg);
      changed = true;
      rotOrTiltChanged = true;
    }
    sliderActive |= ImGui::IsItemActive();
    drawHoverTip("Camera azimuth rotation (0 to 360 deg).\nDrag to adjust or Ctrl+Click to type.");

    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::SetNextItemWidth(cellItemW());
    if (ImGui::SliderScalar("Tilt (deg)##cam_tilt", ImGuiDataType_Double, &tiltDeg, &tiltMin, &tiltMax, "%.1f",
                            baseFlags | ImGuiSliderFlags_AlwaysClamp)) {
      tiltDeg = std::clamp(tiltDeg, tiltMin, tiltMax);
      tiltRad = degToRad(tiltDeg);
      changed = true;
      rotOrTiltChanged = true;
    }
    sliderActive |= ImGui::IsItemActive();
    drawHoverTip("Camera tilt from vertical (0 to 87 deg).\nDrag to adjust or Ctrl+Click to type.");
    ImGui::EndTable();
  }

  if (changed) {
    pane->camera.goToLocation(lon, lat, htKm, rotRad, tiltRad);
    const double curRot = pane->camera.rotateRad();
    const bool rotIsZero = (curRot <= 1e-4) || ((2.0 * M_PI - curRot) <= 1e-4);
    const bool tiltIsZero = (pane->camera.tiltRad() <= 1e-4);
    if (rotOrTiltChanged && rotIsZero && tiltIsZero) {
      setPaneFlatProjection(*pane, true);
    } else {
      checkAutoExitFlatOnTilt(*pane);
      syncOtherCameras(*pane);
    }
  }
  if (sliderActive) {
    notifyPaneCompassMoving(*pane, true);
  } else if (changed) {
    notifyPaneCompassMoving(*pane, false, 0.35f);
  }

  auto sameLineIfFits = [&](float nextItemW) {
    const float curRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const float maxRight = ImGui::GetWindowContentRegionMax().x;
    if (curRight + st.ItemSpacing.x + nextItemW <= maxRight) {
      ImGui::SameLine();
    }
  };

  ImGui::Spacing();
  bool flat = pane->flatProjection;
  if (ImGui::Checkbox("Plan View (Flat 2D)", &flat)) {
    setPaneFlatProjection(*pane, flat);
  }
  drawHoverTip("Toggle flat 2D plan view (resets tilt/rotation) vs 3D spherical globe (Numpad 5).");
  const bool hasSel = (pane->selectedProductIdx >= 0 &&
                       pane->selectedProductIdx < static_cast<int>(pane->products.size()));
  sameLineIfFits(btnW("Center on Active Product"));
  ImGui::BeginDisabled(!hasSel);
  if (ImGui::Button("Center on Active Product") && hasSel) {
    jumpToProductCenter(*pane, pane->selectedProductIdx);
  }
  ImGui::EndDisabled();

  ImGui::EndChild();

  if (splitCols) {
    ImGui::SameLine();
  }

  // Right / bottom panel: Saved Camera Waypoints (Bookmarks)
  ImGui::BeginChild("##cam_views_wrap", ImVec2(0.0f, 0.0f), true);
  ImGui::Text("Saved Waypoints (%zu)", myCameraBookmarks.size());
  const char* viewsHint = "Double-click to jump";
  const float viewsHintW = ImGui::CalcTextSize(viewsHint).x;
  const float viewsCurRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
  const float viewsMaxRight = ImGui::GetWindowContentRegionMax().x;
  if (viewsCurRight + st.ItemSpacing.x + viewsHintW <= viewsMaxRight) {
    ImGui::SameLine(viewsMaxRight - viewsHintW);
    ImGui::TextDisabled("%s", viewsHint);
  }
  ImGui::Separator();

  // Add / Update row
  std::string rawName(myCameraViewNameBuf);
  size_t firstNonSp = 0;
  while (firstNonSp < rawName.size() &&
         std::isspace(static_cast<unsigned char>(rawName[firstNonSp]))) {
    ++firstNonSp;
  }
  size_t lastNonSp = rawName.size();
  while (lastNonSp > firstNonSp &&
         std::isspace(static_cast<unsigned char>(rawName[lastNonSp - 1]))) {
    --lastNonSp;
  }
  const std::string trimmedName = rawName.substr(firstNonSp, lastNonSp - firstNonSp);

  int existingIdx = -1;
  for (size_t i = 0; i < myCameraBookmarks.size(); ++i) {
    if (myCameraBookmarks[i].name == trimmedName) {
      existingIdx = static_cast<int>(i);
      break;
    }
  }

  const float saveBtnW = std::max(btnW("Add"), btnW("Update")) + 6.0f;
  ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x - saveBtnW - st.ItemSpacing.x));
  const bool enterPressed = ImGui::InputTextWithHint(
    "##cam_view_name", "Waypoint name...", myCameraViewNameBuf, sizeof(myCameraViewNameBuf),
    ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  ImGui::BeginDisabled(trimmedName.empty());
  const char* saveLbl = (existingIdx >= 0) ? "Update##cam_view_save" : "Add##cam_view_save";
  const bool saveClicked = ImGui::Button(saveLbl, ImVec2(saveBtnW, 0.0f));
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip(existingIdx >= 0
      ? "Overwrite existing waypoint '%s' with the current camera."
      : "Save the current camera position as a new waypoint.",
      trimmedName.c_str());
  }
  if ((saveClicked || enterPressed) && !trimmedName.empty()) {
    saveCameraBookmark(*pane, trimmedName);
  }

  // Middle scrollable table of saved camera waypoints
  const float footerH = myUiMetrics.frameH + st.ItemSpacing.y;
  const float tableH = std::max(myUiMetrics.frameH * 2.5f, ImGui::GetContentRegionAvail().y - footerH);

  if (myCameraBookmarks.empty()) {
    ImGui::BeginChild("##cam_views_empty", ImVec2(0.0f, tableH), true);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("No saved camera waypoints yet. Enter a name above and click Add to save the current camera position.");
    ImGui::PopStyleColor();
    ImGui::EndChild();
  } else {
    if (ImGui::BeginTable("##cam_views_tbl", 2,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                          ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                          ImVec2(0.0f, tableH))) {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.26f);
      ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthStretch, 0.74f);
      ImGui::TableHeadersRow();

      int pendingJumpIdx = -1;
      int pendingUpdateIdx = -1;
      int pendingRemoveIdx = -1;
      int focusedRow = -1;

      for (int i = 0; i < static_cast<int>(myCameraBookmarks.size()); ++i) {
        const auto& bm = myCameraBookmarks[static_cast<size_t>(i)];
        const bool isSel = (i == mySelectedCameraViewIdx);

        ImGui::TableNextRow();
        ImGui::PushID(i);
        ImGui::TableSetColumnIndex(0);
        if (ImGui::Selectable(bm.name.c_str(), isSel,
                              ImGuiSelectableFlags_SpanAllColumns |
                              ImGuiSelectableFlags_AllowDoubleClick)) {
          selectCameraBookmark(i);
          if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            pendingJumpIdx = i;
          }
        }
        if (isSel) ImGui::SetItemDefaultFocus();
        if (ImGui::IsItemFocused()) focusedRow = i;

        if (ImGui::BeginPopupContextItem("##cam_view_ctx")) {
          selectCameraBookmark(i);
          if (ImGui::MenuItem("Jump to Waypoint")) {
            pendingJumpIdx = i;
          }
          if (ImGui::MenuItem("Update to Current Camera")) {
            pendingUpdateIdx = i;
          }
          ImGui::Separator();
          if (ImGui::MenuItem("Remove")) {
            pendingRemoveIdx = i;
          }
          ImGui::EndPopup();
        } else if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip(
            "%s\nLat: %.4f deg, Lon: %.4f deg\nHeight: %.1f km\nRotate: %.1f deg, Tilt: %.1f deg (%s)\nDouble-click to jump.",
            bm.name.c_str(), bm.latitude, bm.longitude, bm.viewHeightKm,
            radToDeg(bm.rotateRad), radToDeg(bm.tiltRad),
            bm.flatProjection ? "Flat" : "3D");
        }

        ImGui::TableSetColumnIndex(1);
        char locBuf[96];
        if (bm.flatProjection) {
          std::snprintf(locBuf, sizeof(locBuf), "%.2f, %.2f, %.0f km (Flat)",
                        bm.latitude, bm.longitude, bm.viewHeightKm);
        } else {
          int bmRotDeg = static_cast<int>(std::lround(radToDeg(bm.rotateRad))) % 360;
          if (bmRotDeg < 0) bmRotDeg += 360;
          const int bmTiltDeg = static_cast<int>(std::lround(radToDeg(bm.tiltRad)));
          std::snprintf(locBuf, sizeof(locBuf), "%.2f, %.2f, %.0f km (3D R:%d T:%d)",
                        bm.latitude, bm.longitude, bm.viewHeightKm, bmRotDeg, bmTiltDeg);
        }
        ImGui::TextUnformatted(locBuf);

        ImGui::PopID();
      }

      if (focusedRow >= 0 &&
          myCameraViewTableFocusedRow >= 0 &&
          focusedRow != myCameraViewTableFocusedRow &&
          focusedRow != mySelectedCameraViewIdx) {
        selectCameraBookmark(focusedRow);
      }
      myCameraViewTableFocusedRow = focusedRow;

      ImGui::EndTable();

      if (pendingJumpIdx >= 0 && pendingJumpIdx < static_cast<int>(myCameraBookmarks.size())) {
        applyCameraBookmark(*pane, myCameraBookmarks[static_cast<size_t>(pendingJumpIdx)]);
      } else if (pendingUpdateIdx >= 0 && pendingUpdateIdx < static_cast<int>(myCameraBookmarks.size())) {
        saveCameraBookmark(*pane, myCameraBookmarks[static_cast<size_t>(pendingUpdateIdx)].name);
      } else if (pendingRemoveIdx >= 0 && pendingRemoveIdx < static_cast<int>(myCameraBookmarks.size())) {
        removeCameraBookmark(pendingRemoveIdx);
      }
    }
  }

  // Footer action row: Jump | Remove ... Up | Down
  const bool hasSelView = (mySelectedCameraViewIdx >= 0 &&
                           mySelectedCameraViewIdx < static_cast<int>(myCameraBookmarks.size()));
  ImGui::BeginDisabled(!hasSelView);
  if (ImGui::Button("Jump##cam_view_jump") && hasSelView) {
    applyCameraBookmark(*pane, myCameraBookmarks[static_cast<size_t>(mySelectedCameraViewIdx)]);
  }
  ImGui::SameLine();
  if (ImGui::Button("Remove##cam_view_remove") && hasSelView) {
    removeCameraBookmark(mySelectedCameraViewIdx);
  }
  ImGui::EndDisabled();

  const bool canMoveUp = hasSelView && (mySelectedCameraViewIdx > 0);
  const bool canMoveDown = hasSelView && (mySelectedCameraViewIdx + 1 < static_cast<int>(myCameraBookmarks.size()));
  const float moveGrpW = btnW("Up") + btnW("Down") + st.ItemSpacing.x;
  const float ftrCurRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
  const float ftrMaxRight = ImGui::GetWindowContentRegionMax().x;
  if (ftrCurRight + st.ItemSpacing.x + moveGrpW <= ftrMaxRight) {
    ImGui::SameLine(ftrMaxRight - moveGrpW);
    ImGui::BeginDisabled(!canMoveUp);
    if (ImGui::Button("Up##cam_view_up") && canMoveUp) {
      moveCameraBookmark(mySelectedCameraViewIdx, -1);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canMoveDown);
    if (ImGui::Button("Down##cam_view_down") && canMoveDown) {
      moveCameraBookmark(mySelectedCameraViewIdx, 1);
    }
    ImGui::EndDisabled();
  }

  ImGui::EndChild();
}

void wg_App::drawFeaturesTab(DisplayPane* pane)
{
  if (!pane) {
    ImGui::TextDisabled("No active display pane.");
    return;
  }

  if (ImGui::BeginTabBar("##features_tabs")) {
    if (ImGui::BeginTabItem("Tools")) {
      myFeaturesSubTab = 0;
      myOverlayItemTableFocusedRow = -1;
      myOverlayTableFocusedRow = -1;
      drawFeaturesToolsSubTab(*pane);
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("HUD")) {
      myFeaturesSubTab = 1;
      myViewTableFocusedRow = -1;
      myOverlayTableFocusedRow = -1;
      drawFeaturesHudSubTab(*pane);
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Maps/Overlays")) {
      myFeaturesSubTab = 2;
      myViewTableFocusedRow = -1;
      myOverlayItemTableFocusedRow = -1;
      drawFeaturesMapsSubTab(*pane);
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
}

void wg_App::drawFeaturesToolsSubTab(DisplayPane& pane)
{
  enum class ViewKind : int
  {
    Table2D = 0,
    VerticalSlice,
    CappiView,
    Isosurface,
    PpiView,
    VolumeDebug
  };
  struct ViewItem
  {
    ViewKind kind;
    const char* name;
    bool visible;
  };
  const ViewItem views[] = {
    { ViewKind::Table2D,       "2D Table",       pane.show2DTable },
    { ViewKind::VerticalSlice, "Vertical Slice", pane.slice.isVSliceActive() },
    { ViewKind::CappiView,     "3D CAPPI",       pane.slice.isCappiActive() },
    { ViewKind::Isosurface,    "Isosurface",     pane.iso.enabled },
    { ViewKind::PpiView,       "PPI View",       pane.slice.showPpiView },
    { ViewKind::VolumeDebug,   "Volume Debug",   pane.slice.showVolumeDebug },
  };
  constexpr int kNumViews = static_cast<int>(sizeof(views) / sizeof(views[0]));
  mySelectedViewIdx = std::clamp(mySelectedViewIdx, 0, kNumViews - 1);

  auto setViewVisible = [&](ViewKind kind, bool vis) {
    switch (kind) {
      case ViewKind::Table2D:       pane.show2DTable = vis; break;
      case ViewKind::VerticalSlice: setPaneShowVerticalSlice(pane, vis); break;
      case ViewKind::CappiView:     setPaneShowCappiView(pane, vis); break;
      case ViewKind::Isosurface:    setPaneShowIsosurface(pane, vis); break;
      case ViewKind::PpiView:       pane.slice.showPpiView = vis; break;
      case ViewKind::VolumeDebug:   pane.slice.showVolumeDebug = vis; break;
    }
  };

  const ImGuiStyle& st = ImGui::GetStyle();

  // Shared top bar: Tool Product binding (Follow Selected / Pin) + shared left Panel width
  const float barH = myUiMetrics.frameH + myUiMetrics.statusBarPadY * 2.0f + 2.0f;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(myUiMetrics.statusBarPadX, myUiMetrics.statusBarPadY));
  ImGui::BeginChild("##tools_shared_bar", ImVec2(0.0f, barH), true, ImGuiWindowFlags_NoScrollbar);
  {
    const float barAvailW = ImGui::GetContentRegionAvail().x;
    const ProductLayer* target = resolvePaneSliceTarget(pane);

    const float rstBtnW = ImGui::CalcTextSize("50%").x + st.FramePadding.x * 2.0f + 4.0f;
    const float pwW = std::min(150.0f * myUiMetrics.textScale, std::max(76.0f, barAvailW * 0.22f));
    const float rightGroupW = pwW + st.ItemSpacing.x + rstBtnW;
    const float prodLblW = ImGui::CalcTextSize("Product:").x;
    const float pinChkW = ImGui::GetFrameHeight() + st.ItemInnerSpacing.x + ImGui::CalcTextSize("Pin").x;
    const float fixedW = prodLblW + pinChkW + rightGroupW + st.ItemSpacing.x * 4.0f;
    const float comboW = std::clamp(barAvailW - fixedW,
                                    100.0f * myUiMetrics.textScale,
                                    320.0f * myUiMetrics.textScale);

    std::string preview;
    const bool isMissingPin = pane.slice.pinProduct && !target;
    if (pane.slice.pinProduct) {
      if (target) {
        preview = target->sourceName + " " + myData.getShortName(target->productName) + " (Pinned)";
      } else {
        preview = pane.slice.pinnedSourceName + " " +
                  myData.getShortName(pane.slice.pinnedProductName) + " (Missing)";
      }
    } else if (target) {
      preview = "Follow Selected (" + target->sourceName + " " +
                myData.getShortName(target->productName) + ")";
    } else {
      preview = "Follow Selected (None)";
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Product:");
    ImGui::SameLine();

    const bool comboDisabled = pane.products.empty() && !pane.slice.pinProduct;
    ImGui::BeginDisabled(comboDisabled);
    ImGui::SetNextItemWidth(comboW);
    if (isMissingPin) {
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.65f, 0.35f, 1.0f));
    }
    const bool comboOpen = ImGui::BeginCombo("##tools_product_combo", preview.c_str());
    if (comboOpen) {
      if (isMissingPin) {
        ImGui::PopStyleColor();
      }
      if (ImGui::Selectable("Follow Selected", !pane.slice.pinProduct)) {
        unpinPaneToolsProduct(pane);
      }
      if (!pane.products.empty()) {
        ImGui::Separator();
        for (size_t i = 0; i < pane.products.size(); ++i) {
          ImGui::PushID(static_cast<int>(i));
          const auto& pl = pane.products[i];
          const std::string shortProd = myData.getShortName(pl.productName);
          const std::string itemLbl = pl.sourceName + " " + shortProd;
          const bool isPinnedItem = isPaneToolsPinnedTo(pane, pl);
          if (ImGui::Selectable(itemLbl.c_str(), isPinnedItem)) {
            pinPaneToolsProduct(pane, pl.sourceName, pl.productName);
          }
          if (shortProd != pl.productName && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s %s", pl.sourceName.c_str(), pl.productName.c_str());
          }
          ImGui::PopID();
        }
      }
      ImGui::EndCombo();
    } else if (isMissingPin) {
      ImGui::PopStyleColor();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      std::string fullProd = "None";
      if (target) {
        fullProd = target->sourceName + " " + target->productName;
      } else if (pane.slice.pinProduct && !pane.slice.pinnedProductName.empty()) {
        fullProd = pane.slice.pinnedSourceName + " " + pane.slice.pinnedProductName + " (no longer in pane)";
      }
      ImGui::SetTooltip("Bound Product: %s\nFollow Selected tracks the active product in the Products tab.\nChoosing a product pins all Tools to it.",
                        fullProd.c_str());
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!pane.slice.pinProduct && !target);
    bool pinned = pane.slice.pinProduct;
    if (ImGui::Checkbox("Pin##tools_pin", &pinned)) {
      if (pinned) {
        if (target) {
          pinPaneToolsProduct(pane, target->sourceName, target->productName);
        }
      } else {
        unpinPaneToolsProduct(pane);
      }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip("Lock all Tools (2D Table, Vertical Slice, 3D CAPPI,\nIsosurface, PPI View, Volume Debug) to this product\ninstead of following the selected product.");
    }

    const float curRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const float maxRight = ImGui::GetWindowContentRegionMax().x;
    if (curRight + st.ItemSpacing.x + rightGroupW <= maxRight) {
      ImGui::SameLine(maxRight - rightGroupW);
    } else {
      ImGui::SameLine();
    }

    float splitPct = std::clamp(pane.tableSplitFrac, 0.15f, 0.85f) * 100.0f;
    ImGui::SetNextItemWidth(pwW);
    if (ImGui::SliderFloat("##tools_panel_width", &splitPct, 15.0f, 85.0f, "Panel %.0f%%")) {
      pane.tableSplitFrac = std::clamp(splitPct / 100.0f, 0.15f, 0.85f);
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Shared width of the left Tools panel column.");
    }
    ImGui::SameLine();
    if (ImGui::Button("50%##tools_panel_reset", ImVec2(rstBtnW, 0.0f))) {
      pane.tableSplitFrac = 0.5f;
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", "Reset left Tools panel width to 50%.");
    }
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();

  const float availW = ImGui::GetContentRegionAvail().x;
  const float listW = std::min(myUiMetrics.overlayListW, std::max(140.0f, availW * 0.36f));

  ImGui::BeginChild("##views_list", ImVec2(listW, 0.0f), true);
  if (ImGui::BeginTable("##views_tbl", 2,
                        ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY)) {
    const float onColW = ImGui::GetFrameHeight() + st.CellPadding.x * 2.0f + 4.0f;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, onColW);
    ImGui::TableSetupColumn("Tool", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();

    int focusedRow = -1;
    for (int i = 0; i < kNumViews; ++i) {
      ImGui::TableNextRow();
      ImGui::PushID(i);
      ImGui::TableSetColumnIndex(0);
      bool rowVis = views[i].visible;
      if (ImGui::Checkbox("##vw_on", &rowVis)) {
        setViewVisible(views[i].kind, rowVis);
      }
      if (ImGui::IsItemFocused()) focusedRow = i;
      ImGui::TableSetColumnIndex(1);
      const bool isSel = (i == mySelectedViewIdx);
      if (ImGui::Selectable(views[i].name, isSel)) {
        mySelectedViewIdx = i;
      }
      if (isSel) ImGui::SetItemDefaultFocus();
      if (ImGui::IsItemFocused()) focusedRow = i;
      ImGui::PopID();
    }
    if (focusedRow >= 0 &&
        myViewTableFocusedRow >= 0 &&
        focusedRow != myViewTableFocusedRow &&
        focusedRow != mySelectedViewIdx) {
      mySelectedViewIdx = focusedRow;
    }
    myViewTableFocusedRow = focusedRow;

    ImGui::EndTable();
  }
  ImGui::EndChild();

  const ViewItem& sel = views[std::clamp(mySelectedViewIdx, 0, kNumViews - 1)];

  ImGui::SameLine();

  ImGui::BeginChild("##views_props", ImVec2(0.0f, 0.0f), true);
  ImGui::Text("Tool: %s", sel.name);
  ImGui::Separator();
  const float propAvail = ImGui::GetContentRegionAvail().x;
  const float ctrlW = std::min(220.0f * myUiMetrics.textScale, std::max(110.0f, propAvail * 0.52f));
  SliceProbe& probe = sliceProbeForPane(pane);

  auto sameLineIfFits = [&](float nextItemW) {
    const float curRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const float maxRight = ImGui::GetWindowContentRegionMax().x;
    if (curRight + st.ItemSpacing.x + nextItemW <= maxRight) {
      ImGui::SameLine();
    }
  };
  auto chkW = [&](const char* lbl) -> float {
    return ImGui::GetFrameHeight() + st.ItemInnerSpacing.x + ImGui::CalcTextSize(lbl).x;
  };
  auto btnW = [&](const char* lbl) -> float {
    return ImGui::CalcTextSize(lbl).x + st.FramePadding.x * 2.0f;
  };

  auto drawSliceSupportWarning = [&]() {
    if (pane.slice.supportStatus != SliceSupportStatus::Supported && !pane.slice.statusDetail.empty()) {
      ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.35f, 1.0f), "%s", pane.slice.statusDetail.c_str());
    }
  };

  switch (sel.kind) {
    case ViewKind::Table2D: {
      drawTableTrackModeControls(
        pane, propAvail, ctrlW, myUiMetrics.textScale,
        [&]() { seedTablePinLocation(pane); },
        [&]() {
          if (!pane.table2D.hasPinLocation) {
            seedTablePinLocation(pane);
          }
          const double jumpLat = std::clamp(pane.table2D.pinLat, -89.4, 89.4);
          const double jumpLon = std::clamp(pane.table2D.pinLon, -180.0, 180.0);
          pane.camera.setLatLon(jumpLat, jumpLon);
          syncOtherCameras(pane);
        });

      ImGui::Checkbox("Show Table Tracker##table2d_ov", &pane.showTableTracker);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draws the 2D Table cell outline and target marker on the 3D map while 2D Table is on.");
      }
      sameLineIfFits(ctrlW + st.ItemInnerSpacing.x + ImGui::CalcTextSize("Tracker Opacity").x);
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Tracker Opacity##table2d_op", &pane.tableTrackerOpacity, 0.1f, 1.0f, "%.2f")) {
        pane.tableTrackerOpacity = std::clamp(pane.tableTrackerOpacity, 0.1f, 1.0f);
      }

      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Font Scale##table2d_fs", &pane.table2D.fontScale, 0.65f, 2.0f, "%.2fx")) {
        pane.table2D.fontScale = std::clamp(pane.table2D.fontScale, 0.65f, 2.0f);
      }
      sameLineIfFits(chkW("Paper Light"));
      ImGui::Checkbox("Paper Light##table2d_light", &pane.table2D.lightTheme);
      sameLineIfFits(btnW("Export..."));
      if (ImGui::Button("Export...##vw_table2d_export")) {
        ImGui::OpenPopup("##table2d_cp_export_menu");
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Export the 2D table as CSV, scaled PNG screenshot, or Python/Matplotlib figure.");
      }
      if (ImGui::BeginPopup("##table2d_cp_export_menu")) {
        const LoadedProduct* tblProd = findPaneTableProduct(pane, nullptr);
        size_t tRows = 0, tCols = 0;
        if (tblProd && tblProd->data.isValid() && tblProd->colorMap) {
          productGridDimensions(tblProd->data, tRows, tCols);
        }
        const bool canExportTable = (tRows > 0 && tCols > 0);
        if (ImGui::MenuItem("Export as CSV (.csv)...", nullptr, false, canExportTable)) {
          openTable2DCsvExportModal(pane);
        }
        if (ImGui::MenuItem("Table Screenshot (PNG)...", nullptr, false, canExportTable)) {
          openTable2DPngExportModal(pane);
        }
        if (ImGui::MenuItem("Python / Matplotlib Figure (.py)...", nullptr, false, canExportTable)) {
          openTable2DPythonExportModal(pane);
        }
        ImGui::EndPopup();
      }

      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Displays numeric grid values alongside the map. Drag the divider to resize, use the table toolbar (A-/A+, Light/Dark, Export...), or right-click the table.");
      ImGui::PopStyleColor();
      break;
    }

    case ViewKind::VerticalSlice: {
      drawSliceSupportWarning();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Display:");
      sameLineIfFits(chkW("2D Panel"));
      if (ImGui::Checkbox("2D Panel##vw_vs_2d", &pane.slice.showVerticalSlice) &&
          pane.slice.showVerticalSlice) {
        pane.slice.lastVSliceGeomGen = 0;
      }
      sameLineIfFits(chkW("Transect Line"));
      ImGui::Checkbox("Transect Line##vw_vs_line", &pane.slice.showSliceLine);
      sameLineIfFits(chkW("3D Curtain"));
      if (ImGui::Checkbox("3D Curtain##vw_vs_curt", &pane.slice.showWorldVSlice) &&
          pane.slice.showWorldVSlice) {
        pane.slice.lastVSliceGeomGen = 0;
      }
      sameLineIfFits(chkW("3D Intersect"));
      ImGui::Checkbox("3D Intersect##vw_vs_depth", &pane.slice.vsliceDepthIntersect);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Depth-intersect 3D slices with radar scans and CAPPI planes. Uncheck to draw 3D VSlice on top.");
      }
      sameLineIfFits(chkW("Layer Line"));
      ImGui::Checkbox("Layer Line##vw_vs_layer", &pane.slice.showLayerOverlay);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Show the active height layer (LatLonHeightGrid) or elevation tilt curve (RadialSet) on the 2D Vertical Slice and 3D curtain.");
      }
      const float opSliderW = std::min(115.0f * myUiMetrics.textScale, std::max(64.0f, propAvail * 0.25f));
      sameLineIfFits(opSliderW + st.ItemInnerSpacing.x + ImGui::CalcTextSize("3D Opacity").x);
      ImGui::SetNextItemWidth(opSliderW);
      ImGui::SliderFloat("3D Opacity##vw_vs_op", &pane.slice.worldVSliceOpacity, 0.1f, 1.0f, "%.2f");

      if (ImGui::Button("Draw / Reset Line##vw_vs_reset")) {
        probe.resetLine();
        if (!pane.slice.isVSliceActive()) {
          setPaneShowVerticalSlice(pane, true);
        } else {
          pane.slice.showSliceLine = true;
        }
      }
      const double hScale = myReadoutPrefs.englishUnits ? 3.280839895013123 : 1.0;
      float hDisp = static_cast<float>(probe.vsliceHeightKm * hScale);
      const float hMin = static_cast<float>(probe.minHeightKm * hScale);
      const float hMax = static_cast<float>(probe.maxHeightKm * hScale);
      const float htSliderW = std::min(125.0f * myUiMetrics.textScale, std::max(72.0f, propAvail * 0.30f));
      sameLineIfFits(htSliderW + st.ItemInnerSpacing.x + ImGui::CalcTextSize("Max Ht").x);
      ImGui::SetNextItemWidth(htSliderW);
      if (ImGui::SliderFloat("Max Ht##vw_vs_ht", &hDisp, hMin, hMax,
                             myReadoutPrefs.englishUnits ? "%.1f Kft" : "%.1f km")) {
        probe.vsliceHeightKm = std::clamp(static_cast<double>(hDisp) / hScale, probe.minHeightKm, probe.maxHeightKm);
        probe.touchVSliceGeom();
        myDataResPrefs.vsliceLastHeightKm = static_cast<float>(probe.vsliceHeightKm);
      }

      sameLineIfFits(btnW("Export..."));
      if (ImGui::Button("Export...##vw_vs_export")) {
        ImGui::OpenPopup("##vslice_export_menu");
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Export the Vertical Slice as a PNG screenshot or publication-ready Python/Matplotlib script.");
      }
      if (ImGui::BeginPopup("##vslice_export_menu")) {
        const bool canExportData = (probe.mode == VSliceMode::LineFinished &&
                                    pane.slice.supportStatus == SliceSupportStatus::Supported &&
                                    pane.slice.volume && pane.slice.volume->volume != nullptr);
        const bool canCapturePng = canExportData &&
                                   pane.slice.showVerticalSlice &&
                                   pane.slice.lastVSliceViewRect.valid();
        if (ImGui::MenuItem("VSlice Screenshot (PNG)...", nullptr, false, canCapturePng)) {
          openVSlicePngExportModal(pane);
        }
        if (!canCapturePng && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ImGui::SetTooltip("Enable 2D Panel and draw a transect line on a volumetric product first.");
        }
        if (ImGui::MenuItem("Python / Matplotlib Figure (.py)...", nullptr, false, canExportData)) {
          openVSlicePythonExportModal(pane);
        }
        if (!canExportData && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ImGui::SetTooltip("Draw a transect line on a loaded volumetric product first.");
        }
        ImGui::EndPopup();
      }

      if (probe.mode == VSliceMode::LineFinished) {
        const double lenDisp = myReadoutPrefs.englishUnits
          ? (probe.vsliceWidthKm() / 1.852)
          : probe.vsliceWidthKm();
        ImGui::TextWrapped("Line: %.2f, %.2f -> %.2f, %.2f (%.1f %s)",
                           probe.startLat, probe.startLon, probe.endLat, probe.endLon,
                           lenDisp, myReadoutPrefs.englishUnits ? "nmi" : "km");
      } else {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("Line: None (left-drag in viewport to draw a transect).");
        ImGui::PopStyleColor();
      }

      if (ImGui::Checkbox("Interpolate##vw_vs", &probe.interpolate)) probe.touchOptions();
      sameLineIfFits(chkW("Transparent"));
      if (ImGui::Checkbox("Transparent##vw_vs", &probe.transparent)) probe.touchOptions();
      sameLineIfFits(chkW("Latest Volume"));
      if (ImGui::Checkbox("Latest Volume##vw_vs", &probe.useVirtualVolume)) probe.touchOptions();

      // Storm Motion (SRM) controls
      bool srmOn = probe.applySrm;
      if (ImGui::Checkbox("SRM##vw_srm", &srmOn)) {
        const float dir = static_cast<float>(std::atof(probe.srmDirBuf));
        float spd = static_cast<float>(std::atof(probe.srmSpeedBuf));
        if (myReadoutPrefs.englishUnits) spd = static_cast<float>(spd * 0.5144444444444445);
        probe.setStormMotion(dir, spd, srmOn, myReadoutPrefs.englishUnits);
      }
      ImGui::SameLine();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Dir:");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(myUiMetrics.vsliceInputW);
      ImGui::InputText("##vw_srm_dir", probe.srmDirBuf, sizeof(probe.srmDirBuf), ImGuiInputTextFlags_CharsDecimal);
      const char* spdLbl = myReadoutPrefs.englishUnits ? "Spd(kt):" : "Spd(m/s):";
      sameLineIfFits(ImGui::CalcTextSize(spdLbl).x + st.ItemSpacing.x + myUiMetrics.vsliceInputW);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(spdLbl);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(myUiMetrics.vsliceInputW);
      ImGui::InputText("##vw_srm_spd", probe.srmSpeedBuf, sizeof(probe.srmSpeedBuf), ImGuiInputTextFlags_CharsDecimal);
      sameLineIfFits(btnW("Apply"));
      if (ImGui::Button("Apply##vw_srm")) {
        const float dir = static_cast<float>(std::atof(probe.srmDirBuf));
        float spd = static_cast<float>(std::atof(probe.srmSpeedBuf));
        if (myReadoutPrefs.englishUnits) spd = static_cast<float>(spd * 0.5144444444444445);
        probe.setStormMotion(dir, spd, true, myReadoutPrefs.englishUnits);
      }
      sameLineIfFits(btnW("Reset"));
      if (ImGui::Button("Reset##vw_srm")) {
        probe.setStormMotion(0.0f, 0.0f, false, myReadoutPrefs.englishUnits);
      }
      break;
    }

    case ViewKind::CappiView: {
      drawSliceSupportWarning();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Display:");
      sameLineIfFits(chkW("2D Panel"));
      if (ImGui::Checkbox("2D Panel##vw_cap_2d", &pane.slice.showCappiView) &&
          pane.slice.showCappiView) {
        pane.slice.lastCappiGeomGen = 0;
      }
      sameLineIfFits(chkW("3D World Plane"));
      if (ImGui::Checkbox("3D World Plane##vw_cap_world", &pane.slice.showWorldCappi) &&
          pane.slice.showWorldCappi) {
        pane.slice.lastCappiGeomGen = 0;
      }
      const float opSliderW = std::min(120.0f * myUiMetrics.textScale, std::max(64.0f, propAvail * 0.26f));
      sameLineIfFits(opSliderW + st.ItemInnerSpacing.x + ImGui::CalcTextSize("3D Opacity").x);
      ImGui::SetNextItemWidth(opSliderW);
      ImGui::SliderFloat("3D Opacity##vw_cap_op", &pane.slice.worldCappiOpacity, 0.1f, 1.0f, "%.2f");

      const double hScale = myReadoutPrefs.englishUnits ? 3.280839895013123 : 1.0;
      float hDisp = static_cast<float>(probe.cappiHeightKm * hScale);
      const float hMin = static_cast<float>(probe.minHeightKm * hScale);
      const float hMax = static_cast<float>(probe.maxHeightKm * hScale);
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Altitude##vw_cap_ht", &hDisp, hMin, hMax,
                             myReadoutPrefs.englishUnits ? "%.1f Kft" : "%.1f km")) {
        probe.cappiHeightKm = std::clamp(static_cast<double>(hDisp) / hScale, probe.minHeightKm, probe.maxHeightKm);
        probe.touchCappiGeom();
        myDataResPrefs.cappiLastHeightKm = static_cast<float>(probe.cappiHeightKm);
      }
      if (ImGui::Checkbox("Interpolate##vw_cap", &probe.interpolate)) probe.touchOptions();
      sameLineIfFits(chkW("Transparent"));
      if (ImGui::Checkbox("Transparent##vw_cap", &probe.transparent)) probe.touchOptions();
      sameLineIfFits(chkW("Latest Volume"));
      if (ImGui::Checkbox("Latest Volume##vw_cap", &probe.useVirtualVolume)) probe.touchOptions();
      break;
    }

    case ViewKind::Isosurface: {
      drawSliceSupportWarning();
      IsoBoxState& iso = pane.iso;
      if (pane.flatProjection && iso.showWorldIso) {
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.35f, 1.0f),
                           "3D World overlay requires 3D Globe view (Chart Panel works in Flat mode).");
      }

      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Display:");
      sameLineIfFits(chkW("Chart Panel"));
      if (ImGui::Checkbox("Chart Panel##vw_iso_chart", &iso.showChartPanel) && iso.showChartPanel) {
        iso.markAllChartProjectDirty();
        iso.floorDirty = true;
      }
      sameLineIfFits(chkW("Full"));
      ImGui::BeginDisabled(!iso.showChartPanel);
      ImGui::Checkbox("Full##vw_iso_full", &iso.fullPaneMode);
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Expand the 3D isosurface chart across the full pane, hiding the 3D globe.");
      }
      sameLineIfFits(chkW("3D World"));
      if (ImGui::Checkbox("3D World##vw_iso_world", &iso.showWorldIso) && iso.showWorldIso) {
        iso.markAllProjectDirty();
      }
      sameLineIfFits(chkW("Show Box"));
      if (ImGui::Checkbox("Show Box##vw_iso_box", &iso.showBox) && iso.showBox) {
        iso.boxMeshDirty = true;
      }
      sameLineIfFits(chkW("Floor Map"));
      if (ImGui::Checkbox("Floor Map##vw_iso_floor", &iso.chartShowFloorMap) && iso.chartShowFloorMap) {
        iso.floorDirty = true;
      }
      if (ImGui::IsItemHovered()) {
        if (iso.floorMode == IsoFloorMode::Auto) {
          ImGui::SetTooltip("Floor Map (Auto: %s) — right-click to change projection.",
                            IsoBoxState::floorModeLabel(iso.effectiveFloorMode()));
        } else {
          ImGui::SetTooltip("Floor Map (%s) — right-click to change projection.",
                            IsoBoxState::floorModeLabel(iso.floorMode));
        }
      }
      if (ImGui::BeginPopupContextItem("##vw_iso_floor_ctx", ImGuiPopupFlags_MouseButtonRight)) {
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
      sameLineIfFits(chkW("Light BG"));
      ImGui::Checkbox("Light BG##vw_iso_light", &iso.chartLightTheme);

      if (ImGui::Button("Fit View##vw_iso_fit")) {
        fitIsoBoxToView(pane);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Fit the isosurface bounding box to the current viewport.");
      }
      const bool hasVSliceLine = (probe.mode == VSliceMode::LineFinished);
      sameLineIfFits(btnW("Match VSlice"));
      ImGui::BeginDisabled(!hasVSliceLine);
      if (ImGui::Button("Match VSlice##vw_iso_vs")) {
        fitIsoBoxToVSlice(pane);
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip(hasVSliceLine
                            ? "Frame the bounding box around the active Vertical Slice line."
                            : "Draw a Vertical Slice line first.");
      }
      sameLineIfFits(btnW("Full Vol"));
      if (ImGui::Button("Full Vol##vw_iso_full")) {
        fitIsoBoxToVolume(pane);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Fit the bounding box to the full LatLonHeightGrid or radar core area.");
      }
      sameLineIfFits(btnW("Auto Shell"));
      ImGui::BeginDisabled(pane.slice.volume == nullptr);
      if (ImGui::Button("Auto Shell##vw_iso_autoshell") && pane.slice.volume) {
        iso.applyAutoShellPreset(*pane.slice.volume);
      }
      if (pane.slice.volume && ImGui::BeginPopupContextItem("##vw_iso_autoshell_ctx", ImGuiPopupFlags_MouseButtonRight)) {
        if (ImGui::Selectable("Auto (Smart)")) iso.applyAutoShellPreset(*pane.slice.volume, IsoAutoPolarity::Auto);
        if (ImGui::Selectable("Positive (+)")) iso.applyAutoShellPreset(*pane.slice.volume, IsoAutoPolarity::Positive);
        if (ImGui::Selectable("Negative (-)")) iso.applyAutoShellPreset(*pane.slice.volume, IsoAutoPolarity::Negative);
        if (ImGui::Selectable("Bipolar (+/-)")) iso.applyAutoShellPreset(*pane.slice.volume, IsoAutoPolarity::Bipolar);
        ImGui::EndPopup();
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Configure 3 nested shells from the product color key and current box data. Right-click for polarity override.");
      }
      sameLineIfFits(btnW("Export..."));
      if (ImGui::Button("Export...##vw_iso_export")) {
        ImGui::OpenPopup("##iso_export_menu");
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Export the 3D Isosurface Chart as a PNG screenshot or self-contained Python/Matplotlib 3D script.");
      }
      if (ImGui::BeginPopup("##iso_export_menu")) {
        bool anyIsoTris = false;
        for (int k = 0; k < kMaxIsoSurfaces; ++k) {
          if (iso.slots[k].enabled && iso.slots[k].mesh.indices.size() >= 3) {
            anyIsoTris = true;
            break;
          }
        }
        const bool canCapturePng = iso.enabled && iso.showChartPanel && iso.lastIsoCanvasRect.valid();
        const bool canExportPy = iso.enabled &&
                                 pane.slice.supportStatus == SliceSupportStatus::Supported &&
                                 pane.slice.volume != nullptr && anyIsoTris;
        if (ImGui::MenuItem("Isosurface Chart Screenshot (PNG)...", nullptr, false, canCapturePng)) {
          openIsoPngExportModal(pane);
        }
        if (!canCapturePng && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ImGui::SetTooltip("Enable Isosurface and Chart Panel first.");
        }
        if (ImGui::MenuItem("Python / Matplotlib 3D Figure (.py)...", nullptr, false, canExportPy)) {
          openIsoPythonExportModal(pane);
        }
        if (!canExportPy && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ImGui::SetTooltip("Enable at least one active isosurface shell with data in the bounding box.");
        }
        ImGui::EndPopup();
      }
      const float zSliderW = std::min(115.0f * myUiMetrics.textScale, std::max(68.0f, propAvail * 0.25f));
      sameLineIfFits(zSliderW + st.ItemInnerSpacing.x + ImGui::CalcTextSize("Z Scale").x);
      ImGui::SetNextItemWidth(zSliderW);
      if (ImGui::SliderFloat("Z Scale##vw_iso_zscale", &iso.chartZScale, 1.0f, 10.0f, "%.1fx")) {
        iso.markAllChartProjectDirty();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Vertical exaggeration used inside the 3D Isosurface Chart Panel.");
      }

      const double hScale = myReadoutPrefs.englishUnits ? 3.280839895013123 : 1.0;
      const char* hFmt = myReadoutPrefs.englishUnits ? "%.1f Kft" : "%.1f km";
      const float htW = std::min(92.0f * myUiMetrics.textScale, std::max(60.0f, propAvail * 0.20f));
      const float maxVolH = static_cast<float>((pane.slice.volume ? std::max(2.0, pane.slice.volume->maxHeightKm) : 25.0) * hScale);

      float minHDisp = static_cast<float>(iso.minHeightKm * hScale);
      float maxHDisp = static_cast<float>(iso.maxHeightKm * hScale);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("H:");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(htW);
      if (ImGui::DragFloat("##vw_iso_hmin", &minHDisp, 0.25f, 0.0f, std::max(0.5f, maxHDisp - static_cast<float>(0.5 * hScale)), hFmt)) {
        iso.minHeightKm = std::clamp(static_cast<double>(minHDisp) / hScale, 0.0, iso.maxHeightKm - 0.5);
        iso.markGridDirty();
      }
      ImGui::SameLine();
      ImGui::TextUnformatted("-");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(htW);
      if (ImGui::DragFloat("##vw_iso_hmax", &maxHDisp, 0.25f, std::max(static_cast<float>(0.5 * hScale), minHDisp + static_cast<float>(0.5 * hScale)), maxVolH, hFmt)) {
        iso.maxHeightKm = std::clamp(static_cast<double>(maxHDisp) / hScale, iso.minHeightKm + 0.5, 40.0);
        iso.markGridDirty();
      }

      static const char* kResLabels[] = { "Coarse (32)", "Medium (48)", "Fine (64)", "Ultra (80)" };
      int resIdx = std::clamp(static_cast<int>(iso.resPreset), 0, 3);
      const float resW = ImGui::CalcTextSize("Medium (48)").x + st.FramePadding.x * 2.0f +
                         ImGui::GetFrameHeight() + 12.0f;
      sameLineIfFits(resW + st.ItemSpacing.x);
      ImGui::SetNextItemWidth(resW);
      if (ImGui::Combo("##vw_iso_res", &resIdx, kResLabels, 4)) {
        iso.resPreset = static_cast<IsoResPreset>(resIdx);
        iso.markGridDirty();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("3D sampling grid resolution (NX x NY x NZ). Higher values capture finer detail.");
      }

      sameLineIfFits(chkW("Interp"));
      if (ImGui::Checkbox("Interp##vw_iso_interp", &iso.interpolate)) {
        iso.markGridDirty();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Vertically interpolate between radar tilts or height layers.");
      }
      sameLineIfFits(chkW("Cap Box"));
      if (ImGui::Checkbox("Cap Box##vw_iso_cap", &iso.capBoundaries)) {
        iso.markGridDirty();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Close open isosurfaces where they intersect the bounding box walls.");
      }
      sameLineIfFits(chkW("Link"));
      ImGui::Checkbox("Link##vw_iso_link", &iso.linkShells);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Shift all 3 shell thresholds together when dragging any threshold slider.");
      }

      // Nested surface slots table
      const std::string units = (pane.slice.volume && !pane.slice.volume->units.empty())
        ? pane.slice.volume->units
        : "";
      size_t totalTris = 0;
      if (ImGui::BeginTable("##iso_slots_tbl", 6,
                            ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
        const float onW = ImGui::GetFrameHeight() + st.CellPadding.x * 2.0f + 2.0f;
        const float opW = ImGui::CalcTextSize("<=").x + st.FramePadding.x * 2.0f + st.CellPadding.x * 2.0f + 4.0f;
        const float colW = ImGui::GetFrameHeight() + st.CellPadding.x * 2.0f + 4.0f;
        const float lockW = ImGui::GetFrameHeight() + st.CellPadding.x * 2.0f + 2.0f;
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, onW);
        ImGui::TableSetupColumn("Op", ImGuiTableColumnFlags_WidthFixed, opW);
        ImGui::TableSetupColumn("Threshold", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Col", ImGuiTableColumnFlags_WidthFixed, colW);
        ImGui::TableSetupColumn("Lk", ImGuiTableColumnFlags_WidthFixed, lockW);
        ImGui::TableSetupColumn("Opacity", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();

        for (int s = 0; s < kMaxIsoSurfaces; ++s) {
          IsoSurfaceSlot& slot = iso.slots[s];
          ImGui::TableNextRow();
          ImGui::PushID(s);

          ImGui::TableSetColumnIndex(0);
          if (ImGui::Checkbox("##iso_on", &slot.enabled)) {
            slot.extractDirty = true;
            slot.projectDirty = true;
          }

          ImGui::TableSetColumnIndex(1);
          const bool isBelow = slot.belowThreshold;
          if (isBelow) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.42f, 0.68f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.52f, 0.80f, 1.0f));
          }
          if (ImGui::Button(isBelow ? "<=##iso_pol" : ">=##iso_pol", ImVec2(-FLT_MIN, 0.0f))) {
            iso.toggleSlotPolarity(s);
          }
          if (isBelow) {
            ImGui::PopStyleColor(2);
          }
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(isBelow
                                ? "Shell values <= threshold (click to switch to >=)."
                                : "Shell values >= threshold (click to switch to <=).");
          }

          ImGui::TableSetColumnIndex(2);
          ImGui::SetNextItemWidth(-FLT_MIN);
          std::string valFmt = units.empty() ? "%.1f" : ("%.1f " + units);
          float newVal = slot.isoValue;
          if (ImGui::SliderFloat("##iso_val", &newVal, iso.rangeMin, iso.rangeMax, valFmt.c_str())) {
            iso.setSlotIsoValue(s, newVal, pane.slice.volume.get());
          }
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Isosurface threshold (Ctrl+click to type exact value).");
          }

          ImGui::TableSetColumnIndex(3);
          if (ImGui::ColorEdit3("##iso_col", slot.color, ImGuiColorEditFlags_NoInputs)) {
            slot.lockColor = true;
          }

          ImGui::TableSetColumnIndex(4);
          if (ImGui::Checkbox("##iso_lk", &slot.lockColor)) {
            if (!slot.lockColor && pane.slice.volume) {
              iso.syncUnlockedSlotColors(*pane.slice.volume);
            }
          }
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Lock custom color (unchecked follows the product colormap).");
          }

          ImGui::TableSetColumnIndex(5);
          ImGui::SetNextItemWidth(-FLT_MIN);
          float opPct = std::clamp(slot.opacity, 0.05f, 1.0f) * 100.0f;
          if (ImGui::SliderFloat("##iso_op", &opPct, 5.0f, 100.0f, "%.0f%%")) {
            slot.opacity = std::clamp(opPct / 100.0f, 0.05f, 1.0f);
          }

          if (slot.enabled) totalTris += slot.triangleCount;
          ImGui::PopID();
        }
        ImGui::EndTable();
      }

      if (iso.fieldValid) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (!units.empty()) {
          ImGui::TextWrapped("%.1f..%.1f %s | %dx%dx%d | %zu tris",
                             iso.fieldMin, iso.fieldMax, units.c_str(),
                             iso.gridNx, iso.gridNy, iso.gridNz, totalTris);
        } else {
          ImGui::TextWrapped("%.1f..%.1f | %dx%dx%d | %zu tris",
                             iso.fieldMin, iso.fieldMax,
                             iso.gridNx, iso.gridNy, iso.gridNz, totalTris);
        }
        ImGui::PopStyleColor();
      } else if (pane.iso.enabled && pane.slice.supportStatus == SliceSupportStatus::Supported) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("No valid data in box (drag handles or click Full Vol).");
        ImGui::PopStyleColor();
      }
      break;
    }

    case ViewKind::PpiView: {
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Displays a flat plan-view projection synced to the pane camera. Shows visible products when following selection, or locks to the pinned Tools product.");
      ImGui::PopStyleColor();
      break;
    }

    case ViewKind::VolumeDebug: {
      drawSliceSupportWarning();
      ImGui::Text("Volume Cache: %zu / %zu cached volumes",
                  myVolumeCache.size(), myVolumeCache.capacity());
      break;
    }
  }
  ImGui::EndChild();
}

void wg_App::drawFeaturesHudSubTab(DisplayPane& pane)
{
  enum class OverlayItemKind : int
  {
    StatusText = 0,
    ColorKey,
    Readout,
    Compass,
    TitleBar,
    LoopBar
  };
  struct OverlayItem
  {
    OverlayItemKind kind;
    const char* name;
    bool visible;
  };
  const OverlayItem items[] = {
    { OverlayItemKind::StatusText, "Status Text", pane.showStatusText },
    { OverlayItemKind::ColorKey,   "Color Key",   pane.showColorKey },
    { OverlayItemKind::Readout,    "Readout",     pane.showReadout },
    { OverlayItemKind::Compass,    "Compass",     pane.showCompass },
    { OverlayItemKind::TitleBar,   "Title Bar",   pane.showTitleBar },
    { OverlayItemKind::LoopBar,    "Loop Bar",    pane.showLoopBar },
  };
  constexpr int kNumItems = static_cast<int>(sizeof(items) / sizeof(items[0]));
  mySelectedOverlayItemIdx = std::clamp(mySelectedOverlayItemIdx, 0, kNumItems - 1);

  auto setItemVisible = [&](OverlayItemKind kind, bool vis) {
    switch (kind) {
      case OverlayItemKind::StatusText: pane.showStatusText = vis; break;
      case OverlayItemKind::ColorKey:   pane.showColorKey = vis; break;
      case OverlayItemKind::Readout:    setPaneShowReadout(pane, vis); break;
      case OverlayItemKind::Compass:    pane.showCompass = vis; break;
      case OverlayItemKind::TitleBar:   pane.showTitleBar = vis; break;
      case OverlayItemKind::LoopBar:    pane.showLoopBar = vis; break;
    }
  };

  const float availW = ImGui::GetContentRegionAvail().x;
  const float listW = std::min(myUiMetrics.overlayListW, std::max(140.0f, availW * 0.36f));

  ImGui::BeginChild("##feat_overlays_list", ImVec2(listW, 0.0f), true);
  if (ImGui::BeginTable("##feat_overlays_tbl", 2,
                        ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY)) {
    const float onColW = ImGui::GetFrameHeight() + ImGui::GetStyle().CellPadding.x * 2.0f + 4.0f;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, onColW);
    ImGui::TableSetupColumn("HUD", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();

    int focusedRow = -1;
    for (int i = 0; i < kNumItems; ++i) {
      ImGui::TableNextRow();
      ImGui::PushID(i);
      ImGui::TableSetColumnIndex(0);
      bool rowVis = items[i].visible;
      if (ImGui::Checkbox("##fov_on", &rowVis)) {
        setItemVisible(items[i].kind, rowVis);
      }
      if (ImGui::IsItemFocused()) focusedRow = i;
      ImGui::TableSetColumnIndex(1);
      const bool isSel = (i == mySelectedOverlayItemIdx);
      if (ImGui::Selectable(items[i].name, isSel)) {
        mySelectedOverlayItemIdx = i;
      }
      if (isSel) ImGui::SetItemDefaultFocus();
      if (ImGui::IsItemFocused()) focusedRow = i;
      ImGui::PopID();
    }
    if (focusedRow >= 0 &&
        myOverlayItemTableFocusedRow >= 0 &&
        focusedRow != myOverlayItemTableFocusedRow &&
        focusedRow != mySelectedOverlayItemIdx) {
      mySelectedOverlayItemIdx = focusedRow;
    }
    myOverlayItemTableFocusedRow = focusedRow;

    ImGui::EndTable();
  }
  ImGui::EndChild();

  const OverlayItem& sel = items[std::clamp(mySelectedOverlayItemIdx, 0, kNumItems - 1)];

  ImGui::SameLine();

  ImGui::BeginChild("##feat_overlays_props", ImVec2(0.0f, 0.0f), true);
  ImGui::Text("HUD: %s", sel.name);
  ImGui::Separator();

  const float propAvail = ImGui::GetContentRegionAvail().x;
  const float ctrlW = std::min(220.0f * myUiMetrics.textScale, std::max(110.0f, propAvail * 0.56f));

  auto drawDisabledWrapped = [](const char* txt) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", txt);
    ImGui::PopStyleColor();
  };

  switch (sel.kind) {
    case OverlayItemKind::StatusText: {
      float bgOp = std::clamp(myReadoutPrefs.boxBgOpacity, 0.20f, 1.0f);
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Box Opacity##ov_stat_op", &bgOp, 0.20f, 1.0f, "%.2f")) {
        myReadoutPrefs.boxBgOpacity = std::clamp(bgOp, 0.20f, 1.0f);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Shared background box opacity for Readout and Status Text.");
      }
      ImGui::Spacing();
      const char* modeStr = (myStatusTextPrefs.type == 2)
        ? "All visible products"
        : "Selected product only";
      const std::string& patStr = myStatusTextPrefs.windowPattern.empty()
        ? std::string("%s %t %p %e %dt")
        : myStatusTextPrefs.windowPattern;
      ImGui::TextWrapped("Mode: %s", modeStr);
      ImGui::TextWrapped("Pattern: %s", patStr.c_str());
      ImGui::Spacing();
      if (ImGui::Button("Status Text Preferences...##ov_statustext")) {
        myPrefsDialog.open(wg_PrefsDialog::PageId::StatusText);
      }
      ImGui::Spacing();
      drawDisabledWrapped("Configure text mode, format patterns, and snapshot overrides in Preferences.");
      break;
    }

    case OverlayItemKind::ColorKey: {
      static const char* kColorKeyPos[] = {
        "Top of Pane", "Bottom of Pane", "Left of Pane", "Right of Pane"
      };
      myDisplayPrefs.colorKeyPosition = std::clamp(myDisplayPrefs.colorKeyPosition, 0, 3);
      ImGui::SetNextItemWidth(ctrlW);
      ImGui::Combo("Placement", &myDisplayPrefs.colorKeyPosition, kColorKeyPos, 4);

      myDisplayPrefs.colorKeyHeight = std::clamp(myDisplayPrefs.colorKeyHeight, 18, 40);
      const bool isVert = (myDisplayPrefs.colorKeyPosition >= 2);
      ImGui::SetNextItemWidth(ctrlW);
      ImGui::SliderInt(isVert ? "Color Strip Width" : "Minimum Height",
                       &myDisplayPrefs.colorKeyHeight, 18, 40, "%d px");

      if (ImGui::Button("Reset Defaults##colorkey")) {
        const DisplayPrefs defD;
        myDisplayPrefs.colorKeyPosition = defD.colorKeyPosition;
        myDisplayPrefs.colorKeyHeight = defD.colorKeyHeight;
      }
      break;
    }

    case OverlayItemKind::Readout: {
      static const char* kReadoutPlacements[] = {
        "Follow Cursor", "Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right"
      };
      myReadoutPrefs.placement = std::clamp(myReadoutPrefs.placement, 0, 4);
      ImGui::SetNextItemWidth(ctrlW);
      ImGui::Combo("Placement##ov_ro_place", &myReadoutPrefs.placement, kReadoutPlacements, 5);

      float bgOp = std::clamp(myReadoutPrefs.boxBgOpacity, 0.20f, 1.0f);
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Box Opacity##ov_ro_op", &bgOp, 0.20f, 1.0f, "%.2f")) {
        myReadoutPrefs.boxBgOpacity = std::clamp(bgOp, 0.20f, 1.0f);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Shared background box opacity for Readout and Status Text.");
      }

      ImGui::Checkbox("Show Crosshair##ov_ro_cross", &myReadoutPrefs.showCrosshair);

      const char* roModeStr = "Single product";
      if (myReadoutPrefs.displayMode == 1) roModeStr = "Selected source all";
      else if (myReadoutPrefs.displayMode == 2) roModeStr = "All sources";
      const char* roUnitsStr = myReadoutPrefs.englishUnits ? "English (Kft/nmi)" : "Metric (km)";
      ImGui::TextWrapped("Mode: %s | Units: %s", roModeStr, roUnitsStr);
      ImGui::Spacing();
      if (ImGui::Button("Readout Preferences...##ov_readout")) {
        myPrefsDialog.open(wg_PrefsDialog::PageId::Readout);
      }
      ImGui::Spacing();
      drawDisabledWrapped("Configure readout mode, displayed fields, and crosshair styling in Preferences. Shortcut: R.");
      break;
    }

    case OverlayItemKind::Compass: {
      static const char* kCompassModes[] = {
        "While Moving (wxDisplay)", "Always Visible"
      };
      myDisplayPrefs.compassMode = std::clamp(myDisplayPrefs.compassMode, 0, 1);
      ImGui::SetNextItemWidth(ctrlW);
      ImGui::Combo("Display Mode##ov_compass_mode", &myDisplayPrefs.compassMode, kCompassModes, 2);

      float scale = std::clamp(myDisplayPrefs.compassScale, 0.5f, 2.5f);
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Compass Scale##ov_compass_scale", &scale, 0.50f, 2.50f, "%.2fx")) {
        myDisplayPrefs.compassScale = std::clamp(scale, 0.5f, 2.5f);
      }

      if (ImGui::Button("Reset Defaults##compass")) {
        const DisplayPrefs defD;
        myDisplayPrefs.compassMode = defD.compassMode;
        myDisplayPrefs.compassScale = defD.compassScale;
      }
      ImGui::Spacing();
      drawDisabledWrapped("Draws an Earth-tangent North compass at the center of the viewport (ported from wxDisplay wd_Compass).");
      break;
    }

    case OverlayItemKind::TitleBar: {
      ImGui::AlignTextToFramePadding();
      ImGui::Text("Window Title: %s", pane.title.c_str());
      ImGui::SameLine();
      if (ImGui::Button("Rename...##titlebar")) {
        myShowRenameModal = true;
        myRenamePaneId = pane.id;
        std::snprintf(myRenameBuf, sizeof(myRenameBuf), "%s", pane.title.c_str());
      }

      ImGui::Checkbox("Show in New Windows by Default", &myDisplayPrefs.showTitleViews);

      if (ImGui::Button("Apply Visibility to All Windows##titlebar")) {
        for (auto& p : myPanes) p.showTitleBar = pane.showTitleBar;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Apply this window's Title Bar visibility to all open windows.");
      }
      break;
    }

    case OverlayItemKind::LoopBar: {
      ImGui::TextWrapped("Frames: %d | Interval: %d min | Speed: %d ms",
                         myLoopPrefs.numberOfFrames, myLoopPrefs.minPerFrame, myLoopPrefs.millisecPerFrame);
      ImGui::TextWrapped("Dwell: %ds first, %ds last | Mode: %s",
                         myLoopPrefs.firstDwellSec, myLoopPrefs.endDwellSec,
                         myLoopPrefs.type != 0 ? "Rock" : "Forward");
      ImGui::Spacing();
      if (ImGui::Button("Looping Preferences...##views_loop")) {
        myPrefsDialog.open(wg_PrefsDialog::PageId::Looping);
      }
      ImGui::Spacing();
      drawDisabledWrapped("Configure frame count, time interval, playback speed, dwell times, and rock loop mode in Preferences.");
      break;
    }
  }
  ImGui::EndChild();
}

void wg_App::drawPolarLegendControls(float propAvail, float ctrlW)
{
  float op = std::clamp(myLegendPrefs.colorA / 255.0f, 0.1f, 1.0f);
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::SliderFloat("Opacity##ov_leg_op", &op, 0.1f, 1.0f, "%.2f")) {
    myLegendPrefs.colorA = static_cast<unsigned char>(std::clamp(op * 255.0f, 25.0f, 255.0f));
  }
  const float compactW = std::min(140.0f * myUiMetrics.textScale, std::max(80.0f, propAvail * 0.36f));
  ImGui::SetNextItemWidth(compactW);
  if (myReadoutPrefs.englishUnits) {
    int gapNmi = std::max(1, static_cast<int>(std::lround(myLegendPrefs.gridGapKm / 1.852f)));
    if (ImGui::InputInt("Ring Gap (nmi)##ov_leg_gap", &gapNmi, 5, 25)) {
      gapNmi = std::clamp(gapNmi, 1, 540);
      myLegendPrefs.gridGapKm = std::clamp(static_cast<float>(gapNmi) * 1.852f, 2.0f, 1000.0f);
    }
  } else {
    int gapKm = static_cast<int>(std::lround(myLegendPrefs.gridGapKm));
    if (ImGui::InputInt("Ring Gap (km)##ov_leg_gap", &gapKm, 5, 25)) {
      myLegendPrefs.gridGapKm = static_cast<float>(std::clamp(gapKm, 2, 1000));
    }
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Units follow Preferences -> Overlays & Viewport (English nmi / Metric km).");
  }

  int lineW = myLegendPrefs.lineSize;
  ImGui::SetNextItemWidth(compactW);
  if (ImGui::InputInt("Line Thickness##ov_leg_lw", &lineW, 1, 1)) {
    myLegendPrefs.lineSize = std::clamp(lineW, 1, 5);
  }

  float legCol[3] = {
    myLegendPrefs.colorR / 255.0f,
    myLegendPrefs.colorG / 255.0f,
    myLegendPrefs.colorB / 255.0f
  };
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::ColorEdit3("Line Color##ov_leg_col", legCol)) {
    myLegendPrefs.colorR = static_cast<unsigned char>(std::clamp(legCol[0] * 255.0f, 0.0f, 255.0f));
    myLegendPrefs.colorG = static_cast<unsigned char>(std::clamp(legCol[1] * 255.0f, 0.0f, 255.0f));
    myLegendPrefs.colorB = static_cast<unsigned char>(std::clamp(legCol[2] * 255.0f, 0.0f, 255.0f));
  }

  ImGui::Checkbox("Show Range Labels##ov_leg_lbl", &myLegendPrefs.showLabels);
  ImGui::SameLine();
  if (ImGui::Button("Reset Defaults##ov_leg")) {
    myLegendPrefs = LegendPrefs{};
  }
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  ImGui::TextWrapped("Draws range rings, 30-deg radials, and cardinal range labels for the active radial product; hides for non-radial products.");
  ImGui::PopStyleColor();
}

void wg_App::drawGridLegendControls(float propAvail, float ctrlW)
{
  float op = std::clamp(myLatLonGridPrefs.colorA / 255.0f, 0.1f, 1.0f);
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::SliderFloat("Opacity##ov_llg_op", &op, 0.1f, 1.0f, "%.2f")) {
    myLatLonGridPrefs.colorA = static_cast<unsigned char>(std::clamp(op * 255.0f, 25.0f, 255.0f));
  }
  const float compactW = std::min(140.0f * myUiMetrics.textScale, std::max(80.0f, propAvail * 0.36f));
  static const char* kLlgModes[] = { "Equal Divisions", "Degree Step" };
  myLatLonGridPrefs.spacingMode = std::clamp(myLatLonGridPrefs.spacingMode, 0, 1);
  ImGui::SetNextItemWidth(ctrlW);
  ImGui::Combo("Spacing##ov_llg_mode", &myLatLonGridPrefs.spacingMode, kLlgModes, 2);

  ImGui::SetNextItemWidth(compactW);
  if (myLatLonGridPrefs.spacingMode == 0) {
    int div = std::clamp(myLatLonGridPrefs.divisions, 1, 40);
    if (ImGui::InputInt("Grid Divisions##ov_llg_div", &div, 1, 5)) {
      myLatLonGridPrefs.divisions = std::clamp(div, 1, 40);
    }
  } else {
    float step = std::clamp(myLatLonGridPrefs.stepDeg, 0.05f, 30.0f);
    if (ImGui::InputFloat("Grid Step (deg)##ov_llg_step", &step, 0.25f, 1.0f, "%.2f")) {
      myLatLonGridPrefs.stepDeg = std::clamp(step, 0.05f, 30.0f);
    }
  }

  int lineW = myLatLonGridPrefs.lineSize;
  ImGui::SetNextItemWidth(compactW);
  if (ImGui::InputInt("Line Thickness##ov_llg_lw", &lineW, 1, 1)) {
    myLatLonGridPrefs.lineSize = std::clamp(lineW, 1, 5);
  }

  float llgCol[3] = {
    myLatLonGridPrefs.colorR / 255.0f,
    myLatLonGridPrefs.colorG / 255.0f,
    myLatLonGridPrefs.colorB / 255.0f
  };
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::ColorEdit3("Line Color##ov_llg_col", llgCol)) {
    myLatLonGridPrefs.colorR = static_cast<unsigned char>(std::clamp(llgCol[0] * 255.0f, 0.0f, 255.0f));
    myLatLonGridPrefs.colorG = static_cast<unsigned char>(std::clamp(llgCol[1] * 255.0f, 0.0f, 255.0f));
    myLatLonGridPrefs.colorB = static_cast<unsigned char>(std::clamp(llgCol[2] * 255.0f, 0.0f, 255.0f));
  }

  ImGui::Checkbox("Show Lat/Lon Labels##ov_llg_lbl", &myLatLonGridPrefs.showLabels);
  ImGui::SameLine();
  if (ImGui::Button("Reset Defaults##ov_llg")) {
    myLatLonGridPrefs = LatLonGridPrefs{};
  }
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  ImGui::TextWrapped("Draws a lat/lon grid and border over the active LatLonGrid product; hides for non-grid products.");
  ImGui::PopStyleColor();
}

void wg_App::drawFeaturesMapsSubTab(DisplayPane& pane)
{
  normalizeOverlayStack(pane);
  const int totalMaps = static_cast<int>(pane.overlays.size());
  pane.selectedOverlayIdx = std::clamp(pane.selectedOverlayIdx, 0, totalMaps - 1);

  auto overlayLabel = [&](const WorldOverlayLayer& ov) -> std::string {
    switch (ov.kind) {
      case MapLayerKind::PolarLegend: return "Polar Legend";
      case MapLayerKind::GridLegend:  return "Grid Legend";
      case MapLayerKind::Products:    return "Products";
      case MapLayerKind::BaseMap:     return "Base Map";
      case MapLayerKind::Shapefile:
        return ov.shapefile.name.empty() ? std::string("Map") : ov.shapefile.name;
    }
    return "Overlay";
  };

  const ImGuiStyle& st = ImGui::GetStyle();
  const float availW = ImGui::GetContentRegionAvail().x;
  const float listW = std::min(myUiMetrics.overlayListW, std::max(140.0f, availW * 0.44f));
  const float btnRowsH = (myUiMetrics.frameH + st.ItemSpacing.y) * 2.0f;

  // Left: Ordered Overlay stack (top = drawn on top, Base Map locked at bottom)
  ImGui::BeginChild("##maps_left", ImVec2(listW, 0.0f), false);
  ImGui::BeginChild("##maps_list", ImVec2(0.0f, -btnRowsH), true);
  int pendingDragFrom = -1;
  int pendingDragTo = -1;
  if (ImGui::BeginTable("##maps_tbl", 2,
                        ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY)) {
    const float onColW = ImGui::GetFrameHeight() + st.CellPadding.x * 2.0f + 4.0f;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, onColW);
    ImGui::TableSetupColumn("Overlay", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();

    int focusedRow = -1;
    for (int i = 0; i < totalMaps; ++i) {
      auto& ov = pane.overlays[static_cast<size_t>(i)];
      ImGui::TableNextRow();
      if (ov.kind == MapLayerKind::Products) {
        ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_Header);
        accent.w *= 0.35f;
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(accent));
      }
      ImGui::PushID(i);

      ImGui::TableSetColumnIndex(0);
      if (ov.kind == MapLayerKind::Products) {
        const float txtW = ImGui::CalcTextSize("-").x;
        const float cellW = ImGui::GetContentRegionAvail().x;
        if (cellW > txtW) {
          ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (cellW - txtW) * 0.5f);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("-");
      } else {
        bool vis = false;
        switch (ov.kind) {
          case MapLayerKind::BaseMap:     vis = pane.baseMap.visible; break;
          case MapLayerKind::PolarLegend: vis = pane.showLegend; break;
          case MapLayerKind::GridLegend:  vis = pane.showLatLonGrid; break;
          case MapLayerKind::Shapefile:   vis = ov.shapefile.visible; break;
          case MapLayerKind::Products:    break;
        }
        if (ImGui::Checkbox("##mp_on", &vis)) {
          switch (ov.kind) {
            case MapLayerKind::BaseMap:     pane.baseMap.visible = vis; break;
            case MapLayerKind::PolarLegend: pane.showLegend = vis; break;
            case MapLayerKind::GridLegend:  pane.showLatLonGrid = vis; break;
            case MapLayerKind::Shapefile:   ov.shapefile.visible = vis; break;
            case MapLayerKind::Products:    break;
          }
        }
        if (ImGui::IsItemFocused()) focusedRow = i;
      }

      ImGui::TableSetColumnIndex(1);
      const bool isSel = (i == pane.selectedOverlayIdx);
      const std::string lbl = overlayLabel(ov);
      if (ImGui::Selectable(lbl.c_str(), isSel)) {
        pane.selectedOverlayIdx = i;
      }
      if (isSel) ImGui::SetItemDefaultFocus();
      if (ImGui::IsItemFocused()) focusedRow = i;
      if (ov.kind == MapLayerKind::BaseMap && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Base Map is locked at the bottom of the render stack.");
      }

      if (ov.kind != MapLayerKind::BaseMap) {
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
          ImGui::SetDragDropPayload("RGUI_OVERLAY_ROW", &i, sizeof(int));
          ImGui::TextUnformatted(lbl.c_str());
          ImGui::EndDragDropSource();
        }
        if (ImGui::BeginDragDropTarget()) {
          if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RGUI_OVERLAY_ROW")) {
            if (payload->DataSize == sizeof(int)) {
              pendingDragFrom = *static_cast<const int*>(payload->Data);
              pendingDragTo = i;
            }
          }
          ImGui::EndDragDropTarget();
        }
      }

      ImGui::PopID();
    }
    if (focusedRow >= 0 &&
        myOverlayTableFocusedPaneId == pane.id &&
        myOverlayTableFocusedRow >= 0 &&
        focusedRow != myOverlayTableFocusedRow &&
        focusedRow != pane.selectedOverlayIdx) {
      pane.selectedOverlayIdx = focusedRow;
    }
    myOverlayTableFocusedRow = focusedRow;
    myOverlayTableFocusedPaneId = (focusedRow >= 0) ? pane.id : -1;
    ImGui::EndTable();
  }
  ImGui::EndChild();

  if (pendingDragFrom >= 0 && pendingDragTo >= 0) {
    if (moveOverlayRow(pane, pendingDragFrom, pendingDragTo)) {
      myOverlayTableFocusedRow = -1;
    }
  }

  int selIdx = std::clamp(pane.selectedOverlayIdx, 0, static_cast<int>(pane.overlays.size()) - 1);
  MapLayerKind selKind = pane.overlays[static_cast<size_t>(selIdx)].kind;
  const bool selIsBaseMap = (selKind == MapLayerKind::BaseMap);
  const bool selIsShapefile = (selKind == MapLayerKind::Shapefile);
  const bool canMoveUp = !selIsBaseMap && (selIdx > 0);
  const bool canMoveDown = !selIsBaseMap && (selIdx + 1 < static_cast<int>(pane.overlays.size()) - 1);

  const float halfBtnW = std::max(40.0f, (ImGui::GetContentRegionAvail().x - st.ItemSpacing.x) * 0.5f);
  ImGui::BeginDisabled(!canMoveUp);
  if (ImGui::Button("Up##ov", ImVec2(halfBtnW, 0.0f)) && canMoveUp) {
    if (moveOverlayRow(pane, selIdx, selIdx - 1)) {
      myOverlayTableFocusedRow = -1;
      selIdx = pane.selectedOverlayIdx;
    }
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(!canMoveDown);
  if (ImGui::Button("Down##ov", ImVec2(-1.0f, 0.0f)) && canMoveDown) {
    if (moveOverlayRow(pane, selIdx, selIdx + 1)) {
      myOverlayTableFocusedRow = -1;
      selIdx = pane.selectedOverlayIdx;
    }
  }
  ImGui::EndDisabled();

  if (ImGui::Button("Add Map...##ov", ImVec2(halfBtnW, 0.0f))) {
    myShowAddMapModal = true;
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!selIsShapefile);
  if (ImGui::Button("Delete##ov", ImVec2(-1.0f, 0.0f)) && selIsShapefile) {
    pane.overlays.erase(pane.overlays.begin() + selIdx);
    normalizeOverlayStack(pane);
    myOverlayTableFocusedRow = -1;
    selIdx = pane.selectedOverlayIdx;
    selKind = pane.overlays[static_cast<size_t>(selIdx)].kind;
  }
  ImGui::EndDisabled();
  ImGui::EndChild();

  ImGui::SameLine();

  // Right: Selected overlay properties
  auto& selOv = pane.overlays[static_cast<size_t>(selIdx)];
  ImGui::BeginChild("##maps_props", ImVec2(0.0f, 0.0f), true);
  ImGui::Text("Overlay: %s", overlayLabel(selOv).c_str());
  ImGui::Separator();

  const float propAvail = ImGui::GetContentRegionAvail().x;
  const float ctrlW = std::min(220.0f * myUiMetrics.textScale, std::max(110.0f, propAvail * 0.56f));

  switch (selOv.kind) {
    case MapLayerKind::PolarLegend:
      drawPolarLegendControls(propAvail, ctrlW);
      break;

    case MapLayerKind::GridLegend:
      drawGridLegendControls(propAvail, ctrlW);
      break;

    case MapLayerKind::Products: {
      ImGui::TextWrapped("Active data products render at this position in the stack. Move this slot or other overlays Up/Down to draw overlays above or below products.");
      ImGui::Spacing();
      int visCount = 0;
      std::string prodSummary;
      for (size_t pi = 0; pi < pane.products.size(); ++pi) {
        if (!shouldProductShow(pane, pi)) continue;
        ++visCount;
        if (visCount <= 4) {
          if (!prodSummary.empty()) prodSummary += ", ";
          prodSummary += myData.getShortName(pane.products[pi].productName);
        }
      }
      if (pane.products.empty()) {
        ImGui::TextDisabled("No products loaded in this window.");
      } else {
        if (visCount > 4) prodSummary += ", ...";
        ImGui::TextWrapped("Loaded products: %zu (%d visible%s%s)",
                           pane.products.size(), visCount,
                           prodSummary.empty() ? "" : ": ",
                           prodSummary.c_str());
      }
      ImGui::Spacing();
      if (ImGui::Button("Go to Products Tab##ov_goto_prod")) {
        myControlTab = 0;
      }
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Note: Map and legend text labels always draw on top for readability.");
      ImGui::PopStyleColor();
      break;
    }

    case MapLayerKind::BaseMap: {
      const char* curBaseLabel = pane.baseMap.name.empty() ? "Earth" : pane.baseMap.name.c_str();
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::BeginCombo("Surface", curBaseLabel)) {
        for (const auto& mc : myMapCatalog) {
          if (mc.type != "earth") continue;
          const bool sel = (pane.baseMap.url == mc.resolvedPath);
          if (ImGui::Selectable(mc.name.c_str(), sel)) {
            pane.baseMap.name = mc.name;
            pane.baseMap.url = mc.resolvedPath;
          }
          if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
      }

      float ebPct = std::clamp(myDisplayPrefs.earthBrightness, 0.15f, 1.0f) * 100.0f;
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::SliderFloat("Brightness", &ebPct, 15.0f, 100.0f, "%.0f%%")) {
        myDisplayPrefs.earthBrightness = std::clamp(ebPct / 100.0f, 0.15f, 1.0f);
      }

      static constexpr float kEarthPresets[] = { 1.00f, 0.60f, 0.35f };
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Presets:");
      for (size_t i = 0; i < sizeof(kEarthPresets) / sizeof(kEarthPresets[0]); ++i) {
        char visLbl[16];
        char pLbl[32];
        std::snprintf(visLbl, sizeof(visLbl), "%.0f%%", kEarthPresets[i] * 100.0f);
        std::snprintf(pLbl, sizeof(pLbl), "%s##earth_br_%zu", visLbl, i);
        ImGui::SameLine();
        const bool active = std::abs(myDisplayPrefs.earthBrightness - kEarthPresets[i]) < 0.02f;
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImGui::GetStyleColorVec4(active ? ImGuiCol_TabSelected : ImGuiCol_Tab));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImGui::GetStyleColorVec4(ImGuiCol_TabHovered));
        if (ImGui::Button(pLbl)) {
          myDisplayPrefs.earthBrightness = kEarthPresets[i];
        }
        ImGui::PopStyleColor(2);
      }

      float bgCol[3] = {
        myDisplayPrefs.bgColorR / 255.0f,
        myDisplayPrefs.bgColorG / 255.0f,
        myDisplayPrefs.bgColorB / 255.0f
      };
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::ColorEdit3("Backdrop", bgCol)) {
        myDisplayPrefs.bgColorR = static_cast<unsigned char>(std::clamp(bgCol[0] * 255.0f, 0.0f, 255.0f));
        myDisplayPrefs.bgColorG = static_cast<unsigned char>(std::clamp(bgCol[1] * 255.0f, 0.0f, 255.0f));
        myDisplayPrefs.bgColorB = static_cast<unsigned char>(std::clamp(bgCol[2] * 255.0f, 0.0f, 255.0f));
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Viewport backdrop color shown when Base Map is hidden or off-limb.");
      }

      ImGui::Checkbox("Space Backdrop (Stars & Glow)", &myDisplayPrefs.showSpaceBackdrop);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("In 3D view, renders a twinkling starfield and subtle atmospheric limb glow around Earth.");
      }
      ImGui::Checkbox("Orbiting Satellites", &myDisplayPrefs.showSpaceSatellites);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("In 3D view when zoomed out, renders orbiting weather satellites with glowing orbital tracks and beacons.");
      }

      if (ImGui::Button("Reset Defaults##earth")) {
        const DisplayPrefs defD;
        myDisplayPrefs.earthBrightness = defD.earthBrightness;
        myDisplayPrefs.bgColorR = defD.bgColorR;
        myDisplayPrefs.bgColorG = defD.bgColorG;
        myDisplayPrefs.bgColorB = defD.bgColorB;
        myDisplayPrefs.showSpaceBackdrop = defD.showSpaceBackdrop;
        myDisplayPrefs.showSpaceSatellites = defD.showSpaceSatellites;
      }
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Base Map is locked at the bottom of the render stack.");
      ImGui::PopStyleColor();
      break;
    }

    case MapLayerKind::Shapefile:
      drawShapefileOverlayControls(selOv.shapefile, ctrlW, "ctrl_map", true);
      break;
  }
  ImGui::EndChild();
}

void wg_App::drawShapefileOverlayControls(ShapefileOverlay& ov, float ctrlW,
                                          const char* idPrefix, bool showSourceLine,
                                          bool allowPrefetch)
{
  ImGui::PushID(idPrefix ? idPrefix : "shp_ctrl");

  float op = std::clamp(ov.opacity, 0.1f, 1.0f);
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::SliderFloat("Opacity##mp_op", &op, 0.1f, 1.0f, "%.2f")) {
    ov.opacity = std::clamp(op, 0.1f, 1.0f);
  }

  float col[3] = { ov.r, ov.g, ov.b };
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::ColorEdit3("Map Color", col)) {
    ov.r = col[0];
    ov.g = col[1];
    ov.b = col[2];
  }

  const RgMapShapeType shpType = myRenderer.getShapefileType(ov.url);
  const bool isPoint = (shpType == RgMapShapeType::Point);
  int lw = std::clamp(ov.lineWidth, 1, 5);
  ImGui::SetNextItemWidth(ctrlW);
  if (ImGui::InputInt(isPoint ? "Marker Size##mp_lw" : "Line Thickness##mp_lw", &lw, 1, 1)) {
    ov.lineWidth = std::clamp(lw, 1, 5);
  }

  if (ov.url.empty()) {
    ImGui::TextDisabled("Select a map to configure text overlay.");
  } else {
    const std::vector<std::string>* fields = myRenderer.getShapefileFields(ov.url);
    if (!fields) {
      if (allowPrefetch) {
        myRenderer.prefetchShapefile(ov.url);
        ImGui::TextDisabled("Text Overlay: Loading...");
      } else if (myRenderer.isShapefileLoading(ov.url)) {
        ImGui::TextDisabled("Text Overlay: Loading...");
      } else {
        if (ImGui::Button("Load DBF fields...##mp_load_dbf")) {
          myRenderer.prefetchShapefile(ov.url);
        }
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("Load shapefile header/geometry to inspect available Text Overlay DBF fields.");
        }
      }
    } else if (!fields->empty()) {
      const float checkW = ImGui::GetFrameHeight();
      const float spacing = ImGui::GetStyle().ItemSpacing.x;
      if (ImGui::Checkbox("##mp_lbl_on", &ov.showLabels)) {
        if (ov.showLabels && ov.labelField.empty()) {
          ov.labelField = pickDefaultLabelField(*fields);
        }
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Quickly toggle text overlay labels on or off while keeping the chosen attribute.");
      }
      ImGui::SameLine();

      const char* preview = ov.labelField.empty() ? "None" : ov.labelField.c_str();
      ImGui::SetNextItemWidth(std::max(72.0f, ctrlW - checkW - spacing));
      if (ImGui::BeginCombo("Text Overlay##mp_lbl", preview)) {
        if (ImGui::Selectable("None", ov.labelField.empty())) {
          ov.labelField.clear();
          ov.showLabels = false;
        }
        if (ov.labelField.empty()) ImGui::SetItemDefaultFocus();
        for (const std::string& f : *fields) {
          const bool sel = (ov.labelField == f);
          if (ImGui::Selectable(f.c_str(), sel)) {
            ov.labelField = f;
            ov.showLabels = true;
          }
          if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
      }

      if (ov.showLabels && !ov.labelField.empty()) {
        if (isMapLabelsLoading(ov.url, ov.labelField)) {
          ImGui::TextDisabled("Labels: loading...");
        } else if (const CachedMapLabelSet* lbls = getOrRequestMapLabels(ov.url, ov.labelField)) {
          ImGui::TextDisabled("Labels: %zu entries", lbls->items.size());
        }
      } else if (!ov.labelField.empty()) {
        ImGui::TextDisabled("Labels: off (%s)", ov.labelField.c_str());
      }
    } else {
      ImGui::TextDisabled("No DBF attributes available for text overlay.");
    }
  }

  if (showSourceLine && !ov.url.empty()) {
    ImGui::Spacing();
    ImGui::TextWrapped("Source: %s", ov.url.c_str());
  }

  ImGui::PopID();
}

void wg_App::drawSourcesTab(DisplayPane* pane)
{
  // Keep myActiveSourceName synced to existing sources
  if (myData.sources().empty()) {
    myActiveSourceName.clear();
  } else if (!myData.findSource(myActiveSourceName)) {
    myActiveSourceName = myData.sources().front().name;
  }

  const DataSource* activeSrc = myActiveSourceName.empty() ? nullptr : myData.findSource(myActiveSourceName);

  const ImGuiStyle& style = ImGui::GetStyle();
  const float availW = ImGui::GetContentRegionAvail().x;
  const float actionsW = std::min(myUiMetrics.srcActionsW, std::max(80.0f, availW * 0.24f));

  // Left action button stack matching gtk_ProductSelector.cpp
  ImGui::BeginChild("##src_actions", ImVec2(actionsW, 0.0f), false);
  const char* connLabel = (activeSrc && !activeSrc->connected) ? "Connect" : "Reconnect";
  ImGui::BeginDisabled(!activeSrc);
  if (ImGui::Button(connLabel, ImVec2(-1.0f, 0.0f)) && activeSrc) {
    const std::string sname = activeSrc->name;
    reconnectSourceSafe(sname);
  }
  ImGui::EndDisabled();

  ImGui::BeginDisabled(!activeSrc || !activeSrc->connected);
  if (ImGui::Button("Disconnect", ImVec2(-1.0f, 0.0f)) && activeSrc) {
    myPendingSourceActionName = activeSrc->name;
    myShowDisconnectConfirm = true;
  }
  ImGui::EndDisabled();

  if (ImGui::Button("Add...##src", ImVec2(-1.0f, 0.0f))) {
    myAddSourceError.clear();
    myShowAddSourceModal = true;
  }

  ImGui::Dummy(ImVec2(0.0f, std::round(8.0f * myUiMetrics.textScale)));

  ImGui::BeginDisabled(!activeSrc);
  if (ImGui::Button("Remove##src", ImVec2(-1.0f, 0.0f)) && activeSrc) {
    myPendingSourceActionName = activeSrc->name;
    myShowRemoveConfirm = true;
  }
  ImGui::EndDisabled();

  ImGui::BeginDisabled(myData.sources().empty());
  if (ImGui::Button("Remove All", ImVec2(-1.0f, 0.0f))) {
    myShowRemoveAllConfirm = true;
  }
  ImGui::EndDisabled();
  ImGui::EndChild();

  ImGui::SameLine();

  // Right area: [History button + Status bar] on top, Source notebook tabs below
  ImGui::BeginChild("##src_right", ImVec2(0.0f, 0.0f), false);

  // Top bar: History interval button + colored status bar
  ImGui::BeginDisabled(!activeSrc);
  std::string histLabel = "ALL";
  if (activeSrc && activeSrc->historyMinutes > 0) {
    histLabel = std::to_string(activeSrc->historyMinutes) + " mins";
  }
  const float histBtnW = std::ceil(std::max(
    myUiMetrics.srcHistBtnW,
    ImGui::CalcTextSize(histLabel.c_str()).x + style.FramePadding.x * 2.0f + 10.0f));
  const float topBarH = myUiMetrics.srcTopBarH;
  if (ImGui::Button((histLabel + "##src_hist").c_str(), ImVec2(histBtnW, topBarH)) && activeSrc) {
    myPendingSourceActionName = activeSrc->name;
    myHistoryEditMinutes = activeSrc->historyMinutes;
    if (myHistoryEditMinutes == 0) {
      std::snprintf(myHistoryCustomBuf, sizeof(myHistoryCustomBuf), "All");
    } else {
      std::snprintf(myHistoryCustomBuf, sizeof(myHistoryCustomBuf), "%d", myHistoryEditMinutes);
    }
    myShowHistoryModal = true;
  }
  ImGui::EndDisabled();

  ImGui::SameLine();

  ImVec4 statusBg = ImVec4(0.20f, 0.22f, 0.25f, 1.0f);
  std::string statusMsg = "-- No Sources --";
  if (activeSrc) {
    statusMsg = activeSrc->statusText;
    statusBg = activeSrc->connected
      ? ImVec4(0.20f, 0.56f, 0.34f, 1.0f)   // sea-green connected
      : ImVec4(0.56f, 0.33f, 0.33f, 1.0f);  // rosy-brown disconnected
  }
  const float statusPadY = std::max(2.0f, std::floor((topBarH - myUiMetrics.lineH) * 0.5f));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, statusBg);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(myUiMetrics.statusBarPadX, statusPadY));
  ImGui::BeginChild("##src_status", ImVec2(0.0f, topBarH), true, ImGuiWindowFlags_NoScrollbar);
  ImGui::TextUnformatted(statusMsg.c_str());
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();

  // Source Notebook: one tab per source (no ALL tab, matching bin/wg)
  if (ImGui::BeginTabBar("##source_notebook")) {
    for (const auto& s : myData.sources()) {
      ImVec4 tabCol = s.connected
        ? ImVec4(0.18f, 0.46f, 0.28f, 1.0f)
        : ImVec4(0.48f, 0.27f, 0.27f, 1.0f);
      ImVec4 tabActiveCol = s.connected
        ? ImVec4(0.24f, 0.60f, 0.36f, 1.0f)
        : ImVec4(0.62f, 0.36f, 0.36f, 1.0f);
      ImGui::PushStyleColor(ImGuiCol_Tab, tabCol);
      ImGui::PushStyleColor(ImGuiCol_TabHovered, tabActiveCol);
      ImGui::PushStyleColor(ImGuiCol_TabSelected, tabActiveCol);

      if (ImGui::BeginTabItem(s.name.c_str())) {
        myActiveSourceName = s.name;
        SourceTabState& st = mySourceTabStates[s.name];

        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float splitterW = myUiMetrics.srcSplitterW;
        const float minTableW = std::min(myUiMetrics.srcMinTableW, std::max(60.0f, avail.x * 0.28f));
        const float usableW = std::max(minTableW * 3.0f, avail.x - 2.0f * splitterW);
        const float tableH = std::max(myUiMetrics.frameH * 2.5f, avail.y);

        // Clamp pane fractions so all 3 tables remain >= minTableW wide
        float minFrac = std::min(0.25f, minTableW / usableW);
        st.col1Frac = std::clamp(st.col1Frac, minFrac, 1.0f - 2.0f * minFrac);
        st.col2Frac = std::clamp(st.col2Frac, minFrac, 1.0f - st.col1Frac - minFrac);
        float w1 = usableW * st.col1Frac;
        float w2 = usableW * st.col2Frac;
        float w3 = std::max(minTableW, usableW - w1 - w2);

        // --- Table 1: Product ---
        ImGui::BeginChild("##tbl_prod_wrap", ImVec2(w1, tableH), false);
        if (ImGui::BeginTable("##src_tbl_prod", 1,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable)) {
          ImGui::TableSetupScrollFreeze(0, 1);
          ImGui::TableSetupColumn("Product",
                                  ImGuiTableColumnFlags_DefaultSort |
                                  ImGuiTableColumnFlags_PreferSortAscending |
                                  ImGuiTableColumnFlags_WidthStretch);
          ImGui::TableHeadersRow();

          if (s.connected) {
            struct ProdRow { std::string full; std::string shortNm; };
            std::vector<ProdRow> prodRows;
            for (const auto& pkv : s.products) {
              if (myData.isProductHidden(pkv.first)) continue;
              prodRows.push_back({ pkv.first, myData.getShortName(pkv.first) });
            }
            bool sortDesc = false;
            if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs()) {
              if (specs->SpecsCount > 0) {
                sortDesc = (specs->Specs[0].SortDirection == ImGuiSortDirection_Descending);
              }
            }
            std::sort(prodRows.begin(), prodRows.end(), [&](const ProdRow& a, const ProdRow& b) {
              return sortDesc ? (a.shortNm > b.shortNm) : (a.shortNm < b.shortNm);
            });

            for (const auto& pr : prodRows) {
              ImGui::TableNextRow();
              ImGui::TableSetColumnIndex(0);
              const bool isSel = (st.selectedProduct == pr.full);
              ImVec4 tcol = isSel
                ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f)
                : colorToImVec4(myData.getProductTextColor(pr.full));
              ImGui::PushStyleColor(ImGuiCol_Text, tcol);
              std::string lbl = pr.shortNm + "##prod_" + pr.full;
              if (ImGui::Selectable(lbl.c_str(), isSel,
                                    ImGuiSelectableFlags_AllowDoubleClick)) {
                if (st.selectedProduct != pr.full) {
                  st.selectedProduct = pr.full;
                  st.selectedCategory.clear();
                  st.selectedTimeStr.clear();
                }
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && pane) {
                  showProductInPane(*pane, s.name, pr.full, "default", "default");
                }
              }
              ImGui::PopStyleColor();
            }
          }
          ImGui::EndTable();
        }
        ImGui::EndChild();

        // Splitter 1
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::InvisibleButton("##src_split1", ImVec2(splitterW, tableH));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
          ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
        if (ImGui::IsItemActive()) {
          float dx = ImGui::GetIO().MouseDelta.x / usableW;
          float newF1 = std::clamp(st.col1Frac + dx, minFrac, 1.0f - 2.0f * minFrac);
          float applied = newF1 - st.col1Frac;
          st.col1Frac = newF1;
          st.col2Frac = std::clamp(st.col2Frac - applied, minFrac, 1.0f - st.col1Frac - minFrac);
        }
        {
          ImVec2 rMin = ImGui::GetItemRectMin();
          ImVec2 rMax = ImGui::GetItemRectMax();
          float cx = 0.5f * (rMin.x + rMax.x);
          ImGui::GetWindowDrawList()->AddLine(ImVec2(cx, rMin.y + 4), ImVec2(cx, rMax.y - 4),
                                              IM_COL32(110, 115, 125, 180), 1.0f);
        }

        // --- Table 2: Category | Latest ---
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::BeginChild("##tbl_cat_wrap", ImVec2(w2, tableH), false);
        if (ImGui::BeginTable("##src_tbl_cat", 2,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                              ImGuiTableFlags_Resizable)) {
          ImGui::TableSetupScrollFreeze(0, 1);
          ImGui::TableSetupColumn("Category",
                                  ImGuiTableColumnFlags_DefaultSort |
                                  ImGuiTableColumnFlags_PreferSortAscending |
                                  ImGuiTableColumnFlags_WidthFixed, myUiMetrics.srcCatColW);
          ImGui::TableSetupColumn("Latest",
                                  ImGuiTableColumnFlags_PreferSortAscending |
                                  ImGuiTableColumnFlags_WidthStretch);
          if (st.appliedLayoutGen != myUiLayoutGen) {
            if (ImGuiTable* tbl = ImGui::GetCurrentTable()) {
              if (tbl->ColumnsCount > 0) {
                tbl->Columns[0].WidthRequest = myUiMetrics.srcCatColW;
                tbl->RefScale = ImGui::GetFontSize();
              }
            }
            st.appliedLayoutGen = myUiLayoutGen;
          }
          ImGui::TableHeadersRow();

          if (s.connected && !st.selectedProduct.empty()) {
            auto cats = myData.getCategoriesForProduct(s.name, st.selectedProduct);

            int sortCol = 0;
            bool sortDesc = false;
            if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs()) {
              if (specs->SpecsCount > 0) {
                sortCol = specs->Specs[0].ColumnIndex;
                sortDesc = (specs->Specs[0].SortDirection == ImGuiSortDirection_Descending);
              }
            }
            auto tryParseD = [](const std::string& str, double& out) -> bool {
              if (str.empty()) return false;
              char* endp = nullptr;
              out = std::strtod(str.c_str(), &endp);
              return endp != str.c_str() && *endp == '\0';
            };
            std::sort(cats.begin(), cats.end(), [&](const CategoryRow& a, const CategoryRow& b) {
              bool less = false;
              if (sortCol == 0) {
                double da = 0.0, db = 0.0;
                if (tryParseD(a.category, da) && tryParseD(b.category, db) && std::abs(da - db) > 1e-6) {
                  less = (da < db);
                } else {
                  less = (a.category < b.category);
                }
              } else {
                less = (a.latestTime != b.latestTime) ? (a.latestTime < b.latestTime)
                                                      : (a.latestTimeStr < b.latestTimeStr);
              }
              return sortDesc ? !less : less;
            });

            for (const auto& cr : cats) {
              ImGui::TableNextRow();
              ImGui::TableSetColumnIndex(0);
              const bool isSel = (st.selectedCategory == cr.category);
              std::string lbl = cr.category + "##cat_" + cr.category;
              if (ImGui::Selectable(lbl.c_str(), isSel,
                                    ImGuiSelectableFlags_SpanAllColumns |
                                    ImGuiSelectableFlags_AllowDoubleClick)) {
                if (st.selectedCategory != cr.category) {
                  st.selectedCategory = cr.category;
                  st.selectedTimeStr.clear();
                }
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && pane) {
                  showProductInPane(*pane, s.name, st.selectedProduct, cr.category, "default");
                }
              }
              ImGui::TableSetColumnIndex(1);
              ImGui::TextUnformatted(cr.latestTimeStr.c_str());
            }
          }
          ImGui::EndTable();
        }
        ImGui::EndChild();

        // Splitter 2
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::InvisibleButton("##src_split2", ImVec2(splitterW, tableH));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
          ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
        if (ImGui::IsItemActive()) {
          float dx = ImGui::GetIO().MouseDelta.x / usableW;
          st.col2Frac = std::clamp(st.col2Frac + dx, minFrac, 1.0f - st.col1Frac - minFrac);
        }
        {
          ImVec2 rMin = ImGui::GetItemRectMin();
          ImVec2 rMax = ImGui::GetItemRectMax();
          float cx = 0.5f * (rMin.x + rMax.x);
          ImGui::GetWindowDrawList()->AddLine(ImVec2(cx, rMin.y + 4), ImVec2(cx, rMax.y - 4),
                                              IM_COL32(110, 115, 125, 180), 1.0f);
        }

        // --- Table 3: Time ---
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::BeginChild("##tbl_time_wrap", ImVec2(w3, tableH), false);
        if (ImGui::BeginTable("##src_tbl_time", 1,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable)) {
          ImGui::TableSetupScrollFreeze(0, 1);
          ImGui::TableSetupColumn("Time",
                                  ImGuiTableColumnFlags_DefaultSort |
                                  ImGuiTableColumnFlags_PreferSortDescending |
                                  ImGuiTableColumnFlags_WidthStretch);
          ImGui::TableHeadersRow();

          if (s.connected && !st.selectedProduct.empty() && !st.selectedCategory.empty()) {
            const std::string subKey = (st.selectedCategory == "default") ? "" : st.selectedCategory;
            auto times = myData.getTimesForSubtype(s.name, st.selectedProduct, subKey);

            bool sortDesc = true;
            if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs()) {
              if (specs->SpecsCount > 0) {
                sortDesc = (specs->Specs[0].SortDirection == ImGuiSortDirection_Descending);
              }
            }
            if (sortDesc) {
              std::reverse(times.begin(), times.end());
            }

            for (const auto& entry : times) {
              ImGui::TableNextRow();
              ImGui::TableSetColumnIndex(0);
              const bool isSel = (st.selectedTimeStr == entry.timeStr);
              std::string lbl = entry.timeStr + "##tm_" + entry.timeStr;
              if (ImGui::Selectable(lbl.c_str(), isSel)) {
                st.selectedTimeStr = entry.timeStr;
                if (pane) {
                  showProductInPane(*pane, s.name, st.selectedProduct, st.selectedCategory, entry.timeStr);
                }
              }
            }
          }
          ImGui::EndTable();
        }
        ImGui::EndChild();

        ImGui::EndTabItem();
      }
      ImGui::PopStyleColor(3);
    }
    ImGui::EndTabBar();
  }

  ImGui::EndChild();
}

} // namespace w2sdl
