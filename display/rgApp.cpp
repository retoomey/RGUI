#include "rgApp.h"
#include "rgThemes.h"

#include <ctime>

#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>

namespace w2sdl
{

namespace
{

std::vector<ImGuiID> splitDockChain(ImGuiID node, ImGuiDir dir, const std::vector<float>& weights)
{
  std::vector<ImGuiID> out;
  if (weights.empty()) return out;
  if (weights.size() == 1) {
    out.push_back(node);
    return out;
  }

  float remWeight = 0.0f;
  for (float w : weights) remWeight += std::max(w, 0.01f);

  ImGuiID cur = node;
  for (size_t i = 0; i + 1 < weights.size(); ++i) {
    float w = std::max(weights[i], 0.01f);
    float ratio = std::clamp(w / std::max(remWeight, 0.01f), 0.05f, 0.95f);
    ImGuiID sliceId = 0, restId = 0;
    ImGui::DockBuilderSplitNode(cur, dir, ratio, &sliceId, &restId);
    out.push_back(sliceId);
    remWeight -= w;
    cur = restId;
  }
  out.push_back(cur);
  return out;
}

class BackendEventRouter final : public IDataBackendEvents
{
public:
  using OnSourcesFn = void (wg_App::*)(std::vector<RgSourceSnapshot>&&);
  using OnCatalogMetaFn = void (wg_App::*)();
  using OnProductFn = void (wg_App::*)(RequestId, const std::string&, const RecordEntry&, bool, RgProductData&&);
  using OnVolumeFn = void (wg_App::*)(RequestId, bool, bool, RgVolumeLoadResult&&);
  using OnEarthFn = void (wg_App::*)(RequestId, const std::string&, bool, RgEarthImage&&);
  using OnShpFn = void (wg_App::*)(RequestId, const std::string&, bool, RgPolylineSet&&);
  using OnShpLabelsFn = void (wg_App::*)(RequestId, const std::string&, const std::string&, bool, RgMapLabelSet&&);

  BackendEventRouter(wg_App& app,
                     OnSourcesFn onSources,
                     OnCatalogMetaFn onCatalogMeta,
                     OnProductFn onProduct,
                     OnVolumeFn onVolume,
                     OnEarthFn onEarth,
                     OnShpFn onShp,
                     OnShpLabelsFn onShpLabels)
    : myApp(app)
    , myOnSources(onSources)
    , myOnCatalogMeta(onCatalogMeta)
    , myOnProduct(onProduct)
    , myOnVolume(onVolume)
    , myOnEarth(onEarth)
    , myOnShp(onShp)
    , myOnShpLabels(onShpLabels)
  {
  }

  void onSourcesUpdated(std::vector<RgSourceSnapshot>&& updated) override
  {
    (myApp.*myOnSources)(std::move(updated));
  }

  void onCatalogMetadataUpdated() override
  {
    (myApp.*myOnCatalogMeta)();
  }

  void onProductLoaded(RequestId reqId, const std::string& sourceName,
                       const RecordEntry& entry, bool ok, RgProductData&& data) override
  {
    (myApp.*myOnProduct)(reqId, sourceName, entry, ok, std::move(data));
  }

  void onVolumeLoaded(RequestId reqId, bool ok, bool unchanged,
                      RgVolumeLoadResult&& vol) override
  {
    (myApp.*myOnVolume)(reqId, ok, unchanged, std::move(vol));
  }

  void onEarthTextureLoaded(RequestId reqId, const std::string& mapId,
                            bool ok, RgEarthImage&& img) override
  {
    (myApp.*myOnEarth)(reqId, mapId, ok, std::move(img));
  }

  void onShapefileLoaded(RequestId reqId, const std::string& mapId,
                         bool ok, RgPolylineSet&& polylines) override
  {
    (myApp.*myOnShp)(reqId, mapId, ok, std::move(polylines));
  }

  void onShapefileLabelsLoaded(RequestId reqId, const std::string& mapId,
                               const std::string& fieldName, bool ok,
                               RgMapLabelSet&& labels) override
  {
    (myApp.*myOnShpLabels)(reqId, mapId, fieldName, ok, std::move(labels));
  }

private:
  wg_App& myApp;
  OnSourcesFn myOnSources;
  OnCatalogMetaFn myOnCatalogMeta;
  OnProductFn myOnProduct;
  OnVolumeFn myOnVolume;
  OnEarthFn myOnEarth;
  OnShpFn myOnShp;
  OnShpLabelsFn myOnShpLabels;
};

} // namespace

wg_App::wg_App(SDL_Window* window,
               IDataBackend& backend,
               IPlatform& platform,
               const std::string& customPrefPath,
               double pollIntervalSec)
  : myWindow(window)
  , myBackend(backend)
  , myPlatform(platform)
  , myCustomPrefPath(customPrefPath)
  , myPollIntervalSec(std::max(0.5, pollIntervalSec))
  , myData(backend)
{
}

wg_App::~wg_App()
{
  shutdown();
}

bool wg_App::init()
{
  if (!myRenderer.init(&myBackend)) return false;
  if (!myIcons.init()) return false;
  myMapCatalog = myBackend.loadMapsCatalog();
  loadFromPrefs();
  applyGuiStyleIfDirty();
  if (myPlatform.isWebPlatform()) {
    myData.requestSourcePoll();
  }
  return true;
}

void wg_App::shutdown()
{
  for (const auto& kv : myPendingMapLabelReqs) {
    myBackend.cancelRequest(kv.second);
  }
  myPendingMapLabelReqs.clear();
  myMapLabelCache.clear();
  myFailedMapLabelUntilSec.clear();
  myData.clearAllCache();
  myVolumeCache.clearAll(myBackend);
  for (auto& pane : myPanes) {
    retirePaneSliceResources(pane);
  }
  for (auto& fbo : myRetiredFBOs) {
    fbo.destroy();
  }
  myRetiredFBOs.clear();
  for (auto& pane : myPanes) {
    pane.fbo.destroy();
  }
  myPanes.clear();
  myMapPreviewFbo.destroy();
  myIcons.shutdown();
  myRenderer.shutdown();
}

void wg_App::handleCatalogMetadataUpdated()
{
  myMapCatalog = myBackend.loadMapsCatalog();
  myData.loadProdTextColors();
  myData.loadProductInfo();

  for (auto& pane : myPanes) {
    for (auto& pl : pane.products) {
      pl.wantsGeoX = myData.productWantsGeoX(pl.productName);
    }
    const std::string earthId = myBackend.defaultEarthMapId();
    if (!earthId.empty() && pane.baseMap.url.empty()) {
      pane.baseMap.name = "Earth";
      pane.baseMap.url = earthId;
      for (const auto& mc : myMapCatalog) {
        if (mc.type == "earth" && mc.resolvedPath == earthId) {
          pane.baseMap.name = mc.name;
          break;
        }
      }
    }
  }
}

void wg_App::handleSourcesUpdated(std::vector<RgSourceSnapshot>&& updated)
{
  myData.applySourceSnapshots(updated, myPlatform.isWebPlatform());
  if (myActiveSourceName.empty() && !myData.sources().empty()) {
    myActiveSourceName = myData.sources().front().name;
  }

  for (auto& pane : myPanes) {
    for (size_t pi = 0; pi < pane.products.size(); ++pi) {
      auto& pl = pane.products[pi];
      if (!pl.hasRecord) {
        RecordEntry rec;
        if (myData.findInitialRecord(pl.sourceName, pl.productName, pl.subtype, rec)) {
          setLayerRecord(pl, rec);
          if (static_cast<int>(pi) == pane.selectedProductIdx || !pane.hasSimTime) {
            setPaneSimTime(pane, rec.time, false);
          }
          if (static_cast<int>(pi) == pane.selectedProductIdx && !myData.isProductLoading(pl.sourceName, rec)) {
            pl.pendingCenterCamera = true;
          }
        }
        continue;
      }
      if (!pane.autoUpdate || pane.looping) continue;
      NavInfo nav = myData.computeNavInfo(pl.sourceName, pl.productName, pl.subtype, pl.currentTime);
      if (nav.latestTime.valid && nav.latestTime.entry.time > pl.currentTime) {
        if (!nav.nextTime.valid || nav.nextTime.entry.time == nav.latestTime.entry.time) {
          if (nav.latestTime.entry.time > effectivePaneSimTime(pane)) {
            gotoRecord(pane, static_cast<int>(pi), nav.latestTime.entry, NavKind::Time);
          } else {
            setLayerRecord(pl, nav.latestTime.entry);
          }
        }
      }
    }
  }

  if (myWebNeedsAutoProduct && !myPanes.empty() && myPanes[0].products.empty()) {
    for (const auto& src : myData.sources()) {
      if (!src.connected || src.products.empty()) continue;
      std::string chosenProd;
      if (src.products.find("Reflectivity") != src.products.end()) {
        chosenProd = "Reflectivity";
      } else {
        for (const auto& pkv : src.products) {
          if (!myData.isProductHidden(pkv.first)) {
            chosenProd = pkv.first;
            break;
          }
        }
        if (chosenProd.empty()) {
          chosenProd = src.products.begin()->first;
        }
      }
      if (!chosenProd.empty()) {
        addProductToPane(myPanes[0], src.name, chosenProd, "");
        myWebNeedsAutoProduct = false;
        break;
      }
    }
  }
}

void wg_App::handleProductLoaded(RequestId reqId, const std::string& sourceName,
                                 const RecordEntry& entry, bool ok, RgProductData&& data)
{
  const LoadedProduct* lp = myData.onProductLoaded(reqId, sourceName, entry, ok, std::move(data));
  for (auto& pane : myPanes) {
    for (auto& pl : pane.products) {
      if (!pl.hasRecord) continue;
      if (pl.sourceName == sourceName &&
          pl.currentRecord.product == entry.product &&
          pl.currentRecord.subtype == entry.subtype &&
          pl.currentRecord.timeStr == entry.timeStr) {
        if (lp) {
          pl.expiryInterval = lp->expiryInterval;
          if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
            if (pl.hasTargetHeightKm) {
              pl.heightLayerIdx = lp->data.heightGrid->nearestLayerForHeightKm(pl.targetHeightKm);
            } else {
              const size_t k = lp->data.heightGrid->clampLayer(pl.heightLayerIdx);
              pl.heightLayerIdx = static_cast<int>(k);
              pl.targetHeightKm = lp->data.heightGrid->heightsKm[k];
              pl.hasTargetHeightKm = true;
            }
          }
          if (pl.pendingCenterCamera) {
            centerCameraOnProduct(pane, pl);
            syncOtherCameras(pane);
          }
        } else {
          pl.pendingCenterCamera = false;
        }
      }
    }
  }
}

void wg_App::handleVolumeLoaded(RequestId reqId, bool ok, bool unchanged,
                                RgVolumeLoadResult&& vol)
{
  myVolumeCache.onVolumeLoaded(reqId, ok, unchanged, std::move(vol));
}

void wg_App::handleEarthTextureLoaded(RequestId reqId, const std::string& mapId,
                                      bool ok, RgEarthImage&& img)
{
  myRenderer.onEarthTextureLoaded(reqId, mapId, ok, std::move(img));
}

void wg_App::handleShapefileLoaded(RequestId reqId, const std::string& mapId,
                                   bool ok, RgPolylineSet&& polylines)
{
  myRenderer.onShapefileLoaded(reqId, mapId, ok, std::move(polylines));
}

void wg_App::handleShapefileLabelsLoaded(RequestId reqId, const std::string& mapId,
                                         const std::string& fieldName, bool ok,
                                         RgMapLabelSet&& labels)
{
  const std::string key = mapId + "\n" + fieldName;
  auto pendIt = myPendingMapLabelReqs.find(key);
  if (pendIt == myPendingMapLabelReqs.end() || pendIt->second != reqId) {
    return;
  }
  myPendingMapLabelReqs.erase(pendIt);

  if (!ok || labels.empty()) {
    myFailedMapLabelUntilSec[key] = ImGui::GetTime() + 10.0;
    return;
  }

  myFailedMapLabelUntilSec.erase(key);
  CachedMapLabelSet& dst = myMapLabelCache[key];
  dst.items.clear();
  dst.items.reserve(labels.labels.size());
  for (auto& lbl : labels.labels) {
    if (lbl.text.empty()) continue;
    CachedMapLabelItem item;
    item.lat = lbl.lat;
    item.lon = lbl.lon;
    item.ecef = latLonHeightToECEF(lbl.lat, lbl.lon, 0.42);
    item.unitDir = item.ecef.unit();
    item.text = std::move(lbl.text);
    dst.items.push_back(std::move(item));
  }
}

const wg_App::CachedMapLabelSet* wg_App::getOrRequestMapLabels(const std::string& mapId,
                                                               const std::string& fieldName)
{
  if (mapId.empty() || fieldName.empty()) return nullptr;
  const std::string key = mapId + "\n" + fieldName;
  auto it = myMapLabelCache.find(key);
  if (it != myMapLabelCache.end()) {
    return &it->second;
  }
  if (myPendingMapLabelReqs.find(key) != myPendingMapLabelReqs.end()) {
    return nullptr;
  }
  auto failIt = myFailedMapLabelUntilSec.find(key);
  if (failIt != myFailedMapLabelUntilSec.end() && ImGui::GetTime() < failIt->second) {
    return nullptr;
  }
  const RequestId reqId = myBackend.requestShapefileLabels(mapId, fieldName);
  if (reqId != kInvalidRequestId) {
    myPendingMapLabelReqs[key] = reqId;
  }
  return nullptr;
}

bool wg_App::isMapLabelsLoading(const std::string& mapId, const std::string& fieldName) const
{
  if (mapId.empty() || fieldName.empty()) return false;
  return myPendingMapLabelReqs.find(mapId + "\n" + fieldName) != myPendingMapLabelReqs.end();
}

void wg_App::requestClosePrompt()
{
  if (myPlatform.isWebPlatform()) return;
  if (myShouldQuit) return;
  if (!myGuiPrefs.confirmOnExit) {
    myShouldQuit = true;
    return;
  }
  myCloseConfirmError.clear();
  myShowCloseConfirmModal = true;
}

void wg_App::captureNonFullscreenWindowGeom()
{
  if (!myWindow || myFullscreen || myPlatform.isWebPlatform()) return;
  int x = 0, y = 0, w = 0, h = 0;
  SDL_GetWindowPosition(myWindow, &x, &y);
  SDL_GetWindowSize(myWindow, &w, &h);
  if (w > 100 && h > 100) {
    myNonFsWindowX = x;
    myNonFsWindowY = y;
    myNonFsWindowW = w;
    myNonFsWindowH = h;
    myHasNonFsGeom = true;
  }
}

void wg_App::applyWindowGeometryFromPrefs(const PrefState& prefs)
{
  if (!myWindow || myPlatform.isWebPlatform()) return;
  if (prefs.hasWindowGeom) {
    const int numDisplays = std::max(1, SDL_GetNumVideoDisplays());
    SDL_Rect bounds = { 0, 0, 1400, 950 };
    if (SDL_GetDisplayUsableBounds(0, &bounds) != 0) {
      SDL_GetDisplayBounds(0, &bounds);
    }
    for (int d = 0; d < numDisplays; ++d) {
      SDL_Rect db;
      if (SDL_GetDisplayUsableBounds(d, &db) == 0 &&
          prefs.windowX >= db.x && prefs.windowX < db.x + db.w &&
          prefs.windowY >= db.y && prefs.windowY < db.y + db.h) {
        bounds = db;
        break;
      }
    }

    const int maxW = std::max(640, bounds.w);
    const int maxH = std::max(480, bounds.h);
    const int w = std::clamp(prefs.windowWidth, 640, maxW);
    const int h = std::clamp(prefs.windowHeight, 480, maxH);
    const int x = std::clamp(prefs.windowX, bounds.x, bounds.x + std::max(0, bounds.w - w));
    const int y = std::clamp(prefs.windowY, bounds.y, bounds.y + std::max(0, bounds.h - h));

    SDL_SetWindowSize(myWindow, w, h);
    SDL_SetWindowPosition(myWindow, x, y);
    myNonFsWindowX = x;
    myNonFsWindowY = y;
    myNonFsWindowW = w;
    myNonFsWindowH = h;
    myHasNonFsGeom = true;
  } else {
    captureNonFullscreenWindowGeom();
  }

  if (prefs.fullscreen) {
    myFullscreen = true;
    SDL_SetWindowFullscreen(myWindow, SDL_WINDOW_FULLSCREEN_DESKTOP);
  }
}

void wg_App::loadFromPrefs()
{
  PrefState prefs;
  const bool prefsLoaded = myPlatform.loadPrefs(myCustomPrefPath, prefs);
  myWebNeedsAutoProduct = myPlatform.isWebPlatform() && !prefsLoaded;

  myPreservedOptionsXml = prefs.preservedOptionsXml;
  myCameraBookmarks = prefs.cameraBookmarks;
  selectCameraBookmark(myCameraBookmarks.empty() ? -1 : 0);
  myLayoutMode = static_cast<LayoutMode>(std::clamp(prefs.layoutMode, 0, 3));
  myShowControlPanel = layoutShowsControls(myLayoutMode);
  myThumbWidthPx = std::clamp(prefs.layoutThumbWidth, 140, 600);
  myControlHeightPx = std::clamp(prefs.layoutControlHeight, 160, 900);
  myShowToolbar = prefs.showToolbar;
  myControlTab = std::clamp(prefs.controlTab, 0, 3);
  mySelectedViewIdx = std::clamp(prefs.selectedViewIdx, 0, 4);
  mySyncGroups = prefs.syncGroups;
  myDisplayPrefs = prefs.display;
  myLegendPrefs = prefs.legend;
  myLatLonGridPrefs = prefs.llgGrid;
  myStatusTextPrefs = prefs.statusText;
  myLoopPrefs = prefs.loop;
  myDataResPrefs = prefs.dataRes;
  mySnapshotPrefs = prefs.snapshot;
  myCachePrefs = prefs.cache;
  myPathPrefs = prefs.paths;
  myDebugPrefs = prefs.debug;
  myGuiPrefs = prefs.gui;
  myReadoutPrefs = prefs.readout;
  myData.setCacheCapacity(static_cast<size_t>(std::max(1, myCachePrefs.productCacheSize)));
  myVolumeCache.setCapacity(static_cast<size_t>(std::max(1, myCachePrefs.vsliceCacheSize)));
  myGlobalSliceProbe.resetLine();
  myGlobalSliceProbe.vsliceHeightKm = std::clamp(static_cast<double>(myDataResPrefs.vsliceLastHeightKm), 0.5, 30.0);
  myGlobalSliceProbe.cappiHeightKm = std::clamp(static_cast<double>(myDataResPrefs.cappiLastHeightKm), 0.1, 30.0);
  myGlobalSliceProbe.sampleRes = std::clamp(myDataResPrefs.sliceMinResolution, 8, 200);
  myGlobalSliceProbe.interpolate = prefs.sliceProbe.interpolate;
  myGlobalSliceProbe.transparent = prefs.sliceProbe.transparent;
  myGlobalSliceProbe.useVirtualVolume = prefs.sliceProbe.useVirtualVolume;
  if (prefs.sliceProbe.hasLine) {
    auto wrapLon = [](double lon) {
      while (lon <= -180.0) lon += 360.0;
      while (lon > 180.0) lon -= 360.0;
      return lon;
    };
    myGlobalSliceProbe.startLat = std::clamp(prefs.sliceProbe.startLat, -89.5, 89.5);
    myGlobalSliceProbe.startLon = wrapLon(prefs.sliceProbe.startLon);
    myGlobalSliceProbe.endLat = std::clamp(prefs.sliceProbe.endLat, -89.5, 89.5);
    myGlobalSliceProbe.endLon = wrapLon(prefs.sliceProbe.endLon);
    if (myGlobalSliceProbe.vsliceWidthKm() >= 0.5) {
      myGlobalSliceProbe.mode = VSliceMode::LineFinished;
      myGlobalSliceProbe.orientVSlicePoints();
    }
  }
  myGlobalSliceProbe.setStormMotion(prefs.sliceProbe.srmDirectionDeg,
                                    prefs.sliceProbe.srmSpeedMs,
                                    prefs.sliceProbe.applySrm,
                                    myReadoutPrefs.englishUnits);
  myGlobalSliceProbe.touchVSliceGeom();
  myGlobalSliceProbe.touchCappiGeom();
  myGlobalSliceProbe.touchOptions();
  if (prefsLoaded) {
    myPollIntervalSec = std::clamp(static_cast<double>(myGuiPrefs.sourcePollIntervalSec), 0.5, 300.0);
  } else {
    myGuiPrefs.sourcePollIntervalSec = static_cast<float>(myPollIntervalSec);
  }
  if (!myPlatform.isWebPlatform()) {
    SDL_GL_SetSwapInterval(myDisplayPrefs.vsync ? 1 : 0);
  }
  myGuiStyleDirty = true;
  myUiLayoutDirty = true;
  myLastControlRecH = 0.0f;
  myHasAppliedUiLayoutSig = false;
  myNeedLayout = true;

  applyWindowGeometryFromPrefs(prefs);

  for (const auto& ps : prefs.sources) {
    myData.addSource(ps.name, ps.url, ps.historyMinutes);
  }
  if (!myData.sources().empty()) {
    myActiveSourceName = myData.sources().front().name;
  }

  myPanes.clear();
  myNextPaneNum = 1;
  for (const auto& pw : prefs.windows) {
    DisplayPane pane;
    pane.id = myNextPaneNum++;
    pane.title = pw.name.empty() ? ("#" + std::to_string(pane.id)) : pw.name;
    pane.camera.goToLocation(pw.longitude, pw.latitude, pw.viewHeightKm, pw.rotateRad, pw.tiltRad);
    pane.showColorKey = pw.colorKey;
    pane.autoUpdate = pw.autoUpdate;
    pane.syncGroup = pw.syncGroup;
    pane.flatProjection = pw.flatProjection && (pane.camera.tiltRad() < kFlatTiltThresholdRad);
    pane.camera.setFlatProjection(pane.flatProjection);
    pane.show2DTable = pw.show2DTable;
    pane.tableSplitFrac = std::clamp(pw.tableSplitFrac, 0.15f, 0.85f);
    pane.showTableTracker = pw.showTableTracker;
    pane.tableTrackerOpacity = std::clamp(pw.tableTrackerOpacity, 0.1f, 1.0f);
    pane.table2D.trackMode = static_cast<TableTrackMode>(std::clamp(pw.tableTrackMode, 0, 2));
    pane.table2D.pinLat = std::clamp(pw.tablePinLat, -90.0, 90.0);
    pane.table2D.pinLon = std::clamp(pw.tablePinLon, -180.0, 180.0);
    pane.table2D.hasPinLocation = (pane.table2D.trackMode == TableTrackMode::Location) ||
                                  std::abs(pane.table2D.pinLat) > 1e-9 ||
                                  std::abs(pane.table2D.pinLon) > 1e-9;
    pane.showTitleBar = pw.showTitleBar;
    pane.showLoopBar = pw.showLoopBar;
    pane.showReadout = pw.showReadout;
    pane.showStatusText = pw.showStatusText;
    pane.showCompass = pw.showCompass;
    pane.showLegend = pw.showLegend;
    pane.showLatLonGrid = pw.showLatLonGrid;
    pane.slice.showVerticalSlice = pw.showVerticalSlice;
    pane.slice.showCappiView = pw.showCappiView;
    pane.slice.showPpiView = pw.showPpiView;
    pane.slice.showVolumeDebug = pw.showVolumeDebug;
    pane.slice.showSliceLine = pw.showSliceLine;
    pane.slice.showWorldVSlice = pw.showWorldVSlice;
    pane.slice.showWorldCappi = pw.showWorldCappi;
    pane.slice.vsliceDepthIntersect = pw.vsliceDepthIntersect;
    pane.slice.showLayerOverlay = pw.showVSliceLayerOverlay;
    pane.slice.worldVSliceOpacity = std::clamp(pw.worldVSliceOpacity, 0.1f, 1.0f);
    pane.slice.worldCappiOpacity = std::clamp(pw.worldCappiOpacity, 0.1f, 1.0f);
    pane.slice.pinProduct = pw.slicePinProduct &&
                            !pw.slicePinnedSource.empty() &&
                            !pw.slicePinnedProduct.empty();
    pane.slice.pinnedSourceName = pane.slice.pinProduct ? pw.slicePinnedSource : std::string();
    pane.slice.pinnedProductName = pane.slice.pinProduct ? pw.slicePinnedProduct : std::string();
    pane.slice.lastVSliceGeomGen = 0;
    pane.slice.lastCappiGeomGen = 0;
    pane.slice.lastOptionsGen = 0;
    pane.loopIntervalSec = static_cast<double>(myLoopPrefs.millisecPerFrame) / 1000.0;

    pane.baseMap.name = "Earth";
    pane.baseMap.url.clear();
    pane.baseMap.visible = pw.showEarth;

    std::vector<ShapefileOverlay> loadedShps;
    for (const auto& pm : pw.maps) {
      if (isEarthUrl(pm.url) || pm.name == "Earth") {
        pane.baseMap.name = pm.name.empty() ? "Earth" : pm.name;
        pane.baseMap.url = pm.url;
        pane.baseMap.visible = pm.visible && pw.showEarth;
      } else {
        ShapefileOverlay ov;
        ov.name = pm.name;
        ov.url = pm.url;
        ov.visible = pm.visible;
        ov.only = pm.only;
        ov.lineWidth = std::clamp(pm.lineWidth, 1, 5);
        ov.r = pm.r / 255.0f;
        ov.g = pm.g / 255.0f;
        ov.b = pm.b / 255.0f;
        ov.opacity = std::clamp(pm.opacity, 0.1f, 1.0f);
        ov.labelField = pm.labelField;
        ov.showLabels = pm.showLabels;
        loadedShps.push_back(std::move(ov));
      }
    }

    // Ensure Base Map has default Earth url if none specified
    if (pane.baseMap.url.empty()) {
      const std::string earthPath = myBackend.defaultEarthMapId();
      if (!earthPath.empty()) {
        pane.baseMap.url = earthPath;
        for (const auto& mc : myMapCatalog) {
          if (mc.type == "earth" && mc.resolvedPath == earthPath) {
            pane.baseMap.name = mc.name;
            break;
          }
        }
      }
    }

    if (!pw.overlayOrder.empty()) {
      bool usedPolar = false;
      bool usedGrid = false;
      bool usedProducts = false;
      std::vector<bool> usedShp(loadedShps.size(), false);

      for (const std::string& tok : pw.overlayOrder) {
        if (tok == "polar_legend" && !usedPolar) {
          pane.overlays.push_back({ MapLayerKind::PolarLegend, {} });
          usedPolar = true;
        } else if (tok == "grid_legend" && !usedGrid) {
          pane.overlays.push_back({ MapLayerKind::GridLegend, {} });
          usedGrid = true;
        } else if (tok == "products" && !usedProducts) {
          pane.overlays.push_back({ MapLayerKind::Products, {} });
          usedProducts = true;
        } else if (tok == "base_map") {
          // Base Map is always appended at the bottom by normalizeOverlayStack
        } else if (tok.rfind("shp:", 0) == 0 && tok.size() > 4) {
          const char* p = tok.c_str() + 4;
          char* endp = nullptr;
          long idx = std::strtol(p, &endp, 10);
          if (endp != p && *endp == '\0' && idx >= 0 &&
              static_cast<size_t>(idx) < loadedShps.size() && !usedShp[static_cast<size_t>(idx)]) {
            pane.overlays.push_back({ MapLayerKind::Shapefile, loadedShps[static_cast<size_t>(idx)] });
            usedShp[static_cast<size_t>(idx)] = true;
          }
        }
      }

      std::vector<WorldOverlayLayer> unusedLayers;
      for (size_t i = loadedShps.size(); i-- > 0;) {
        if (!usedShp[i]) {
          unusedLayers.push_back({ MapLayerKind::Shapefile, loadedShps[i] });
        }
      }
      if (!unusedLayers.empty()) {
        auto prodIt = std::find_if(pane.overlays.begin(), pane.overlays.end(),
                                   [](const WorldOverlayLayer& l) { return l.kind == MapLayerKind::Products; });
        pane.overlays.insert(prodIt, unusedLayers.begin(), unusedLayers.end());
      }
    } else {
      pane.overlays.push_back({ MapLayerKind::PolarLegend, {} });
      pane.overlays.push_back({ MapLayerKind::GridLegend, {} });
      for (auto it = loadedShps.rbegin(); it != loadedShps.rend(); ++it) {
        pane.overlays.push_back({ MapLayerKind::Shapefile, *it });
      }
      pane.overlays.push_back({ MapLayerKind::Products, {} });
    }

    normalizeOverlayStack(pane);
    const int maxMapIdx = static_cast<int>(pane.overlays.size()) - 1;
    pane.selectedOverlayIdx = std::clamp(pw.selectedOverlayIdx, 0, maxMapIdx);

    RgTime maxProdTime;
    int latestProdIdx = -1;
    for (const auto& pp : pw.products) {
      ProductLayer pl;
      pl.sourceName = pp.sourceName;
      pl.productName = pp.productName;
      pl.subtype = pp.subtype;
      pl.visible = pp.visible;
      pl.only = pp.only;
      if (pp.legend) pane.showLegend = true;
      pl.opacity = std::clamp(pp.opacity, 0.1f, 1.0f);
      pl.heightLayerIdx = std::max(0, pp.heightLayerIdx);
      pl.heightLayerStride = std::clamp(pp.heightLayerStride, 1, 20);
      pl.wantsGeoX = myData.productWantsGeoX(pl.productName);
      RecordEntry rec;
      if (myData.findInitialRecord(pl.sourceName, pl.productName, pl.subtype, rec)) {
        setLayerRecord(pl, rec);
        if (rec.time > maxProdTime) {
          maxProdTime = rec.time;
          latestProdIdx = static_cast<int>(pane.products.size());
        }
      }
      pane.products.push_back(std::move(pl));
    }

    const int targetSelIdx = (pw.selectedProductIdx >= 0 &&
                              pw.selectedProductIdx < static_cast<int>(pane.products.size()))
                               ? pw.selectedProductIdx
                               : latestProdIdx;
    for (size_t pi = 0; pi < pane.products.size(); ++pi) {
      if (static_cast<int>(pi) != targetSelIdx) {
        selectProductInPane(pane, static_cast<int>(pi));
      }
    }
    if (targetSelIdx >= 0) {
      if (pane.products[targetSelIdx].hasRecord) {
        setPaneSimTime(pane, pane.products[targetSelIdx].currentTime, false);
      } else if (latestProdIdx >= 0) {
        setPaneSimTime(pane, maxProdTime, false);
      }
      selectProductInPane(pane, targetSelIdx);
    } else if (!pane.products.empty()) {
      selectProductInPane(pane, 0);
    }

    myPanes.push_back(std::move(pane));
  }

  if (myPanes.empty()) {
    addNewPane(false);
  }
  myActivePaneIdx = 0;
  myFocusPaneId = myPanes.empty() ? -1 : myPanes[0].id;
  myLastFocusedPaneId = myFocusPaneId;
}

PrefState wg_App::buildPrefState() const
{
  PrefState state;
  state.configFilePath = myCustomPrefPath.empty() ? myPlatform.defaultPrefPath() : myCustomPrefPath;
  state.layoutMode = static_cast<int>(myLayoutMode);
  state.layoutThumbWidth = myThumbWidthPx;
  state.layoutControlHeight = myControlHeightPx;
  state.hasWindowGeom = myHasNonFsGeom;
  state.windowX = myNonFsWindowX;
  state.windowY = myNonFsWindowY;
  state.windowWidth = myNonFsWindowW;
  state.windowHeight = myNonFsWindowH;
  state.fullscreen = myFullscreen;
  state.showToolbar = myShowToolbar;
  state.controlTab = std::clamp(myControlTab, 0, 3);
  state.selectedViewIdx = std::clamp(mySelectedViewIdx, 0, 4);
  state.syncGroups = mySyncGroups;
  state.display = myDisplayPrefs;
  state.legend = myLegendPrefs;
  state.llgGrid = myLatLonGridPrefs;
  state.statusText = myStatusTextPrefs;
  state.loop = myLoopPrefs;
  state.dataRes = myDataResPrefs;
  state.dataRes.vsliceLastHeightKm = static_cast<float>(std::clamp(myGlobalSliceProbe.vsliceHeightKm, 0.5, 30.0));
  state.dataRes.cappiLastHeightKm = static_cast<float>(std::clamp(myGlobalSliceProbe.cappiHeightKm, 0.1, 30.0));
  state.sliceProbe.hasLine = (myGlobalSliceProbe.mode == VSliceMode::LineFinished &&
                              myGlobalSliceProbe.vsliceWidthKm() >= 0.5);
  state.sliceProbe.startLat = myGlobalSliceProbe.startLat;
  state.sliceProbe.startLon = myGlobalSliceProbe.startLon;
  state.sliceProbe.endLat = myGlobalSliceProbe.endLat;
  state.sliceProbe.endLon = myGlobalSliceProbe.endLon;
  state.sliceProbe.interpolate = myGlobalSliceProbe.interpolate;
  state.sliceProbe.transparent = myGlobalSliceProbe.transparent;
  state.sliceProbe.useVirtualVolume = myGlobalSliceProbe.useVirtualVolume;
  state.sliceProbe.applySrm = myGlobalSliceProbe.applySrm;
  state.sliceProbe.srmDirectionDeg = myGlobalSliceProbe.srmDirectionDeg;
  state.sliceProbe.srmSpeedMs = myGlobalSliceProbe.srmSpeedMs;
  state.snapshot = mySnapshotPrefs;
  state.cache = myCachePrefs;
  state.paths = myPathPrefs;
  state.debug = myDebugPrefs;
  state.gui = myGuiPrefs;
  state.readout = myReadoutPrefs;
  state.preservedOptionsXml = myPreservedOptionsXml;
  state.cameraBookmarks = myCameraBookmarks;

  for (const auto& s : myData.sources()) {
    state.sources.push_back({s.name, s.url, s.historyMinutes});
  }

  for (const auto& pane : myPanes) {
    if (!pane.open) continue;
    PrefWindow pw;
    pw.name = pane.title;
    pane.camera.getCamera(pw.longitude, pw.latitude, pw.viewHeightKm, pw.rotateRad, pw.tiltRad);
    pw.colorKey = pane.showColorKey;
    pw.autoUpdate = pane.autoUpdate;
    pw.syncGroup = pane.syncGroup;
    pw.showEarth = pane.baseMap.visible;
    pw.flatProjection = pane.flatProjection;
    pw.show2DTable = pane.show2DTable;
    pw.tableSplitFrac = pane.tableSplitFrac;
    pw.showTableTracker = pane.showTableTracker;
    pw.tableTrackerOpacity = std::clamp(pane.tableTrackerOpacity, 0.1f, 1.0f);
    pw.tableTrackMode = static_cast<int>(pane.table2D.trackMode);
    pw.tablePinLat = pane.table2D.pinLat;
    pw.tablePinLon = pane.table2D.pinLon;
    pw.showTitleBar = pane.showTitleBar;
    pw.showLoopBar = pane.showLoopBar;
    pw.showReadout = pane.showReadout;
    pw.showStatusText = pane.showStatusText;
    pw.showCompass = pane.showCompass;
    pw.showLegend = pane.showLegend;
    pw.showLatLonGrid = pane.showLatLonGrid;
    pw.selectedOverlayIdx = pane.selectedOverlayIdx;
    pw.showVerticalSlice = pane.slice.showVerticalSlice;
    pw.showCappiView = pane.slice.showCappiView;
    pw.showPpiView = pane.slice.showPpiView;
    pw.showVolumeDebug = pane.slice.showVolumeDebug;
    pw.showSliceLine = pane.slice.showSliceLine;
    pw.showWorldVSlice = pane.slice.showWorldVSlice;
    pw.showWorldCappi = pane.slice.showWorldCappi;
    pw.vsliceDepthIntersect = pane.slice.vsliceDepthIntersect;
    pw.showVSliceLayerOverlay = pane.slice.showLayerOverlay;
    pw.worldVSliceOpacity = std::clamp(pane.slice.worldVSliceOpacity, 0.1f, 1.0f);
    pw.worldCappiOpacity = std::clamp(pane.slice.worldCappiOpacity, 0.1f, 1.0f);
    pw.slicePinProduct = pane.slice.pinProduct;
    pw.slicePinnedSource = pane.slice.pinnedSourceName;
    pw.slicePinnedProduct = pane.slice.pinnedProductName;

    if (!pane.baseMap.url.empty()) {
      PrefMapObject earthMap;
      earthMap.name = pane.baseMap.name.empty() ? "Earth" : pane.baseMap.name;
      earthMap.url = pane.baseMap.url;
      earthMap.visible = pane.baseMap.visible;
      pw.maps.push_back(std::move(earthMap));
    }

    // Store shapefiles back-to-front in pw.maps for legacy compatibility, and
    // record top-to-bottom stack indices in pw.overlayOrder.
    std::vector<int> shpSaveIdx(pane.overlays.size(), -1);
    int nextShpIdx = 0;
    for (size_t i = pane.overlays.size(); i-- > 0;) {
      if (pane.overlays[i].kind != MapLayerKind::Shapefile) continue;
      const auto& m = pane.overlays[i].shapefile;
      shpSaveIdx[i] = nextShpIdx++;
      PrefMapObject pm;
      pm.name = m.name;
      pm.url = m.url;
      pm.visible = m.visible;
      pm.only = m.only;
      pm.lineWidth = std::clamp(m.lineWidth, 1, 5);
      pm.r = static_cast<unsigned char>(std::clamp(m.r * 255.0f, 0.0f, 255.0f));
      pm.g = static_cast<unsigned char>(std::clamp(m.g * 255.0f, 0.0f, 255.0f));
      pm.b = static_cast<unsigned char>(std::clamp(m.b * 255.0f, 0.0f, 255.0f));
      pm.opacity = std::clamp(m.opacity, 0.1f, 1.0f);
      pm.labelField = m.labelField;
      pm.showLabels = m.showLabels;
      pw.maps.push_back(std::move(pm));
    }
    for (size_t i = 0; i < pane.overlays.size(); ++i) {
      switch (pane.overlays[i].kind) {
        case MapLayerKind::PolarLegend: pw.overlayOrder.push_back("polar_legend"); break;
        case MapLayerKind::GridLegend:  pw.overlayOrder.push_back("grid_legend"); break;
        case MapLayerKind::Products:    pw.overlayOrder.push_back("products"); break;
        case MapLayerKind::BaseMap:     pw.overlayOrder.push_back("base_map"); break;
        case MapLayerKind::Shapefile:
          pw.overlayOrder.push_back("shp:" + std::to_string(shpSaveIdx[i]));
          break;
      }
    }
    int savedIdx = -1;
    for (size_t pi = 0; pi < pane.products.size(); ++pi) {
      const auto& p = pane.products[pi];
      if (static_cast<int>(pi) == pane.selectedProductIdx) {
        savedIdx = static_cast<int>(pw.products.size());
      }
      PrefProductObject pp;
      pp.sourceName = p.sourceName;
      pp.productName = p.productName;
      pp.subtype = p.subtype;
      pp.visible = p.visible;
      pp.only = p.only;
      pp.legend = false;
      pp.opacity = p.opacity;
      pp.heightLayerIdx = p.heightLayerIdx;
      pp.heightLayerStride = p.heightLayerStride;
      pw.products.push_back(std::move(pp));
    }
    pw.selectedProductIdx = savedIdx;
    state.windows.push_back(std::move(pw));
  }

  return state;
}

bool wg_App::savePrefs()
{
  captureNonFullscreenWindowGeom();
  const PrefState state = buildPrefState();
  const bool ok = myPlatform.savePrefs(state);
  if (ok) {
    std::cout << "WG: Saved settings to " << state.configFilePath << "\n";
    myStatusMessage = "Settings saved to " + state.configFilePath;
    myStatusIsError = false;
  } else {
    std::cerr << "WG: Failed to save settings to " << state.configFilePath << "\n";
    myStatusMessage = "Failed to save settings to " + state.configFilePath;
    myStatusIsError = true;
  }
  myStatusMessageTimer = 3.5f;
  return ok;
}

void wg_App::applyGuiStyleIfDirty()
{
  if (!myGuiStyleDirty) return;
  myGuiStyleDirty = false;

  const int newTheme = clampGuiThemeIndex(myGuiPrefs.theme);
  myGuiPrefs.theme = newTheme;

  ImGuiStyle s;
  applyGuiTheme(newTheme, s);

  const float rounding = std::clamp(myGuiPrefs.frameRounding, 0.0f, 8.0f);
  s.FrameRounding = rounding;
  s.GrabRounding = rounding;
  s.TabRounding = rounding;
  s.PopupRounding = std::min(rounding, 4.0f);

  if (myGuiPrefs.compactLayout) {
    auto scaleCompact = [](ImVec2& v) {
      v.x = std::max(2.0f, std::floor(v.x * 0.78f));
      v.y = std::max(2.0f, std::floor(v.y * 0.78f));
    };
    scaleCompact(s.FramePadding);
    scaleCompact(s.ItemSpacing);
    scaleCompact(s.CellPadding);
    scaleCompact(s.WindowPadding);
  }

  const float scale = std::clamp(myGuiPrefs.displayScale, 0.75f, 2.0f);
  if (std::abs(scale - 1.0f) > 0.001f) {
    s.ScaleAllSizes(scale);
  }
  s.WindowBorderSize = std::max(1.0f, s.WindowBorderSize);
  s.ChildBorderSize = std::max(1.0f, s.ChildBorderSize);
  s.PopupBorderSize = std::max(1.0f, s.PopupBorderSize);
  s.ScrollbarSize = std::max(10.0f, s.ScrollbarSize);
  s.GrabMinSize = std::max(8.0f, s.GrabMinSize);
  s.WindowMenuButtonPosition = ImGuiDir_None;
  s.DockingNodeHasCloseButton = false;

  const int newFontSize = std::clamp(myGuiPrefs.fontSize, 10, 24);
  const float newScale = std::clamp(myGuiPrefs.displayScale, 0.75f, 2.0f);
  const int newFamily = myGuiFonts.empty()
                          ? 0
                          : std::clamp(myGuiPrefs.fontFamily, 0, static_cast<int>(myGuiFonts.size()) - 1);
  const bool newCompact = myGuiPrefs.compactLayout;

  s.FontSizeBase = static_cast<float>(newFontSize);
  s.FontScaleMain = newScale;
  ImGui::GetStyle() = s;

  if (!myGuiFonts.empty()) {
    if (myGuiFonts[newFamily].font) {
      ImGui::GetIO().FontDefault = myGuiFonts[newFamily].font;
    }
  }

  if (!myHasAppliedUiLayoutSig ||
      newFontSize != myAppliedFontSize ||
      std::abs(newScale - myAppliedDisplayScale) > 0.001f ||
      newFamily != myAppliedFontFamily ||
      newTheme != myAppliedTheme ||
      newCompact != myAppliedCompactLayout) {
    myAppliedFontSize = newFontSize;
    myAppliedDisplayScale = newScale;
    myAppliedFontFamily = newFamily;
    myAppliedTheme = newTheme;
    myAppliedCompactLayout = newCompact;
    myHasAppliedUiLayoutSig = true;
    ++myUiLayoutGen;
    myUiLayoutDirty = true;
  }
}

void wg_App::recomputeUiLayoutMetrics()
{
  const ImGuiStyle& st = ImGui::GetStyle();
  const float fontSize = ImGui::GetFontSize();
  const float frameH = ImGui::GetFrameHeight();
  const float frameHWithSp = ImGui::GetFrameHeightWithSpacing();
  const float lineH = ImGui::GetTextLineHeight();
  const float textScale = std::max(std::clamp(myGuiPrefs.displayScale, 0.75f, 2.0f), fontSize / 14.0f);

  auto textW = [](const char* s) -> float {
    return ImGui::CalcTextSize(s).x;
  };
  auto btnW = [&](const char* s) -> float {
    return textW(s) + st.FramePadding.x * 2.0f;
  };
  auto chkW = [&](const char* s) -> float {
    return frameH + st.ItemInnerSpacing.x + textW(s);
  };

  UiLayoutMetrics m;
  m.generation = myUiLayoutGen;
  m.fontSize = fontSize;
  m.textScale = textScale;
  m.frameH = frameH;
  m.frameHWithSp = frameHWithSp;
  m.lineH = lineH;

  // Control Panel left tab rail
  const float maxTabBtnW = std::max({
    btnW("Products"), btnW("Features"), btnW("Sources"), btnW("Camera")
  });
  m.tabRailW = std::ceil(std::max(88.0f * textScale, maxTabBtnW + st.WindowPadding.x * 2.0f + 12.0f));
  m.tabBtnH = std::ceil(std::max(frameH + 4.0f * textScale, 24.0f * textScale));

  m.statusBarPadX = std::max(6.0f, std::round(st.FramePadding.x));
  m.statusBarPadY = std::max(3.0f, std::round(st.FramePadding.y));
  m.statusBarH = std::ceil(lineH + m.statusBarPadY * 2.0f + 2.0f);

  // Products tab
  const float maxProdActW = std::max({
    chkW("Hide"), chkW("Only"), btnW("Delete"), btnW("Op 1.00") + 12.0f
  });
  m.prodActionsW = std::ceil(std::max(100.0f * textScale, maxProdActW + 12.0f));
  m.prodListW = std::ceil(std::max(
    150.0f * textScale,
    textW("Source") + textW("Product") + st.CellPadding.x * 4.0f +
    st.WindowPadding.x * 2.0f + st.ScrollbarSize + 18.0f));
  m.navBtnH = std::ceil(std::max(frameH + 6.0f * textScale, 28.0f * textScale));
  m.vsliceInputW = std::ceil(std::max(54.0f * textScale, textW("360.00") + st.FramePadding.x * 2.0f + 8.0f));

  // World tab
  m.camInputW = std::ceil(std::max(
    160.0f * textScale,
    textW("-180.0000") + frameH * 2.0f + st.FramePadding.x * 2.0f + st.ItemInnerSpacing.x * 2.0f + 16.0f));

  // Features (Views, Overlays, Maps) lists
  const float onColW = frameH + st.CellPadding.x * 2.0f + 4.0f;
  const float maxOverlayTxtW = std::max({
    textW("Vertical Slice"),
    textW("Volume Debug"),
    textW("Polar Legend"),
    textW("Grid Legend"),
    textW("Status Text"),
    textW("Base Map")
  });
  m.overlayListW = std::ceil(std::max(
    240.0f * textScale,
    onColW + maxOverlayTxtW + st.CellPadding.x * 4.0f +
    st.WindowPadding.x * 2.0f + st.ScrollbarSize + 18.0f));

  // Sources tab
  const float maxSrcActW = std::max({
    btnW("Reconnect"), btnW("Disconnect"), btnW("Add..."), btnW("Remove"), btnW("Remove All")
  });
  m.srcActionsW = std::ceil(std::max(105.0f * textScale, maxSrcActW + 12.0f));
  m.srcHistBtnW = std::ceil(std::max({ btnW("ALL"), btnW("360 mins"), 76.0f * textScale }) + 10.0f);
  m.srcTopBarH = std::ceil(std::max(frameH, m.statusBarH));
  m.srcSplitterW = std::ceil(std::max(6.0f, 6.0f * textScale));
  m.srcMinTableW = std::ceil(std::max(
    90.0f * textScale,
    textW("Category") + st.CellPadding.x * 2.0f + st.ScrollbarSize + 16.0f));
  m.srcCatColW = std::ceil(std::max(
    90.0f * textScale,
    std::max(textW("Category"), textW("01.45")) + st.CellPadding.x * 2.0f + 22.0f));

  // Control Panel vertical & horizontal requirements
  const float tabRailH = 4.0f * m.tabBtnH + 3.0f * st.ItemSpacing.y + st.WindowPadding.y * 2.0f + 4.0f;
  const float actionsH = 5.0f * frameH + 4.0f * st.ItemSpacing.y + 4.0f;
  const float matrixH = 4.0f * (m.navBtnH + st.CellPadding.y * 2.0f) + 4.0f;
  const float prodContentH = m.statusBarH + st.ItemSpacing.y + std::max(actionsH, matrixH);
  const float chromeH = frameH + st.WindowPadding.y * 2.0f + 12.0f;

  m.controlPanelMinH = std::ceil(std::max(210.0f, std::max(tabRailH, prodContentH) + chromeH));
  m.controlPanelRecH = std::ceil(std::max(245.0f, m.controlPanelMinH + 10.0f));
  const float navIconExtraW = ((textScale >= 1.95f) ? 32.0f : 16.0f) + std::max(3.0f, st.ItemInnerSpacing.x);
  m.controlPanelMinW = std::ceil(
    m.tabRailW + m.prodActionsW + m.prodListW +
    4.0f * (textW("00:00:00") + navIconExtraW + st.FramePadding.x * 2.0f + st.CellPadding.x * 2.0f) +
    st.WindowPadding.x * 2.0f + st.ItemSpacing.x * 4.0f);

  myUiMetrics = m;
}

void wg_App::relayoutForFontChange(ImGuiID dockspaceId, const ImVec2& dockSize)
{
  (void)dockspaceId;
  (void)dockSize;
  if (myUiMetrics.generation != myUiLayoutGen ||
      std::abs(myUiMetrics.fontSize - ImGui::GetFontSize()) > 0.1f) {
    recomputeUiLayoutMetrics();
  }

  const float ratio = (myLastControlRecH > 1.0f) ? (myUiMetrics.controlPanelRecH / myLastControlRecH) : 1.0f;

  if (ImGuiWindow* cpWin = ImGui::FindWindowByName("Control Panel")) {
    if (cpWin->DockNode && cpWin->DockNode->ParentNode &&
        cpWin->DockNode->ParentNode->SplitAxis == ImGuiAxis_Y) {
      ImGuiDockNode* cpNode = cpWin->DockNode;
      ImGuiDockNode* parent = cpNode->ParentNode;
      ImGuiDockNode* other = (parent->ChildNodes[0] == cpNode) ? parent->ChildNodes[1] : parent->ChildNodes[0];
      if (other) {
        const float availY = std::max(1.0f, parent->Size.y - ImGui::GetStyle().DockingSeparatorSize);
        const float baseH = (cpNode->Size.y > 1.0f) ? cpNode->Size.y : static_cast<float>(myControlHeightPx);
        const float scaledH = baseH * ratio;
        const float maxAllowedH = std::max(160.0f, availY * 0.58f);
        const float targetH = std::clamp(std::max(scaledH, myUiMetrics.controlPanelMinH), 160.0f, maxAllowedH);
        cpNode->SizeRef.y = targetH;
        other->SizeRef.y = std::max(1.0f, availY - targetH);
        myControlHeightPx = std::clamp(static_cast<int>(std::round(targetH)), 160, 900);
      }
    } else if (!cpWin->DockIsActive) {
      const ImGuiViewport* vp = ImGui::GetMainViewport();
      const float maxW = std::max(320.0f, vp->WorkSize.x * 0.95f);
      const float maxH = std::max(200.0f, vp->WorkSize.y * 0.70f);
      const float curW = (cpWin->Size.x > 1.0f) ? cpWin->Size.x : myUiMetrics.controlPanelMinW;
      const float curH = (cpWin->Size.y > 1.0f) ? cpWin->Size.y : myUiMetrics.controlPanelRecH;
      const float newW = std::clamp(std::max(curW * ratio, myUiMetrics.controlPanelMinW), 320.0f, maxW);
      const float newH = std::clamp(std::max(curH * ratio, myUiMetrics.controlPanelRecH), 200.0f, maxH);
      ImGui::SetWindowSize(cpWin, ImVec2(newW, newH), ImGuiCond_Always);
      myControlHeightPx = std::clamp(static_cast<int>(std::round(newH)), 160, 900);
    } else {
      const float scaledH = std::max(static_cast<float>(myControlHeightPx) * ratio, myUiMetrics.controlPanelRecH);
      myControlHeightPx = std::clamp(static_cast<int>(std::round(scaledH)), 160, 900);
    }
  } else {
    const float scaledH = std::max(static_cast<float>(myControlHeightPx) * ratio, myUiMetrics.controlPanelRecH);
    myControlHeightPx = std::clamp(static_cast<int>(std::round(scaledH)), 160, 900);
  }

  if (myPanes.size() > 1) {
    myThumbWidthPx = std::clamp(
      std::max(myThumbWidthPx, static_cast<int>(std::ceil(myUiMetrics.tabRailW * 1.15f))),
      140, 600);
  }

  myLastControlRecH = myUiMetrics.controlPanelRecH;
  mySuppressControlHeightCaptureFrames = 2;
}

void wg_App::clearProductCacheSafe()
{
  myData.clearAllCache();
  myVolumeCache.clearAll(myBackend);
  myRenderer.retireAllProducts();
  for (auto& pane : myPanes) {
    pane.slice.volume.reset();
    pane.slice.lastSampledVolumeKey.clear();
  }
  myStatusMessage = "Cleared and reloaded product cache";
  myStatusIsError = false;
  myStatusMessageTimer = 3.0f;
}

void wg_App::clearColorMapsSafe()
{
  myData.clearAllCache();
  myVolumeCache.clearAll(myBackend);
  myRenderer.retireAllProducts();
  for (auto& pane : myPanes) {
    pane.slice.volume.reset();
    pane.slice.lastSampledVolumeKey.clear();
  }
  myStatusMessage = "Cleared and reloaded color maps";
  myStatusIsError = false;
  myStatusMessageTimer = 3.0f;
}

bool wg_App::layoutShowsControls(LayoutMode mode)
{
  return mode == LayoutMode::RightC || mode == LayoutMode::TileC;
}

std::string wg_App::paneWindowId(const DisplayPane& pane)
{
  return "###wg_pane_" + std::to_string(pane.id);
}

std::string wg_App::paneWindowTitle(const DisplayPane& pane)
{
  std::string title = pane.title;
  if (pane.syncGroup >= 0 && pane.syncGroup < kNumSyncGroups) {
    title += " (group '";
    title += static_cast<char>('A' + pane.syncGroup);
    title += "')";
  }
  title += "###wg_pane_" + std::to_string(pane.id);
  return title;
}

void wg_App::normalizeOverlayStack(DisplayPane& pane)
{
  std::vector<WorldOverlayLayer> clean;
  clean.reserve(pane.overlays.size() + 4);
  bool hasPolar = false;
  bool hasGrid = false;
  bool hasProducts = false;

  for (auto& ov : pane.overlays) {
    switch (ov.kind) {
      case MapLayerKind::PolarLegend:
        if (!hasPolar) {
          clean.push_back({ MapLayerKind::PolarLegend, {} });
          hasPolar = true;
        }
        break;
      case MapLayerKind::GridLegend:
        if (!hasGrid) {
          clean.push_back({ MapLayerKind::GridLegend, {} });
          hasGrid = true;
        }
        break;
      case MapLayerKind::Products:
        if (!hasProducts) {
          clean.push_back({ MapLayerKind::Products, {} });
          hasProducts = true;
        }
        break;
      case MapLayerKind::Shapefile:
        clean.push_back(std::move(ov));
        break;
      case MapLayerKind::BaseMap:
        // Base Map is always locked at the bottom
        break;
    }
  }

  if (!hasPolar) {
    clean.insert(clean.begin(), WorldOverlayLayer{ MapLayerKind::PolarLegend, {} });
  }
  if (!hasGrid) {
    auto polarIt = std::find_if(clean.begin(), clean.end(),
                                [](const WorldOverlayLayer& l) { return l.kind == MapLayerKind::PolarLegend; });
    auto insIt = (polarIt != clean.end()) ? std::next(polarIt) : clean.begin();
    clean.insert(insIt, WorldOverlayLayer{ MapLayerKind::GridLegend, {} });
  }
  if (!hasProducts) {
    clean.push_back(WorldOverlayLayer{ MapLayerKind::Products, {} });
  }
  clean.push_back(WorldOverlayLayer{ MapLayerKind::BaseMap, {} });

  pane.overlays = std::move(clean);
  pane.selectedOverlayIdx = std::clamp(pane.selectedOverlayIdx, 0,
                                       static_cast<int>(pane.overlays.size()) - 1);
}

int wg_App::insertNewShapefileOverlay(DisplayPane& pane, ShapefileOverlay ov)
{
  normalizeOverlayStack(pane);
  size_t ins = 0;
  while (ins + 1 < pane.overlays.size() &&
         (pane.overlays[ins].kind == MapLayerKind::PolarLegend ||
          pane.overlays[ins].kind == MapLayerKind::GridLegend)) {
    ++ins;
  }
  pane.overlays.insert(pane.overlays.begin() + static_cast<ptrdiff_t>(ins),
                       WorldOverlayLayer{ MapLayerKind::Shapefile, std::move(ov) });
  pane.selectedOverlayIdx = static_cast<int>(ins);
  return pane.selectedOverlayIdx;
}

bool wg_App::moveOverlayRow(DisplayPane& pane, int fromIdx, int toIdx)
{
  normalizeOverlayStack(pane);
  const int movableCount = static_cast<int>(pane.overlays.size()) - 1; // excludes locked Base Map
  if (fromIdx < 0 || fromIdx >= movableCount ||
      toIdx < 0 || toIdx >= movableCount ||
      fromIdx == toIdx) {
    return false;
  }
  if (fromIdx < toIdx) {
    std::rotate(pane.overlays.begin() + fromIdx,
                pane.overlays.begin() + fromIdx + 1,
                pane.overlays.begin() + toIdx + 1);
  } else {
    std::rotate(pane.overlays.begin() + toIdx,
                pane.overlays.begin() + fromIdx,
                pane.overlays.begin() + fromIdx + 1);
  }
  pane.selectedOverlayIdx = toIdx;
  return true;
}

void wg_App::addNewPane(bool copyFromPrimary)
{
  DisplayPane pane;
  pane.id = myNextPaneNum++;
  pane.title = "#" + std::to_string(pane.id);
  pane.syncGroup = -1;
  pane.showTitleBar = myDisplayPrefs.showTitleViews;
  pane.loopIntervalSec = static_cast<double>(myLoopPrefs.millisecPerFrame) / 1000.0;

  if (copyFromPrimary && !myPanes.empty()) {
    const DisplayPane* src = &myPanes[0];
    pane.camera = src->camera;
    pane.baseMap = src->baseMap;
    pane.overlays = src->overlays;
    normalizeOverlayStack(pane);
    pane.selectedOverlayIdx = std::clamp(src->selectedOverlayIdx, 0,
                                         static_cast<int>(pane.overlays.size()) - 1);
    pane.selectedProductIdx = -1;
    pane.showColorKey = src->showColorKey;
    pane.show2DTable = src->show2DTable;
    pane.tableSplitFrac = src->tableSplitFrac;
    pane.showTableTracker = src->showTableTracker;
    pane.tableTrackerOpacity = src->tableTrackerOpacity;
    pane.table2D.trackMode = src->table2D.trackMode;
    pane.table2D.hasPinLocation = src->table2D.hasPinLocation;
    pane.table2D.pinLat = src->table2D.pinLat;
    pane.table2D.pinLon = src->table2D.pinLon;
    pane.showTitleBar = src->showTitleBar;
    pane.showLoopBar = src->showLoopBar;
    pane.showReadout = src->showReadout;
    pane.showStatusText = src->showStatusText;
    pane.showCompass = src->showCompass;
    pane.showLegend = src->showLegend;
    pane.showLatLonGrid = src->showLatLonGrid;
    pane.flatProjection = src->flatProjection;
    pane.camera.setFlatProjection(pane.flatProjection);
    pane.autoUpdate = src->autoUpdate;
    pane.slice.showVerticalSlice = src->slice.showVerticalSlice;
    pane.slice.showCappiView = src->slice.showCappiView;
    pane.slice.showPpiView = src->slice.showPpiView;
    pane.slice.showVolumeDebug = src->slice.showVolumeDebug;
    pane.slice.showSliceLine = src->slice.showSliceLine;
    pane.slice.showWorldVSlice = src->slice.showWorldVSlice;
    pane.slice.showWorldCappi = src->slice.showWorldCappi;
    pane.slice.vsliceDepthIntersect = src->slice.vsliceDepthIntersect;
    pane.slice.showLayerOverlay = src->slice.showLayerOverlay;
    pane.slice.worldVSliceOpacity = src->slice.worldVSliceOpacity;
    pane.slice.worldCappiOpacity = src->slice.worldCappiOpacity;
  } else {
    const double homeLat = std::clamp(myDisplayPrefs.defaultHomeLat, -89.0, 89.0);
    const double homeLon = std::clamp(myDisplayPrefs.defaultHomeLon, -180.0, 180.0);
    const double homeKm  = std::clamp(myDisplayPrefs.defaultHomeHeightKm, 10.0, 25000.0);
    pane.camera.goToLocation(homeLon, homeLat, homeKm, 0.0, 0.0);
    pane.flatProjection = myDisplayPrefs.defaultFlatProjection;
    pane.camera.setFlatProjection(pane.flatProjection);
    pane.showColorKey = myDisplayPrefs.defaultShowColorKey;
    pane.showReadout = myDisplayPrefs.defaultShowReadout;
    pane.autoUpdate = myDisplayPrefs.defaultAutoUpdate;
    pane.baseMap.name = "Earth";
    pane.baseMap.url = myBackend.defaultEarthMapId();
    pane.baseMap.visible = myDisplayPrefs.defaultShowEarth;
    for (const auto& mc : myMapCatalog) {
      if (mc.type == "earth" && mc.resolvedPath == pane.baseMap.url) {
        pane.baseMap.name = mc.name;
        break;
      }
    }
    normalizeOverlayStack(pane);
    pane.selectedOverlayIdx = 0;
  }

  myPanes.push_back(std::move(pane));
  if (myPanes.size() > 1 && (myLayoutMode == LayoutMode::RightC || myLayoutMode == LayoutMode::Right)) {
    std::swap(myPanes[0], myPanes.back());
    myActivePaneIdx = 0;
  } else {
    myActivePaneIdx = static_cast<int>(myPanes.size()) - 1;
  }
  myFocusPaneId = myPanes[myActivePaneIdx].id;
  myLastFocusedPaneId = myPanes[myActivePaneIdx].id;
  myNeedLayout = true;
}

void wg_App::setLayoutMode(LayoutMode mode)
{
  myLayoutMode = mode;
  myShowControlPanel = layoutShowsControls(mode);
  myNeedLayout = true;
}

void wg_App::setControlPanelVisible(bool visible)
{
  if (myLayoutMode == LayoutMode::RightC || myLayoutMode == LayoutMode::Right) {
    myLayoutMode = visible ? LayoutMode::RightC : LayoutMode::Right;
  } else {
    myLayoutMode = visible ? LayoutMode::TileC : LayoutMode::Tile;
  }
  myShowControlPanel = visible;
  myNeedLayout = true;
}

void wg_App::setMainWindow(size_t paneIdx)
{
  if (paneIdx >= myPanes.size()) return;
  if (paneIdx != 0) {
    std::swap(myPanes[0], myPanes[paneIdx]);
    myNeedLayout = true;
  }
  myActivePaneIdx = 0;
  myFocusPaneId = myPanes[0].id;
  myLastFocusedPaneId = myPanes[0].id;
}

void wg_App::closePane(size_t paneIdx)
{
  if (myPanes.size() <= 1 || paneIdx >= myPanes.size()) return;
  int prevActiveId = (myActivePaneIdx >= 0 && myActivePaneIdx < static_cast<int>(myPanes.size()))
    ? myPanes[myActivePaneIdx].id : -1;

  myRetiredFBOs.push_back(myPanes[paneIdx].fbo);
  myPanes[paneIdx].fbo = PaneFBO{};
  retirePaneSliceResources(myPanes[paneIdx]);
  myPanes.erase(myPanes.begin() + static_cast<std::ptrdiff_t>(paneIdx));

  int newActiveIdx = 0;
  for (size_t i = 0; i < myPanes.size(); ++i) {
    if (myPanes[i].id == prevActiveId) {
      newActiveIdx = static_cast<int>(i);
      break;
    }
  }
  myActivePaneIdx = std::clamp(newActiveIdx, 0, static_cast<int>(myPanes.size()) - 1);
  myFocusPaneId = myPanes[myActivePaneIdx].id;
  myLastFocusedPaneId = myPanes[myActivePaneIdx].id;
  myNeedLayout = true;
}

void wg_App::rebuildDockLayout(ImGuiID dockspaceId, const ImVec2& dockSize)
{
  recomputeUiLayoutMetrics();

  ImGui::DockBuilderRemoveNode(dockspaceId);
  ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockspaceId, dockSize);

  if (myPanes.empty()) {
    if (myShowControlPanel) {
      ImGui::DockBuilderDockWindow("Control Panel", dockspaceId);
    }
    ImGui::DockBuilderFinish(dockspaceId);
    myLastControlRecH = myUiMetrics.controlPanelRecH;
    myUiLayoutDirty = false;
    mySuppressControlHeightCaptureFrames = 2;
    return;
  }

  const float desiredControlH = std::max(static_cast<float>(myControlHeightPx), myUiMetrics.controlPanelRecH);
  const float controlFrac = std::clamp(
    desiredControlH / std::max(dockSize.y, 1.0f),
    0.18f, 0.55f);

  if (myLayoutMode == LayoutMode::RightC || myLayoutMode == LayoutMode::Right) {
    const bool showControls = (myLayoutMode == LayoutMode::RightC);
    if (myPanes.size() == 1) {
      if (showControls) {
        ImGuiID dockBottom = 0, dockTop = 0;
        ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Down, controlFrac, &dockBottom, &dockTop);
        ImGui::DockBuilderDockWindow("Control Panel", dockBottom);
        ImGui::DockBuilderDockWindow(paneWindowId(myPanes[0]).c_str(), dockTop);
      } else {
        ImGui::DockBuilderDockWindow(paneWindowId(myPanes[0]).c_str(), dockspaceId);
      }
    } else {
      const float minThumbW = std::max(140.0f, myUiMetrics.tabRailW * 1.15f);
      const float desiredThumbW = std::max(static_cast<float>(myThumbWidthPx), minThumbW);
      const float thumbFrac = std::clamp(
        desiredThumbW / std::max(dockSize.x, 1.0f),
        0.14f, 0.42f);
      ImGuiID dockLeft = 0, dockRight = 0;
      ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Left, thumbFrac, &dockLeft, &dockRight);

      if (showControls) {
        ImGuiID dockBottom = 0, dockMain = 0;
        ImGui::DockBuilderSplitNode(dockRight, ImGuiDir_Down, controlFrac, &dockBottom, &dockMain);
        ImGui::DockBuilderDockWindow("Control Panel", dockBottom);
        ImGui::DockBuilderDockWindow(paneWindowId(myPanes[0]).c_str(), dockMain);
      } else {
        ImGui::DockBuilderDockWindow(paneWindowId(myPanes[0]).c_str(), dockRight);
      }

      std::vector<float> thumbWeights(myPanes.size() - 1, 1.0f);
      std::vector<ImGuiID> thumbNodes = splitDockChain(dockLeft, ImGuiDir_Up, thumbWeights);
      for (size_t k = 0; k < thumbNodes.size(); ++k) {
        ImGui::DockBuilderDockWindow(paneWindowId(myPanes[k + 1]).c_str(), thumbNodes[k]);
      }
    }
  } else {
    const bool showControls = (myLayoutMode == LayoutMode::TileC);
    ImGuiID tileArea = dockspaceId;
    if (showControls) {
      ImGuiID dockBottom = 0;
      ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Down, controlFrac, &dockBottom, &tileArea);
      ImGui::DockBuilderDockWindow("Control Panel", dockBottom);
    }

    const int n = static_cast<int>(myPanes.size());
    int rows = 1, cols = 1;
    while (rows * cols < n) {
      if (cols <= rows) cols++;
      else rows++;
    }
    int add = cols * rows - n;

    struct TileSlot { size_t paneIdx; int row; float span; };
    std::vector<std::vector<TileSlot>> colSlots(cols);
    std::vector<bool> used(rows * cols, false);
    int row = 0, col = 0;
    for (int i = 0; i < n; ++i) {
      used[row * cols + col] = true;
      float span = 1.0f;
      if (add > 0) {
        used[(row + 1) * cols + col] = true;
        span = 2.0f;
        add--;
      }
      colSlots[col].push_back({ static_cast<size_t>(i), row, span });
      while (row < rows && col < cols && used[row * cols + col]) {
        col++;
        if (col == cols) {
          col = 0;
          row++;
        }
      }
    }

    std::vector<ImGuiID> colNodes = splitDockChain(tileArea, ImGuiDir_Left, std::vector<float>(cols, 1.0f));
    for (int c = 0; c < cols; ++c) {
      if (colSlots[c].empty()) continue;
      std::vector<float> rowWeights;
      rowWeights.reserve(colSlots[c].size());
      for (const auto& s : colSlots[c]) rowWeights.push_back(s.span);
      std::vector<ImGuiID> rowNodes = splitDockChain(colNodes[c], ImGuiDir_Up, rowWeights);
      for (size_t r = 0; r < colSlots[c].size() && r < rowNodes.size(); ++r) {
        ImGui::DockBuilderDockWindow(paneWindowId(myPanes[colSlots[c][r].paneIdx]).c_str(), rowNodes[r]);
      }
    }
  }

  ImGui::DockBuilderFinish(dockspaceId);
  myLastControlRecH = myUiMetrics.controlPanelRecH;
  myUiLayoutDirty = false;
  mySuppressControlHeightCaptureFrames = 2;
}

DisplayPane* wg_App::activePane()
{
  if (myPanes.empty()) return nullptr;
  if (myActivePaneIdx < 0 || myActivePaneIdx >= static_cast<int>(myPanes.size())) {
    myActivePaneIdx = 0;
  }
  return &myPanes[myActivePaneIdx];
}

const DisplayPane* wg_App::activePane() const
{
  if (myPanes.empty()) return nullptr;
  int idx = std::clamp(myActivePaneIdx, 0, static_cast<int>(myPanes.size()) - 1);
  return &myPanes[idx];
}

namespace
{

void replaceAllTokens(std::string& s, const std::string& from, const std::string& to)
{
  if (from.empty()) return;
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
}

std::string sanitizeToken(std::string v)
{
  for (char& ch : v) {
    if (ch == ' ' || ch == '/' || ch == '\\' || ch == ':') ch = '_';
  }
  return v;
}

std::string collapseDoubleSpaces(const std::string& in)
{
  std::string out;
  out.reserve(in.size());
  bool lastSpace = false;
  bool atLineStart = true;
  for (char ch : in) {
    if (ch == '\n') {
      while (!out.empty() && out.back() == ' ') out.pop_back();
      out.push_back('\n');
      lastSpace = false;
      atLineStart = true;
      continue;
    }
    if (ch == ' ') {
      if (!atLineStart && !lastSpace) out.push_back(' ');
      lastSpace = true;
    } else {
      out.push_back(ch);
      lastSpace = false;
      atLineStart = false;
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

} // namespace

std::string wg_App::formatStatusPattern(const std::string& pattern, const DisplayPane& pane,
                                        const ProductLayer* layer, const LoadedProduct* loaded) const
{
  std::string out = pattern;
  const RgTime paneSimTime = effectivePaneSimTime(pane);

  std::string srcStr;
  std::string tStr;
  std::string pStr;
  std::string eStr;
  std::string vcpStr;
  std::string utStr;
  std::string fuStr;
  std::string dtStr;

  if (layer && layer->hasRecord) {
    srcStr = layer->sourceName;
    tStr = wg_DataManager::formatTimeFile(layer->currentTime);
    pStr = layer->productName;
    if (loaded && loaded->data.kind == RgProductData::Kind::LatLonHeightGrid && loaded->data.heightGrid) {
      eStr = loaded->data.heightGrid->formatLayerLabel(layer->heightLayerIdx, myReadoutPrefs.englishUnits);
    } else {
      eStr = layer->subtype;
    }
    if (loaded) vcpStr = loaded->vcp;
    utStr = "[" + wg_DataManager::formatTimeFull(layer->currentTime) + "]";
    if (layer->currentTime.getSecondsSinceEpoch() > 0) {
      std::time_t sec = layer->currentTime.getSecondsSinceEpoch();
      std::tm utc{};
      gmtime_r(&sec, &utc);
      char fbuf[64];
      std::snprintf(fbuf, sizeof(fbuf), "%04d-%02d-%02d-%02d:%02d:%02d UTC",
                    utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                    utc.tm_hour, utc.tm_min, utc.tm_sec);
      fuStr = fbuf;
    }
    if (paneSimTime.getSecondsSinceEpoch() > 0 &&
        layer->currentTime.getSecondsSinceEpoch() > 0) {
      const long long offset = std::llround((paneSimTime - layer->currentTime).seconds());
      if (offset > 0) {
        dtStr = "[" + std::to_string(offset) + " s behind]";
      } else if (offset < 0) {
        dtStr = "[" + std::to_string(-offset) + " s in FUTURE]";
      }
    }
  }

  replaceAllTokens(out, "%vcp", vcpStr);
  replaceAllTokens(out, "%nt", "[" + wg_DataManager::formatTimeFull(paneSimTime) + "]");
  replaceAllTokens(out, "%ut", utStr);
  replaceAllTokens(out, "%fu", fuStr);
  replaceAllTokens(out, "%dt", dtStr);
  replaceAllTokens(out, "%s", srcStr);
  replaceAllTokens(out, "%t", tStr);
  replaceAllTokens(out, "%p", pStr);
  replaceAllTokens(out, "%e", eStr);
  replaceAllTokens(out, "\\n", "\n");

  return collapseDoubleSpaces(out);
}

std::string wg_App::calcDefaultSnapshotPath(const DisplayPane& pane) const
{
  std::string prodStr = "Unknown";
  std::string subStr = "None";
  std::string timeStr;
  if (pane.selectedProductIdx >= 0 && pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
    const auto& pl = pane.products[pane.selectedProductIdx];
    prodStr = pl.sourceName + "_" + pl.productName;
    if (!pl.subtype.empty()) subStr = pl.subtype;
    if (pl.hasRecord) {
      timeStr = wg_DataManager::formatTimeFile(pl.currentTime);
      if (const LoadedProduct* lp = myData.getCachedProduct(pl.sourceName, pl.currentRecord)) {
        if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
          subStr = lp->data.heightGrid->formatLayerLabel(pl.heightLayerIdx, myReadoutPrefs.englishUnits);
        }
      }
    }
  }
  if (timeStr.empty()) {
    timeStr = wg_DataManager::formatTimeFile(effectivePaneSimTime(pane));
  }
  prodStr = sanitizeToken(prodStr);
  subStr = sanitizeToken(subStr);
  std::string winStr = sanitizeToken(pane.title.empty() ? "win" : pane.title);

  return myPlatform.resolveNextSnapshotPath(
    mySnapshotPrefs.directory, mySnapshotPrefs.filenamePattern,
    winStr, timeStr, prodStr, subStr);
}

std::string wg_App::calcDefaultToolExportPath(const DisplayPane& pane, const char* prefix, const char* ext) const
{
  const std::string pfx = (prefix && *prefix) ? prefix : "export";
  std::string prodStr;
  if (!pane.slice.boundSourceName.empty() && !pane.slice.boundProductName.empty()) {
    prodStr = pane.slice.boundSourceName + "_" + pane.slice.boundProductName;
  } else if (pane.selectedProductIdx >= 0 &&
             pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
    const auto& pl = pane.products[pane.selectedProductIdx];
    prodStr = pl.sourceName + "_" + pl.productName;
  } else {
    prodStr = pfx;
  }

  std::string timeStr;
  if (pane.slice.boundRecord.time.getSecondsSinceEpoch() > 0) {
    timeStr = wg_DataManager::formatTimeFile(pane.slice.boundRecord.time);
  } else {
    timeStr = wg_DataManager::formatTimeFile(effectivePaneSimTime(pane));
  }

  prodStr = sanitizeToken(prodStr);
  const std::string winStr = sanitizeToken(pane.title.empty() ? "win" : pane.title);
  const std::string extStr = (ext && *ext) ? ext : "png";
  return myPlatform.resolveNextSnapshotPath(
    mySnapshotPrefs.directory, pfx + "-%p-%t-%c." + extStr,
    winStr, timeStr, prodStr, pfx);
}

std::string wg_App::calcDefaultVSliceExportPath(const DisplayPane& pane, const char* ext) const
{
  return calcDefaultToolExportPath(pane, "vslice", ext);
}

VSliceHighlight wg_App::computePaneVSliceHighlight(const DisplayPane& pane,
                                                   std::string* outLabel) const
{
  VSliceHighlight highlight;
  if (outLabel) outLabel->clear();
  const ProductLayer* target = resolvePaneSliceTarget(pane);
  if (!target || !target->hasRecord) return highlight;
  const LoadedProduct* lp = myData.getCachedProduct(target->sourceName, target->currentRecord);
  if (!lp) return highlight;

  if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
    const size_t k = lp->data.heightGrid->clampLayer(target->heightLayerIdx);
    highlight.kind = VSliceHighlight::Kind::ConstantHeight;
    highlight.heightKm = static_cast<double>(lp->data.heightGrid->heightsKm[k]);
    if (outLabel) {
      *outLabel = lp->data.heightGrid->formatLayerLabel(k, myVSlicePyOpts.englishUnits);
    }
  } else if (lp->data.kind == RgProductData::Kind::Radial && lp->data.radial) {
    const RgRadialData& rs = *lp->data.radial;
    highlight.kind = VSliceHighlight::Kind::RadialTilt;
    highlight.radarLoc = rs.radarLocation;
    highlight.elevationDeg = rs.elevationDeg;
    highlight.minRangeKm = rs.distToFirstGateM * 0.001;
    highlight.maxRangeKm = highlight.minRangeKm + static_cast<double>(rs.numGates) * rs.gateWidthKm;
    if (outLabel) {
      const double el = rs.elevationDeg;
      char lbl[32];
      if (std::abs(el * 10.0 - std::round(el * 10.0)) < 0.05) {
        std::snprintf(lbl, sizeof(lbl), "%.1f deg", el);
      } else {
        std::snprintf(lbl, sizeof(lbl), "%.2f deg", el);
      }
      *outLabel = lbl;
    }
  }
  return highlight;
}

void wg_App::openVSlicePngExportModal(const DisplayPane& pane)
{
  myToolPngTarget = ToolPngTarget::VSlice;
  myVSlicePngPaneId = pane.id;
  const std::string defPath = calcDefaultVSliceExportPath(pane, "png");
  std::snprintf(myVSlicePngPathBuf, sizeof(myVSlicePngPathBuf), "%s", defPath.c_str());
  myVSlicePngError.clear();
  myShowVSlicePngModal = true;
}

void wg_App::openIsoPngExportModal(const DisplayPane& pane)
{
  myToolPngTarget = ToolPngTarget::Isosurface;
  myVSlicePngPaneId = pane.id;
  const std::string defPath = calcDefaultToolExportPath(pane, "isosurface", "png");
  std::snprintf(myVSlicePngPathBuf, sizeof(myVSlicePngPathBuf), "%s", defPath.c_str());
  myVSlicePngError.clear();
  myShowVSlicePngModal = true;
}

void wg_App::openIsoPythonExportModal(const DisplayPane& pane)
{
  myIsoPyPaneId = pane.id;
  const std::string defPath = calcDefaultToolExportPath(pane, "isosurface", "py");
  std::snprintf(myIsoPyPathBuf, sizeof(myIsoPyPathBuf), "%s", defPath.c_str());
  myIsoPyOpts.theme = pane.iso.chartLightTheme ? 0 : 1;
  myIsoPyOpts.englishUnits = myReadoutPrefs.englishUnits;
  myIsoPyOpts.includeFloorMap = pane.iso.chartShowFloorMap;
  myIsoPyOpts.includeGrid = pane.iso.chartShowGrid;
  myIsoPyError.clear();
  myShowIsoPyModal = true;
}

bool wg_App::executeIsoPythonExport(const DisplayPane& pane, const std::string& path,
                                    std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }
  if (!pane.slice.volume || !pane.slice.volume->volume) {
    outError = "No volumetric data is loaded for export.";
    return false;
  }

  const SliceProbe& probe = sliceProbeForPane(pane);
  const LoadedVolume& vol = *pane.slice.volume;

  IsoPythonExportMeta meta;
  meta.sourceName = !pane.slice.boundSourceName.empty() ? pane.slice.boundSourceName : vol.sourceName;
  meta.productName = !pane.slice.boundProductName.empty() ? pane.slice.boundProductName : vol.productName;
  const std::string dispProd = pane.slice.activeDisplayProductName(probe, myIsoPyOpts.englishUnits);
  meta.displayProductName = dispProd.empty() ? meta.productName : myData.getShortName(dispProd);

  if (pane.slice.boundRecord.time.getSecondsSinceEpoch() > 0) {
    meta.timestampUtc = pane.slice.boundRecord.time.formatUTC("%Y-%m-%d %H:%M:%S UTC");
  } else {
    meta.timestampUtc = effectivePaneSimTime(pane).formatUTC("%Y-%m-%d %H:%M:%S UTC");
  }

  meta.units = (vol.colorMap && !vol.colorMap->unit.empty()) ? vol.colorMap->unit : vol.units;
  meta.colormapName = vol.colorMapName;

  std::string base = path;
  const size_t slash = base.find_last_of("/\\");
  if (slash != std::string::npos) base = base.substr(slash + 1);
  if (base.size() > 3 && base.compare(base.size() - 3, 3, ".py") == 0) {
    base.resize(base.size() - 3);
  }
  meta.suggestedFigureStem = base.empty() ? "isosurface_figure" : base;

  myIsoPyOpts.customTitle = myIsoPyTitleBuf;

  std::string script;
  if (!generateIsoPythonScript(vol, pane.iso, meta, myIsoPyOpts, script, outError)) {
    return false;
  }

  if (!myPlatform.saveTextFile(path, script, "text/x-python;charset=utf-8")) {
    outError = "Failed to write file: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported Isosurface Python script to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

std::string wg_App::calcDefaultTimeHeightExportPath(const DisplayPane& pane, const char* ext) const
{
  const ProductLayer* thLayer = nullptr;
  const LoadedProduct* thLoaded = const_cast<wg_App*>(this)->findPaneTimeHeightProduct(pane, &thLayer);
  std::string prodStr = "timeheight";
  std::string timeStr;
  if (thLayer) {
    prodStr = thLayer->sourceName + "_" + thLayer->productName;
    if (thLoaded && thLoaded->data.timeHeight && thLoaded->data.timeHeight->baseTime.getSecondsSinceEpoch() > 0) {
      timeStr = wg_DataManager::formatTimeFile(thLoaded->data.timeHeight->baseTime);
    } else if (thLayer->currentTime.getSecondsSinceEpoch() > 0) {
      timeStr = wg_DataManager::formatTimeFile(thLayer->currentTime);
    }
  }
  if (timeStr.empty()) {
    timeStr = wg_DataManager::formatTimeFile(effectivePaneSimTime(pane));
  }
  prodStr = sanitizeToken(prodStr);
  const std::string winStr = sanitizeToken(pane.title.empty() ? "win" : pane.title);
  const std::string extStr = (ext && *ext) ? ext : "png";
  return myPlatform.resolveNextSnapshotPath(
    mySnapshotPrefs.directory, "timeheight-%p-%t-%c." + extStr,
    winStr, timeStr, prodStr, "timeheight");
}

void wg_App::openTimeHeightPngExportModal(const DisplayPane& pane)
{
  myToolPngTarget = ToolPngTarget::TimeHeight;
  myVSlicePngPaneId = pane.id;
  const std::string defPath = calcDefaultTimeHeightExportPath(pane, "png");
  std::snprintf(myVSlicePngPathBuf, sizeof(myVSlicePngPathBuf), "%s", defPath.c_str());
  myVSlicePngError.clear();
  myShowVSlicePngModal = true;
}

void wg_App::openTimeHeightPythonExportModal(const DisplayPane& pane)
{
  myTimeHeightPyPaneId = pane.id;
  const std::string defPath = calcDefaultTimeHeightExportPath(pane, "py");
  std::snprintf(myTimeHeightPyPathBuf, sizeof(myTimeHeightPyPathBuf), "%s", defPath.c_str());
  myTimeHeightPyOpts.theme = pane.timeHeight.lightTheme ? 0 : 1;
  myTimeHeightPyOpts.englishUnits = myReadoutPrefs.englishUnits;
  myTimeHeightPyOpts.relativeTimeAxis = pane.timeHeight.relativeTimeAxis;
  myTimeHeightPyOpts.linearInterp = pane.timeHeight.linearInterp;
  myTimeHeightPyOpts.maskTimeGaps = pane.timeHeight.maskTimeGaps;
  myTimeHeightPyOpts.includeGrid = pane.timeHeight.showGrid;
  myTimeHeightPyError.clear();
  myShowTimeHeightPyModal = true;
}

bool wg_App::executeTimeHeightPythonExport(const DisplayPane& pane, const std::string& path,
                                           std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }

  const ProductLayer* thLayer = nullptr;
  const LoadedProduct* thLoaded = findPaneTimeHeightProduct(pane, &thLayer);
  if (!thLoaded || !thLayer || !thLoaded->data.timeHeight || !thLoaded->data.timeHeight->valid()) {
    outError = "No valid TimeHeightGrid data is loaded for export.";
    return false;
  }

  TimeHeightPythonExportMeta meta;
  meta.sourceName = thLayer->sourceName;
  meta.productName = thLayer->productName;
  meta.displayProductName = myData.getShortName(thLayer->productName);
  meta.subtype = thLayer->subtype;
  meta.timestampUtc = thLoaded->data.timeHeight->baseTime.formatUTC("%Y-%m-%d %H:%M:%S UTC");
  meta.units = (thLoaded->colorMap && !thLoaded->colorMap->unit.empty())
                 ? thLoaded->colorMap->unit
                 : thLoaded->units;
  meta.colormapName = thLoaded->colorMapName;
  meta.hasZoomBounds = pane.timeHeight.hasViewBounds;
  meta.viewTMin = pane.timeHeight.viewTMin;
  meta.viewTMax = pane.timeHeight.viewTMax;
  meta.viewHMin = pane.timeHeight.viewHMin;
  meta.viewHMax = pane.timeHeight.viewHMax;

  std::string base = path;
  const size_t slash = base.find_last_of("/\\");
  if (slash != std::string::npos) base = base.substr(slash + 1);
  if (base.size() > 3 && base.compare(base.size() - 3, 3, ".py") == 0) {
    base.resize(base.size() - 3);
  }
  meta.suggestedFigureStem = base.empty() ? "timeheight_figure" : base;

  myTimeHeightPyOpts.customTitle = myTimeHeightPyTitleBuf;

  std::string script;
  if (!generateTimeHeightPythonScript(*thLoaded, meta, myTimeHeightPyOpts, script, outError)) {
    return false;
  }

  if (!myPlatform.saveTextFile(path, script, "text/x-python;charset=utf-8")) {
    outError = "Failed to write file: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported Time-Height Python script to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

std::string wg_App::calcDefaultTrendExportPath(const DisplayPane& pane, const char* ext) const
{
  const ProductLayer* dtLayer = nullptr;
  const LoadedProduct* dtLoaded = const_cast<wg_App*>(this)->findPaneDataTableProduct(pane, &dtLayer);
  std::string prodStr = "trend";
  std::string timeStr;
  if (dtLayer) {
    prodStr = dtLayer->sourceName + "_" + dtLayer->productName;
    if (!pane.dataTable.selectedCellId.empty()) {
      prodStr += "_" + pane.dataTable.selectedCellId;
    }
    if (dtLoaded && dtLoaded->data.dataTable && dtLoaded->data.dataTable->time.getSecondsSinceEpoch() > 0) {
      timeStr = wg_DataManager::formatTimeFile(dtLoaded->data.dataTable->time);
    } else if (dtLayer->currentTime.getSecondsSinceEpoch() > 0) {
      timeStr = wg_DataManager::formatTimeFile(dtLayer->currentTime);
    }
  }
  if (timeStr.empty()) {
    timeStr = wg_DataManager::formatTimeFile(effectivePaneSimTime(pane));
  }
  prodStr = sanitizeToken(prodStr);
  const std::string winStr = sanitizeToken(pane.title.empty() ? "win" : pane.title);
  const std::string extStr = (ext && *ext) ? ext : "png";
  return myPlatform.resolveNextSnapshotPath(
    mySnapshotPrefs.directory, "trend-%p-%t-%c." + extStr,
    winStr, timeStr, prodStr, "trend");
}

void wg_App::openDataTableTrendPngExportModal(const DisplayPane& pane)
{
  myToolPngTarget = ToolPngTarget::DataTableTrend;
  myVSlicePngPaneId = pane.id;
  const std::string defPath = calcDefaultTrendExportPath(pane, "png");
  std::snprintf(myVSlicePngPathBuf, sizeof(myVSlicePngPathBuf), "%s", defPath.c_str());
  myVSlicePngError.clear();
  myShowVSlicePngModal = true;
}

void wg_App::openDataTableTrendPythonExportModal(const DisplayPane& pane)
{
  myTrendPyPaneId = pane.id;
  const std::string defPath = calcDefaultTrendExportPath(pane, "py");
  std::snprintf(myTrendPyPathBuf, sizeof(myTrendPyPathBuf), "%s", defPath.c_str());
  myTrendPyOpts.theme = pane.dataTable.trendLightTheme ? 0 : 1;
  myTrendPyOpts.includeGrid = pane.dataTable.trendShowGrid;
  myTrendPyError.clear();
  myShowTrendPyModal = true;
}

bool wg_App::executeDataTableTrendPythonExport(const DisplayPane& pane, const std::string& path,
                                               std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }

  const ProductLayer* dtLayer = nullptr;
  const LoadedProduct* dtLoaded = findPaneDataTableProduct(pane, &dtLayer);
  if (!dtLoaded || !dtLayer || !dtLoaded->data.dataTable) {
    outError = "No valid DataTable is loaded for trend export.";
    return false;
  }

  DataTableTrendSeries series;
  if (!buildDataTableCellTrend(pane, *dtLoaded, *dtLayer, series) || series.samples.empty()) {
    outError = "No trend samples are available for the selected cell.";
    return false;
  }

  DataTableTrendPythonExportMeta meta;
  meta.sourceName = dtLayer->sourceName;
  meta.productName = dtLayer->productName;
  meta.displayProductName = myData.getShortName(dtLayer->productName);
  meta.subtype = dtLayer->subtype;
  meta.timestampUtc = dtLayer->currentTime.formatUTC("%Y-%m-%d %H:%M:%S UTC");

  std::string base = path;
  const size_t slash = base.find_last_of("/\\");
  if (slash != std::string::npos) base = base.substr(slash + 1);
  if (base.size() > 3 && base.compare(base.size() - 3, 3, ".py") == 0) {
    base.resize(base.size() - 3);
  }
  meta.suggestedFigureStem = base.empty() ? "trend_figure" : base;

  myTrendPyOpts.customTitle = myTrendPyTitleBuf;

  std::string script;
  if (!generateDataTableTrendPythonScript(series, meta, myTrendPyOpts, script, outError)) {
    return false;
  }

  if (!myPlatform.saveTextFile(path, script, "text/x-python;charset=utf-8")) {
    outError = "Failed to write file: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported Cell Trend Python script to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

void wg_App::openTable2DCsvExportModal(const DisplayPane& pane)
{
  myTable2DCsvPaneId = pane.id;
  const std::string defPath = calcDefaultToolExportPath(pane, "table2d", "csv");
  std::snprintf(myTable2DCsvPathBuf, sizeof(myTable2DCsvPathBuf), "%s", defPath.c_str());
  myTable2DCsvError.clear();
  myShowTable2DCsvModal = true;
}

void wg_App::openTable2DPngExportModal(const DisplayPane& pane)
{
  myTable2DPngPaneId = pane.id;
  const std::string defPath = calcDefaultToolExportPath(pane, "table2d", "png");
  std::snprintf(myTable2DPngPathBuf, sizeof(myTable2DPngPathBuf), "%s", defPath.c_str());
  myTable2DPngOpts.fontScale = std::clamp(pane.table2D.fontScale, 0.60f, 2.50f);
  myTable2DPngOpts.lightTheme = pane.table2D.lightTheme;
  myTable2DPngError.clear();
  myShowTable2DPngModal = true;
}

void wg_App::openTable2DPythonExportModal(const DisplayPane& pane)
{
  myTable2DPyPaneId = pane.id;
  const std::string defPath = calcDefaultToolExportPath(pane, "table2d", "py");
  std::snprintf(myTable2DPyPathBuf, sizeof(myTable2DPyPathBuf), "%s", defPath.c_str());
  myTable2DPyOpts.theme = pane.table2D.lightTheme ? 0 : 1;
  myTable2DPyOpts.englishUnits = myReadoutPrefs.englishUnits;
  myTable2DPyError.clear();
  myShowTable2DPyModal = true;
}

bool wg_App::executeTable2DPythonExport(const DisplayPane& pane, const std::string& path,
                                        std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }

  const ProductLayer* layer = nullptr;
  const LoadedProduct* loaded = findPaneTableProduct(pane, &layer);
  if (!loaded || !loaded->data.isValid()) {
    outError = "No valid 2D table product is loaded.";
    return false;
  }

  size_t numRows = 0, numCols = 0;
  productGridDimensions(loaded->data, numRows, numCols);
  if (numRows == 0 || numCols == 0) {
    outError = "Active product has no 2D grid data.";
    return false;
  }

  size_t r0 = 0, r1 = 0, c0 = 0, c1 = 0;
  resolveTable2DWindow(pane.table2D, numRows, numCols,
                       myTable2DPyOpts.regionMode,
                       myTable2DPyOpts.centerRows,
                       myTable2DPyOpts.centerCols,
                       r0, r1, c0, c1);

  Table2DPythonExportMeta meta;
  if (layer) {
    meta.sourceName = layer->sourceName;
    meta.productName = layer->productName;
    meta.displayProductName = myData.getShortName(layer->productName);
    meta.subtype = layer->subtype;
    if (layer->currentTime.getSecondsSinceEpoch() > 0) {
      meta.timestampUtc = layer->currentTime.formatUTC("%Y-%m-%d %H:%M:%S UTC");
    }
    meta.heightLayerIdx = layer->heightLayerIdx;
  } else {
    meta.displayProductName = "2D Table";
  }
  meta.units = loaded->units;
  meta.colormapName = loaded->colorMapName;
  meta.firstRow = r0;
  meta.lastRowPlus1 = r1;
  meta.firstCol = c0;
  meta.lastColPlus1 = c1;
  meta.hasTrackedCell = pane.table2D.hasTrackedCell;
  meta.trackedRow = pane.table2D.trackedRow;
  meta.trackedCol = pane.table2D.trackedCol;
  meta.trackMode = static_cast<int>(pane.table2D.trackMode);

  std::string base = path;
  const size_t slash = base.find_last_of("/\\");
  if (slash != std::string::npos) base = base.substr(slash + 1);
  if (base.size() > 3 && base.compare(base.size() - 3, 3, ".py") == 0) {
    base.resize(base.size() - 3);
  }
  meta.suggestedFigureStem = base.empty() ? "table2d_figure" : base;

  myTable2DPyOpts.customTitle = myTable2DPyTitleBuf;

  std::string script;
  if (!generateTable2DPythonScript(*loaded, meta, myTable2DPyOpts, script, outError)) {
    return false;
  }

  if (!myPlatform.saveTextFile(path, script, "text/x-python;charset=utf-8")) {
    outError = "Failed to write file: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported 2D Table Python script to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

void wg_App::openVSlicePythonExportModal(const DisplayPane& pane)
{
  myVSlicePyPaneId = pane.id;
  const std::string defPath = calcDefaultVSliceExportPath(pane, "py");
  std::snprintf(myVSlicePyPathBuf, sizeof(myVSlicePyPathBuf), "%s", defPath.c_str());
  myVSlicePyOpts.includeLayerLine = pane.slice.showLayerOverlay;
  myVSlicePyError.clear();
  myShowVSlicePyModal = true;
}

bool wg_App::executeVSlicePythonExport(const DisplayPane& pane, const std::string& path,
                                       std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }
  if (!pane.slice.volume || !pane.slice.volume->volume) {
    outError = "No volumetric data is loaded for export.";
    return false;
  }

  const SliceProbe& probe = sliceProbeForPane(pane);
  const LoadedVolume& vol = *pane.slice.volume;

  VSlicePythonExportMeta meta;
  meta.sourceName = !pane.slice.boundSourceName.empty() ? pane.slice.boundSourceName : vol.sourceName;
  meta.productName = !pane.slice.boundProductName.empty() ? pane.slice.boundProductName : vol.productName;
  const std::string dispProd = pane.slice.activeDisplayProductName(probe, myVSlicePyOpts.englishUnits);
  meta.displayProductName = dispProd.empty() ? meta.productName : myData.getShortName(dispProd);

  if (pane.slice.boundRecord.time.getSecondsSinceEpoch() > 0) {
    meta.timestampUtc = pane.slice.boundRecord.time.formatUTC("%Y-%m-%d %H:%M:%S UTC");
  } else {
    meta.timestampUtc = effectivePaneSimTime(pane).formatUTC("%Y-%m-%d %H:%M:%S UTC");
  }

  meta.units = (vol.colorMap && !vol.colorMap->unit.empty()) ? vol.colorMap->unit : vol.units;
  meta.colormapName = vol.colorMapName;
  meta.highlight = computePaneVSliceHighlight(pane, &meta.highlightLabel);

  // Derive clean stem from output basename (without .py)
  std::string base = path;
  const size_t slash = base.find_last_of("/\\");
  if (slash != std::string::npos) base = base.substr(slash + 1);
  if (base.size() > 3 && base.compare(base.size() - 3, 3, ".py") == 0) {
    base.resize(base.size() - 3);
  }
  meta.suggestedFigureStem = base.empty() ? "vslice_figure" : base;

  myVSlicePyOpts.customTitle = myVSlicePyTitleBuf;

  std::string script;
  if (!generateVSlicePythonScript(vol, probe, meta, myVSlicePyOpts, script, outError)) {
    return false;
  }

  if (!myPlatform.saveTextFile(path, script, "text/x-python;charset=utf-8")) {
    outError = "Failed to write file: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported VSlice Python script to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

void wg_App::processPendingSnapshot(int fbW, int fbH, float dpiScale)
{
  if (!myPendingSnapshot.active) return;
  if (myPendingSnapshot.framesDelay > 0) {
    --myPendingSnapshot.framesDelay;
    return;
  }

  myPendingSnapshot.active = false;
  const DisplayPane* targetPane = nullptr;
  for (const auto& p : myPanes) {
    if (p.id == myPendingSnapshot.paneId) {
      targetPane = &p;
      break;
    }
  }
  if (!targetPane || fbW <= 0 || fbH <= 0) return;

  float rx0 = targetPane->lastContentMin.x;
  float ry0 = targetPane->lastContentMin.y;
  float rx1 = targetPane->lastContentMax.x;
  float ry1 = targetPane->lastContentMax.y;
  switch (myPendingSnapshot.region) {
    case SnapshotRegion::VSlicePanelFull: {
      const SliceRect2f& vr = targetPane->slice.lastVSliceViewRect;
      if (!vr.valid()) {
        myStatusMessage = "Failed to capture VSlice: 2D panel is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = vr.x0; ry0 = vr.y0; rx1 = vr.x1; ry1 = vr.y1;
      break;
    }
    case SnapshotRegion::VSlicePanelNoSlider: {
      const SliceRect2f& vr = targetPane->slice.lastVSliceViewRect;
      const SliceRect2f& dr = targetPane->slice.lastVSliceDataRect;
      if (!vr.valid()) {
        myStatusMessage = "Failed to capture VSlice: 2D panel is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = vr.x0;
      ry0 = vr.y0;
      rx1 = dr.valid() ? std::min(vr.x1, dr.x1 + 4.0f) : vr.x1;
      ry1 = vr.y1;
      break;
    }
    case SnapshotRegion::VSliceDataOnly: {
      const SliceRect2f& dr = targetPane->slice.lastVSliceDataRect;
      if (!dr.valid()) {
        myStatusMessage = "Failed to capture VSlice: data area is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = dr.x0; ry0 = dr.y0; rx1 = dr.x1; ry1 = dr.y1;
      break;
    }
    case SnapshotRegion::IsoChartCanvasOnly: {
      const SliceRect2f& dr = targetPane->iso.lastIsoCanvasRect;
      if (!dr.valid()) {
        myStatusMessage = "Failed to capture Isosurface: chart panel is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = dr.x0; ry0 = dr.y0; rx1 = dr.x1; ry1 = dr.y1;
      break;
    }
    case SnapshotRegion::IsoChartPanelFull: {
      const SliceRect2f& vr = targetPane->iso.lastIsoViewRect;
      if (!vr.valid()) {
        myStatusMessage = "Failed to capture Isosurface: chart panel is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = vr.x0; ry0 = vr.y0; rx1 = vr.x1; ry1 = vr.y1;
      break;
    }
    case SnapshotRegion::TimeHeightChartNoToolbar: {
      const SliceRect2f& rc = targetPane->timeHeight.lastChartNoToolbarRect;
      if (!rc.valid()) {
        myStatusMessage = "Failed to capture Time-Height: chart panel is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = rc.x0; ry0 = rc.y0; rx1 = rc.x1; ry1 = rc.y1;
      break;
    }
    case SnapshotRegion::TimeHeightPanelFull: {
      const SliceRect2f& vr = targetPane->timeHeight.lastViewRect;
      if (!vr.valid()) {
        myStatusMessage = "Failed to capture Time-Height: chart panel is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = vr.x0; ry0 = vr.y0; rx1 = vr.x1; ry1 = vr.y1;
      break;
    }
    case SnapshotRegion::TimeHeightDataOnly: {
      const SliceRect2f& dr = targetPane->timeHeight.lastDataRect;
      if (!dr.valid()) {
        myStatusMessage = "Failed to capture Time-Height: data area is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = dr.x0; ry0 = dr.y0; rx1 = dr.x1; ry1 = dr.y1;
      break;
    }
    case SnapshotRegion::DataTableTrendNoToolbar: {
      const SliceRect2f& rc = targetPane->dataTable.lastTrendNoToolbarRect;
      if (!rc.valid()) {
        myStatusMessage = "Failed to capture Trend: trend chart is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = rc.x0; ry0 = rc.y0; rx1 = rc.x1; ry1 = rc.y1;
      break;
    }
    case SnapshotRegion::DataTableTrendFull: {
      const SliceRect2f& vr = targetPane->dataTable.lastTrendViewRect;
      if (!vr.valid()) {
        myStatusMessage = "Failed to capture Trend: trend chart is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = vr.x0; ry0 = vr.y0; rx1 = vr.x1; ry1 = vr.y1;
      break;
    }
    case SnapshotRegion::DataTableTrendPlotOnly: {
      const SliceRect2f& dr = targetPane->dataTable.lastTrendPlotRect;
      if (!dr.valid()) {
        myStatusMessage = "Failed to capture Trend: plot area is not visible.";
        myStatusIsError = true;
        myStatusMessageTimer = 3.5f;
        return;
      }
      rx0 = dr.x0; ry0 = dr.y0; rx1 = dr.x1; ry1 = dr.y1;
      break;
    }
    case SnapshotRegion::FullPane:
    default:
      break;
  }

  const float scale = (dpiScale > 0.0f) ? dpiScale : 1.0f;
  const int x0 = static_cast<int>(std::floor(rx0 * scale));
  const int x1 = static_cast<int>(std::ceil(rx1 * scale));
  const int yTop = static_cast<int>(std::floor(ry0 * scale));
  const int yBot = static_cast<int>(std::ceil(ry1 * scale));
  const int targetW = myPendingSnapshot.useCustomSize ? myPendingSnapshot.customW : 0;
  const int targetH = myPendingSnapshot.useCustomSize ? myPendingSnapshot.customH : 0;
  int snapW = 0;
  int snapH = 0;
  std::vector<uint8_t> snapRGBA;
  const bool ok = captureFramebufferRect(x0, yTop, x1, yBot, fbW, fbH, targetW, targetH,
                                         snapW, snapH, snapRGBA) &&
                  myPlatform.saveSnapshotRGBA(myPendingSnapshot.path, snapW, snapH, snapRGBA);
  if (ok) {
    myStatusMessage = "Saved snapshot to " + myPendingSnapshot.path;
    myStatusIsError = false;
  } else {
    myStatusMessage = "Failed to save snapshot to " + myPendingSnapshot.path;
    myStatusIsError = true;
  }
  myStatusMessageTimer = 3.5f;
}

bool wg_App::shouldSuppressImGuiEvent(const SDL_Event& ev)
{
  if (ev.type != SDL_KEYDOWN) return false;
  if (ImGui::GetIO().WantTextInput) return false;
  if ((ev.key.keysym.mod & KMOD_SHIFT) == 0) return false;
  const SDL_Keycode key = ev.key.keysym.sym;
  return key == SDLK_UP || key == SDLK_DOWN || key == SDLK_LEFT || key == SDLK_RIGHT;
}

void wg_App::handleSDLEvent(const SDL_Event& ev)
{
  if (ev.type == SDL_WINDOWEVENT &&
      (ev.window.event == SDL_WINDOWEVENT_MOVED ||
       ev.window.event == SDL_WINDOWEVENT_RESIZED ||
       ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) {
    captureNonFullscreenWindowGeom();
    return;
  }

  if (ev.type != SDL_KEYDOWN) return;
  if (ImGui::GetIO().WantTextInput) return;

  const SDL_Keycode key = ev.key.keysym.sym;
  const Uint16 mod = ev.key.keysym.mod;
  const bool ctrl = (mod & KMOD_CTRL) != 0;
  const bool shift = (mod & KMOD_SHIFT) != 0;

  if (!myPlatform.isWebPlatform()) {
    if (ctrl && key == SDLK_q) {
      myShouldQuit = true;
      return;
    }
    if (ctrl && key == SDLK_x) {
      if (savePrefs()) myShouldQuit = true;
      return;
    }
  }
  if (ctrl && key == SDLK_s) {
    savePrefs();
    return;
  }
  if (ctrl && key == SDLK_COMMA) {
    myPrefsDialog.open();
    return;
  }
  if (ctrl && key == SDLK_n) {
    addNewPane(true);
    return;
  }
  if (ctrl && key == SDLK_t) {
    myShowToolbar = !myShowToolbar;
    return;
  }
  if (ctrl && key == SDLK_p) {
    setControlPanelVisible(!myShowControlPanel);
    return;
  }
  if (ctrl && key == SDLK_f) {
    if (!myFullscreen) captureNonFullscreenWindowGeom();
    myFullscreen = !myFullscreen;
    SDL_SetWindowFullscreen(myWindow, myFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    return;
  }

  DisplayPane* pane = activePane();
  if (!pane) return;

  if (key == SDLK_LEFTBRACKET || (shift && key == SDLK_LEFT)) {
    stepSelectedLayerTime(*pane, -1);
  } else if (key == SDLK_RIGHTBRACKET || (shift && key == SDLK_RIGHT)) {
    stepSelectedLayerTime(*pane, 1);
  } else if (ctrl && key == SDLK_RIGHT) {
    stepSelectedLayerTime(*pane, 999);
  } else if (key == SDLK_EQUALS || (shift && key == SDLK_UP)) {
    stepSelectedLayerSubtype(*pane, 1);
  } else if (key == SDLK_QUOTE || (shift && key == SDLK_DOWN)) {
    stepSelectedLayerSubtype(*pane, -1);
  } else if (key == SDLK_SPACE) {
    pane->looping = !pane->looping;
  } else if (key == SDLK_r) {
    setPaneShowReadout(*pane, !pane->showReadout);
  } else if (key == SDLK_KP_5) {
    setPaneFlatProjection(*pane, !pane->flatProjection);
  } else if (key == SDLK_KP_PLUS) {
    pane->camera.zoomWheel(1.0);
    syncOtherCameras(*pane);
    notifyPaneCompassMoving(*pane, false, 0.35f);
  } else if (key == SDLK_KP_MINUS) {
    pane->camera.zoomWheel(-1.0);
    syncOtherCameras(*pane);
    notifyPaneCompassMoving(*pane, false, 0.35f);
  }
}

void wg_App::update(double dtSec, double rawDtSec)
{
  applyGuiStyleIfDirty();

  const double checkDt = (rawDtSec > 0.0) ? rawDtSec : dtSec;
  if (myDebugPrefs.whineOnLag && checkDt > static_cast<double>(myDebugPrefs.whineAfterSeconds)) {
    std::cerr << "WG LAG: main loop frame took " << checkDt << " s (threshold "
              << myDebugPrefs.whineAfterSeconds << " s)\n";
  }

  if (myStatusMessageTimer > 0.0f) {
    myStatusMessageTimer = std::max(0.0f, myStatusMessageTimer - static_cast<float>(dtSec));
  }
  for (auto& fbo : myRetiredFBOs) {
    fbo.destroy();
  }
  myRetiredFBOs.clear();
  myRenderer.flushRetiredResources();
  myRenderer.advanceTime(dtSec);

  myAboutDialog.recordFrame(dtSec);
  myStipplePhasePx = std::fmod(myStipplePhasePx + static_cast<float>(dtSec) * 20.0f, 16.0f);

  myPollAccumSec += dtSec;
  if (myPollAccumSec >= myPollIntervalSec) {
    myPollAccumSec = 0.0;
    myData.requestSourcePoll();
  }

  BackendEventRouter router(
    *this,
    &wg_App::handleSourcesUpdated,
    &wg_App::handleCatalogMetadataUpdated,
    &wg_App::handleProductLoaded,
    &wg_App::handleVolumeLoaded,
    &wg_App::handleEarthTextureLoaded,
    &wg_App::handleShapefileLoaded,
    &wg_App::handleShapefileLabelsLoaded);
  myBackend.poll(router);

  // Reset per-frame drag movement flag & decay transient wheel/key hold timer before renderUI()
  for (auto& pane : myPanes) {
    pane.compassMoving = false;
    if (pane.compassHoldSec > 0.0f) {
      pane.compassHoldSec = std::max(0.0f, pane.compassHoldSec - static_cast<float>(dtSec));
    }
  }

  // Loop playback honoring LoopPrefs (numberOfFrames, minPerFrame, millisecPerFrame, first/end dwell, rock mode)
  for (auto& pane : myPanes) {
    if (!pane.looping) {
      pane.loopFrameIndex = -1;
      pane.loopDirection = 1;
      continue;
    }
    if (pane.selectedProductIdx < 0 || pane.selectedProductIdx >= static_cast<int>(pane.products.size())) {
      pane.looping = false;
      continue;
    }
    auto& pl = pane.products[pane.selectedProductIdx];

    if (pl.hasRecord) {
      if (const LoadedProduct* thLp = myData.requestProduct(pl.sourceName, pl.currentRecord);
          thLp && thLp->data.kind == RgProductData::Kind::TimeHeightGrid &&
          thLp->data.timeHeight && thLp->data.timeHeight->valid() &&
          thLp->data.timeHeight->numTimes >= 2) {
        syncLayerSubTimeToLoaded(pl, thLp);
        const auto& th = *thLp->data.timeHeight;
        const int nTimes = static_cast<int>(th.numTimes);
        const int stride = std::max(1, pl.subTimeStride);
        std::vector<int> subIndices;
        subIndices.reserve(static_cast<size_t>((nTimes + stride - 1) / stride + 1));
        for (int i = 0; i < nTimes; i += stride) {
          subIndices.push_back(i);
        }
        if (subIndices.empty() || subIndices.back() != nTimes - 1) {
          subIndices.push_back(nTimes - 1);
        }

        const int curSub = static_cast<int>(th.clampTimeIndex(pl.subTimeIdx));
        const int n = static_cast<int>(subIndices.size());
        if (pane.loopFrameIndex < 0 || pane.loopFrameIndex >= n ||
            subIndices[pane.loopFrameIndex] != curSub) {
          int bestIdx = 0;
          int bestDiff = std::abs(subIndices[0] - curSub);
          for (int i = 1; i < n; ++i) {
            const int d = std::abs(subIndices[i] - curSub);
            if (d < bestDiff) {
              bestDiff = d;
              bestIdx = i;
            }
          }
          pane.loopFrameIndex = bestIdx;
        }

        double waitSec = static_cast<double>(std::clamp(myLoopPrefs.millisecPerFrame, 50, 3000)) / 1000.0;
        if (pane.loopFrameIndex == 0) {
          waitSec += static_cast<double>(std::clamp(myLoopPrefs.firstDwellSec, 0, 25));
        }
        if (pane.loopFrameIndex == n - 1) {
          waitSec += static_cast<double>(std::clamp(myLoopPrefs.endDwellSec, 0, 25));
        }

        pane.loopAccumSec += dtSec;
        if (pane.loopAccumSec >= waitSec) {
          pane.loopAccumSec = 0.0;
          if (myLoopPrefs.type == 1) {
            int nextIdx = pane.loopFrameIndex + pane.loopDirection;
            if (nextIdx >= n) {
              pane.loopDirection = -1;
              nextIdx = std::max(0, n - 2);
            } else if (nextIdx < 0) {
              pane.loopDirection = 1;
              nextIdx = std::min(n - 1, 1);
            }
            pane.loopFrameIndex = nextIdx;
          } else {
            pane.loopDirection = 1;
            pane.loopFrameIndex = (pane.loopFrameIndex + 1) % n;
          }
          setLayerSubTimeIndex(pane, pane.selectedProductIdx,
                               subIndices[pane.loopFrameIndex],
                               pane.timeHeight.syncSubTime, true);
        }
        continue;
      }
    }

    const auto allTimes = myData.getTimesForSubtype(pl.sourceName, pl.productName, pl.subtype);
    if (allTimes.size() < 2) {
      pane.looping = false;
      continue;
    }

    const size_t maxFrames = static_cast<size_t>(std::clamp(myLoopPrefs.numberOfFrames, 2, 100));
    const double minIntervalSec = static_cast<double>(std::max(1, myLoopPrefs.minPerFrame)) * 60.0;
    std::vector<RecordEntry> frames;
    frames.reserve(maxFrames);
    // Walk backwards from latest to thin by minPerFrame when dataset is denser, then reverse
    RgTime lastPicked;
    for (auto it = allTimes.rbegin(); it != allTimes.rend() && frames.size() < maxFrames; ++it) {
      if (frames.empty() || (lastPicked - it->time).seconds() >= minIntervalSec - 5.0) {
        frames.push_back(*it);
        lastPicked = it->time;
      }
    }
    std::reverse(frames.begin(), frames.end());
    if (frames.size() < 2) {
      const size_t count = std::min(maxFrames, allTimes.size());
      frames.assign(allTimes.end() - static_cast<std::ptrdiff_t>(count), allTimes.end());
    }

    if (pane.loopFrameIndex < 0 || pane.loopFrameIndex >= static_cast<int>(frames.size())) {
      int curIdx = 0;
      for (size_t i = 0; i < frames.size(); ++i) {
        if (frames[i].time == pl.currentTime) {
          curIdx = static_cast<int>(i);
          break;
        }
      }
      pane.loopFrameIndex = curIdx;
    }

    double waitSec = static_cast<double>(std::clamp(myLoopPrefs.millisecPerFrame, 50, 3000)) / 1000.0;
    if (pane.loopFrameIndex == 0) {
      waitSec += static_cast<double>(std::clamp(myLoopPrefs.firstDwellSec, 0, 25));
    }
    if (pane.loopFrameIndex == static_cast<int>(frames.size()) - 1) {
      waitSec += static_cast<double>(std::clamp(myLoopPrefs.endDwellSec, 0, 25));
    }

    pane.loopAccumSec += dtSec;
    if (pane.loopAccumSec >= waitSec) {
      pane.loopAccumSec = 0.0;
      const int n = static_cast<int>(frames.size());
      if (myLoopPrefs.type == 1) {
        int nextIdx = pane.loopFrameIndex + pane.loopDirection;
        if (nextIdx >= n) {
          pane.loopDirection = -1;
          nextIdx = std::max(0, n - 2);
        } else if (nextIdx < 0) {
          pane.loopDirection = 1;
          nextIdx = std::min(n - 1, 1);
        }
        pane.loopFrameIndex = nextIdx;
      } else {
        pane.loopDirection = 1;
        pane.loopFrameIndex = (pane.loopFrameIndex + 1) % n;
      }
      gotoRecord(pane, pane.selectedProductIdx, frames[pane.loopFrameIndex], NavKind::Time);
    }
  }

  // Dynamic VSlice / CAPPI volume sync, progressive refinement & GPU upload
  myVolumeCache.setCapacity(static_cast<size_t>(std::max(1, myCachePrefs.vsliceCacheSize)));
  for (auto& pane : myPanes) {
    if (!pane.open) continue;
    updatePaneSliceVolumeAndBuffers(pane, dtSec);
  }
}

void wg_App::renderOffscreenPanes()
{
  // Sync Time-Height textures before any render pass begins
  for (auto& pane : myPanes) {
    if (!pane.open) continue;
    if (pane.timeHeight.rasterGen != pane.timeHeightGpu.uploadedGen &&
        pane.timeHeight.texW > 0 && pane.timeHeight.texH > 0) {
      myRenderer.syncTimeHeightGPU(pane.timeHeightGpu,
                                   pane.timeHeight.texW,
                                   pane.timeHeight.texH,
                                   pane.timeHeight.rgba,
                                   pane.timeHeight.rasterGen);
    }
  }

  for (auto& pane : myPanes) {
    if (!pane.open) continue;
    const ProductLayer* thLayerOff = nullptr;
    const LoadedProduct* thLoadedOff = findPaneTimeHeightProduct(pane, &thLayerOff);
    const ProductLayer* dtLayerOff = nullptr;
    const LoadedProduct* dtLoadedOff = findPaneDataTableProduct(pane, &dtLayerOff);
    const bool skipWorldRender = (thLoadedOff != nullptr && pane.timeHeight.showChart &&
                                  pane.timeHeight.fullPaneMode) ||
                                 (dtLoadedOff != nullptr && pane.dataTable.showTable &&
                                  pane.dataTable.fullPaneMode);
    const bool isoFullPane = (pane.iso.enabled && pane.iso.showChartPanel &&
                              pane.iso.fullPaneMode);
    if (skipWorldRender) continue;
    if (!isoFullPane && (pane.fbo.width <= 0 || pane.fbo.height <= 0)) continue;

    RenderPaneParams rp;
    rp.width = pane.fbo.width;
    rp.height = pane.fbo.height;
    pane.camera.setFlatProjection(pane.flatProjection);
    rp.camera = &pane.camera;
    rp.flatProjection = pane.flatProjection;
    rp.showSpaceBackdrop = myDisplayPrefs.showSpaceBackdrop;
    rp.showSpaceSatellites = myDisplayPrefs.showSpaceSatellites;
    rp.showCompass = pane.showCompass &&
      (myDisplayPrefs.compassMode == 1 || pane.compassMoving || pane.compassHoldSec > 0.0f);
    rp.compassScale = std::clamp(myDisplayPrefs.compassScale, 0.5f, 2.5f);
    rp.depthIntersect3D = !pane.flatProjection && pane.slice.vsliceDepthIntersect;
    rp.heightScale = std::clamp(myDisplayPrefs.heightScale, 1, 20);
    rp.earthBrightness = std::clamp(myDisplayPrefs.earthBrightness, 0.15f, 1.0f);
    rp.bgColor[0] = myDisplayPrefs.bgColorR / 255.0f;
    rp.bgColor[1] = myDisplayPrefs.bgColorG / 255.0f;
    rp.bgColor[2] = myDisplayPrefs.bgColorB / 255.0f;
    rp.legendGridGapKm = myLegendPrefs.gridGapKm;
    rp.legendLineSize = myLegendPrefs.lineSize;
    rp.legendColor[0] = myLegendPrefs.colorR / 255.0f;
    rp.legendColor[1] = myLegendPrefs.colorG / 255.0f;
    rp.legendColor[2] = myLegendPrefs.colorB / 255.0f;
    rp.legendColor[3] = myLegendPrefs.colorA / 255.0f;
    rp.llgGridMode = std::clamp(myLatLonGridPrefs.spacingMode, 0, 1);
    rp.llgGridDivisions = std::clamp(myLatLonGridPrefs.divisions, 1, 40);
    rp.llgGridStepDeg = std::clamp(myLatLonGridPrefs.stepDeg, 0.05f, 30.0f);
    rp.llgGridLineSize = std::clamp(myLatLonGridPrefs.lineSize, 1, 5);
    rp.llgGridColor[0] = myLatLonGridPrefs.colorR / 255.0f;
    rp.llgGridColor[1] = myLatLonGridPrefs.colorG / 255.0f;
    rp.llgGridColor[2] = myLatLonGridPrefs.colorB / 255.0f;
    rp.llgGridColor[3] = myLatLonGridPrefs.colorA / 255.0f;

    // Collect all showing products and sort ascending by selectSeq so top product draws last
    std::vector<size_t> showingIdx;
    showingIdx.reserve(pane.products.size());
    for (size_t pi = 0; pi < pane.products.size(); ++pi) {
      if (shouldProductShow(pane, pi)) {
        showingIdx.push_back(pi);
      }
    }
    std::sort(showingIdx.begin(), showingIdx.end(), [&](size_t a, size_t b) {
      return pane.products[a].selectSeq < pane.products[b].selectSeq;
    });

    const LoadedProduct* legendLp = resolvePaneLegendProduct(pane);
    const LoadedProduct* llgGridLp = resolvePaneLatLonGridProduct(pane);
    bool drewLegend = false;
    bool drewLlgGrid = false;
    for (size_t pi : showingIdx) {
      const auto& pl = pane.products[pi];
      const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
      if (!lp) continue;
      bool drawLeg = false;
      if (!drewLegend && lp == legendLp) {
        drawLeg = true;
        drewLegend = true;
      }
      if (!drewLlgGrid && lp == llgGridLp) {
        drawLeg = true;
        drewLlgGrid = true;
      }
      rp.products.push_back({ lp, true, drawLeg, pl.opacity, pl.heightLayerIdx });
    }

    const SliceProbe& probe = sliceProbeForPane(pane);
    const bool sliceSupported = (pane.slice.supportStatus == SliceSupportStatus::Supported) &&
                                (pane.slice.volume != nullptr);
    if (sliceSupported) {
      if (pane.slice.showWorldCappi && pane.slice.cappiGpu.valid) {
        RenderSliceLayer sl;
        sl.gpu = &pane.slice.cappiGpu;
        sl.opacity = pane.slice.worldCappiOpacity;
        sl.drawGroundBorder = !pane.flatProjection;
        pane.slice.getBorderColor(true, sl.borderColor);
        rp.cappiSlices.push_back(sl);
      }
      if (pane.slice.showWorldVSlice && !pane.flatProjection &&
          (probe.mode == VSliceMode::LineFinished || probe.draggingNewLine) &&
          pane.slice.vsliceGpu.valid) {
        RenderSliceLayer sl;
        sl.gpu = &pane.slice.vsliceGpu;
        sl.opacity = pane.slice.worldVSliceOpacity;
        sl.drawGroundBorder = false;
        sl.highlightColor[0] = 0.25f;
        sl.highlightColor[1] = 0.95f;
        sl.highlightColor[2] = 1.0f;
        sl.highlightColor[3] = 0.95f;
        pane.slice.getBorderColor(false, sl.borderColor);
        rp.vsliceSlices.push_back(sl);
      }
      if (pane.iso.enabled) {
        if (pane.iso.showWorldIso && !pane.flatProjection) {
          for (int k = 0; k < kMaxIsoSurfaces; ++k) {
            const auto& slot = pane.iso.slots[k];
            const auto& slotGpu = pane.isoGpu.slots[k];
            if (!slot.enabled || !slotGpu.valid || slotGpu.indexCount <= 0) continue;
            RenderIsoSurface ri;
            ri.gpu = &slotGpu;
            ri.isoValue = slot.isoValue;
            ri.color[0] = slot.color[0];
            ri.color[1] = slot.color[1];
            ri.color[2] = slot.color[2];
            ri.color[3] = std::clamp(slot.opacity, 0.0f, 1.0f);
            rp.isoSurfaces.push_back(ri);
          }
        }
        if (pane.iso.showBox && pane.isoGpu.boxVbuf.id != SG_INVALID_ID &&
            pane.isoGpu.boxVertCount > 0) {
          rp.isoBox.gpu = &pane.isoGpu;
        }
      }
    }

    if (!pane.baseMap.url.empty()) {
      rp.maps.push_back({ pane.baseMap.url, true, pane.baseMap.visible, 1.0f, 1.0f, 1.0f, 1.0f, 1 });
    }
    normalizeOverlayStack(pane);
    for (auto it = pane.overlays.rbegin(); it != pane.overlays.rend(); ++it) {
      switch (it->kind) {
        case MapLayerKind::BaseMap:
          break;
        case MapLayerKind::Products:
          rp.overlaySteps.push_back({ RenderOverlayKind::Products, 0 });
          break;
        case MapLayerKind::PolarLegend:
          rp.overlaySteps.push_back({ RenderOverlayKind::PolarLegend, 0 });
          break;
        case MapLayerKind::GridLegend:
          rp.overlaySteps.push_back({ RenderOverlayKind::GridLegend, 0 });
          break;
        case MapLayerKind::Shapefile: {
          const auto& ml = it->shapefile;
          const size_t mapIdx = rp.maps.size();
          rp.maps.push_back({ ml.url, false, ml.visible, ml.r, ml.g, ml.b,
                              std::clamp(ml.opacity, 0.1f, 1.0f),
                              std::clamp(ml.lineWidth, 1, 5) });
          rp.overlaySteps.push_back({ RenderOverlayKind::Shapefile, mapIdx });
          break;
        }
      }
    }

    if (pane.show2DTable && pane.showTableTracker && pane.table2D.hasVisibleRange) {
      const ProductLayer* tableLayer = nullptr;
      if (const LoadedProduct* tableProd = findPaneTableProduct(pane, &tableLayer)) {
        const int tableLayerIdx = tableLayer ? tableLayer->heightLayerIdx : 0;
        buildTableBoundingBox3D(*tableProd, pane.flatProjection,
                                pane.table2D.firstRow, pane.table2D.lastRowPlus1,
                                pane.table2D.firstCol, pane.table2D.lastColPlus1,
                                rp.tableOutline, tableLayerIdx, rp.heightScale);
        rp.stipplePhasePx = myStipplePhasePx;
        rp.tableOutlineOpacity = std::clamp(pane.tableTrackerOpacity, 0.1f, 1.0f);
      }
    }

    if (!isoFullPane) {
      myRenderer.renderPane(pane.fbo, rp);
    }

    // Secondary VSlice views (3D CAPPI Tracking View + optional flat PPI View)
    if (sliceSupported && pane.iso.enabled && pane.iso.showChartPanel &&
        pane.isoChartFbo.width > 0 && pane.isoChartFbo.height > 0) {
      const IsoChartCameraFrame frame = pane.iso.buildChartCamera(pane.isoChartFbo.width,
                                                                  pane.isoChartFbo.height);
      RenderIsoChartParams chartRp;
      chartRp.width = pane.isoChartFbo.width;
      chartRp.height = pane.isoChartFbo.height;
      chartRp.vpMat = frame.vpMat;
      chartRp.eyePos = frame.eye;
      chartRp.hx = frame.hx;
      chartRp.hy = frame.hy;
      chartRp.hz = frame.hz;
      chartRp.lightTheme = pane.iso.chartLightTheme;
      chartRp.showGrid = pane.iso.chartShowGrid;
      chartRp.showFloorMap = pane.iso.chartShowFloorMap;
      chartRp.floorGpu = &pane.isoGpu;
      for (int k = 0; k < kMaxIsoSurfaces; ++k) {
        const auto& slot = pane.iso.slots[k];
        const auto& slotGpu = pane.isoGpu.chartSlots[k];
        if (!slot.enabled || !slotGpu.valid || slotGpu.indexCount <= 0) continue;
        RenderIsoSurface ri;
        ri.gpu = &slotGpu;
        ri.isoValue = slot.isoValue;
        ri.color[0] = slot.color[0];
        ri.color[1] = slot.color[1];
        ri.color[2] = slot.color[2];
        ri.color[3] = std::clamp(slot.opacity, 0.0f, 1.0f);
        chartRp.surfaces.push_back(ri);
      }
      myRenderer.renderIsoChart(pane.isoChartFbo, chartRp);
    }
    if (sliceSupported && pane.slice.showCappiView &&
        pane.slice.cappiFbo.width > 0 && pane.slice.cappiFbo.height > 0) {
      RenderPaneParams capRp;
      capRp.width = pane.slice.cappiFbo.width;
      capRp.height = pane.slice.cappiFbo.height;
      pane.slice.cappiCamera.setFlatProjection(true);
      capRp.camera = &pane.slice.cappiCamera;
      capRp.flatProjection = true;
      capRp.earthBrightness = rp.earthBrightness;
      capRp.bgColor[0] = rp.bgColor[0];
      capRp.bgColor[1] = rp.bgColor[1];
      capRp.bgColor[2] = rp.bgColor[2];
      capRp.maps = rp.maps;
      capRp.overlaySteps = rp.overlaySteps;
      if (pane.slice.cappiGpu.valid) {
        RenderSliceLayer sl;
        sl.gpu = &pane.slice.cappiGpu;
        sl.opacity = pane.slice.worldCappiOpacity;
        sl.drawGroundBorder = false;
        pane.slice.getBorderColor(true, sl.borderColor);
        capRp.cappiSlices.push_back(sl);
      }
      myRenderer.renderPane(pane.slice.cappiFbo, capRp);
    }
    if (pane.slice.showPpiView &&
        pane.slice.ppiFbo.width > 0 && pane.slice.ppiFbo.height > 0) {
      RenderPaneParams ppiRp;
      ppiRp.width = pane.slice.ppiFbo.width;
      ppiRp.height = pane.slice.ppiFbo.height;
      pane.slice.ppiCamera.setFlatProjection(true);
      ppiRp.camera = &pane.slice.ppiCamera;
      ppiRp.flatProjection = true;
      ppiRp.earthBrightness = rp.earthBrightness;
      ppiRp.bgColor[0] = rp.bgColor[0];
      ppiRp.bgColor[1] = rp.bgColor[1];
      ppiRp.bgColor[2] = rp.bgColor[2];
      if (pane.slice.pinProduct) {
        const ProductLayer* target = resolvePaneSliceTarget(pane);
        if (target && target->hasRecord) {
          if (const LoadedProduct* lp = myData.requestProduct(target->sourceName, target->currentRecord)) {
            const bool drawLeg =
              (pane.showLegend && lp->data.kind == RgProductData::Kind::Radial &&
               lp->data.radial && lp->data.radial->numRadials > 0 && lp->data.radial->numGates > 0) ||
              (pane.showLatLonGrid && lp->data.isGridLike() &&
               lp->data.activeGrid(target->heightLayerIdx)->numLats > 0 &&
               lp->data.activeGrid(target->heightLayerIdx)->numLons > 0);
            ppiRp.products.push_back({ lp, true, drawLeg, target->opacity, target->heightLayerIdx });
          }
        }
      } else {
        ppiRp.products = rp.products;
      }
      ppiRp.maps = rp.maps;
      ppiRp.overlaySteps = rp.overlaySteps;
      ppiRp.legendGridGapKm = rp.legendGridGapKm;
      ppiRp.legendLineSize = rp.legendLineSize;
      std::memcpy(ppiRp.legendColor, rp.legendColor, sizeof(ppiRp.legendColor));
      ppiRp.llgGridMode = rp.llgGridMode;
      ppiRp.llgGridDivisions = rp.llgGridDivisions;
      ppiRp.llgGridStepDeg = rp.llgGridStepDeg;
      ppiRp.llgGridLineSize = rp.llgGridLineSize;
      std::memcpy(ppiRp.llgGridColor, rp.llgGridColor, sizeof(ppiRp.llgGridColor));
      myRenderer.renderPane(pane.slice.ppiFbo, ppiRp);
    }
  }

  if (myMapPreviewActiveThisFrame && myShowAddMapPreview && !myAddMapDraft.url.empty() &&
      myMapPreviewFbo.width > 0 && myMapPreviewFbo.height > 0) {
    RenderPaneParams previewRp;
    previewRp.width = myMapPreviewFbo.width;
    previewRp.height = myMapPreviewFbo.height;
    myMapPreviewCamera.setFlatProjection(true);
    previewRp.camera = &myMapPreviewCamera;
    previewRp.flatProjection = true;
    previewRp.showSpaceBackdrop = false;
    previewRp.showSpaceSatellites = false;
    previewRp.depthIntersect3D = false;
    previewRp.earthBrightness = std::clamp(myDisplayPrefs.earthBrightness, 0.15f, 1.0f);
    previewRp.bgColor[0] = 14.0f / 255.0f;
    previewRp.bgColor[1] = 20.0f / 255.0f;
    previewRp.bgColor[2] = 30.0f / 255.0f;

    if (myShowAddMapPreviewEarth) {
      const DisplayPane* ap = activePane();
      std::string earthUrl = (ap && !ap->baseMap.url.empty())
        ? ap->baseMap.url
        : myBackend.defaultEarthMapId();
      if (!earthUrl.empty()) {
        previewRp.maps.push_back({ earthUrl, true, true, 1.0f, 1.0f, 1.0f, 1.0f, 1 });
      }
    }

    previewRp.maps.push_back({ myAddMapDraft.url, false, true,
                               myAddMapDraft.r, myAddMapDraft.g, myAddMapDraft.b,
                               std::clamp(myAddMapDraft.opacity, 0.1f, 1.0f),
                               std::clamp(myAddMapDraft.lineWidth, 1, 5) });
    myRenderer.renderPane(myMapPreviewFbo, previewRp);
  }
}

void wg_App::renderUI()
{
  myMapPreviewActiveThisFrame = false;
  if (myUiMetrics.generation != myUiLayoutGen ||
      std::abs(myUiMetrics.fontSize - ImGui::GetFontSize()) > 0.1f) {
    recomputeUiLayoutMetrics();
  }
  drawMainMenuBar();
  if (myShowToolbar) drawToolbar();
  drawDockSpaceAndPanes();
  if (myShowControlPanel) {
    bool prevShowCP = myShowControlPanel;
    drawControlPanel();
    if (prevShowCP && !myShowControlPanel) {
      setControlPanelVisible(false);
    }
  }
  drawStatusToast();
  drawFpsOverlay();
  drawModals();
}

void wg_App::seedTablePinLocation(DisplayPane& pane)
{
  double lat = pane.camera.latDeg();
  double lon = pane.camera.lonDeg();
  if (pane.table2D.hasTrackedCell) {
    const ProductLayer* tableLayer = nullptr;
    if (const LoadedProduct* lp = findPaneTableProduct(pane, &tableLayer)) {
      const int tableLayerIdx = tableLayer ? tableLayer->heightLayerIdx : 0;
      double cellLat = 0.0, cellLon = 0.0;
      if (productCellToLatLon(*lp, pane.table2D.trackedRow, pane.table2D.trackedCol,
                              pane.flatProjection, cellLat, cellLon, nullptr, tableLayerIdx)) {
        lat = cellLat;
        lon = cellLon;
      }
    }
  }
  pane.table2D.pinLat = std::clamp(lat, -90.0, 90.0);
  pane.table2D.pinLon = std::clamp(lon, -180.0, 180.0);
  pane.table2D.hasPinLocation = true;
}

void wg_App::drawFpsOverlay()
{
  if (!myGuiPrefs.showFpsOverlay) return;

  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(
    ImVec2(vp->WorkPos.x + vp->WorkSize.x - 10.0f, vp->WorkPos.y + vp->WorkSize.y - 10.0f),
    ImGuiCond_Always, ImVec2(1.0f, 1.0f));
  ImGui::SetNextWindowBgAlpha(0.82f);

  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                           ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                           ImGuiWindowFlags_NoDocking;

  const float fps = ImGui::GetIO().Framerate;
  const float ms = (fps > 0.1f) ? (1000.0f / fps) : 0.0f;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ImGui::GetStyle().FrameRounding);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(8.0f * myUiMetrics.textScale, 4.0f * myUiMetrics.textScale));
  if (ImGui::Begin("##wg_fps_hud", nullptr, flags)) {
    ImGui::Text("%.1f FPS (%.2f ms)", fps, ms);
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

void wg_App::selectCameraBookmark(int idx)
{
  if (idx >= 0 && idx < static_cast<int>(myCameraBookmarks.size())) {
    mySelectedCameraViewIdx = idx;
    std::snprintf(myCameraViewNameBuf, sizeof(myCameraViewNameBuf), "%s",
                  myCameraBookmarks[static_cast<size_t>(idx)].name.c_str());
  } else {
    mySelectedCameraViewIdx = -1;
    myCameraViewNameBuf[0] = '\0';
  }
}

bool wg_App::saveCameraBookmark(const DisplayPane& pane, const std::string& rawName)
{
  size_t first = 0;
  while (first < rawName.size() &&
         std::isspace(static_cast<unsigned char>(rawName[first]))) {
    ++first;
  }
  size_t last = rawName.size();
  while (last > first &&
         std::isspace(static_cast<unsigned char>(rawName[last - 1]))) {
    --last;
  }
  const std::string name = rawName.substr(first, last - first);
  if (name.empty()) return false;

  PrefCameraBookmark bm;
  bm.name = name;
  pane.camera.getCamera(bm.longitude, bm.latitude, bm.viewHeightKm, bm.rotateRad, bm.tiltRad);
  bm.flatProjection = pane.flatProjection && (bm.tiltRad < kFlatTiltThresholdRad);
  if (bm.flatProjection) {
    bm.rotateRad = 0.0;
    bm.tiltRad = 0.0;
  }

  for (size_t i = 0; i < myCameraBookmarks.size(); ++i) {
    if (myCameraBookmarks[i].name == name) {
      myCameraBookmarks[i] = std::move(bm);
      selectCameraBookmark(static_cast<int>(i));
      myStatusMessage = "Updated camera waypoint '" + name + "'";
      myStatusIsError = false;
      myStatusMessageTimer = 3.0f;
      return true;
    }
  }

  myCameraBookmarks.push_back(std::move(bm));
  selectCameraBookmark(static_cast<int>(myCameraBookmarks.size()) - 1);
  myStatusMessage = "Added camera waypoint '" + name + "'";
  myStatusIsError = false;
  myStatusMessageTimer = 3.0f;
  return true;
}

bool wg_App::removeCameraBookmark(int idx)
{
  if (idx < 0 || idx >= static_cast<int>(myCameraBookmarks.size())) return false;
  const std::string removedName = myCameraBookmarks[static_cast<size_t>(idx)].name;
  myCameraBookmarks.erase(myCameraBookmarks.begin() + idx);
  const int nextIdx = myCameraBookmarks.empty()
    ? -1
    : std::min(idx, static_cast<int>(myCameraBookmarks.size()) - 1);
  selectCameraBookmark(nextIdx);
  myStatusMessage = "Removed camera waypoint '" + removedName + "'";
  myStatusIsError = false;
  myStatusMessageTimer = 3.0f;
  return true;
}

bool wg_App::moveCameraBookmark(int idx, int delta)
{
  const int targetIdx = idx + delta;
  if (idx < 0 || idx >= static_cast<int>(myCameraBookmarks.size()) ||
      targetIdx < 0 || targetIdx >= static_cast<int>(myCameraBookmarks.size()) ||
      idx == targetIdx) {
    return false;
  }
  std::swap(myCameraBookmarks[static_cast<size_t>(idx)],
            myCameraBookmarks[static_cast<size_t>(targetIdx)]);
  mySelectedCameraViewIdx = targetIdx;
  return true;
}

void wg_App::applyCameraBookmark(DisplayPane& pane, const PrefCameraBookmark& bm)
{
  if (bm.flatProjection && bm.tiltRad < kFlatTiltThresholdRad) {
    pane.camera.goToLocation(bm.longitude, bm.latitude, bm.viewHeightKm, 0.0, 0.0);
    setPaneFlatProjection(pane, true);
  } else {
    pane.flatProjection = false;
    pane.camera.setFlatProjection(false);
    pane.camera.goToLocation(bm.longitude, bm.latitude, bm.viewHeightKm,
                             std::max(0.0, bm.rotateRad),
                             std::max(0.0, bm.tiltRad));
    syncOtherCameras(pane);
  }
}

} // namespace w2sdl
