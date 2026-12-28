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
    if (ImGui::MenuItem("Preferences...", "Ctrl+,")) {
      myPrefsDialog.open();
    }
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

  if (ImGui::BeginMenu("Products")) {
    const ProductLayer* selLayer = nullptr;
    if (pane && pane->selectedProductIdx >= 0 &&
        pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
      selLayer = &pane->products[pane->selectedProductIdx];
    }
    for (const auto& src : myData.sources()) {
      if (ImGui::BeginMenu(src.name.c_str())) {
        for (const auto& pkv : src.products) {
          if (myData.isProductHidden(pkv.first)) continue;
          const bool isSelected = (selLayer != nullptr &&
                                   selLayer->sourceName == src.name &&
                                   selLayer->productName == pkv.first);
          if (ImGui::MenuItem(pkv.first.c_str(), nullptr, isSelected, pane != nullptr) && pane) {
            if (!isSelected) {
              int existingIdx = -1;
              for (size_t pi = 0; pi < pane->products.size(); ++pi) {
                if (pane->products[pi].sourceName == src.name &&
                    pane->products[pi].productName == pkv.first) {
                  existingIdx = static_cast<int>(pi);
                  break;
                }
              }
              if (existingIdx >= 0) {
                pane->products[existingIdx].visible = true;
                selectProductInPane(*pane, existingIdx);
              } else {
                addProductToPane(*pane, src.name, pkv.first, pkv.second.latestSubtype);
              }
            }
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

  if (ImGui::BeginMenu("Navigate")) {
    const bool hasSelProd = (pane && pane->selectedProductIdx >= 0 &&
                             pane->selectedProductIdx < static_cast<int>(pane->products.size()));
    if (ImGui::MenuItem("Previous Time", "[", false, hasSelProd) && pane) stepSelectedLayerTime(*pane, -1);
    if (ImGui::MenuItem("Next Time", "]", false, hasSelProd) && pane) stepSelectedLayerTime(*pane, 1);
    if (ImGui::MenuItem("Latest Time", nullptr, false, hasSelProd) && pane) stepSelectedLayerTime(*pane, 999);
    ImGui::Separator();
    if (ImGui::MenuItem("Higher Elevation", "=", false, hasSelProd) && pane) stepSelectedLayerSubtype(*pane, 1);
    if (ImGui::MenuItem("Lower Elevation", "'", false, hasSelProd) && pane) stepSelectedLayerSubtype(*pane, -1);
    if (ImGui::MenuItem("Lowest Elevation", nullptr, false, hasSelProd) && pane) stepSelectedLayerSubtype(*pane, -999);
    ImGui::Separator();
    const bool looping = pane ? pane->looping : false;
    if (ImGui::MenuItem("Play / Pause Loop", "Space", looping, pane != nullptr) && pane) {
      pane->looping = !pane->looping;
    }
    bool autoUpd = pane ? pane->autoUpdate : false;
    if (ImGui::MenuItem("Auto-Update", nullptr, &autoUpd, pane != nullptr) && pane) {
      pane->autoUpdate = autoUpd;
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Features")) {
    auto drawMenuSection = [](const char* title) {
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextPadding, ImVec2(8.0f, 2.0f));
      ImGui::SeparatorText(title);
      ImGui::PopStyleVar();
      ImGui::PopStyleColor();
    };

    drawMenuSection("Tools");
    bool showTable = pane ? pane->show2DTable : false;
    if (ImGui::MenuItem("2D Table", nullptr, &showTable, pane != nullptr) && pane) {
      pane->show2DTable = showTable;
    }
    bool showVS = pane ? pane->slice.isVSliceActive() : false;
    if (ImGui::MenuItem("Vertical Slice", nullptr, &showVS, pane != nullptr) && pane) {
      setPaneShowVerticalSlice(*pane, showVS);
    }
    bool showCap = pane ? pane->slice.isCappiActive() : false;
    if (ImGui::MenuItem("3D CAPPI", nullptr, &showCap, pane != nullptr) && pane) {
      setPaneShowCappiView(*pane, showCap);
    }
    bool showPpi = pane ? pane->slice.showPpiView : false;
    if (ImGui::MenuItem("PPI View", nullptr, &showPpi, pane != nullptr) && pane) {
      pane->slice.showPpiView = showPpi;
    }
    bool showVolDbg = pane ? pane->slice.showVolumeDebug : false;
    if (ImGui::MenuItem("Volume Debug", nullptr, &showVolDbg, pane != nullptr) && pane) {
      pane->slice.showVolumeDebug = showVolDbg;
    }

    drawMenuSection("HUD");
    bool showStat = pane ? pane->showStatusText : false;
    if (ImGui::MenuItem("Status Text", nullptr, &showStat, pane != nullptr) && pane) {
      pane->showStatusText = showStat;
    }
    bool showCk = pane ? pane->showColorKey : false;
    if (ImGui::MenuItem("Color Key", nullptr, &showCk, pane != nullptr) && pane) {
      pane->showColorKey = showCk;
    }
    bool showTb = pane ? pane->showTitleBar : false;
    if (ImGui::MenuItem("Title Bar", nullptr, &showTb, pane != nullptr) && pane) {
      pane->showTitleBar = showTb;
    }
    bool showLb = pane ? pane->showLoopBar : false;
    if (ImGui::MenuItem("Loop Bar", nullptr, &showLb, pane != nullptr) && pane) {
      pane->showLoopBar = showLb;
    }
    bool showCmp = pane ? pane->showCompass : false;
    if (ImGui::MenuItem("Compass", nullptr, &showCmp, pane != nullptr) && pane) {
      pane->showCompass = showCmp;
    }
    if (ImGui::BeginMenu("Readout")) {
      const bool showRo = pane ? pane->showReadout : false;
      if (ImGui::MenuItem("Show Readout", "R", showRo, pane != nullptr) && pane) {
        setPaneShowReadout(*pane, !pane->showReadout);
      }

      drawMenuSection("Fields");
      ImGui::MenuItem("Latitude / Longitude", nullptr, &myReadoutPrefs.showLatLon);
      ImGui::MenuItem("Azimuth / Range", nullptr, &myReadoutPrefs.showAzRan);
      ImGui::MenuItem("Height above MSL", nullptr, &myReadoutPrefs.showHtSurface);
      ImGui::MenuItem("Height above Radar", nullptr, &myReadoutPrefs.showHtRadar);
      ImGui::MenuItem("Crosshair", nullptr, &myReadoutPrefs.showCrosshair);

      drawMenuSection("Units");
      if (ImGui::MenuItem("English (Kft / nmi)", nullptr, myReadoutPrefs.englishUnits)) {
        myReadoutPrefs.englishUnits = true;
      }
      if (ImGui::MenuItem("Metric (km)", nullptr, !myReadoutPrefs.englishUnits)) {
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
      if (ImGui::BeginMenu("Placement")) {
        static const char* kPlacements[] = {
          "Follow Cursor", "Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right"
        };
        const int curPlacement = std::clamp(myReadoutPrefs.placement, 0, 4);
        for (int pIdx = 0; pIdx < 5; ++pIdx) {
          if (ImGui::MenuItem(kPlacements[pIdx], nullptr, curPlacement == pIdx)) {
            myReadoutPrefs.placement = pIdx;
          }
        }
        ImGui::EndMenu();
      }

      ImGui::Separator();
      if (ImGui::MenuItem("Readout Preferences...")) {
        myPrefsDialog.open(wg_PrefsDialog::PageId::Readout);
      }
      ImGui::EndMenu();
    }

    drawMenuSection("Maps/Overlays");
    if (ImGui::MenuItem("Add Map...")) myShowAddMapModal = true;
    if (pane) {
      ImGui::MenuItem("Polar Legend", nullptr, &pane->showLegend);
      ImGui::MenuItem("Grid Legend", nullptr, &pane->showLatLonGrid);
      for (size_t i = 0; i < pane->overlays.size(); ++i) {
        auto& ov = pane->overlays[i];
        if (ov.kind != MapLayerKind::Shapefile) continue;
        std::string lbl = (ov.shapefile.name.empty() ? std::string("Map") : ov.shapefile.name) +
                          "##menu_ov_shp_" + std::to_string(i);
        ImGui::MenuItem(lbl.c_str(), nullptr, &ov.shapefile.visible);
      }
      ImGui::MenuItem("Base Map", nullptr, &pane->baseMap.visible);
    }

    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Camera")) {
    bool flat = pane ? pane->flatProjection : false;
    if (ImGui::MenuItem("Plan View (Flat 2D)", "KP_5", &flat, pane != nullptr) && pane) {
      setPaneFlatProjection(*pane, flat);
    }
    if (ImGui::MenuItem("Zoom In", "KP_+") && pane) {
      pane->camera.zoomWheel(1.0);
      syncOtherCameras(*pane);
      notifyPaneCompassMoving(*pane, false, 0.35f);
    }
    if (ImGui::MenuItem("Zoom Out", "KP_-") && pane) {
      pane->camera.zoomWheel(-1.0);
      syncOtherCameras(*pane);
      notifyPaneCompassMoving(*pane, false, 0.35f);
    }
    if (ImGui::MenuItem("Center on Active Product") && pane &&
        pane->selectedProductIdx >= 0 &&
        pane->selectedProductIdx < static_cast<int>(pane->products.size())) {
      centerCameraOnProduct(*pane, pane->products[pane->selectedProductIdx]);
      syncOtherCameras(*pane);
    }
    ImGui::Separator();
    if (ImGui::BeginMenu("Saved Waypoints", pane != nullptr)) {
      if (myCameraBookmarks.empty()) {
        ImGui::MenuItem("No Saved Waypoints", nullptr, false, false);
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

  if (ImGui::BeginMenu("Help")) {
    if (ImGui::MenuItem("About RGUI")) myAboutDialog.open();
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

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float grpPadX = std::round(3.0f * scale);
    const float grpPadY = std::max(1.0f, std::min(padY - 1.0f, std::round(2.0f * scale)));
    const float grpGap = std::round(8.0f * scale);
    const float grpRounding = std::max(3.0f, ImGui::GetStyle().FrameRounding);
    const ImU32 grpBg = ImGui::GetColorU32(ImGuiCol_FrameBg, 0.45f);
    const ImU32 grpBorder = ImGui::GetColorU32(ImGuiCol_Border, 0.75f);

    auto drawToolbarGroup = [&](auto&& drawButtonsFn) {
      dl->ChannelsSplit(2);
      dl->ChannelsSetCurrent(1);
      const float x0 = ImGui::GetCursorScreenPos().x;
      const float y0 = ImGui::GetCursorScreenPos().y - grpPadY;
      ImGui::Dummy(ImVec2(grpPadX, btnSz));
      ImGui::SameLine(0.0f, 0.0f);
      drawButtonsFn();
      ImGui::SameLine(0.0f, 0.0f);
      ImGui::Dummy(ImVec2(grpPadX, btnSz));
      const float x1 = ImGui::GetItemRectMax().x;
      const float y1 = y0 + btnSz + grpPadY * 2.0f;
      dl->ChannelsSetCurrent(0);
      dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), grpBg, grpRounding);
      dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), grpBorder, grpRounding);
      dl->ChannelsMerge();
    };

    // Group 1: Navigate (Back, Sync, Next, Latest | Loop, Auto-Update)
    drawToolbarGroup([&]() {
      const TimeHeightStepInfo thStep = (hasSel && selLayer)
        ? computeTimeHeightStepInfo(*selLayer, nav)
        : TimeHeightStepInfo{};

      const bool canBack = thStep.active ? thStep.canPrev : (hasSel && nav.prevTime.valid);
      std::string backTip;
      if (thStep.active) {
        backTip = thStep.canPrev
          ? ((thStep.prevIsFileRollover ? "Back (prev file): " : "Back: ") +
             wg_DataManager::formatTimeHMS(thStep.prevDisplayTime))
          : "Back (None)";
      } else {
        backTip = (hasSel && nav.prevTime.valid)
          ? ("Back: " + wg_DataManager::formatTimeHMS(nav.prevTime.entry.time))
          : "Back (None)";
      }
      if (drawToolbarIconButton("##tb_back", myIcons, IconId::NavBack, backTip.c_str(),
                                false, canBack,
                                btnSz, iconSz) && pane && selLayer) {
        stepSelectedLayerTime(*pane, -1);
      }
      ImGui::SameLine();

      const RgTime layerSyncTime = thStep.active ? thStep.curSubTime : (selLayer ? selLayer->currentTime : RgTime{});
      const bool canSync = hasSel && (layerSyncTime != simTime);
      std::string syncTip = canSync
                              ? ("Sync Simtime to " + wg_DataManager::formatTimeHMS(layerSyncTime))
                              : "Synced";
      if (drawToolbarIconButton("##tb_sync", myIcons, IconId::NavSync, syncTip.c_str(),
                                false, canSync,
                                btnSz, iconSz) && pane) {
        syncPaneToSelectedLayer(*pane);
      }
      ImGui::SameLine();

      const bool canNext = thStep.active ? thStep.canNext : (hasSel && nav.nextTime.valid);
      std::string nextTip;
      if (thStep.active) {
        nextTip = thStep.canNext
          ? ((thStep.nextIsFileRollover ? "Next (next file): " : "Next: ") +
             wg_DataManager::formatTimeHMS(thStep.nextDisplayTime))
          : "Next (At latest)";
      } else {
        nextTip = (hasSel && nav.nextTime.valid)
          ? ("Next: " + wg_DataManager::formatTimeHMS(nav.nextTime.entry.time))
          : "Next (At latest)";
      }
      if (drawToolbarIconButton("##tb_next", myIcons, IconId::NavNext, nextTip.c_str(),
                                false, canNext,
                                btnSz, iconSz) && pane && selLayer) {
        stepSelectedLayerTime(*pane, 1);
      }
      ImGui::SameLine();

      const bool canLatest = thStep.active
        ? thStep.canLatest
        : (hasSel && nav.latestTime.valid && (nav.latestTime.entry.time != selLayer->currentTime));
      std::string latestTip;
      if (thStep.active) {
        latestTip = thStep.canLatest
          ? ("Latest: " + wg_DataManager::formatTimeHMS(thStep.latestDisplayTime))
          : "Latest (Already at latest)";
      } else {
        latestTip = canLatest
          ? ("Latest: " + wg_DataManager::formatTimeHMS(nav.latestTime.entry.time))
          : "Latest (Already at latest)";
      }
      if (drawToolbarIconButton("##tb_latest", myIcons, IconId::NavLatest, latestTip.c_str(),
                                false, canLatest,
                                btnSz, iconSz) && pane && selLayer) {
        stepSelectedLayerTime(*pane, 999);
      }
      ImGui::SameLine();

      drawToolbarSeparator(btnSz, sepH);
      ImGui::SameLine();

      if (drawToolbarIconButton("##tb_loop", myIcons, IconId::Loop,
                                "Loop (Space)", hasPane && pane->looping, hasPane,
                                btnSz, iconSz) && pane) {
        pane->looping = !pane->looping;
      }
      ImGui::SameLine();

      if (drawToolbarIconButton("##tb_update", myIcons, IconId::AutoUpdate,
                                "Auto-Update", hasPane && pane->autoUpdate, hasPane,
                                btnSz, iconSz) && pane) {
        pane->autoUpdate = !pane->autoUpdate;
      }
    });
    ImGui::SameLine(0.0f, grpGap);

    // Group 2: Tools (2D Tracking Tool, Vertical Slice Tool)
    drawToolbarGroup([&]() {
      if (drawToolbarIconButton("##tb_table2d", myIcons, IconId::Table2D,
                                "2D Tracking Tool", hasPane && pane->show2DTable, hasPane,
                                btnSz, iconSz) && pane) {
        pane->show2DTable = !pane->show2DTable;
      }
      ImGui::SameLine();

      const bool isVS = hasPane && pane->slice.isVSliceActive();
      if (drawToolbarIconButton("##tb_vslice", myIcons, IconId::VSlice,
                                "Vertical Slice Tool", isVS, hasPane,
                                btnSz, iconSz) && pane) {
        setPaneShowVerticalSlice(*pane, !isVS);
      }
    });
    ImGui::SameLine(0.0f, grpGap);

    // Group 3: HUD (Color Key, Readout)
    drawToolbarGroup([&]() {
      if (drawToolbarIconButton("##tb_colorkey", myIcons, IconId::ColorKey,
                                "Color Key", hasPane && pane->showColorKey, hasPane,
                                btnSz, iconSz) && pane) {
        pane->showColorKey = !pane->showColorKey;
      }
      ImGui::SameLine();

      if (drawToolbarIconButton("##tb_readout", myIcons, IconId::Readout,
                                "Readout (R)", hasPane && pane->showReadout, hasPane,
                                btnSz, iconSz) && pane) {
        setPaneShowReadout(*pane, !pane->showReadout);
      }
    });
    ImGui::SameLine(0.0f, grpGap);

    // Group 4: Camera (Plan View / Flat 2D)
    drawToolbarGroup([&]() {
      const bool isFlat = hasPane && pane->flatProjection;
      if (drawToolbarIconButton("##tb_planview", myIcons, IconId::PlanView,
                                "Plan View / Flat 2D Projection (Numpad 5)", isFlat, hasPane,
                                btnSz, iconSz) && pane) {
        setPaneFlatProjection(*pane, !pane->flatProjection);
      }
    });

    const float lastRightX = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;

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
    if (rightX > lastRightX + 10.0f) {
      ImGui::SameLine(rightX);
      ImGui::Dummy(ImVec2(frameW, frameH));
      const ImVec2 rMin = ImGui::GetItemRectMin();
      const ImVec2 rMax = ImGui::GetItemRectMax();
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
