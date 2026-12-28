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
        myPendingSnapshot.region = SnapshotRegion::FullPane;
        myPendingSnapshot.useCustomSize = mySnapshotPrefs.customSize;
        myPendingSnapshot.customW = mySnapshotPrefs.width;
        myPendingSnapshot.customH = mySnapshotPrefs.height;
        myPendingSnapshot.path = mySnapshotPathBuf;
        myPendingSnapshot.framesDelay = 1;
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  // Export Tool Screenshot (PNG) Modal — shared by Vertical Slice, Isosurface, Time-Height, and Trend Charts
  const char* pngModalTitle = (myToolPngTarget == ToolPngTarget::Isosurface)
    ? "Export Isosurface Screenshot"
    : ((myToolPngTarget == ToolPngTarget::TimeHeight)
         ? "Export Time-Height Screenshot"
         : ((myToolPngTarget == ToolPngTarget::DataTableTrend)
              ? "Export Trend Screenshot"
              : "Export VSlice Screenshot"));
  if (myShowVSlicePngModal) {
    ImGui::OpenPopup(pngModalTitle);
    myShowVSlicePngModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal(pngModalTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const bool isIsoTarget = (myToolPngTarget == ToolPngTarget::Isosurface);
    const bool isThTarget = (myToolPngTarget == ToolPngTarget::TimeHeight);
    const bool isTrendTarget = (myToolPngTarget == ToolPngTarget::DataTableTrend);
    const DisplayPane* vsPane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myVSlicePngPaneId) {
        vsPane = &p;
        break;
      }
    }
    if (myPlatform.isWebPlatform()) {
      ImGui::TextDisabled(isIsoTarget
                            ? "Triggers a browser PNG download of the 3D Isosurface Chart."
                            : (isThTarget
                                 ? "Triggers a browser PNG download of the Time-Height Chart."
                                 : (isTrendTarget
                                      ? "Triggers a browser PNG download of the Cell Trend Chart."
                                      : "Triggers a browser PNG download of the 2D Vertical Slice.")));
    } else {
      ImGui::TextUnformatted(isIsoTarget
                               ? "Save 3D Isosurface Chart screenshot as PNG (or .ppm):"
                               : (isThTarget
                                    ? "Save Time-Height Chart screenshot as PNG (or .ppm):"
                                    : (isTrendTarget
                                         ? "Save Cell Trend Chart screenshot as PNG (or .ppm):"
                                         : "Save 2D Vertical Slice screenshot as PNG (or .ppm):")));
    }
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##vspng_file", myVSlicePngPathBuf,
                                               sizeof(myVSlicePngPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (isIsoTarget) {
      ImGui::RadioButton("Chart Canvas Only (clean figure)##isopng_canvas", &myIsoPngRegion, 0);
      ImGui::RadioButton("Full Panel (title & toolbar)##isopng_full", &myIsoPngRegion, 1);
    } else if (isThTarget) {
      ImGui::RadioButton("Chart + Axes (no toolbar)##thpng_notb", &myTimeHeightPngRegion, 0);
      ImGui::RadioButton("Full Panel (with toolbar)##thpng_full", &myTimeHeightPngRegion, 1);
      ImGui::RadioButton("Data Area Only##thpng_data", &myTimeHeightPngRegion, 2);
    } else if (isTrendTarget) {
      ImGui::RadioButton("Chart + Axes (no toolbar)##trpng_notb", &myTrendPngRegion, 0);
      ImGui::RadioButton("Full Panel (with toolbar)##trpng_full", &myTrendPngRegion, 1);
      ImGui::RadioButton("Plot Area Only##trpng_plot", &myTrendPngRegion, 2);
    } else {
      ImGui::RadioButton("Full VSlice Panel (axes & labels)##vspng_full", &myVSlicePngRegion, 0);
      ImGui::RadioButton("Data Area Only##vspng_data", &myVSlicePngRegion, 1);

      if (myVSlicePngRegion == 0) {
        ImGui::Indent(18.0f * s);
        ImGui::Checkbox("Hide right height bar##vspng_noslider", &myVSlicePngHideHeightBar);
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("Crops out the interactive blue height slider on the right edge for cleaner figures.");
        }
        ImGui::Unindent(18.0f * s);
      }
    }

    if (vsPane) {
      float w = 0.0f, h = 0.0f;
      if (isIsoTarget) {
        const SliceRect2f& rc = (myIsoPngRegion == 1) ? vsPane->iso.lastIsoViewRect : vsPane->iso.lastIsoCanvasRect;
        if (rc.valid()) {
          w = rc.x1 - rc.x0;
          h = rc.y1 - rc.y0;
        }
      } else if (isThTarget) {
        const SliceRect2f& rc = (myTimeHeightPngRegion == 1)
          ? vsPane->timeHeight.lastViewRect
          : ((myTimeHeightPngRegion == 2) ? vsPane->timeHeight.lastDataRect
                                          : vsPane->timeHeight.lastChartNoToolbarRect);
        if (rc.valid()) {
          w = rc.x1 - rc.x0;
          h = rc.y1 - rc.y0;
        }
      } else if (isTrendTarget) {
        const SliceRect2f& rc = (myTrendPngRegion == 1)
          ? vsPane->dataTable.lastTrendViewRect
          : ((myTrendPngRegion == 2) ? vsPane->dataTable.lastTrendPlotRect
                                     : vsPane->dataTable.lastTrendNoToolbarRect);
        if (rc.valid()) {
          w = rc.x1 - rc.x0;
          h = rc.y1 - rc.y0;
        }
      } else {
        const SliceRect2f& vr = vsPane->slice.lastVSliceViewRect;
        const SliceRect2f& dr = vsPane->slice.lastVSliceDataRect;
        if (myVSlicePngRegion == 1 && dr.valid()) {
          w = dr.x1 - dr.x0;
          h = dr.y1 - dr.y0;
        } else if (vr.valid()) {
          const float rx1 = (myVSlicePngRegion == 0 && myVSlicePngHideHeightBar && dr.valid())
                              ? std::min(vr.x1, dr.x1 + 4.0f)
                              : vr.x1;
          w = rx1 - vr.x0;
          h = vr.y1 - vr.y0;
        }
      }
      if (w > 1.0f && h > 1.0f) {
        ImGui::TextDisabled("Native capture size: %d x %d px (before DPI scaling)",
                            static_cast<int>(std::lround(w)),
                            static_cast<int>(std::lround(h)));
      }
    }

    ImGui::Checkbox("Custom output size##vspng_cust", &myVSlicePngCustomSize);
    if (myVSlicePngCustomSize) {
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputInt("W##vspng_w", &myVSlicePngWidth, 0, 0);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputInt("H##vspng_h", &myVSlicePngHeight, 0, 0);
      myVSlicePngWidth = std::clamp(myVSlicePngWidth, 64, 8192);
      myVSlicePngHeight = std::clamp(myVSlicePngHeight, 64, 8192);
    }

    if (!myVSlicePngError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myVSlicePngError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Save##vspng_save", ImVec2(modalBtnW("Save"), 0.0f))) {
      if (myVSlicePngPathBuf[0] == '\0') {
        myVSlicePngError = "Filename cannot be empty.";
      } else {
        myPendingSnapshot.active = true;
        myPendingSnapshot.paneId = myVSlicePngPaneId;
        if (isIsoTarget) {
          myPendingSnapshot.region = (myIsoPngRegion == 1)
            ? SnapshotRegion::IsoChartPanelFull
            : SnapshotRegion::IsoChartCanvasOnly;
        } else if (isThTarget) {
          myPendingSnapshot.region = (myTimeHeightPngRegion == 1)
            ? SnapshotRegion::TimeHeightPanelFull
            : ((myTimeHeightPngRegion == 2) ? SnapshotRegion::TimeHeightDataOnly
                                            : SnapshotRegion::TimeHeightChartNoToolbar);
        } else if (isTrendTarget) {
          myPendingSnapshot.region = (myTrendPngRegion == 1)
            ? SnapshotRegion::DataTableTrendFull
            : ((myTrendPngRegion == 2) ? SnapshotRegion::DataTableTrendPlotOnly
                                       : SnapshotRegion::DataTableTrendNoToolbar);
        } else if (myVSlicePngRegion == 1) {
          myPendingSnapshot.region = SnapshotRegion::VSliceDataOnly;
        } else if (myVSlicePngHideHeightBar) {
          myPendingSnapshot.region = SnapshotRegion::VSlicePanelNoSlider;
        } else {
          myPendingSnapshot.region = SnapshotRegion::VSlicePanelFull;
        }
        myPendingSnapshot.useCustomSize = myVSlicePngCustomSize;
        myPendingSnapshot.customW = myVSlicePngWidth;
        myPendingSnapshot.customH = myVSlicePngHeight;
        myPendingSnapshot.path = myVSlicePngPathBuf;
        myPendingSnapshot.framesDelay = 1;
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##vspng_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export VSlice to Python / Matplotlib Modal
  if (myShowVSlicePyModal) {
    ImGui::OpenPopup("Export VSlice to Python / Matplotlib");
    myShowVSlicePyModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export VSlice to Python / Matplotlib", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* vsPane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myVSlicePyPaneId) {
        vsPane = &p;
        break;
      }
    }
    if (myPlatform.isWebPlatform()) {
      ImGui::TextDisabled("Downloads a self-contained .py script (requires numpy + matplotlib).");
    } else {
      ImGui::TextUnformatted("Save self-contained Python/Matplotlib script (.py):");
    }
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##vspy_file", myVSlicePyPathBuf,
                                               sizeof(myVSlicePyPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (ImGui::BeginTable("##vspy_opts_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableSetupColumn("##vspy_lbl", ImGuiTableColumnFlags_WidthFixed, 130.0f * s);
      ImGui::TableSetupColumn("##vspy_val", ImGuiTableColumnFlags_WidthStretch);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Sample Grid:");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputInt("W##vspy_gw", &myVSlicePyOpts.gridWidth, 0, 0);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputInt("H##vspy_gh", &myVSlicePyOpts.gridHeight, 0, 0);
      myVSlicePyOpts.gridWidth = std::clamp(myVSlicePyOpts.gridWidth, 50, 2000);
      myVSlicePyOpts.gridHeight = std::clamp(myVSlicePyOpts.gridHeight, 50, 1200);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Style:");
      ImGui::TableSetColumnIndex(1);
      static const char* kThemes[] = { "Paper (White Background)", "Screen (Dark Background)" };
      ImGui::SetNextItemWidth(230.0f * s);
      ImGui::Combo("##vspy_theme", &myVSlicePyOpts.theme, kThemes, 2);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Default Output:");
      ImGui::TableSetColumnIndex(1);
      static const char* kFmts[] = { "PNG (Raster)", "PDF (Vector)", "SVG (Vector)", "Interactive Window" };
      ImGui::SetNextItemWidth(160.0f * s);
      ImGui::Combo("##vspy_fmt", &myVSlicePyOpts.defaultFormat, kFmts, 4);
      if (myVSlicePyOpts.defaultFormat == 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(76.0f * s);
        ImGui::InputInt("DPI##vspy_dpi", &myVSlicePyOpts.dpi, 0, 0);
        myVSlicePyOpts.dpi = std::clamp(myVSlicePyOpts.dpi, 72, 1200);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Figure Size (in):");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("W##vspy_fw", &myVSlicePyOpts.figWidthIn, 0.0f, 0.0f, "%.1f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("H##vspy_fh", &myVSlicePyOpts.figHeightIn, 0.0f, 0.0f, "%.1f");
      myVSlicePyOpts.figWidthIn = std::clamp(myVSlicePyOpts.figWidthIn, 2.0f, 24.0f);
      myVSlicePyOpts.figHeightIn = std::clamp(myVSlicePyOpts.figHeightIn, 2.0f, 24.0f);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Units:");
      ImGui::TableSetColumnIndex(1);
      int unitIdx = myVSlicePyOpts.englishUnits ? 1 : 0;
      static const char* kUnits[] = { "Metric (km)", "English (nmi / kft)" };
      ImGui::SetNextItemWidth(170.0f * s);
      if (ImGui::Combo("##vspy_units", &unitIdx, kUnits, 2)) {
        myVSlicePyOpts.englishUnits = (unitIdx == 1);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Custom Title:");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(260.0f * s);
      ImGui::InputTextWithHint("##vspy_title_txt", "Auto (Source - Product + UTC)",
                               myVSlicePyTitleBuf, sizeof(myVSlicePyTitleBuf));

      ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##vspy_chk_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Colorbar##vspy_cbar", &myVSlicePyOpts.includeColorbar);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Grid lines##vspy_grid", &myVSlicePyOpts.includeGrid);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Title & transect metadata##vspy_title", &myVSlicePyOpts.includeMetadataTitle);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Use RGUI colormap##vspy_cmap", &myVSlicePyOpts.useRguiColormap);

      const bool hasHighlight = vsPane &&
        (computePaneVSliceHighlight(*vsPane).kind != VSliceHighlight::Kind::None);
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::BeginDisabled(!hasHighlight);
      ImGui::Checkbox("Layer / tilt overlay line##vspy_ov", &myVSlicePyOpts.includeLayerLine);
      ImGui::EndDisabled();
      if (!hasHighlight && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("No active height layer or radar elevation tilt is available for the current product.");
      }

      ImGui::EndTable();
    }

    if (!myVSlicePyError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myVSlicePyError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Export##vspy_export", ImVec2(modalBtnW("Export"), 0.0f))) {
      if (!vsPane) {
        myVSlicePyError = "Source display pane is no longer open.";
      } else if (executeVSlicePythonExport(*vsPane, myVSlicePyPathBuf, myVSlicePyError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##vspy_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export Isosurface to Python / Matplotlib Modal
  if (myShowIsoPyModal) {
    ImGui::OpenPopup("Export Isosurface to Python / Matplotlib");
    myShowIsoPyModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export Isosurface to Python / Matplotlib", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* isoPane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myIsoPyPaneId) {
        isoPane = &p;
        break;
      }
    }
    if (myPlatform.isWebPlatform()) {
      ImGui::TextDisabled("Downloads a self-contained 3D .py script (requires numpy + matplotlib).");
    } else {
      ImGui::TextUnformatted("Save self-contained Python/Matplotlib 3D script (.py):");
    }
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##isopy_file", myIsoPyPathBuf,
                                               sizeof(myIsoPyPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (ImGui::BeginTable("##isopy_opts_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableSetupColumn("##isopy_lbl", ImGuiTableColumnFlags_WidthFixed, 130.0f * s);
      ImGui::TableSetupColumn("##isopy_val", ImGuiTableColumnFlags_WidthStretch);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Style:");
      ImGui::TableSetColumnIndex(1);
      static const char* kThemes[] = { "Paper (White Background)", "Screen (Dark Background)" };
      ImGui::SetNextItemWidth(230.0f * s);
      ImGui::Combo("##isopy_theme", &myIsoPyOpts.theme, kThemes, 2);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Default Output:");
      ImGui::TableSetColumnIndex(1);
      static const char* kFmts[] = { "PNG (Raster)", "PDF (Vector)", "SVG (Vector)", "Interactive Window" };
      ImGui::SetNextItemWidth(160.0f * s);
      ImGui::Combo("##isopy_fmt", &myIsoPyOpts.defaultFormat, kFmts, 4);
      if (myIsoPyOpts.defaultFormat == 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(76.0f * s);
        ImGui::InputInt("DPI##isopy_dpi", &myIsoPyOpts.dpi, 0, 0);
        myIsoPyOpts.dpi = std::clamp(myIsoPyOpts.dpi, 72, 1200);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Figure Size (in):");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("W##isopy_fw", &myIsoPyOpts.figWidthIn, 0.0f, 0.0f, "%.1f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("H##isopy_fh", &myIsoPyOpts.figHeightIn, 0.0f, 0.0f, "%.1f");
      myIsoPyOpts.figWidthIn = std::clamp(myIsoPyOpts.figWidthIn, 2.0f, 24.0f);
      myIsoPyOpts.figHeightIn = std::clamp(myIsoPyOpts.figHeightIn, 2.0f, 24.0f);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Units:");
      ImGui::TableSetColumnIndex(1);
      int unitIdx = myIsoPyOpts.englishUnits ? 1 : 0;
      static const char* kUnits[] = { "Metric (km)", "English (nmi / kft)" };
      ImGui::SetNextItemWidth(170.0f * s);
      if (ImGui::Combo("##isopy_units", &unitIdx, kUnits, 2)) {
        myIsoPyOpts.englishUnits = (unitIdx == 1);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Custom Title:");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(260.0f * s);
      ImGui::InputTextWithHint("##isopy_title_txt", "Auto (Source - Product + UTC)",
                               myIsoPyTitleBuf, sizeof(myIsoPyTitleBuf));

      ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##isopy_chk_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Floor composite map##isopy_floor", &myIsoPyOpts.includeFloorMap);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("3D grid lines##isopy_grid", &myIsoPyOpts.includeGrid);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Colorbar##isopy_cbar", &myIsoPyOpts.includeColorbar);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Shell legend##isopy_leg", &myIsoPyOpts.includeLegend);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Title & box metadata##isopy_title", &myIsoPyOpts.includeMetadataTitle);
      ImGui::EndTable();
    }

    if (isoPane) {
      int activeShells = 0;
      size_t totalTris = 0;
      for (int k = 0; k < kMaxIsoSurfaces; ++k) {
        if (isoPane->iso.slots[k].enabled && isoPane->iso.slots[k].mesh.indices.size() >= 3) {
          ++activeShells;
          totalTris += isoPane->iso.slots[k].mesh.indices.size() / 3;
        }
      }
      ImGui::TextDisabled("Embedded geometry: %d active shell(s), %zu triangles", activeShells, totalTris);
    }

    if (!myIsoPyError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myIsoPyError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Export##isopy_export", ImVec2(modalBtnW("Export"), 0.0f))) {
      if (!isoPane) {
        myIsoPyError = "Source display pane is no longer open.";
      } else if (executeIsoPythonExport(*isoPane, myIsoPyPathBuf, myIsoPyError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##isopy_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export Time-Height to Python / Matplotlib Modal
  if (myShowTimeHeightPyModal) {
    ImGui::OpenPopup("Export Time-Height to Python / Matplotlib");
    myShowTimeHeightPyModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export Time-Height to Python / Matplotlib", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* thPane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myTimeHeightPyPaneId) {
        thPane = &p;
        break;
      }
    }
    if (myPlatform.isWebPlatform()) {
      ImGui::TextDisabled("Downloads a self-contained Time-Height .py script (requires numpy + matplotlib).");
    } else {
      ImGui::TextUnformatted("Save self-contained Python/Matplotlib Time-Height script (.py):");
    }
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##thpy_file", myTimeHeightPyPathBuf,
                                               sizeof(myTimeHeightPyPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (ImGui::BeginTable("##thpy_opts_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableSetupColumn("##thpy_lbl", ImGuiTableColumnFlags_WidthFixed, 130.0f * s);
      ImGui::TableSetupColumn("##thpy_val", ImGuiTableColumnFlags_WidthStretch);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Style:");
      ImGui::TableSetColumnIndex(1);
      static const char* kThemes[] = { "Paper (White Background)", "Screen (Dark Background)" };
      ImGui::SetNextItemWidth(230.0f * s);
      ImGui::Combo("##thpy_theme", &myTimeHeightPyOpts.theme, kThemes, 2);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Default Output:");
      ImGui::TableSetColumnIndex(1);
      static const char* kFmts[] = { "PNG (Raster)", "PDF (Vector)", "SVG (Vector)", "Interactive Window" };
      ImGui::SetNextItemWidth(160.0f * s);
      ImGui::Combo("##thpy_fmt", &myTimeHeightPyOpts.defaultFormat, kFmts, 4);
      if (myTimeHeightPyOpts.defaultFormat == 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(76.0f * s);
        ImGui::InputInt("DPI##thpy_dpi", &myTimeHeightPyOpts.dpi, 0, 0);
        myTimeHeightPyOpts.dpi = std::clamp(myTimeHeightPyOpts.dpi, 72, 1200);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Figure Size (in):");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("W##thpy_fw", &myTimeHeightPyOpts.figWidthIn, 0.0f, 0.0f, "%.1f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("H##thpy_fh", &myTimeHeightPyOpts.figHeightIn, 0.0f, 0.0f, "%.1f");
      myTimeHeightPyOpts.figWidthIn = std::clamp(myTimeHeightPyOpts.figWidthIn, 2.0f, 24.0f);
      myTimeHeightPyOpts.figHeightIn = std::clamp(myTimeHeightPyOpts.figHeightIn, 2.0f, 24.0f);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Height Units:");
      ImGui::TableSetColumnIndex(1);
      int unitIdx = myTimeHeightPyOpts.englishUnits ? 1 : 0;
      static const char* kUnits[] = { "Metric (km)", "English (kft)" };
      ImGui::SetNextItemWidth(170.0f * s);
      if (ImGui::Combo("##thpy_units", &unitIdx, kUnits, 2)) {
        myTimeHeightPyOpts.englishUnits = (unitIdx == 1);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Time Axis:");
      ImGui::TableSetColumnIndex(1);
      int timeIdx = myTimeHeightPyOpts.relativeTimeAxis ? 1 : 0;
      static const char* kTimeModes[] = { "UTC Clock", "Relative (+min)" };
      ImGui::SetNextItemWidth(170.0f * s);
      if (ImGui::Combo("##thpy_time", &timeIdx, kTimeModes, 2)) {
        myTimeHeightPyOpts.relativeTimeAxis = (timeIdx == 1);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Rendering:");
      ImGui::TableSetColumnIndex(1);
      int interpIdx = myTimeHeightPyOpts.linearInterp ? 1 : 0;
      static const char* kInterpModes[] = { "Cell (Voronoi)", "Linear (Bilinear)" };
      ImGui::SetNextItemWidth(170.0f * s);
      if (ImGui::Combo("##thpy_interp", &interpIdx, kInterpModes, 2)) {
        myTimeHeightPyOpts.linearInterp = (interpIdx == 1);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Custom Title:");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(260.0f * s);
      ImGui::InputTextWithHint("##thpy_title_txt", "Auto (Source - Product + Station)",
                               myTimeHeightPyTitleBuf, sizeof(myTimeHeightPyTitleBuf));

      ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##thpy_chk_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Colorbar##thpy_cbar", &myTimeHeightPyOpts.includeColorbar);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Grid lines##thpy_grid", &myTimeHeightPyOpts.includeGrid);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Title & station metadata##thpy_title", &myTimeHeightPyOpts.includeMetadataTitle);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Use RGUI colormap##thpy_cmap", &myTimeHeightPyOpts.useRguiColormap);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Mask time gaps##thpy_gaps", &myTimeHeightPyOpts.maskTimeGaps);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Match current zoom window##thpy_zoom", &myTimeHeightPyOpts.exportCurrentZoom);

      ImGui::EndTable();
    }

    if (thPane) {
      if (const LoadedProduct* thLp = const_cast<wg_App*>(this)->findPaneTimeHeightProduct(*thPane);
          thLp && thLp->data.timeHeight && thLp->data.timeHeight->valid()) {
        ImGui::TextDisabled("Embedded grid: %zu times x %zu heights",
                            thLp->data.timeHeight->numTimes,
                            thLp->data.timeHeight->numHeights);
      }
    }

    if (!myTimeHeightPyError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myTimeHeightPyError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Export##thpy_export", ImVec2(modalBtnW("Export"), 0.0f))) {
      if (!thPane) {
        myTimeHeightPyError = "Source display pane is no longer open.";
      } else if (executeTimeHeightPythonExport(*thPane, myTimeHeightPyPathBuf, myTimeHeightPyError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##thpy_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export Cell Trend to Python / Matplotlib Modal
  if (myShowTrendPyModal) {
    ImGui::OpenPopup("Export Cell Trend to Python / Matplotlib");
    myShowTrendPyModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export Cell Trend to Python / Matplotlib", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* trPane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myTrendPyPaneId) {
        trPane = &p;
        break;
      }
    }
    if (myPlatform.isWebPlatform()) {
      ImGui::TextDisabled("Downloads a self-contained cell trend .py script (requires numpy + matplotlib).");
    } else {
      ImGui::TextUnformatted("Save self-contained Python/Matplotlib Cell Trend script (.py):");
    }
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##trpy_file", myTrendPyPathBuf,
                                               sizeof(myTrendPyPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (ImGui::BeginTable("##trpy_opts_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableSetupColumn("##trpy_lbl", ImGuiTableColumnFlags_WidthFixed, 130.0f * s);
      ImGui::TableSetupColumn("##trpy_val", ImGuiTableColumnFlags_WidthStretch);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Style:");
      ImGui::TableSetColumnIndex(1);
      static const char* kThemes[] = { "Paper (White Background)", "Screen (Dark Background)" };
      ImGui::SetNextItemWidth(230.0f * s);
      ImGui::Combo("##trpy_theme", &myTrendPyOpts.theme, kThemes, 2);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Default Output:");
      ImGui::TableSetColumnIndex(1);
      static const char* kFmts[] = { "PNG (Raster)", "PDF (Vector)", "SVG (Vector)", "Interactive Window" };
      ImGui::SetNextItemWidth(160.0f * s);
      ImGui::Combo("##trpy_fmt", &myTrendPyOpts.defaultFormat, kFmts, 4);
      if (myTrendPyOpts.defaultFormat == 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(76.0f * s);
        ImGui::InputInt("DPI##trpy_dpi", &myTrendPyOpts.dpi, 0, 0);
        myTrendPyOpts.dpi = std::clamp(myTrendPyOpts.dpi, 72, 1200);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Figure Size (in):");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("W##trpy_fw", &myTrendPyOpts.figWidthIn, 0.0f, 0.0f, "%.1f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(90.0f * s);
      ImGui::InputFloat("H##trpy_fh", &myTrendPyOpts.figHeightIn, 0.0f, 0.0f, "%.1f");
      myTrendPyOpts.figWidthIn = std::clamp(myTrendPyOpts.figWidthIn, 2.0f, 24.0f);
      myTrendPyOpts.figHeightIn = std::clamp(myTrendPyOpts.figHeightIn, 2.0f, 24.0f);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Custom Title:");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(260.0f * s);
      ImGui::InputTextWithHint("##trpy_title_txt", "Auto (Source - Product | Cell ID)",
                               myTrendPyTitleBuf, sizeof(myTrendPyTitleBuf));

      ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##trpy_chk_tbl", 2, ImGuiTableFlags_None)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Grid lines##trpy_grid", &myTrendPyOpts.includeGrid);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Legend##trpy_leg", &myTrendPyOpts.includeLegend);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Current scan line##trpy_cur", &myTrendPyOpts.includeCurrentTimeLine);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Title & cell metadata##trpy_title", &myTrendPyOpts.includeMetadataTitle);
      ImGui::EndTable();
    }

    if (trPane) {
      const ProductLayer* dtLayer = nullptr;
      const LoadedProduct* dtLoaded = const_cast<wg_App*>(this)->findPaneDataTableProduct(*trPane, &dtLayer);
      if (dtLoaded && dtLayer) {
        DataTableTrendSeries sPreview;
        if (const_cast<wg_App*>(this)->buildDataTableCellTrend(*trPane, *dtLoaded, *dtLayer, sPreview)) {
          ImGui::TextDisabled("Cell %s: %zu time point(s) (%d/%d frames loaded)",
                              sPreview.cellId.c_str(), sPreview.samples.size(),
                              sPreview.loadedFrames, sPreview.totalFrames);
        }
      }
    }

    if (!myTrendPyError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myTrendPyError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Export##trpy_export", ImVec2(modalBtnW("Export"), 0.0f))) {
      if (!trPane) {
        myTrendPyError = "Source display pane is no longer open.";
      } else if (executeDataTableTrendPythonExport(*trPane, myTrendPyPathBuf, myTrendPyError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##trpy_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export 2D Table as CSV Modal
  if (myShowTable2DCsvModal) {
    ImGui::OpenPopup("Export 2D Table as CSV");
    myShowTable2DCsvModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export 2D Table as CSV", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* t2Pane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myTable2DCsvPaneId) {
        t2Pane = &p;
        break;
      }
    }
    ImGui::TextUnformatted(myPlatform.isWebPlatform()
                             ? "Download 2D Tracking Table data as CSV:"
                             : "Save 2D Tracking Table data as CSV:");
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##t2csv_file", myTable2DCsvPathBuf,
                                               sizeof(myTable2DCsvPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    ImGui::TextUnformatted("Region:");
    ImGui::RadioButton("Visible Window##t2csv_vis", &myTable2DCsvOpts.regionMode, 0);
    ImGui::RadioButton("Centered on Tracked Cell##t2csv_ctr", &myTable2DCsvOpts.regionMode, 1);
    if (myTable2DCsvOpts.regionMode == 1) {
      ImGui::SameLine();
      ImGui::SetNextItemWidth(68.0f * s);
      ImGui::InputInt("Rows##t2csv_r", &myTable2DCsvOpts.centerRows, 0, 0);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(68.0f * s);
      ImGui::InputInt("Cols##t2csv_c", &myTable2DCsvOpts.centerCols, 0, 0);
      myTable2DCsvOpts.centerRows = std::clamp(myTable2DCsvOpts.centerRows, 1, 500);
      myTable2DCsvOpts.centerCols = std::clamp(myTable2DCsvOpts.centerCols, 1, 500);
    }
    ImGui::RadioButton("Full Product Grid##t2csv_full", &myTable2DCsvOpts.regionMode, 2);

    if (t2Pane) {
      const ProductLayer* tLayer = nullptr;
      const LoadedProduct* tLoaded = const_cast<wg_App*>(this)->findPaneTableProduct(*t2Pane, &tLayer);
      if (tLoaded && tLoaded->data.isValid()) {
        size_t nRows = 0, nCols = 0;
        productGridDimensions(tLoaded->data, nRows, nCols);
        size_t r0 = 0, r1 = 0, c0 = 0, c1 = 0;
        resolveTable2DWindow(t2Pane->table2D, nRows, nCols,
                             myTable2DCsvOpts.regionMode,
                             myTable2DCsvOpts.centerRows,
                             myTable2DCsvOpts.centerCols,
                             r0, r1, c0, c1);
        const size_t cells = (r1 > r0 && c1 > c0) ? ((r1 - r0) * (c1 - c0)) : 0;
        ImGui::TextDisabled("Export size: %zu rows x %zu cols (%zu cells)  [Grid: %zu x %zu]",
                            r1 - r0, c1 - c0, cells, nRows, nCols);
        if (cells > 200000) {
          ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.25f, 1.0f),
                             "Large export (%zu cells) — may take a moment to write.", cells);
        }
      }
    }

    ImGui::Spacing();
    ImGui::Checkbox("Include # metadata comment header##t2csv_meta", &myTable2DCsvOpts.includeMetadataHeader);
    ImGui::Checkbox("Use display units (active colormap conversion)##t2csv_units", &myTable2DCsvOpts.useDisplayUnits);
    const char* missingItems[] = { "Empty cell", "NaN", "-99900" };
    ImGui::SetNextItemWidth(160.0f * s);
    ImGui::Combo("Missing value##t2csv_miss", &myTable2DCsvOpts.missingMode, missingItems, 3);

    if (!myTable2DCsvError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myTable2DCsvError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Export##t2csv_ok", ImVec2(modalBtnW("Export"), 0.0f))) {
      if (!t2Pane) {
        myTable2DCsvError = "Source display pane is no longer open.";
      } else if (executeTable2DCsvExport(*t2Pane, myTable2DCsvPathBuf, myTable2DCsvError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##t2csv_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export 2D Table Screenshot (PNG) Modal with Font Scaling & Built-in Live Preview
  if (myShowTable2DPngModal) {
    ImGui::OpenPopup("Export 2D Table Screenshot");
    myShowTable2DPngModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export 2D Table Screenshot", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* t2Pane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myTable2DPngPaneId) {
        t2Pane = &p;
        break;
      }
    }

    const float previewW = std::min(600.0f * s, vp->WorkSize.x * 0.72f);
    const float previewH = std::min(290.0f * s, vp->WorkSize.y * 0.42f);
    int fullW = 0, fullH = 0;
    size_t prevRows = 0, prevCols = 0;

    if (t2Pane) {
      const ProductLayer* tLayer = nullptr;
      const LoadedProduct* tLoaded = const_cast<wg_App*>(this)->findPaneTableProduct(*t2Pane, &tLayer);
      if (tLoaded && tLoaded->data.isValid() && tLoaded->colorMap) {
        const int hIdx = tLayer ? tLayer->heightLayerIdx : 0;
        drawTable2DPngPreview(*t2Pane, *tLoaded, hIdx, tLayer,
                              ImVec2(previewW, previewH),
                              fullW, fullH, prevRows, prevCols);
      } else {
        ImGui::TextDisabled("No valid 2D table data loaded.");
      }
    }

    ImGui::Checkbox("1:1 Scroll Preview##t2png_1to1", &myTable2DPngOpts.previewScroll1to1);
    if (fullW > 0 && fullH > 0) {
      ImGui::SameLine();
      const float effFontSz = std::clamp(ImGui::GetFontSize() * myTable2DPngOpts.fontScale, 7.0f, 72.0f);
      ImGui::TextDisabled("  |  Output: %d x %d px  |  %zu x %zu cells  |  Font %.1f px",
                          fullW, fullH, prevRows, prevCols, effFontSz);
      if (fullW > 8192 || fullH > 8192) {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                           "Exceeds 8192 px limit — reduce rows/cols or font scale.");
      }
    }

    ImGui::Spacing();
    ImGui::SetNextItemWidth(std::min(460.0f * s, previewW));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Filename##t2png_file", myTable2DPngPathBuf,
                                               sizeof(myTable2DPngPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (ImGui::BeginTable("##t2png_opts", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::RadioButton("Visible Window##t2png_vis", &myTable2DPngOpts.regionMode, 0);
      ImGui::SameLine();
      ImGui::RadioButton("Centered##t2png_ctr", &myTable2DPngOpts.regionMode, 1);
      if (myTable2DPngOpts.regionMode == 1) {
        ImGui::SetNextItemWidth(64.0f * s);
        ImGui::InputInt("Rows##t2png_r", &myTable2DPngOpts.centerRows, 0, 0);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(64.0f * s);
        ImGui::InputInt("Cols##t2png_c", &myTable2DPngOpts.centerCols, 0, 0);
        myTable2DPngOpts.centerRows = std::clamp(myTable2DPngOpts.centerRows, 1, 120);
        myTable2DPngOpts.centerCols = std::clamp(myTable2DPngOpts.centerCols, 1, 120);
      }
      ImGui::TableSetColumnIndex(1);
      int themeIdx = myTable2DPngOpts.lightTheme ? 0 : 1;
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Theme:");
      ImGui::SameLine();
      if (ImGui::RadioButton("Paper Light##t2png_tl", &themeIdx, 0)) myTable2DPngOpts.lightTheme = true;
      ImGui::SameLine();
      if (ImGui::RadioButton("Dark##t2png_td", &themeIdx, 1)) myTable2DPngOpts.lightTheme = false;

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::SetNextItemWidth(160.0f * s);
      if (ImGui::SliderFloat("Font Scale##t2png_fs", &myTable2DPngOpts.fontScale, 0.60f, 2.50f, "%.2fx")) {
        myTable2DPngOpts.fontScale = std::clamp(myTable2DPngOpts.fontScale, 0.60f, 2.50f);
      }
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(62.0f * s);
      ImGui::InputInt("Pad X##t2png_px", &myTable2DPngOpts.cellPadX, 1, 2);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(62.0f * s);
      ImGui::InputInt("Pad Y##t2png_py", &myTable2DPngOpts.cellPadY, 1, 2);
      myTable2DPngOpts.cellPadX = std::clamp(myTable2DPngOpts.cellPadX, 1, 40);
      myTable2DPngOpts.cellPadY = std::clamp(myTable2DPngOpts.cellPadY, 1, 30);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Title bar##t2png_title", &myTable2DPngOpts.includeTitle);
      ImGui::SameLine();
      ImGui::Checkbox("Headers##t2png_hdr", &myTable2DPngOpts.includeHeaders);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Grid lines##t2png_grid", &myTable2DPngOpts.includeGridLines);
      ImGui::SameLine();
      ImGui::Checkbox("Track outline##t2png_trk", &myTable2DPngOpts.highlightTrackedCell);

      ImGui::EndTable();
    }

    if (myTable2DPngOpts.includeTitle) {
      ImGui::SetNextItemWidth(std::min(460.0f * s, previewW));
      ImGui::InputTextWithHint("Custom Title##t2png_tt", "Auto (Source Product | Time | Layer)",
                               myTable2DPngTitleBuf, sizeof(myTable2DPngTitleBuf));
    }

    if (!myTable2DPngError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myTable2DPngError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Save PNG##t2png_ok", ImVec2(modalBtnW("Save PNG"), 0.0f))) {
      if (!t2Pane) {
        myTable2DPngError = "Source display pane is no longer open.";
      } else if (executeTable2DPngExport(*t2Pane, myTable2DPngPathBuf, myTable2DPngError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##t2png_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Export 2D Table to Python / Matplotlib Modal
  if (myShowTable2DPyModal) {
    ImGui::OpenPopup("Export 2D Table to Python / Matplotlib");
    myShowTable2DPyModal = false;
  }
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::BeginPopupModal("Export 2D Table to Python / Matplotlib", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const DisplayPane* t2Pane = nullptr;
    for (const auto& p : myPanes) {
      if (p.id == myTable2DPyPaneId) {
        t2Pane = &p;
        break;
      }
    }
    ImGui::TextUnformatted(myPlatform.isWebPlatform()
                             ? "Download standalone Python / Matplotlib table script (.py):"
                             : "Save standalone Python / Matplotlib table script (.py):");
    ImGui::SetNextItemWidth(std::min(430.0f * s, vp->WorkSize.x * 0.75f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enterPressed = ImGui::InputText("Script File##t2py_file", myTable2DPyPathBuf,
                                               sizeof(myTable2DPyPathBuf),
                                               ImGuiInputTextFlags_EnterReturnsTrue);

    ImGui::Spacing();
    if (ImGui::BeginTable("##t2py_opts", 2, ImGuiTableFlags_None)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Region:");
      ImGui::TableSetColumnIndex(1);
      ImGui::RadioButton("Visible##t2py_vis", &myTable2DPyOpts.regionMode, 0);
      ImGui::SameLine();
      ImGui::RadioButton("Centered##t2py_ctr", &myTable2DPyOpts.regionMode, 1);
      if (myTable2DPyOpts.regionMode == 1) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60.0f * s);
        ImGui::InputInt("R##t2py_r", &myTable2DPyOpts.centerRows, 0, 0);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60.0f * s);
        ImGui::InputInt("C##t2py_c", &myTable2DPyOpts.centerCols, 0, 0);
        myTable2DPyOpts.centerRows = std::clamp(myTable2DPyOpts.centerRows, 3, 100);
        myTable2DPyOpts.centerCols = std::clamp(myTable2DPyOpts.centerCols, 3, 100);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Theme:");
      ImGui::TableSetColumnIndex(1);
      ImGui::RadioButton("Paper Light##t2py_tl", &myTable2DPyOpts.theme, 0);
      ImGui::SameLine();
      ImGui::RadioButton("Screen Dark##t2py_td", &myTable2DPyOpts.theme, 1);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Default Output:");
      ImGui::TableSetColumnIndex(1);
      const char* fmtItems[] = { "PNG (300 DPI)", "PDF (Vector)", "SVG (Vector)", "Interactive Window" };
      ImGui::SetNextItemWidth(165.0f * s);
      ImGui::Combo("##t2py_fmt", &myTable2DPyOpts.defaultFormat, fmtItems, 4);
      if (myTable2DPyOpts.defaultFormat == 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(74.0f * s);
        ImGui::InputInt("DPI##t2py_dpi", &myTable2DPyOpts.dpi, 0, 0);
        myTable2DPyOpts.dpi = std::clamp(myTable2DPyOpts.dpi, 72, 1200);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Figure Size (in):");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(76.0f * s);
      ImGui::InputFloat("W##t2py_fw", &myTable2DPyOpts.figWidthIn, 0.0f, 0.0f, "%.1f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(76.0f * s);
      ImGui::InputFloat("H##t2py_fh", &myTable2DPyOpts.figHeightIn, 0.0f, 0.0f, "%.1f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(68.0f * s);
      ImGui::InputFloat("Font pt##t2py_pt", &myTable2DPyOpts.cellFontSizePt, 0.0f, 0.0f, "%.1f");
      myTable2DPyOpts.figWidthIn = std::clamp(myTable2DPyOpts.figWidthIn, 2.5f, 30.0f);
      myTable2DPyOpts.figHeightIn = std::clamp(myTable2DPyOpts.figHeightIn, 2.0f, 30.0f);
      myTable2DPyOpts.cellFontSizePt = std::clamp(myTable2DPyOpts.cellFontSizePt, 3.0f, 24.0f);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Custom Title:");
      ImGui::TableSetColumnIndex(1);
      ImGui::SetNextItemWidth(265.0f * s);
      ImGui::InputTextWithHint("##t2py_title_txt", "Auto (Source - Product)",
                               myTable2DPyTitleBuf, sizeof(myTable2DPyTitleBuf));
      ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::BeginTable("##t2py_chk", 2, ImGuiTableFlags_None)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Cell values##t2py_vals", &myTable2DPyOpts.includeValues);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Colorbar##t2py_cb", &myTable2DPyOpts.includeColorbar);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Grid lines##t2py_grid", &myTable2DPyOpts.includeGrid);
      ImGui::TableSetColumnIndex(1);
      ImGui::Checkbox("Highlight tracked cell##t2py_trk", &myTable2DPyOpts.highlightTrackedCell);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::Checkbox("Title & metadata##t2py_title", &myTable2DPyOpts.includeMetadataTitle);
      ImGui::EndTable();
    }

    if (t2Pane) {
      const ProductLayer* tLayer = nullptr;
      const LoadedProduct* tLoaded = const_cast<wg_App*>(this)->findPaneTableProduct(*t2Pane, &tLayer);
      if (tLoaded && tLoaded->data.isValid()) {
        size_t nRows = 0, nCols = 0;
        productGridDimensions(tLoaded->data, nRows, nCols);
        size_t r0 = 0, r1 = 0, c0 = 0, c1 = 0;
        resolveTable2DWindow(t2Pane->table2D, nRows, nCols,
                             myTable2DPyOpts.regionMode,
                             myTable2DPyOpts.centerRows,
                             myTable2DPyOpts.centerCols,
                             r0, r1, c0, c1);
        ImGui::TextDisabled("Window: %zu rows x %zu cols (max 200 x 200)", r1 - r0, c1 - c0);
      }
    }

    if (!myTable2DPyError.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", myTable2DPyError.c_str());
    }

    ImGui::Spacing();
    if (enterPressed || ImGui::Button("Export##t2py_ok", ImVec2(modalBtnW("Export"), 0.0f))) {
      if (!t2Pane) {
        myTable2DPyError = "Source display pane is no longer open.";
      } else if (executeTable2DPythonExport(*t2Pane, myTable2DPyPathBuf, myTable2DPyError)) {
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel##t2py_cancel", ImVec2(modalBtnW("Cancel"), 0.0f))) {
      ImGui::CloseCurrentPopup();
    }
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
