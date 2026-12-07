#include "rgApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace w2sdl
{

namespace
{

const char* layoutModeDisplayName(LayoutMode mode)
{
  switch (mode) {
    case LayoutMode::RightC: return "Right Side";
    case LayoutMode::Right:  return "Right Side without Controls";
    case LayoutMode::TileC:  return "Tile";
    case LayoutMode::Tile:   return "Tile without Controls";
  }
  return "Unknown";
}

} // namespace

void wg_App::drawModals()
{
  // About Modal
  AboutRuntimeStats aboutStats;
  for (const auto& p : myPanes) {
    if (p.open) {
      ++aboutStats.paneCount;
      aboutStats.activeProductLayers += p.products.size();
    }
  }
  aboutStats.sourceCount = myData.sources().size();
  for (const auto& s : myData.sources()) {
    if (s.connected) ++aboutStats.connectedSourceCount;
  }
  aboutStats.cachedProducts = myData.cacheSize();
  aboutStats.cacheCapacity = myData.cacheCapacity();
  aboutStats.layoutName = layoutModeDisplayName(myLayoutMode);
  aboutStats.configLocation = myPlatform.configLocationDisplay();
  myAboutDialog.draw(aboutStats);

  // Modeless Edit Preferences Dialog
  if (myPrefsDialog.isOpen()) {
    PrefsDialogContext pctx {
      mySyncGroups,
      myDisplayPrefs,
      myStatusTextPrefs,
      myLoopPrefs,
      myDataResPrefs,
      mySnapshotPrefs,
      myCachePrefs,
      myPathPrefs,
      myDebugPrefs,
      myGuiPrefs,
      myReadoutPrefs,
      myGuiFonts,
      myPanes,
      myData.cacheSize(),
      myData.cacheCapacity(),
      myUiLayoutGen,
      myPlatform.currentWorkingDirectory(),
      myPlatform.defaultTempDirectory(),
      myPlatform.isWebPlatform(),
      [this]() { myGuiStyleDirty = true; },
      [this](bool show) {
        for (auto& p : myPanes) p.showTitleBar = show;
      },
      [this]() {
        myData.clearAllCache();
        myRenderer.retireAllProducts();
      },
      [this](int sz) {
        myData.setCacheCapacity(static_cast<size_t>(std::max(1, sz)));
      },
      [this]() { clearProductCacheSafe(); },
      [this]() { clearColorMapsSafe(); },
      [this]() { savePrefs(); },
      [this]() {
        myGlobalSliceProbe.sampleRes = std::clamp(myDataResPrefs.sliceMinResolution, 8, 200);
        myGlobalSliceProbe.touchOptions();
      },
      [this]() {
        if (const DisplayPane* ap = activePane()) {
          myDisplayPrefs.defaultHomeLat = std::clamp(ap->camera.latDeg(), -89.0, 89.0);
          myDisplayPrefs.defaultHomeLon = std::clamp(ap->camera.lonDeg(), -180.0, 180.0);
          myDisplayPrefs.defaultHomeHeightKm = std::clamp(ap->camera.heightKm(), 10.0, 25000.0);
        }
      },
      [this]() {
        if (DisplayPane* ap = activePane()) {
          ap->camera.goToLocation(
            std::clamp(myDisplayPrefs.defaultHomeLon, -180.0, 180.0),
            std::clamp(myDisplayPrefs.defaultHomeLat, -89.0, 89.0),
            std::clamp(myDisplayPrefs.defaultHomeHeightKm, 10.0, 25000.0),
            0.0, 0.0);
          syncOtherCameras(*ap);
        }
      },
      [this](float sec) {
        myPollIntervalSec = std::clamp(static_cast<double>(sec), 0.5, 300.0);
        myPollAccumSec = 0.0;
      },
      [this](bool enabled) {
        if (!myPlatform.isWebPlatform()) {
          SDL_GL_SetSwapInterval(enabled ? 1 : 0);
        }
      }
    };
    myPrefsDialog.draw(pctx);
  }

  const float s = myUiMetrics.textScale;
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  auto modalBtnW = [&](const char* lbl, float minBase = 100.0f) -> float {
    return std::max(minBase * s, ImGui::CalcTextSize(lbl).x + st.FramePadding.x * 2.0f + 14.0f);
  };

  // Add Source Modal
  if (myShowAddSourceModal) {
    ImGui::OpenPopup("Add Data Source");
    myShowAddSourceModal = false;
  }
  if (ImGui::BeginPopupModal("Add Data Source", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    if (myPlatform.isWebPlatform()) {
      ImGui::TextUnformatted("Data sources are managed by rgui_server.");
      ImGui::Spacing();
      if (ImGui::Button("Refresh Server Sources", ImVec2(modalBtnW("Refresh Server Sources", 170.0f), 0.0f))) {
        myData.requestSourcePoll();
        ImGui::CloseCurrentPopup();
      }
      ImGui::SameLine();
      if (ImGui::Button("Close", ImVec2(modalBtnW("Close"), 0.0f))) ImGui::CloseCurrentPopup();
    } else {
      ImGui::InputText("Name", myAddSourceName, sizeof(myAddSourceName));
      ImGui::InputText("Index URL/Path", myAddSourceUrl, sizeof(myAddSourceUrl));
      ImGui::InputInt("History (minutes, 0=ALL)", &myAddSourceHistoryMins);
      if (myAddSourceHistoryMins < 0) myAddSourceHistoryMins = 0;
      if (!myAddSourceError.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myAddSourceError.c_str());
      }
      if (ImGui::Button("Add", ImVec2(modalBtnW("Add"), 0.0f))) {
        const std::string sname = myAddSourceName;
        if (myData.findSource(sname)) {
          releaseSourceRecordsInPanes(sname);
          myData.clearCacheForSource(sname);
        }
        if (myData.addSource(sname, myAddSourceUrl, myAddSourceHistoryMins)) {
          rebindSourceProductsInPanes(sname);
          validateSourceTabSelections(sname);
          myActiveSourceName = sname;
          ImGui::CloseCurrentPopup();
        } else {
          rebindSourceProductsInPanes(sname);
          myAddSourceError = "Failed to load source index.";
        }
      }
      ImGui::SameLine();
      if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // History Size Modal (matches gtk_SetHistoryDialog.cpp)
  if (myShowHistoryModal) {
    ImGui::OpenPopup("Change this Source's History Size");
    myShowHistoryModal = false;
  }
  if (ImGui::BeginPopupModal("Change this Source's History Size", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("History Size, in minutes:");
    static const char* kHistPresets[] = {
      "All", "1", "2", "5", "10", "15", "30", "60", "120", "240", "360"
    };
    if (ImGui::BeginCombo("Preset", myHistoryCustomBuf)) {
      for (const char* p : kHistPresets) {
        bool sel = (std::string(myHistoryCustomBuf) == p);
        if (ImGui::Selectable(p, sel)) {
          std::snprintf(myHistoryCustomBuf, sizeof(myHistoryCustomBuf), "%s", p);
          myHistoryEditMinutes = (std::string(p) == "All") ? 0 : std::atoi(p);
        }
      }
      ImGui::EndCombo();
    }
    if (ImGui::InputText("Minutes (or All)", myHistoryCustomBuf, sizeof(myHistoryCustomBuf))) {
      if (std::string(myHistoryCustomBuf) == "All" || std::string(myHistoryCustomBuf) == "all" ||
          std::string(myHistoryCustomBuf) == "ALL") {
        myHistoryEditMinutes = 0;
      } else {
        myHistoryEditMinutes = std::max(0, std::atoi(myHistoryCustomBuf));
      }
    }
    ImGui::Spacing();
    ImGui::TextDisabled("A larger history size requires reconnecting to the source.");
    ImGui::Spacing();
    if (ImGui::Button("OK", ImVec2(modalBtnW("OK"), 0.0f))) {
      setSourceHistorySafe(myPendingSourceActionName, myHistoryEditMinutes);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Disconnect Confirmation Modal
  if (myShowDisconnectConfirm) {
    ImGui::OpenPopup("Disconnect Source?");
    myShowDisconnectConfirm = false;
  }
  if (ImGui::BeginPopupModal("Disconnect Source?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Disconnect from source '%s' and remove its products from the display?",
                myPendingSourceActionName.c_str());
    ImGui::Spacing();
    if (ImGui::Button("Disconnect", ImVec2(modalBtnW("Disconnect", 110.0f), 0.0f))) {
      removeSourceProductsFromPanes(myPendingSourceActionName);
      myData.clearCacheForSource(myPendingSourceActionName);
      myData.disconnectSource(myPendingSourceActionName);
      mySourceTabStates.erase(myPendingSourceActionName);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel", 110.0f), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Remove Source Confirmation Modal
  if (myShowRemoveConfirm) {
    ImGui::OpenPopup("Remove Source?");
    myShowRemoveConfirm = false;
  }
  if (ImGui::BeginPopupModal("Remove Source?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Completely remove source '%s' and its products from the display?",
                myPendingSourceActionName.c_str());
    ImGui::Spacing();
    if (ImGui::Button("Remove", ImVec2(modalBtnW("Remove", 110.0f), 0.0f))) {
      removeSourceProductsFromPanes(myPendingSourceActionName);
      myData.clearCacheForSource(myPendingSourceActionName);
      myData.removeSource(myPendingSourceActionName);
      mySourceTabStates.erase(myPendingSourceActionName);
      if (myActiveSourceName == myPendingSourceActionName) {
        myActiveSourceName = myData.sources().empty() ? "" : myData.sources().front().name;
      }
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel", 110.0f), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Remove All Sources Confirmation Modal
  if (myShowRemoveAllConfirm) {
    ImGui::OpenPopup("Remove All Sources?");
    myShowRemoveAllConfirm = false;
  }
  if (ImGui::BeginPopupModal("Remove All Sources?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("Completely remove all sources and their products from the display?");
    ImGui::Spacing();
    if (ImGui::Button("Remove All", ImVec2(modalBtnW("Remove All", 110.0f), 0.0f))) {
      std::vector<std::string> names;
      for (const auto& src : myData.sources()) names.push_back(src.name);
      for (const auto& nm : names) {
        removeSourceProductsFromPanes(nm);
        myData.clearCacheForSource(nm);
      }
      myData.removeAllSources();
      mySourceTabStates.clear();
      myActiveSourceName.clear();
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel", 110.0f), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Add Map Overlay Modal
  if (myShowAddMapModal) {
    ImGui::OpenPopup("Add Map Overlay");
    myShowAddMapModal = false;
  }
  if (ImGui::BeginPopupModal("Add Map Overlay", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    DisplayPane* pane = activePane();
    ImGui::Text("Select from maps.xml or enter custom shapefile path:");
    const float catW = std::min(480.0f * s, vp->WorkSize.x * 0.85f);
    const float catH = std::min(240.0f * s, vp->WorkSize.y * 0.45f);
    if (ImGui::BeginChild("##map_cat", ImVec2(catW, catH), true)) {
      for (size_t i = 0; i < myMapCatalog.size(); ++i) {
        const auto& mc = myMapCatalog[i];
        if (mc.type != "shp") continue;
        bool sel = (mySelectedCatalogIdx == static_cast<int>(i));
        std::string label = mc.name + "  [" + mc.location + "]";
        if (ImGui::Selectable(label.c_str(), sel)) {
          mySelectedCatalogIdx = static_cast<int>(i);
          std::snprintf(myCustomMapName, sizeof(myCustomMapName), "%s", mc.name.c_str());
          std::snprintf(myCustomMapPath, sizeof(myCustomMapPath), "%s", mc.resolvedPath.c_str());
          myCustomMapColor[0] = mc.r / 255.0f;
          myCustomMapColor[1] = mc.g / 255.0f;
          myCustomMapColor[2] = mc.b / 255.0f;
        }
      }
    }
    ImGui::EndChild();

    ImGui::InputText("Overlay Name", myCustomMapName, sizeof(myCustomMapName));
    const ImGuiInputTextFlags pathFlags = myPlatform.isWebPlatform() ? ImGuiInputTextFlags_ReadOnly : 0;
    ImGui::InputText("File Path", myCustomMapPath, sizeof(myCustomMapPath), pathFlags);
    ImGui::ColorEdit3("Line Color", myCustomMapColor);

    if (ImGui::Button("Add Overlay", ImVec2(modalBtnW("Add Overlay", 110.0f), 0.0f)) && pane && myCustomMapPath[0] != '\0') {
      ShapefileOverlay ov;
      ov.name = (myCustomMapName[0] != '\0') ? myCustomMapName : "CustomMap";
      ov.url = myCustomMapPath;
      ov.visible = true;
      ov.r = myCustomMapColor[0];
      ov.g = myCustomMapColor[1];
      ov.b = myCustomMapColor[2];
      pane->shapefiles.push_back(std::move(ov));
      pane->selectedOverlayIdx = kNumBuiltinMaps + static_cast<int>(pane->shapefiles.size()) - 1;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel", 110.0f), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Rename Window Modal
  if (myShowRenameModal) {
    ImGui::OpenPopup("Rename Window");
    myShowRenameModal = false;
  }
  if (ImGui::BeginPopupModal("Rename Window", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Window Name", myRenameBuf, sizeof(myRenameBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);
    if (enterPressed || ImGui::Button("OK", ImVec2(modalBtnW("OK"), 0.0f))) {
      if (myRenameBuf[0] != '\0') {
        for (auto& p : myPanes) {
          if (p.id == myRenamePaneId) {
            p.title = myRenameBuf;
            break;
          }
        }
      }
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Take Snapshot Modal
  if (myShowSnapshotModal) {
    ImGui::OpenPopup("Take Snapshot");
    myShowSnapshotModal = false;
  }
  if (ImGui::BeginPopupModal("Take Snapshot", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("Save window snapshot as PNG (or .ppm):");
    ImGui::SetNextItemWidth(std::min(420.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename", mySnapshotPathBuf, sizeof(mySnapshotPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);
    if (!mySnapshotError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", mySnapshotError.c_str());
    }
    if (enterPressed || ImGui::Button("Save", ImVec2(modalBtnW("Save"), 0.0f))) {
      if (mySnapshotPathBuf[0] == '\0') {
        mySnapshotError = "Filename cannot be empty.";
      } else {
        myPendingSnapshot.active = true;
        myPendingSnapshot.paneId = mySnapshotPaneId;
        myPendingSnapshot.path = mySnapshotPathBuf;
        myPendingSnapshot.framesDelay = 1;
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Delete Window Confirmation Modal
  if (myShowDeletePaneConfirm) {
    ImGui::OpenPopup("Delete this window?");
    myShowDeletePaneConfirm = false;
  }
  if (ImGui::BeginPopupModal("Delete this window?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    std::string targetTitle = "this window";
    for (const auto& p : myPanes) {
      if (p.id == myDeletePaneId) {
        targetTitle = p.title;
        break;
      }
    }
    ImGui::Text("Delete window '%s'?", targetTitle.c_str());
    ImGui::Spacing();
    if (ImGui::Button("Delete", ImVec2(modalBtnW("Delete"), 0.0f))) {
      if (myPanes.size() > 1) {
        for (size_t idx = 0; idx < myPanes.size(); ++idx) {
          if (myPanes[idx].id == myDeletePaneId) {
            closePane(idx);
            break;
          }
        }
      }
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Close Confirmation Modal ("Save current settings?")
  if (myShowCloseConfirmModal) {
    ImGui::OpenPopup("Save current settings?");
    myShowCloseConfirmModal = false;
  }
  const ImVec2 mainCenter = vp->GetCenter();
  ImGui::SetNextWindowPos(mainCenter, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Save current settings?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const std::string targetPath = myCustomPrefPath.empty() ? myPlatform.defaultPrefPath() : myCustomPrefPath;
    ImGui::TextUnformatted("Save current settings before exiting?");
    ImGui::Spacing();
    ImGui::TextDisabled("File: %s", targetPath.c_str());
    if (!myCloseConfirmError.empty()) {
      ImGui::Spacing();
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myCloseConfirmError.c_str());
    }
    ImGui::Spacing();

    const bool enterPressed = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
    const bool escPressed = ImGui::IsKeyPressed(ImGuiKey_Escape);

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.48f, 0.28f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.58f, 0.35f, 1.0f));
    if (ImGui::Button("Save", ImVec2(modalBtnW("Save"), 0.0f)) || enterPressed) {
      if (savePrefs()) {
        myShouldQuit = true;
        ImGui::CloseCurrentPopup();
      } else {
        myCloseConfirmError = "Failed to save settings file.";
      }
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button("Quit without Saving", ImVec2(modalBtnW("Quit without Saving", 150.0f), 0.0f))) {
      myShouldQuit = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f)) || escPressed) {
      myCloseConfirmError.clear();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
}

} // namespace w2sdl
