#include "rgApp.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace w2sdl
{

float wg_App::toolbarHeightPx() const
{
  const float scale = std::max(std::clamp(myGuiPrefs.displayScale, 0.75f, 2.0f),
                               ImGui::GetFontSize() / 14.0f);
  const float btnSz = std::round(24.0f * scale);
  const float textH = ImGui::GetFontSize() + 8.0f;
  return std::max(34.0f, std::max(btnSz, textH) + 10.0f);
}

void wg_App::drawMainMenuBar()
{
  if (!ImGui::BeginMainMenuBar()) return;
  DisplayPane* pane = activePane();

  if (ImGui::BeginMenu("File")) {
    if (ImGui::MenuItem("Save Settings", "Ctrl+S")) savePrefs();
    if (!myPlatform.isWebPlatform()) {
      ImGui::Separator();
      if (ImGui::MenuItem("Quit without Saving", "Ctrl+Q")) myShouldQuit = true;
      if (ImGui::MenuItem("Exit and Save Settings", "Ctrl+X")) {
        if (savePrefs()) myShouldQuit = true;
      }
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("View")) {
    if (ImGui::BeginMenu("Set Main Window")) {
      std::vector<size_t> order;
      order.reserve(myPanes.size());
      for (size_t i = 0; i < myPanes.size(); ++i) order.push_back(i);
      std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return myPanes[a].id < myPanes[b].id;
      });
      for (size_t idx : order) {
        const bool isMain = (idx == 0);
        std::string label = myPanes[idx].title + "##setmain_" + std::to_string(myPanes[idx].id);
        if (ImGui::MenuItem(label.c_str(), nullptr, isMain)) {
          setMainWindow(idx);
        }
      }
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem("New Window", "Ctrl+N")) addNewPane(true);
    ImGui::Separator();
    if (ImGui::BeginMenu("Layout")) {
      if (ImGui::MenuItem("Right Side", nullptr, myLayoutMode == LayoutMode::RightC)) {
        setLayoutMode(LayoutMode::RightC);
      }
      if (ImGui::MenuItem("Right Side without Controls", nullptr, myLayoutMode == LayoutMode::Right)) {
        setLayoutMode(LayoutMode::Right);
      }
      if (ImGui::MenuItem("Tile", nullptr, myLayoutMode == LayoutMode::TileC)) {
        setLayoutMode(LayoutMode::TileC);
      }
      if (ImGui::MenuItem("Tile without Controls", nullptr, myLayoutMode == LayoutMode::Tile)) {
        setLayoutMode(LayoutMode::Tile);
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Re-apply Auto Layout")) {
        myNeedLayout = true;
      }
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Full Screen", "Ctrl+F", myFullscreen)) {
      if (!myFullscreen) captureNonFullscreenWindowGeom();
      myFullscreen = !myFullscreen;
      SDL_SetWindowFullscreen(myWindow, myFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    ImGui::MenuItem("Show Toolbar", "Ctrl+T", &myShowToolbar);
    if (ImGui::MenuItem("Toggle Control Panel", "Ctrl+P", myShowControlPanel)) {
      setControlPanelVisible(!myShowControlPanel);
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Navigate")) {
    if (ImGui::MenuItem("Previous Time", "[") && pane) stepSelectedLayerTime(*pane, -1);
    if (ImGui::MenuItem("Next Time", "]") && pane) stepSelectedLayerTime(*pane, 1);
    if (ImGui::MenuItem("Latest Time") && pane) stepSelectedLayerTime(*pane, 999);
    ImGui::Separator();
    if (ImGui::MenuItem("Higher Elevation", "=") && pane) stepSelectedLayerSubtype(*pane, 1);
    if (ImGui::MenuItem("Lower Elevation", "'") && pane) stepSelectedLayerSubtype(*pane, -1);
    if (ImGui::MenuItem("Lowest Elevation") && pane) stepSelectedLayerSubtype(*pane, -999);
    ImGui::Separator();
    bool looping = pane ? pane->looping : false;
    if (ImGui::MenuItem("Play / Pause Loop", "Space", looping) && pane) {
      pane->looping = !pane->looping;
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Camera")) {
    if (ImGui::MenuItem("Plan View", "KP_5") && pane) {
      setPaneFlatProjection(*pane, true);
    }
    if (ImGui::MenuItem("Zoom In", "KP_+") && pane) {
      pane->camera.zoomWheel(1.0);
      syncOtherCameras(*pane);
    }
    if (ImGui::MenuItem("Zoom Out", "KP_-") && pane) {
      pane->camera.zoomWheel(-1.0);
      syncOtherCameras(*pane);
    }
    if (ImGui::MenuItem("Center on Active Product") && pane &&
        pane->selectedProductIdx >= 0 &&
        pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
      centerCameraOnProduct(*pane, pane->products[pane->selectedProductIdx]);
      syncOtherCameras(*pane);
    }
    ImGui::Separator();
    if (ImGui::BeginMenu("Saved Views", pane != nullptr)) {
      if (myCameraBookmarks.empty()) {
        ImGui::MenuItem("No Saved Views", nullptr, false, false);
      } else {
        for (size_t i = 0; i < myCameraBookmarks.size(); ++i) {
          const auto& bm = myCameraBookmarks[i];
          std::string itemLbl = bm.name + "##menu_cam_bm_" + std::to_string(i);
          if (ImGui::MenuItem(itemLbl.c_str()) && pane) {
            selectCameraBookmark(static_cast<int>(i));
            applyCameraBookmark(*pane, bm);
          }
        }
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Manage in Camera Tab...")) {
        if (!myShowControlPanel) setControlPanelVisible(true);
        myControlTab = 3;
      }
      ImGui::EndMenu();
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Options")) {
    if (pane) {
      bool flat = pane->flatProjection;
      if (ImGui::MenuItem("Flat Earth Projection", nullptr, &flat)) {
        setPaneFlatProjection(*pane, flat);
      }
      ImGui::MenuItem("Show ColorKey", nullptr, &pane->showColorKey);
      ImGui::MenuItem("Auto-Update", nullptr, &pane->autoUpdate);
      ImGui::MenuItem("Show 2D Table View", nullptr, &pane->show2DTable);
      bool showVS = pane->slice.isVSliceActive();
      if (ImGui::MenuItem("Show Vertical Slice", nullptr, &showVS)) {
        setPaneShowVerticalSlice(*pane, showVS);
      }
      bool showCap = pane->slice.isCappiActive();
      if (ImGui::MenuItem("Show 3D CAPPI View", nullptr, &showCap)) {
        setPaneShowCappiView(*pane, showCap);
      }
      ImGui::MenuItem("Show PPI View", nullptr, &pane->slice.showPpiView);
      ImGui::MenuItem("Show Title Bar", nullptr, &pane->showTitleBar);
      ImGui::MenuItem("Show Loop Bar", nullptr, &pane->showLoopBar);
    }
    ImGui::Separator();
    if (ImGui::BeginMenu("Readout")) {
      bool showRo = pane ? pane->showReadout : false;
      if (ImGui::MenuItem("Show Readout", "R", showRo, pane != nullptr) && pane) {
        setPaneShowReadout(*pane, !pane->showReadout);
      }
      ImGui::Separator();
      ImGui::MenuItem("Show Latitude/Longitude", nullptr, &myReadoutPrefs.showLatLon);
      ImGui::MenuItem("Show Azimuth/Range", nullptr, &myReadoutPrefs.showAzRan);
      ImGui::MenuItem("Show Height above MSL", nullptr, &myReadoutPrefs.showHtSurface);
      ImGui::MenuItem("Show Height above Radar", nullptr, &myReadoutPrefs.showHtRadar);
      ImGui::Separator();
      if (ImGui::MenuItem("English Units (Kft / nmi)", nullptr, myReadoutPrefs.englishUnits)) {
        myReadoutPrefs.englishUnits = true;
      }
      if (ImGui::MenuItem("Metric Units (km)", nullptr, !myReadoutPrefs.englishUnits)) {
        myReadoutPrefs.englishUnits = false;
      }
      ImGui::Separator();
      if (ImGui::BeginMenu("Cursor Data Mode")) {
        if (ImGui::MenuItem("Selected Source / Product Only", nullptr, myReadoutPrefs.displayMode == 0)) {
          myReadoutPrefs.displayMode = 0;
        }
        if (ImGui::MenuItem("Selected Source All Products", nullptr, myReadoutPrefs.displayMode == 1)) {
          myReadoutPrefs.displayMode = 1;
        }
        if (ImGui::MenuItem("All Sources & Products", nullptr, myReadoutPrefs.displayMode == 2)) {
          myReadoutPrefs.displayMode = 2;
        }
        ImGui::EndMenu();
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Edit Preferences...", "Ctrl+,")) {
      myPrefsDialog.open();
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Products")) {
    for (const auto& src : myData.sources()) {
      if (ImGui::BeginMenu(src.name.c_str())) {
        for (const auto& pkv : src.products) {
          if (myData.isProductHidden(pkv.first)) continue;
          if (ImGui::MenuItem(pkv.first.c_str()) && pane) {
            addProductToPane(*pane, src.name, pkv.first, pkv.second.latestSubtype);
          }
        }
        ImGui::EndMenu();
      }
    }
    if (myData.sources().empty()) {
      ImGui::TextDisabled("No data sources loaded");
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Overlays")) {
    if (ImGui::MenuItem("Add Map Overlay...")) myShowAddMapModal = true;
    if (pane) {
      ImGui::Separator();
      ImGui::MenuItem("Show Base Map", nullptr, &pane->baseMap.visible);
      ImGui::MenuItem("Status Text", nullptr, &pane->showStatusText);
      ImGui::MenuItem("Polar Legend", nullptr, &pane->showLegend);
      ImGui::MenuItem("Grid Legend", nullptr, &pane->showLatLonGrid);
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Help")) {
    if (ImGui::MenuItem("About WG")) myAboutDialog.open();
    ImGui::EndMenu();
  }

  ImGui::EndMainMenuBar();
}

void wg_App::drawToolbar()
{
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const float scale = std::max(std::clamp(myGuiPrefs.displayScale, 0.75f, 2.0f),
                               ImGui::GetFontSize() / 14.0f);
  const float btnSz = std::round(24.0f * scale);
  const float iconSz = std::round(16.0f * scale);
  const float sepH = std::round(18.0f * scale);
  const float toolbarH = toolbarHeightPx();

  ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y));
  ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, toolbarH));

  ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                           ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;

  const float padY = std::max(3.0f, std::floor((toolbarH - btnSz) * 0.5f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * scale, padY));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f * scale, 4.0f * scale));
  if (ImGui::Begin("##wg_toolbar", nullptr, flags)) {
    DisplayPane* pane = activePane();
    const bool hasPane = (pane != nullptr);

    // 1. Color Key toggle
    if (drawToolbarIconButton("##tb_colorkey", myIcons, IconId::ColorKey,
                              "Color Key", hasPane && pane->showColorKey, hasPane,
                              btnSz, iconSz) && pane) {
      pane->showColorKey = !pane->showColorKey;
    }
    ImGui::SameLine();

    // 2. Readout toggle
    if (drawToolbarIconButton("##tb_readout", myIcons, IconId::Readout,
                              "Readout (R)", hasPane && pane->showReadout, hasPane,
                              btnSz, iconSz) && pane) {
      setPaneShowReadout(*pane, !pane->showReadout);
    }
    ImGui::SameLine();

    drawToolbarSeparator(btnSz, sepH);
    ImGui::SameLine();

    // 3. Loop toggle
    if (drawToolbarIconButton("##tb_loop", myIcons, IconId::Loop,
                              "Loop (Space)", hasPane && pane->looping, hasPane,
                              btnSz, iconSz) && pane) {
      pane->looping = !pane->looping;
    }
    ImGui::SameLine();

    // 4. Auto-Update toggle
    if (drawToolbarIconButton("##tb_update", myIcons, IconId::AutoUpdate,
                              "Auto-Update", hasPane && pane->autoUpdate, hasPane,
                              btnSz, iconSz) && pane) {
      pane->autoUpdate = !pane->autoUpdate;
    }
    ImGui::SameLine();

    drawToolbarSeparator(btnSz, sepH);
    ImGui::SameLine();

    // 5. Flat Projection / Plan View toggle
    const bool isFlat = hasPane && pane->flatProjection;
    if (drawToolbarIconButton("##tb_planview", myIcons, IconId::PlanView,
                              "Flat Projection / Plan View (Numpad 5)", isFlat, hasPane,
                              btnSz, iconSz) && pane) {
      setPaneFlatProjection(*pane, !pane->flatProjection);
    }
    ImGui::SameLine();

    // 5b. Vertical Slice view toggle
    const bool isVS = hasPane && pane->slice.isVSliceActive();
    if (drawToolbarIconButton("##tb_vslice", myIcons, IconId::VSlice,
                              "Vertical Slice View", isVS, hasPane,
                              btnSz, iconSz) && pane) {
      setPaneShowVerticalSlice(*pane, !isVS);
    }
    ImGui::SameLine();

    drawToolbarSeparator(btnSz, sepH);
    ImGui::SameLine();

    // 6. Product Time Navigation group (Back, Sync, Next, Latest)
    ProductLayer* selLayer = nullptr;
    if (pane && pane->selectedProductIdx >= 0 &&
        pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
      selLayer = &pane->products[pane->selectedProductIdx];
    }
    const bool hasSel = (selLayer != nullptr && selLayer->hasRecord);
    const LoadedProduct* selLoaded = hasSel
                                       ? myData.requestProduct(selLayer->sourceName, selLayer->currentRecord)
                                       : nullptr;
    NavInfo nav;
    if (hasSel) {
      nav = myData.computeNavInfo(selLayer->sourceName, selLayer->productName,
                                  selLayer->subtype, selLayer->currentTime);
    }

    const RgTime simTime = hasPane ? effectivePaneSimTime(*pane) : myData.globalLatestTime();

    std::string backTip = (hasSel && nav.prevTime.valid)
                            ? ("Back: " + wg_DataManager::formatTimeHMS(nav.prevTime.entry.time))
                            : "Back (None)";
    if (drawToolbarIconButton("##tb_back", myIcons, IconId::NavBack, backTip.c_str(),
                              false, hasSel && nav.prevTime.valid,
                              btnSz, iconSz) && pane && selLayer) {
      gotoRecord(*pane, pane->selectedProductIdx, nav.prevTime.entry, NavKind::Time);
    }
    ImGui::SameLine();

    const bool canSync = hasSel && (selLayer->currentTime != simTime);
    std::string syncTip = canSync
                            ? ("Sync Simtime to " + wg_DataManager::formatTimeHMS(selLayer->currentTime))
                            : "Synced";
    if (drawToolbarIconButton("##tb_sync", myIcons, IconId::NavSync, syncTip.c_str(),
                              false, canSync,
                              btnSz, iconSz) && pane) {
      syncPaneToSelectedLayer(*pane);
    }
    ImGui::SameLine();

    std::string nextTip = (hasSel && nav.nextTime.valid)
                            ? ("Next: " + wg_DataManager::formatTimeHMS(nav.nextTime.entry.time))
                            : "Next (At latest)";
    if (drawToolbarIconButton("##tb_next", myIcons, IconId::NavNext, nextTip.c_str(),
                              false, hasSel && nav.nextTime.valid,
                              btnSz, iconSz) && pane && selLayer) {
      gotoRecord(*pane, pane->selectedProductIdx, nav.nextTime.entry, NavKind::Time);
    }
    ImGui::SameLine();

    const bool canLatest = hasSel && nav.latestTime.valid &&
                           (nav.latestTime.entry.time != selLayer->currentTime);
    std::string latestTip = canLatest
                              ? ("Latest: " + wg_DataManager::formatTimeHMS(nav.latestTime.entry.time))
                              : "Latest (Already at latest)";
    if (drawToolbarIconButton("##tb_latest", myIcons, IconId::NavLatest, latestTip.c_str(),
                              false, canLatest,
                              btnSz, iconSz) && pane && selLayer) {
      gotoRecord(*pane, pane->selectedProductIdx, nav.latestTime.entry, NavKind::Time);
    }

    // Right-aligned status text recessed frame (toolbar-pattern)
    std::string simStr;
    if (pane && !myStatusTextPrefs.toolbarPattern.empty()) {
      simStr = formatStatusPattern(myStatusTextPrefs.toolbarPattern, *pane, selLayer, selLoaded);
    } else {
      simStr = "Simtime: [" + wg_DataManager::formatTimeFull(simTime) + "]";
    }
    if (simStr.empty()) {
      simStr = "Simtime: [" + wg_DataManager::formatTimeFull(simTime) + "]";
    }
    const ImVec2 textSz = ImGui::CalcTextSize(simStr.c_str());
    const float padX = 8.0f * scale;
    const float frameW = textSz.x + 2.0f * padX;
    const float frameH = std::max(btnSz, textSz.y + 6.0f);
    const float rightX = ImGui::GetWindowWidth() - frameW - 8.0f * scale;
    if (rightX > ImGui::GetCursorPosX() + 10.0f) {
      ImGui::SameLine(rightX);
      ImGui::Dummy(ImVec2(frameW, frameH));
      const ImVec2 rMin = ImGui::GetItemRectMin();
      const ImVec2 rMax = ImGui::GetItemRectMax();
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const float rounding = ImGui::GetStyle().FrameRounding;
      dl->AddRectFilled(rMin, rMax, ImGui::GetColorU32(ImGuiCol_FrameBg), rounding);
      dl->AddRect(rMin, rMax, ImGui::GetColorU32(ImGuiCol_Border), rounding);
      const float ty = std::floor(rMin.y + (frameH - textSz.y) * 0.5f);
      dl->AddText(ImVec2(std::floor(rMin.x + padX), ty),
                  ImGui::GetColorU32(ImGuiCol_Text), simStr.c_str());
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void wg_App::drawStatusToast()
{
  if (myStatusMessageTimer <= 0.0f || myStatusMessage.empty()) return;

  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const float alpha = std::clamp(myStatusMessageTimer / 0.5f, 0.0f, 1.0f);
  const float topY = vp->WorkPos.y + (myShowToolbar ? (toolbarHeightPx() + 6.0f) : 6.0f);

  ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 12.0f, topY),
                          ImGuiCond_Always, ImVec2(1.0f, 0.0f));
  ImGui::SetNextWindowBgAlpha(0.88f * alpha);

  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                           ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                           ImGuiWindowFlags_NoDocking;

  const ImVec4 borderCol = myStatusIsError
    ? ImVec4(0.95f, 0.30f, 0.30f, alpha)
    : ImVec4(0.28f, 0.80f, 0.42f, alpha);
  const ImVec4 textCol = myStatusIsError
    ? ImVec4(1.0f, 0.55f, 0.55f, alpha)
    : ImVec4(0.70f, 1.0f, 0.78f, alpha);

  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.11f, 0.14f, 0.92f * alpha));
  ImGui::PushStyleColor(ImGuiCol_Border, borderCol);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(10.0f * myUiMetrics.textScale, 6.0f * myUiMetrics.textScale));
  if (ImGui::Begin("##wg_status_toast", nullptr, flags)) {
    ImGui::TextColored(textCol, "%s", myStatusMessage.c_str());
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
  ImGui::PopStyleColor(2);
}

} // namespace w2sdl
