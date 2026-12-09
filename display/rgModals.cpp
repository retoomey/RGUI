#include "rgApp.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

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

bool containsCaseInsensitive(const std::string& hay, const char* needle)
{
  if (!needle || needle[0] == '\0') return true;
  const size_t nLen = std::strlen(needle);
  if (nLen > hay.size()) return false;
  for (size_t i = 0; i + nLen <= hay.size(); ++i) {
    bool match = true;
    for (size_t j = 0; j < nLen; ++j) {
      if (std::tolower(static_cast<unsigned char>(hay[i + j])) !=
          std::tolower(static_cast<unsigned char>(needle[j]))) {
        match = false;
        break;
      }
    }
    if (match) return true;
  }
  return false;
}

std::string extractMapTopFolder(const MapCatalogEntry& mc)
{
  std::string path = mc.location.empty() ? mc.resolvedPath : mc.location;
  for (char& ch : path) {
    if (ch == '\\') ch = '/';
  }
  if (path.rfind("mock://", 0) == 0) {
    path.erase(0, 7);
  }
  while (!path.empty() && path.front() == '/') {
    path.erase(path.begin());
  }
  static constexpr const char kShpPrefix[] = "shapefiles/";
  if (path.size() >= sizeof(kShpPrefix) - 1) {
    bool isPrefix = true;
    for (size_t i = 0; i < sizeof(kShpPrefix) - 1; ++i) {
      if (std::tolower(static_cast<unsigned char>(path[i])) != kShpPrefix[i]) {
        isPrefix = false;
        break;
      }
    }
    if (isPrefix) {
      path.erase(0, sizeof(kShpPrefix) - 1);
    }
  }
  const size_t slash = path.find('/');
  if (slash != std::string::npos && slash > 0) {
    return path.substr(0, slash);
  }
  return "General";
}

void fitPreviewCameraToBounds(wg_Camera& cam, const ShapefileBounds& bnd, float aspect)
{
  const double er = earthRadiusKm();
  const double latSpan = std::max(0.05, static_cast<double>(bnd.maxLat) - static_cast<double>(bnd.minLat));
  const double lonSpan = std::max(0.05, static_cast<double>(bnd.spanLonDeg));

  const double minAbsLat =
    (static_cast<double>(bnd.minLat) <= 0.0 && static_cast<double>(bnd.maxLat) >= 0.0)
      ? 0.0
      : std::min(std::abs(static_cast<double>(bnd.minLat)),
                 std::abs(static_cast<double>(bnd.maxLat)));
  const double widestCosLat = std::clamp(std::cos(degToRad(minAbsLat)), 0.15, 1.0);

  const double latHalfKm = (latSpan >= 170.0)
    ? er
    : std::min(er, er * degToRad(latSpan * 0.5));
  const double lonHalfKm = (lonSpan >= 170.0)
    ? (er * widestCosLat)
    : std::min(er, er * widestCosLat * degToRad(lonSpan * 0.5));

  const double safeAspect = std::max(0.25, static_cast<double>(aspect));
  const double reqHalfH = 1.12 * std::max(latHalfKm, lonHalfKm / safeAspect);
  const double tanHalfFov = std::max(1e-4, std::tan(degToRad(cam.fovDeg()) * 0.5));
  const double heightKm = reqHalfH / tanHalfFov;

  cam.setFlatProjection(true);
  cam.goToLocation(static_cast<double>(bnd.centerLon),
                   static_cast<double>(bnd.centerLat),
                   heightKm, 0.0, 0.0);
}

void drawCenteredText(ImDrawList* dl, const ImVec2& pMin, const ImVec2& pMax,
                      ImU32 col, const char* text)
{
  const ImVec2 sz = ImGui::CalcTextSize(text);
  const ImVec2 pos(pMin.x + 0.5f * ((pMax.x - pMin.x) - sz.x),
                   pMin.y + 0.5f * ((pMax.y - pMin.y) - sz.y));
  dl->AddText(pos, col, text);
}

} // namespace

void wg_App::drawShapefilePreview2D(const ShapefileOverlay& ov, const ImVec2& size)
{
  const float w = std::max(40.0f, size.x);
  const float h = std::max(40.0f, size.y);
  const ImVec2 pMin = ImGui::GetCursorScreenPos();
  const ImVec2 pMax(pMin.x + w, pMin.y + h);

  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(pMin, pMax, IM_COL32(14, 20, 30, 255), 3.0f);

  if (ov.url.empty()) {
    ImGui::Dummy(ImVec2(w, h));
    dl->PushClipRect(pMin, pMax, true);
    drawCenteredText(dl, pMin, pMax, IM_COL32(145, 160, 178, 255), "Select a map to preview");
    dl->PopClipRect();
  } else {
    const ShapefileBounds* bnd = myRenderer.getShapefileBounds(ov.url);
    if (!bnd) {
      myRenderer.prefetchShapefile(ov.url);
      ImGui::Dummy(ImVec2(w, h));
      dl->PushClipRect(pMin, pMax, true);
      const char* msg = myRenderer.isShapefileLoading(ov.url)
        ? "Loading preview..."
        : "Preview unavailable";
      drawCenteredText(dl, pMin, pMax, IM_COL32(155, 175, 195, 255), msg);
      dl->PopClipRect();
    } else {
      const float fbScale = std::clamp(ImGui::GetIO().DisplayFramebufferScale.x, 1.0f, 3.0f);
      const int pw = std::max(1, static_cast<int>(std::round(w * fbScale)));
      const int ph = std::max(1, static_cast<int>(std::round(h * fbScale)));
      myMapPreviewFbo.ensureSize(pw, ph);
      myMapPreviewActiveThisFrame = true;
      fitPreviewCameraToBounds(myMapPreviewCamera, *bnd, w / h);

      if (myMapPreviewFbo.imguiTexId()) {
        ImGui::Image(myMapPreviewFbo.imguiTexId(), ImVec2(w, h), ImVec2(0, 1), ImVec2(1, 0));
      } else {
        ImGui::Dummy(ImVec2(w, h));
      }

      dl->PushClipRect(pMin, pMax, true);

      if (ov.showLabels && !ov.labelField.empty()) {
        std::vector<ShapefileOverlay> previewLayers(1, ov);
        previewLayers[0].visible = true;
        drawMapLabelsOverlay(dl, previewLayers, myMapPreviewCamera, pMin, ImVec2(w, h), 40);
      }

      // Bottom-left bounds & feature count badge
      char infoBuf[128];
      if (bnd->totalPoints > 0 && bnd->totalSegments == 0) {
        std::snprintf(infoBuf, sizeof(infoBuf), "%.1f..%.1f, %.1f..%.1f | %zu pts",
                      bnd->minLat, bnd->maxLat, bnd->minLon, bnd->maxLon, bnd->totalPoints);
      } else if (bnd->totalPoints > 0) {
        std::snprintf(infoBuf, sizeof(infoBuf), "%.1f..%.1f, %.1f..%.1f | %zu segs, %zu pts",
                      bnd->minLat, bnd->maxLat, bnd->minLon, bnd->maxLon,
                      bnd->totalSegments, bnd->totalPoints);
      } else {
        std::snprintf(infoBuf, sizeof(infoBuf), "%.1f..%.1f, %.1f..%.1f | %zu segs",
                      bnd->minLat, bnd->maxLat, bnd->minLon, bnd->maxLon, bnd->totalSegments);
      }
      const ImVec2 iSz = ImGui::CalcTextSize(infoBuf);
      const ImVec2 iPos(pMin.x + 6.0f, pMax.y - iSz.y - 5.0f);
      dl->AddRectFilled(ImVec2(iPos.x - 4.0f, iPos.y - 2.0f),
                        ImVec2(iPos.x + iSz.x + 4.0f, iPos.y + iSz.y + 2.0f),
                        IM_COL32(8, 12, 18, 200), 3.0f);
      dl->AddText(iPos, IM_COL32(190, 210, 230, 240), infoBuf);

      dl->PopClipRect();
    }
  }

  dl->AddRect(pMin, pMax, ImGui::GetColorU32(ImGuiCol_Border), 3.0f);
}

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

  // Add Map Modal
  if (myShowAddMapModal) {
    ImGui::OpenPopup("Add Map");
    myShowAddMapModal = false;
  }
  {
    const float modalW = std::min(880.0f * s, vp->WorkSize.x * 0.92f);
    const float modalH = std::min(600.0f * s, vp->WorkSize.y * 0.90f);
    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  }
  if (ImGui::BeginPopupModal("Add Map", nullptr, ImGuiWindowFlags_NoCollapse)) {
    DisplayPane* pane = activePane();

    auto commitDraftOverlay = [&]() {
      if (!pane || myAddMapDraft.url.empty()) return;
      ShapefileOverlay ov = myAddMapDraft;
      if (ov.name.empty()) ov.name = "CustomMap";
      ov.visible = true;
      ov.lineWidth = std::clamp(ov.lineWidth, 1, 5);
      ov.opacity = std::clamp(ov.opacity, 0.1f, 1.0f);
      insertNewShapefileOverlay(*pane, std::move(ov));
      ImGui::CloseCurrentPopup();
    };

    auto selectCatalogItem = [&](size_t idx) {
      const auto& mc = myMapCatalog[idx];
      mySelectedCatalogIdx = static_cast<int>(idx);
      if (myAddMapDraft.url != mc.resolvedPath) {
        myAddMapDraft.labelField.clear();
        myAddMapDraft.showLabels = false;
      }
      myAddMapDraft.name = mc.name;
      myAddMapDraft.url = mc.resolvedPath;
      myAddMapDraft.r = mc.r / 255.0f;
      myAddMapDraft.g = mc.g / 255.0f;
      myAddMapDraft.b = mc.b / 255.0f;
      std::snprintf(myCustomMapName, sizeof(myCustomMapName), "%s", mc.name.c_str());
      std::snprintf(myCustomMapPath, sizeof(myCustomMapPath), "%s", mc.resolvedPath.c_str());
      if (myShowAddMapPreview) {
        myRenderer.prefetchShapefile(myAddMapDraft.url);
      }
    };

    // Top search filter bar
    const float clearW = (myMapCatalogFilter[0] != '\0') ? (modalBtnW("Clear", 64.0f) + st.ItemSpacing.x) : 0.0f;
    ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - clearW));
    ImGui::InputTextWithHint("##map_cat_filter", "Filter maps by name, folder, or path...",
                             myMapCatalogFilter, sizeof(myMapCatalogFilter));
    if (myMapCatalogFilter[0] != '\0') {
      ImGui::SameLine();
      if (ImGui::Button("Clear##map_filt", ImVec2(modalBtnW("Clear", 64.0f), 0.0f))) {
        myMapCatalogFilter[0] = '\0';
      }
    }

    // Group catalog entries by top subfolder (matching maps.xml layout)
    std::map<std::string, int> folderTotals;
    std::map<std::string, int> folderFiltered;
    int allTotal = 0;
    int allFiltered = 0;
    std::vector<size_t> visibleIndices;
    for (size_t i = 0; i < myMapCatalog.size(); ++i) {
      const auto& mc = myMapCatalog[i];
      if (mc.type != "shp" && mc.type != "point") continue;
      const std::string folder = extractMapTopFolder(mc);
      ++folderTotals[folder];
      ++allTotal;
      const bool matchesFilter =
        containsCaseInsensitive(mc.name, myMapCatalogFilter) ||
        containsCaseInsensitive(mc.location, myMapCatalogFilter) ||
        containsCaseInsensitive(folder, myMapCatalogFilter);
      if (!matchesFilter) continue;
      ++folderFiltered[folder];
      ++allFiltered;
      if (mySelectedMapFolder.empty() || mySelectedMapFolder == folder) {
        visibleIndices.push_back(i);
      }
    }
    if (!mySelectedMapFolder.empty() && folderTotals.find(mySelectedMapFolder) == folderTotals.end()) {
      mySelectedMapFolder.clear();
    }

    const float footerH = ImGui::GetFrameHeightWithSpacing() + st.ItemSpacing.y * 2.0f + 4.0f;
    const float bodyH = std::max(220.0f, ImGui::GetContentRegionAvail().y - footerH);
    const float totalW = ImGui::GetContentRegionAvail().x;
    const float leftColW = std::clamp(totalW * 0.48f, 260.0f, std::max(260.0f, totalW - 260.0f));

    // Left column: Subfolders + filtered Map list
    ImGui::BeginChild("##add_map_left", ImVec2(leftColW, bodyH), false);
    {
      const float folderW = std::clamp(leftColW * 0.44f, 125.0f, 195.0f);
      ImGui::BeginChild("##map_folders", ImVec2(folderW, 0.0f), true);
      {
        char allLbl[64];
        if (myMapCatalogFilter[0] != '\0') {
          std::snprintf(allLbl, sizeof(allLbl), "All (%d/%d)", allFiltered, allTotal);
        } else {
          std::snprintf(allLbl, sizeof(allLbl), "All (%d)", allTotal);
        }
        if (ImGui::Selectable(allLbl, mySelectedMapFolder.empty())) {
          mySelectedMapFolder.clear();
        }
        ImGui::Separator();
        for (const auto& kv : folderTotals) {
          const int fCnt = folderFiltered[kv.first];
          char fLbl[96];
          if (myMapCatalogFilter[0] != '\0') {
            std::snprintf(fLbl, sizeof(fLbl), "%s (%d)", kv.first.c_str(), fCnt);
          } else {
            std::snprintf(fLbl, sizeof(fLbl), "%s (%d)", kv.first.c_str(), kv.second);
          }
          const bool sel = (mySelectedMapFolder == kv.first);
          if (ImGui::Selectable(fLbl, sel)) {
            mySelectedMapFolder = kv.first;
          }
        }
      }
      ImGui::EndChild();

      ImGui::SameLine();

      ImGui::BeginChild("##map_cat", ImVec2(0.0f, 0.0f), true);
      {
        if (visibleIndices.empty()) {
          ImGui::TextDisabled("No matching maps.");
          if (!mySelectedMapFolder.empty() && allFiltered > 0) {
            char showAllBtn[64];
            std::snprintf(showAllBtn, sizeof(showAllBtn), "Show all %d matches", allFiltered);
            if (ImGui::Button(showAllBtn)) {
              mySelectedMapFolder.clear();
            }
          }
        } else {
          ImDrawList* dl = ImGui::GetWindowDrawList();
          const float lineH = ImGui::GetTextLineHeight();
          const float swatchSz = std::max(8.0f, std::round(lineH * 0.72f));
          for (size_t idx : visibleIndices) {
            const auto& mc = myMapCatalog[idx];
            const bool sel = (mySelectedCatalogIdx == static_cast<int>(idx));
            ImGui::PushID(static_cast<int>(idx));

            const ImVec2 cur = ImGui::GetCursorScreenPos();
            const float yOff = std::max(0.0f, (lineH - swatchSz) * 0.5f);
            dl->AddRectFilled(
              ImVec2(cur.x + 2.0f, cur.y + yOff),
              ImVec2(cur.x + 2.0f + swatchSz, cur.y + yOff + swatchSz),
              IM_COL32(mc.r, mc.g, mc.b, 255), 2.0f);
            dl->AddRect(
              ImVec2(cur.x + 2.0f, cur.y + yOff),
              ImVec2(cur.x + 2.0f + swatchSz, cur.y + yOff + swatchSz),
              IM_COL32(0, 0, 0, 200), 2.0f);

            ImGui::SetCursorScreenPos(ImVec2(cur.x + swatchSz + 8.0f, cur.y));
            std::string rowLabel = (mc.type == "point") ? (mc.name + " [pt]") : mc.name;
            if (ImGui::Selectable(rowLabel.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
              selectCatalogItem(idx);
              if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                commitDraftOverlay();
              }
            }
            if (ImGui::IsItemHovered() && !mc.location.empty()) {
              ImGui::SetTooltip("%s\n%s", mc.name.c_str(), mc.location.c_str());
            }
            ImGui::PopID();
          }
        }
      }
      ImGui::EndChild();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // Right column: Preview toggle + Live 2D View + Name/Path + Shared Map Controls
    ImGui::BeginChild("##add_map_right", ImVec2(0.0f, bodyH), true);
    {
      const float rightAvail = ImGui::GetContentRegionAvail().x;
      ImGui::Checkbox("Preview##add_map_prev", &myShowAddMapPreview);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Show or hide the live 2D map preview (disabling avoids loading maps while browsing).");
      }
      if (myShowAddMapPreview) {
        ImGui::SameLine();
        ImGui::Checkbox("Earth Backdrop##add_map_earth", &myShowAddMapPreviewEarth);
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("Show Earth base map imagery behind the shapefile preview.");
        }
        const float previewH = std::clamp(bodyH * 0.36f, 110.0f * s, 185.0f * s);
        drawShapefilePreview2D(myAddMapDraft, ImVec2(rightAvail, previewH));
        ImGui::Spacing();
      }

      const float ctrlW = std::min(220.0f * s, std::max(110.0f, rightAvail * 0.58f));
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::InputText("Overlay Name", myCustomMapName, sizeof(myCustomMapName))) {
        myAddMapDraft.name = myCustomMapName;
      }

      const ImGuiInputTextFlags pathFlags = myPlatform.isWebPlatform() ? ImGuiInputTextFlags_ReadOnly : 0;
      ImGui::SetNextItemWidth(ctrlW);
      if (ImGui::InputText("File Path", myCustomMapPath, sizeof(myCustomMapPath), pathFlags)) {
        if (myAddMapDraft.url != myCustomMapPath) {
          mySelectedCatalogIdx = -1;
          myAddMapDraft.url = myCustomMapPath;
          myAddMapDraft.labelField.clear();
          myAddMapDraft.showLabels = false;
        }
      }

      drawShapefileOverlayControls(myAddMapDraft, ctrlW, "add_map_modal", false, myShowAddMapPreview);
    }
    ImGui::EndChild();

    ImGui::Separator();
    const bool canAdd = (pane != nullptr && !myAddMapDraft.url.empty());
    ImGui::BeginDisabled(!canAdd);
    if (ImGui::Button("Add Overlay", ImVec2(modalBtnW("Add Overlay", 110.0f), 0.0f))) {
      commitDraftOverlay();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel", 110.0f), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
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
  const DisplayPane* deleteTargetPane = nullptr;
  for (const auto& p : myPanes) {
    if (p.id == myDeletePaneId) {
      deleteTargetPane = &p;
      break;
    }
  }
  ImVec2 deleteCenter = vp->GetCenter();
  if (deleteTargetPane &&
      deleteTargetPane->lastContentMax.x > deleteTargetPane->lastContentMin.x &&
      deleteTargetPane->lastContentMax.y > deleteTargetPane->lastContentMin.y) {
    deleteCenter = ImVec2(
      0.5f * (deleteTargetPane->lastContentMin.x + deleteTargetPane->lastContentMax.x),
      0.5f * (deleteTargetPane->lastContentMin.y + deleteTargetPane->lastContentMax.y));
  }
  ImGui::SetNextWindowPos(deleteCenter, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Delete this window?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const std::string targetTitle = deleteTargetPane ? deleteTargetPane->title : std::string("this window");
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
