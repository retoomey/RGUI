#include "rgApp.h"

#include <algorithm>
#include <cmath>

namespace w2sdl
{

void wg_App::addProductToPane(DisplayPane& pane, const std::string& sourceName,
                              const std::string& productName, const std::string& preferredSubtype)
{
  const std::string cat = preferredSubtype.empty() ? "default" : preferredSubtype;
  showProductInPane(pane, sourceName, productName, cat, "default");
}

void wg_App::showProductInPane(DisplayPane& pane, const std::string& sourceName,
                               const std::string& productName, const std::string& category,
                               const std::string& timeStr)
{
  RecordEntry rec;
  bool found = false;
  if (timeStr.empty() || timeStr == "default") {
    if (pane.hasSimTime) {
      found = myData.findMostCurrentRecordAt(sourceName, productName, category, pane.simTime, rec);
    }
    if (!found) {
      found = myData.findRecordByTimeStr(sourceName, productName, category, "default", rec);
    }
  } else {
    found = myData.findRecordByTimeStr(sourceName, productName, category, timeStr, rec);
  }
  if (!found) {
    return;
  }

  for (size_t i = 0; i < pane.products.size(); ++i) {
    if (pane.products[i].sourceName == sourceName && pane.products[i].productName == productName) {
      selectProductInPane(pane, static_cast<int>(i));
      gotoRecord(pane, static_cast<int>(i), rec, NavKind::Time);
      return;
    }
  }

  ProductLayer pl;
  pl.sourceName = sourceName;
  pl.productName = productName;
  pl.visible = true;
  pl.opacity = std::clamp(myDisplayPrefs.defaultProductOpacity, 0.1f, 1.0f);
  pl.wantsGeoX = myData.productWantsGeoX(productName);
  pane.products.push_back(std::move(pl));
  const int newIdx = static_cast<int>(pane.products.size()) - 1;
  selectProductInPane(pane, newIdx);
  gotoRecord(pane, newIdx, rec, NavKind::Time);
}

void wg_App::removeSourceProductsFromPanes(const std::string& sourceName)
{
  myVolumeCache.clearForSource(myBackend, sourceName);
  for (auto& pane : myPanes) {
    std::string prevSelKey;
    if (pane.selectedProductIdx >= 0 && pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
      const auto& sp = pane.products[pane.selectedProductIdx];
      prevSelKey = sp.sourceName + "|" + sp.productName;
    }

    if (pane.slice.pinProduct && pane.slice.pinnedSourceName == sourceName) {
      unpinPaneToolsProduct(pane);
    }
    if (pane.slice.boundSourceName == sourceName) {
      pane.slice.volume.reset();
      pane.slice.lastSampledVolumeKey.clear();
    }

    pane.products.erase(
      std::remove_if(pane.products.begin(), pane.products.end(),
                     [&](const ProductLayer& pl) { return pl.sourceName == sourceName; }),
      pane.products.end());

    if (pane.products.empty()) {
      selectProductInPane(pane, -1);
    } else {
      int newIdx = 0;
      for (size_t i = 0; i < pane.products.size(); ++i) {
        if ((pane.products[i].sourceName + "|" + pane.products[i].productName) == prevSelKey) {
          newIdx = static_cast<int>(i);
          break;
        }
      }
      selectProductInPane(pane, newIdx);
    }
  }
}

void wg_App::releaseSourceRecordsInPanes(const std::string& sourceName)
{
  myVolumeCache.clearForSource(myBackend, sourceName);
  for (auto& pane : myPanes) {
    for (auto& pl : pane.products) {
      if (pl.sourceName == sourceName) {
        pl.currentRecord = RecordEntry{};
        pl.hasRecord = false;
      }
    }
    if (pane.slice.boundSourceName == sourceName) {
      pane.slice.volume.reset();
      pane.slice.lastSampledVolumeKey.clear();
    }
  }
}

void wg_App::rebindSourceProductsInPanes(const std::string& sourceName)
{
  const DataSource* src = myData.findSource(sourceName);
  if (!src || !src->connected) {
    removeSourceProductsFromPanes(sourceName);
    return;
  }

  for (auto& pane : myPanes) {
    const RgTime sim = effectivePaneSimTime(pane);
    for (auto& pl : pane.products) {
      if (pl.sourceName != sourceName) continue;
      RecordEntry rec;
      const std::string catKey = pl.subtype.empty() ? "default" : pl.subtype;
      if ((sim.getSecondsSinceEpoch() > 0 &&
           myData.findMostCurrentRecordAt(pl.sourceName, pl.productName, catKey, sim, rec)) ||
          myData.findInitialRecord(pl.sourceName, pl.productName, pl.subtype, rec)) {
        setLayerRecord(pl, rec);
      } else {
        pl.currentRecord = RecordEntry{};
        pl.hasRecord = false;
      }
    }
  }
}

void wg_App::validateSourceTabSelections(const std::string& sourceName)
{
  auto& st = mySourceTabStates[sourceName];
  const DataSource* reSrc = myData.findSource(sourceName);
  if (!reSrc || !reSrc->connected ||
      reSrc->products.find(st.selectedProduct) == reSrc->products.end()) {
    st.selectedProduct.clear();
    st.selectedCategory.clear();
    st.selectedTimeStr.clear();
    return;
  }

  if (!st.selectedCategory.empty()) {
    auto cats = myData.getCategoriesForProduct(sourceName, st.selectedProduct);
    bool catOk = false;
    for (const auto& c : cats) {
      if (c.category == st.selectedCategory) { catOk = true; break; }
    }
    if (!catOk) {
      st.selectedCategory.clear();
      st.selectedTimeStr.clear();
      return;
    }

    if (!st.selectedTimeStr.empty()) {
      const std::string subKey = (st.selectedCategory == "default") ? "" : st.selectedCategory;
      auto times = myData.getTimesForSubtype(sourceName, st.selectedProduct, subKey);
      bool timeOk = false;
      for (const auto& t : times) {
        if (t.timeStr == st.selectedTimeStr) { timeOk = true; break; }
      }
      if (!timeOk) {
        st.selectedTimeStr.clear();
      }
    }
  }
}

bool wg_App::reconnectSourceSafe(const std::string& sourceName)
{
  releaseSourceRecordsInPanes(sourceName);
  myData.clearCacheForSource(sourceName);
  const bool ok = myData.reconnectSource(sourceName);
  rebindSourceProductsInPanes(sourceName);
  validateSourceTabSelections(sourceName);
  return ok;
}

bool wg_App::setSourceHistorySafe(const std::string& sourceName, int historyMinutes)
{
  releaseSourceRecordsInPanes(sourceName);
  myData.clearCacheForSource(sourceName);
  const bool ok = myData.setSourceHistory(sourceName, historyMinutes);
  rebindSourceProductsInPanes(sourceName);
  validateSourceTabSelections(sourceName);
  return ok;
}

void wg_App::setLayerRecord(ProductLayer& layer, const RecordEntry& target)
{
  layer.currentRecord = target;
  layer.currentTime = target.time;
  layer.subtype = target.subtype;
  layer.hasRecord = !target.product.empty();
  layer.pendingCenterCamera = false;
  layer.lastSubTimeProductGen = 0;
  if (layer.hasRecord) {
    if (const LoadedProduct* lp = myData.requestProduct(layer.sourceName, layer.currentRecord)) {
      layer.expiryInterval = lp->expiryInterval;
      if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
        if (layer.hasTargetHeightKm) {
          layer.heightLayerIdx = lp->data.heightGrid->nearestLayerForHeightKm(layer.targetHeightKm);
        } else {
          const size_t k = lp->data.heightGrid->clampLayer(layer.heightLayerIdx);
          layer.heightLayerIdx = static_cast<int>(k);
          layer.targetHeightKm = lp->data.heightGrid->heightsKm[k];
          layer.hasTargetHeightKm = true;
        }
      } else if (lp->data.kind == RgProductData::Kind::TimeHeightGrid &&
                 lp->data.timeHeight && lp->data.timeHeight->valid()) {
        syncLayerSubTimeToLoaded(layer, lp);
      }
    }
  }
}

void wg_App::selectProductInPane(DisplayPane& pane, int idx)
{
  if (idx < 0 || idx >= static_cast<int>(pane.products.size())) {
    pane.selectedProductIdx = -1;
    for (auto& pl : pane.products) {
      pl.anotherIsExclusive = false;
      pl.sourceSelected = false;
      pl.productSelected = false;
    }
    return;
  }

  pane.selectedProductIdx = idx;
  auto& sel = pane.products[idx];
  sel.selectSeq = ++pane.nextSelectSeq;
  const bool selOnly = sel.only;
  const std::string selSource = sel.sourceName;
  const bool selGeoX = sel.wantsGeoX;

  for (size_t i = 0; i < pane.products.size(); ++i) {
    auto& pl = pane.products[i];
    if (static_cast<int>(i) == idx) {
      pl.anotherIsExclusive = false;
      pl.sourceSelected = true;
      pl.productSelected = true;
      pl.amLatestGeoX = pl.wantsGeoX;
    } else {
      pl.anotherIsExclusive = selOnly;
      pl.sourceSelected = (pl.sourceName == selSource);
      pl.productSelected = false;
      if (pl.sourceSelected && selGeoX) {
        pl.amLatestGeoX = false;
      }
    }
  }
}

void wg_App::setProductOnly(DisplayPane& pane, int idx, bool exclusive)
{
  if (idx < 0 || idx >= static_cast<int>(pane.products.size())) return;
  pane.products[idx].only = exclusive;
  selectProductInPane(pane, idx);
}

bool wg_App::shouldProductShow(const DisplayPane& pane, size_t idx) const
{
  if (idx >= pane.products.size()) return false;
  const auto& pl = pane.products[idx];
  if (!pl.hasRecord) return false;

  // 1. User 'Hide' flag always hides this product (even when 'Only' is set)
  if (!pl.visible) return false;

  // 2. Another selected product is in 'Only' mode
  if (pl.anotherIsExclusive) return false;

  // 3. Same-source geographic space-time conflict (only latest selected geoX product per source)
  if (!pl.productSelected && pl.wantsGeoX && !pl.amLatestGeoX) return false;

  // 4. Simulation time window: too new (future) or expired past expiryInterval
  const RgTime sim = effectivePaneSimTime(pane);
  if (sim.getSecondsSinceEpoch() > 0 && pl.currentTime.getSecondsSinceEpoch() > 0) {
    const LoadedProduct* lp = myData.getCachedProduct(pl.sourceName, pl.currentRecord);
    if (lp && lp->data.kind == RgProductData::Kind::TimeHeightGrid &&
        lp->data.timeHeight && lp->data.timeHeight->valid()) {
      const auto& th = *lp->data.timeHeight;
      const RgTime firstT = th.timeAt(0);
      const RgTime lastT = th.timeAt(static_cast<int>(th.numTimes) - 1);
      const RgTime winStart = (pl.currentTime < firstT) ? pl.currentTime : firstT;
      const RgTime winEnd = (pl.currentTime > lastT) ? pl.currentTime : lastT;
      if (sim < winStart) return false;
      const RgTimeDuration timeBehind = sim - winEnd;
      if (timeBehind > pl.expiryInterval) return false;
    } else {
      if (pl.currentTime > sim) return false;
      const RgTimeDuration timeBehind = sim - pl.currentTime;
      if (timeBehind > pl.expiryInterval) return false;
    }
  }

  return true;
}

void wg_App::gotoRecord(DisplayPane& pane, int layerIdx, const RecordEntry& target, NavKind kind)
{
  if (layerIdx < 0 || layerIdx >= static_cast<int>(pane.products.size())) return;
  if (target.product.empty()) return;

  pane.simTime = target.time;
  pane.hasSimTime = true;

  auto& leadLayer = pane.products[layerIdx];
  leadLayer.subTimeSnapMode = SubTimeSnapMode::Nearest;
  leadLayer.pendingSyncSubTimeOnLoad = false;
  leadLayer.targetSubTime = target.time;
  leadLayer.hasTargetSubTime = true;
  leadLayer.lastSubTimeProductGen = 0;
  setLayerRecord(leadLayer, target);

  const std::string reqSource = pane.products[layerIdx].sourceName;
  const std::string reqSub = pane.products[layerIdx].subtype;
  const bool isSubtypeNav = (kind != NavKind::Time);

  for (size_t i = 0; i < pane.products.size(); ++i) {
    if (static_cast<int>(i) == layerIdx) continue;
    auto& other = pane.products[i];

    bool matchedSub = false;
    if (isSubtypeNav && !reqSub.empty() && other.sourceName == reqSource) {
      const auto subs = myData.getSubtypesForProduct(other.sourceName, other.productName);
      if (std::find(subs.begin(), subs.end(), reqSub) != subs.end()) {
        other.subtype = reqSub;
        matchedSub = true;
      }
    }

    other.subTimeSnapMode = SubTimeSnapMode::Nearest;
    other.pendingSyncSubTimeOnLoad = false;
    other.targetSubTime = pane.simTime;
    other.hasTargetSubTime = true;
    other.lastSubTimeProductGen = 0;

    RecordEntry syncedRec;
    const std::string catKey = other.subtype.empty() ? "default" : other.subtype;
    if (myData.findMostCurrentRecordAt(other.sourceName, other.productName, catKey, pane.simTime, syncedRec)) {
      setLayerRecord(other, syncedRec);
    } else if (matchedSub) {
      // Newly matched subtype has all records in the future; bind earliest so subtype stays consistent
      auto times = myData.getTimesForSubtype(other.sourceName, other.productName, other.subtype);
      if (!times.empty()) {
        setLayerRecord(other, times.front());
      }
    } else if (other.hasRecord) {
      syncLayerSubTimeToLoaded(other, myData.getCachedProduct(other.sourceName, other.currentRecord));
    }
  }

  if (pane.syncGroup >= 0) {
    if (isSubtypeNav && !reqSub.empty()) {
      syncGroupSubtype(pane, reqSub, reqSource);
    }
    syncGroupTime(pane);
  }
}

void wg_App::stepSelectedLayerTime(DisplayPane& pane, int dir)
{
  if (pane.selectedProductIdx < 0 || pane.selectedProductIdx >= static_cast<int>(pane.products.size())) return;
  auto& layer = pane.products[pane.selectedProductIdx];
  NavInfo nav = myData.computeNavInfo(layer.sourceName, layer.productName, layer.subtype, layer.currentTime);

  if (layer.hasRecord) {
    if (const LoadedProduct* lp = myData.requestProduct(layer.sourceName, layer.currentRecord)) {
      if (lp->data.kind == RgProductData::Kind::TimeHeightGrid &&
          lp->data.timeHeight && lp->data.timeHeight->valid()) {
        syncLayerSubTimeToLoaded(layer, lp);
        const auto& th = *lp->data.timeHeight;
        const int count = static_cast<int>(th.numTimes);
        const int cur = static_cast<int>(th.clampTimeIndex(layer.subTimeIdx));
        const int stride = std::max(1, layer.subTimeStride);
        const RgTime curT = th.timeAt(cur);
        const bool syncOthers = pane.timeHeight.syncSubTime;

        if (dir < 0) {
          if (cur > 0) {
            setLayerSubTimeIndex(pane, pane.selectedProductIdx, std::max(0, cur - stride), syncOthers, true);
          } else if (nav.prevTime.valid) {
            gotoTimeHeightFile(pane, pane.selectedProductIdx, nav.prevTime.entry,
                               SubTimeSnapMode::LastBeforeOrEnd, curT);
          }
        } else if (dir == 1) {
          if (cur + 1 < count) {
            setLayerSubTimeIndex(pane, pane.selectedProductIdx, std::min(count - 1, cur + stride), syncOthers, true);
          } else if (nav.nextTime.valid) {
            gotoTimeHeightFile(pane, pane.selectedProductIdx, nav.nextTime.entry,
                               SubTimeSnapMode::FirstAfterOrStart, curT);
          }
        } else if (dir > 1) {
          if (nav.latestTime.valid && nav.latestTime.entry.time != layer.currentTime) {
            gotoTimeHeightFile(pane, pane.selectedProductIdx, nav.latestTime.entry,
                               SubTimeSnapMode::End, nav.latestTime.entry.time);
          } else if (cur + 1 < count) {
            setLayerSubTimeIndex(pane, pane.selectedProductIdx, count - 1, syncOthers, true);
          }
        }
        return;
      }
    }
  }

  if (dir < 0 && nav.prevTime.valid) {
    gotoRecord(pane, pane.selectedProductIdx, nav.prevTime.entry, NavKind::Time);
  } else if (dir == 1 && nav.nextTime.valid) {
    gotoRecord(pane, pane.selectedProductIdx, nav.nextTime.entry, NavKind::Time);
  } else if (dir > 1 && nav.latestTime.valid) {
    gotoRecord(pane, pane.selectedProductIdx, nav.latestTime.entry, NavKind::Time);
  }
}

void wg_App::stepSelectedLayerSubtype(DisplayPane& pane, int dir)
{
  if (pane.selectedProductIdx < 0 || pane.selectedProductIdx >= static_cast<int>(pane.products.size())) return;
  auto& layer = pane.products[pane.selectedProductIdx];

  if (layer.hasRecord) {
    if (const LoadedProduct* lp = myData.getCachedProduct(layer.sourceName, layer.currentRecord)) {
      if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid &&
          !lp->data.heightGrid->layers.empty()) {
        const auto& hg = *lp->data.heightGrid;
        const int n = static_cast<int>(hg.layers.size());
        const int cur = static_cast<int>(hg.clampLayer(layer.heightLayerIdx));
        const int stride = std::max(1, layer.heightLayerStride);
        if (dir > 0) {
          if (cur + 1 < n) {
            setLayerHeightIndex(pane, pane.selectedProductIdx, std::min(n - 1, cur + stride), true);
          }
        } else if (dir == -1) {
          if (cur > 0) {
            setLayerHeightIndex(pane, pane.selectedProductIdx, std::max(0, cur - stride), true);
          }
        } else if (dir < -1) {
          setLayerHeightIndex(pane, pane.selectedProductIdx, 0, true);
        }
        return;
      }
    }
  }

  NavInfo nav = myData.computeNavInfo(layer.sourceName, layer.productName, layer.subtype, layer.currentTime);
  if (dir > 0 && nav.nextSubtype.valid) {
    gotoRecord(pane, pane.selectedProductIdx, nav.nextSubtype.entry, NavKind::SubUp);
  } else if (dir == -1 && nav.prevSubtype.valid) {
    gotoRecord(pane, pane.selectedProductIdx, nav.prevSubtype.entry, NavKind::SubDown);
  } else if (dir < -1 && nav.baseSubtype.valid) {
    gotoRecord(pane, pane.selectedProductIdx, nav.baseSubtype.entry, NavKind::SubBase);
  }
}

RgTime wg_App::effectivePaneSimTime(const DisplayPane& pane) const
{
  return pane.hasSimTime ? pane.simTime : myData.globalLatestTime();
}

void wg_App::syncPaneToSelectedLayer(DisplayPane& pane)
{
  if (pane.selectedProductIdx < 0 || pane.selectedProductIdx >= static_cast<int>(pane.products.size())) {
    return;
  }
  auto& selLayer = pane.products[pane.selectedProductIdx];
  if (!selLayer.hasRecord) return;

  if (const LoadedProduct* lp = myData.requestProduct(selLayer.sourceName, selLayer.currentRecord)) {
    if (lp->data.kind == RgProductData::Kind::TimeHeightGrid &&
        lp->data.timeHeight && lp->data.timeHeight->valid()) {
      syncLayerSubTimeToLoaded(selLayer, lp);
      const int clamped = static_cast<int>(lp->data.timeHeight->clampTimeIndex(selLayer.subTimeIdx));
      setLayerSubTimeIndex(pane, pane.selectedProductIdx, clamped, true, true);
      return;
    }
  }

  gotoRecord(pane, pane.selectedProductIdx, selLayer.currentRecord, NavKind::Time);
}

void wg_App::centerCameraOnProduct(DisplayPane& pane, ProductLayer& layer)
{
  if (!layer.hasRecord) {
    layer.pendingCenterCamera = false;
    return;
  }
  const LoadedProduct* lp = myData.requestProduct(layer.sourceName, layer.currentRecord);
  if (!lp || !lp->data.isValid()) {
    if (myData.isProductLoading(layer.sourceName, layer.currentRecord)) {
      layer.pendingCenterCamera = true;
    }
    return;
  }
  layer.pendingCenterCamera = false;

  if (lp->data.kind == RgProductData::Kind::Radial && lp->data.radial) {
    const auto& loc = lp->data.radial->radarLocation;
    pane.camera.goToLocation(loc.lonDeg, loc.latDeg, 500.0, 0.0, 0.0);
  } else if (lp->data.kind == RgProductData::Kind::TimeHeightGrid && lp->data.timeHeight) {
    const auto& loc = lp->data.timeHeight->location;
    pane.camera.goToLocation(loc.lonDeg, loc.latDeg, 400.0, 0.0, 0.0);
  } else if (lp->data.kind == RgProductData::Kind::DataTable && lp->data.dataTable) {
    const auto& tab = *lp->data.dataTable;
    bool haveBounds = false;
    double minLat = 0.0, maxLat = 0.0, minLon = 0.0, maxLon = 0.0;
    for (size_t r = 0; r < tab.numRows; ++r) {
      double lat = 0.0, lon = 0.0, ht = 0.0;
      if (!tab.rowLatLonHeight(r, lat, lon, ht)) continue;
      if (!haveBounds) {
        minLat = maxLat = lat;
        minLon = maxLon = lon;
        haveBounds = true;
      } else {
        minLat = std::min(minLat, lat);
        maxLat = std::max(maxLat, lat);
        minLon = std::min(minLon, lon);
        maxLon = std::max(maxLon, lon);
      }
    }
    if (haveBounds) {
      const double latC = 0.5 * (minLat + maxLat);
      const double lonC = 0.5 * (minLon + maxLon);
      const double spanKm = std::max((maxLat - minLat) * 111.2,
                                     (maxLon - minLon) * 111.2 * std::max(0.2, std::cos(degToRad(latC))));
      pane.camera.goToLocation(lonC, latC, std::clamp(spanKm * 1.45, 180.0, 4000.0), 0.0, 0.0);
    } else {
      pane.camera.goToLocation(tab.origin.lonDeg, tab.origin.latDeg, 400.0, 0.0, 0.0);
    }
  } else if (const RgGridData* llg = lp->data.activeGrid(layer.heightLayerIdx)) {
    const double latNW = llg->origin.latDeg;
    const double lonNW = llg->origin.lonDeg;
    const double latSpan = static_cast<double>(llg->numLats) * llg->latSpacingDeg;
    const double lonSpan = static_cast<double>(llg->numLons) * llg->lonSpacingDeg;
    const double latC = latNW - 0.5 * latSpan;
    const double lonC = lonNW + 0.5 * lonSpan;
    const double spanKm = std::max(latSpan * 111.2, lonSpan * 111.2 * std::max(0.2, std::cos(degToRad(latC))));
    pane.camera.goToLocation(lonC, latC, std::clamp(spanKm * 1.35, 250.0, 4000.0), 0.0, 0.0);
  }
}

void wg_App::jumpToProductCenter(DisplayPane& pane, int layerIdx)
{
  if (layerIdx < 0 || layerIdx >= static_cast<int>(pane.products.size())) return;
  selectProductInPane(pane, layerIdx);
  syncPaneToSelectedLayer(pane);
  centerCameraOnProduct(pane, pane.products[layerIdx]);
  syncOtherCameras(pane);
}

SliceProbe& wg_App::sliceProbeForPane(const DisplayPane& pane)
{
  (void)pane;
  return myGlobalSliceProbe;
}

const SliceProbe& wg_App::sliceProbeForPane(const DisplayPane& pane) const
{
  (void)pane;
  return myGlobalSliceProbe;
}

void wg_App::retirePaneSliceResources(DisplayPane& pane)
{
  myRetiredFBOs.push_back(pane.slice.cappiFbo);
  pane.slice.cappiFbo = PaneFBO{};
  myRetiredFBOs.push_back(pane.slice.ppiFbo);
  pane.slice.ppiFbo = PaneFBO{};
  myRetiredFBOs.push_back(pane.isoChartFbo);
  pane.isoChartFbo = PaneFBO{};
  myRenderer.retireSliceGPU(pane.slice.vsliceGpu);
  myRenderer.retireSliceGPU(pane.slice.cappiGpu);
  myRenderer.retireIsoGPU(pane.isoGpu);
  myRenderer.retireTimeHeightGPU(pane.timeHeightGpu);
  pane.iso.clearMeshes();
  pane.slice.volume.reset();
  pane.slice.clearBuffers();
}

void wg_App::setPaneShowIsosurface(DisplayPane& pane, bool show)
{
  pane.iso.enabled = show;
  if (show) {
    if (!pane.iso.showChartPanel && !pane.iso.showWorldIso) {
      pane.iso.showChartPanel = true;
    }
    if (!pane.iso.boxInitialized) {
      if (pane.camera.heightKm() > 2500.0) {
        fitIsoBoxToVolume(pane);
      } else {
        fitIsoBoxToView(pane);
      }
    }
    pane.iso.markGridDirty();
  } else {
    pane.iso.dragging = false;
    pane.iso.activeHandle = IsoBoxHandle::None;
    pane.iso.hoveredHandle = IsoBoxHandle::None;
  }
}

void wg_App::fitIsoBoxToView(DisplayPane& pane)
{
  const double w = static_cast<double>(std::max(pane.fbo.width, 1));
  const double h = static_cast<double>(std::max(pane.fbo.height, 1));
  const double aspect = w / h;

  double latMin = 1e9, latMax = -1e9;
  double lonMin = 1e9, lonMax = -1e9;
  int hits = 0;
  static constexpr double kPts[4][2] = {
    { -0.45, -0.45 }, { 0.45, -0.45 }, { 0.45, 0.45 }, { -0.45, 0.45 }
  };
  for (const auto& p : kPts) {
    double lat = 0.0, lon = 0.0;
    if (pane.camera.screenToLatLon(p[0], p[1], aspect, lat, lon)) {
      latMin = std::min(latMin, lat);
      latMax = std::max(latMax, lat);
      lonMin = std::min(lonMin, lon);
      lonMax = std::max(lonMax, lon);
      ++hits;
    }
  }

  double cLat = pane.camera.latDeg();
  double cLon = pane.camera.lonDeg();
  double spanLat = 1.0;
  double spanLon = 1.0;
  if (hits >= 3 && latMax > latMin && lonMax > lonMin && (lonMax - lonMin) < 180.0) {
    cLat = 0.5 * (latMin + latMax);
    cLon = 0.5 * (lonMin + lonMax);
    spanLat = latMax - latMin;
    spanLon = lonMax - lonMin;
  } else {
    const double approx = std::clamp(pane.camera.heightKm() / 300.0, 0.4, 4.0);
    spanLat = approx;
    spanLon = approx;
  }

  spanLat = std::clamp(spanLat, 0.12, 6.0);
  spanLon = std::clamp(spanLon, 0.12, 6.0);
  pane.iso.minLat = std::clamp(cLat - 0.5 * spanLat, -89.0, 89.0 - spanLat);
  pane.iso.maxLat = pane.iso.minLat + spanLat;
  pane.iso.minLon = cLon - 0.5 * spanLon;
  pane.iso.maxLon = cLon + 0.5 * spanLon;
  while (pane.iso.minLon <= -180.0) { pane.iso.minLon += 360.0; pane.iso.maxLon += 360.0; }
  while (pane.iso.minLon > 180.0) { pane.iso.minLon -= 360.0; pane.iso.maxLon -= 360.0; }
  pane.iso.boxInitialized = true;
  pane.iso.markGridDirty();
}

void wg_App::fitIsoBoxToVSlice(DisplayPane& pane)
{
  const SliceProbe& probe = sliceProbeForPane(pane);
  if (probe.mode != VSliceMode::LineFinished) return;

  const double latLo = std::min(probe.startLat, probe.endLat);
  const double latHi = std::max(probe.startLat, probe.endLat);
  double dLon = probe.endLon - probe.startLon;
  while (dLon > 180.0) dLon -= 360.0;
  while (dLon < -180.0) dLon += 360.0;
  const double lonLo = (dLon >= 0.0) ? probe.startLon : probe.endLon;
  const double lonHi = lonLo + std::abs(dLon);

  const double padLat = std::max(0.10, 0.35 * (latHi - latLo));
  const double padLon = std::max(0.10, 0.35 * (lonHi - lonLo));
  pane.iso.minLat = std::clamp(latLo - padLat, -89.0, 88.8);
  pane.iso.maxLat = std::clamp(latHi + padLat, pane.iso.minLat + 0.08, 89.0);
  pane.iso.minLon = lonLo - padLon;
  pane.iso.maxLon = lonHi + padLon;
  pane.iso.minHeightKm = 0.5;
  pane.iso.maxHeightKm = std::max(1.0, probe.vsliceHeightKm);
  pane.iso.boxInitialized = true;
  pane.iso.markGridDirty();
}

void wg_App::fitIsoBoxToVolume(DisplayPane& pane)
{
  const ProductLayer* target = resolvePaneSliceTarget(pane);
  if (target) {
    if (const LoadedProduct* lp = myData.getCachedProduct(target->sourceName, target->currentRecord)) {
      if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
        const auto& hg = *lp->data.heightGrid;
        if (hg.numLats >= 2 && hg.numLons >= 2) {
          const double latA = hg.origin.latDeg;
          const double latB = hg.origin.latDeg - static_cast<double>(hg.numLats - 1) * hg.latSpacingDeg;
          const double lonA = hg.origin.lonDeg;
          const double lonB = hg.origin.lonDeg + static_cast<double>(hg.numLons - 1) * hg.lonSpacingDeg;
          pane.iso.minLat = std::clamp(std::min(latA, latB), -89.0, 88.9);
          pane.iso.maxLat = std::clamp(std::max(latA, latB), pane.iso.minLat + 0.06, 89.0);
          pane.iso.minLon = std::min(lonA, lonB);
          pane.iso.maxLon = std::max(lonA, lonB);
          if (!hg.heightsKm.empty()) {
            pane.iso.minHeightKm = std::max(0.0, static_cast<double>(hg.heightsKm.front()));
            pane.iso.maxHeightKm = std::max(pane.iso.minHeightKm + 0.5,
                                            static_cast<double>(hg.heightsKm.back()));
          }
          pane.iso.boxInitialized = true;
          pane.iso.markGridDirty();
          return;
        }
      }
    }
  }

  double cLat = pane.camera.latDeg();
  double cLon = pane.camera.lonDeg();
  double maxH = 16.0;
  if (pane.slice.volume) {
    maxH = std::max(2.0, pane.slice.volume->maxHeightKm);
    if (pane.slice.volume->hasRadarLoc) {
      const double dLat = std::abs(pane.camera.latDeg() - pane.slice.volume->radarLat);
      const double dLon = std::abs(pane.camera.lonDeg() - pane.slice.volume->radarLon);
      if (dLat > 3.5 || dLon > 3.5) {
        cLat = pane.slice.volume->radarLat;
        cLon = pane.slice.volume->radarLon;
      }
    }
  }
  pane.iso.minLat = std::clamp(cLat - 0.7, -89.0, 87.6);
  pane.iso.maxLat = pane.iso.minLat + 1.4;
  pane.iso.minLon = cLon - 0.7;
  pane.iso.maxLon = cLon + 0.7;
  pane.iso.minHeightKm = 0.5;
  pane.iso.maxHeightKm = maxH;
  pane.iso.boxInitialized = true;
  pane.iso.markGridDirty();
}

void wg_App::setPaneShowVerticalSlice(DisplayPane& pane, bool show)
{
  pane.slice.showVerticalSlice = show;
  if (show) {
    pane.slice.showSliceLine = true;
    pane.slice.showWorldVSlice = true;
    pane.slice.lastVSliceGeomGen = 0;
  } else {
    pane.slice.showSliceLine = false;
    pane.slice.showWorldVSlice = false;
  }
}

void wg_App::setPaneShowCappiView(DisplayPane& pane, bool show)
{
  pane.slice.showCappiView = show;
  if (show) {
    pane.slice.lastCappiGeomGen = 0;
  } else {
    pane.slice.showWorldCappi = false;
  }
}

void wg_App::pinPaneToolsProduct(DisplayPane& pane, const std::string& sourceName,
                                 const std::string& productName)
{
  pane.slice.pinProduct = true;
  pane.slice.pinnedSourceName = sourceName;
  pane.slice.pinnedProductName = productName;
}

void wg_App::unpinPaneToolsProduct(DisplayPane& pane)
{
  pane.slice.pinProduct = false;
  pane.slice.pinnedSourceName.clear();
  pane.slice.pinnedProductName.clear();
}

bool wg_App::isPaneToolsPinnedTo(const DisplayPane& pane, const ProductLayer& layer) const
{
  return pane.slice.pinProduct &&
         layer.sourceName == pane.slice.pinnedSourceName &&
         layer.productName == pane.slice.pinnedProductName;
}

const ProductLayer* wg_App::resolvePaneSliceTarget(const DisplayPane& pane) const
{
  if (pane.slice.pinProduct && !pane.slice.pinnedSourceName.empty() && !pane.slice.pinnedProductName.empty()) {
    for (const auto& pl : pane.products) {
      if (pl.sourceName == pane.slice.pinnedSourceName && pl.productName == pane.slice.pinnedProductName) {
        return &pl;
      }
    }
    return nullptr;
  }

  if (pane.selectedProductIdx >= 0 && pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
    return &pane.products[pane.selectedProductIdx];
  }
  return nullptr;
}

const LoadedProduct* wg_App::resolvePaneLegendProduct(const DisplayPane& pane)
{
  if (!pane.showLegend) return nullptr;
  if (pane.selectedProductIdx < 0 ||
      pane.selectedProductIdx >= static_cast<int>(pane.products.size())) {
    return nullptr;
  }
  const size_t idx = static_cast<size_t>(pane.selectedProductIdx);
  if (!shouldProductShow(pane, idx)) return nullptr;
  const ProductLayer& pl = pane.products[idx];
  if (!pl.hasRecord) return nullptr;
  const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
  if (!lp || lp->data.kind != RgProductData::Kind::Radial || !lp->data.radial) return nullptr;
  if (lp->data.radial->numRadials == 0 || lp->data.radial->numGates == 0) return nullptr;
  return lp;
}

const LoadedProduct* wg_App::resolvePaneLatLonGridProduct(const DisplayPane& pane, int* outHeightLayerIdx)
{
  if (outHeightLayerIdx) *outHeightLayerIdx = 0;
  if (!pane.showLatLonGrid) return nullptr;
  if (pane.selectedProductIdx < 0 ||
      pane.selectedProductIdx >= static_cast<int>(pane.products.size())) {
    return nullptr;
  }
  const size_t idx = static_cast<size_t>(pane.selectedProductIdx);
  if (!shouldProductShow(pane, idx)) return nullptr;
  const ProductLayer& pl = pane.products[idx];
  if (!pl.hasRecord) return nullptr;
  const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
  if (!lp) return nullptr;
  const RgGridData* g = lp->data.activeGrid(pl.heightLayerIdx);
  if (!g || g->numLats == 0 || g->numLons == 0) return nullptr;
  if (outHeightLayerIdx) *outHeightLayerIdx = pl.heightLayerIdx;
  return lp;
}

void wg_App::setLayerHeightIndex(DisplayPane& pane, int layerIdx, int newHeightIdx, bool propagateToGroup)
{
  if (layerIdx < 0 || layerIdx >= static_cast<int>(pane.products.size())) return;
  auto& target = pane.products[layerIdx];
  if (!target.hasRecord) return;
  const LoadedProduct* lp = myData.requestProduct(target.sourceName, target.currentRecord);
  if (!lp || lp->data.kind != RgProductData::Kind::LatLonHeightGrid || !lp->data.heightGrid ||
      lp->data.heightGrid->layers.empty()) {
    return;
  }
  const auto& hg = *lp->data.heightGrid;
  const size_t clamped = hg.clampLayer(newHeightIdx);
  const double targetKm = static_cast<double>(hg.heightsKm[clamped]);
  target.heightLayerIdx = static_cast<int>(clamped);
  target.targetHeightKm = targetKm;
  target.hasTargetHeightKm = true;

  const std::string srcName = target.sourceName;
  for (size_t i = 0; i < pane.products.size(); ++i) {
    if (static_cast<int>(i) == layerIdx) continue;
    auto& other = pane.products[i];
    if (other.sourceName != srcName || !other.hasRecord) continue;
    if (const LoadedProduct* olp = myData.getCachedProduct(other.sourceName, other.currentRecord)) {
      if (olp->data.kind == RgProductData::Kind::LatLonHeightGrid && olp->data.heightGrid) {
        const int matched = olp->data.heightGrid->nearestLayerForHeightKm(targetKm);
        other.heightLayerIdx = matched;
        other.targetHeightKm = targetKm;
        other.hasTargetHeightKm = true;
      }
    }
  }

  if (propagateToGroup && pane.syncGroup >= 0) {
    syncGroupHeightLayer(pane, targetKm, srcName);
  }
}

void wg_App::syncLayerSubTimeToLoaded(ProductLayer& layer, const LoadedProduct* lp) const
{
  if (!lp || lp->data.kind != RgProductData::Kind::TimeHeightGrid ||
      !lp->data.timeHeight || !lp->data.timeHeight->valid()) {
    return;
  }
  const auto& th = *lp->data.timeHeight;
  if (layer.lastSubTimeProductGen == lp->generationId) {
    layer.subTimeIdx = static_cast<int>(th.clampTimeIndex(layer.subTimeIdx));
    return;
  }
  switch (layer.subTimeSnapMode) {
    case SubTimeSnapMode::End:
      layer.subTimeIdx = static_cast<int>(th.numTimes) - 1;
      break;
    case SubTimeSnapMode::FirstAfterOrStart:
      layer.subTimeIdx = layer.hasTargetSubTime ? th.firstTimeIndexAfter(layer.targetSubTime) : 0;
      break;
    case SubTimeSnapMode::LastBeforeOrEnd:
      layer.subTimeIdx = layer.hasTargetSubTime ? th.lastTimeIndexBefore(layer.targetSubTime)
                                                : (static_cast<int>(th.numTimes) - 1);
      break;
    case SubTimeSnapMode::Nearest:
    default:
      layer.subTimeIdx = layer.hasTargetSubTime ? th.nearestTimeIndexForTime(layer.targetSubTime)
                                                : static_cast<int>(th.clampTimeIndex(layer.subTimeIdx));
      break;
  }
  layer.targetSubTime = th.timeAt(layer.subTimeIdx);
  layer.hasTargetSubTime = true;
  layer.subTimeSnapMode = SubTimeSnapMode::Nearest;
  layer.lastSubTimeProductGen = lp->generationId;
}

TimeHeightStepInfo wg_App::computeTimeHeightStepInfo(const ProductLayer& layer, const NavInfo& nav) const
{
  TimeHeightStepInfo info;
  if (!layer.hasRecord) return info;
  const LoadedProduct* lp = myData.getCachedProduct(layer.sourceName, layer.currentRecord);
  if (!lp || lp->data.kind != RgProductData::Kind::TimeHeightGrid ||
      !lp->data.timeHeight || !lp->data.timeHeight->valid()) {
    return info;
  }
  const auto& th = *lp->data.timeHeight;
  info.active = true;
  info.count = static_cast<int>(th.numTimes);
  info.curIdx = static_cast<int>(th.clampTimeIndex(layer.subTimeIdx));
  info.stride = std::max(1, layer.subTimeStride);
  info.curSubTime = th.timeAt(info.curIdx);

  if (info.curIdx > 0) {
    info.canPrev = true;
    info.prevIsFileRollover = false;
    info.prevDisplayTime = th.timeAt(std::max(0, info.curIdx - info.stride));
  } else if (nav.prevTime.valid) {
    info.canPrev = true;
    info.prevIsFileRollover = true;
    info.prevDisplayTime = nav.prevTime.entry.time;
    if (const LoadedProduct* plp = myData.getCachedProduct(layer.sourceName, nav.prevTime.entry);
        plp && plp->data.kind == RgProductData::Kind::TimeHeightGrid &&
        plp->data.timeHeight && plp->data.timeHeight->valid()) {
      const auto& pth = *plp->data.timeHeight;
      info.prevDisplayTime = pth.timeAt(pth.lastTimeIndexBefore(info.curSubTime));
    }
  }

  if (info.curIdx + 1 < info.count) {
    info.canNext = true;
    info.nextIsFileRollover = false;
    info.nextDisplayTime = th.timeAt(std::min(info.count - 1, info.curIdx + info.stride));
  } else if (nav.nextTime.valid) {
    info.canNext = true;
    info.nextIsFileRollover = true;
    info.nextDisplayTime = nav.nextTime.entry.time;
    if (const LoadedProduct* nlp = myData.getCachedProduct(layer.sourceName, nav.nextTime.entry);
        nlp && nlp->data.kind == RgProductData::Kind::TimeHeightGrid &&
        nlp->data.timeHeight && nlp->data.timeHeight->valid()) {
      const auto& nth = *nlp->data.timeHeight;
      info.nextDisplayTime = nth.timeAt(nth.firstTimeIndexAfter(info.curSubTime));
    }
  }

  if (nav.latestTime.valid && nav.latestTime.entry.time != layer.currentTime) {
    info.canLatest = true;
    info.latestIsFileJump = true;
    info.latestDisplayTime = nav.latestTime.entry.time;
    if (const LoadedProduct* llp = myData.getCachedProduct(layer.sourceName, nav.latestTime.entry);
        llp && llp->data.kind == RgProductData::Kind::TimeHeightGrid &&
        llp->data.timeHeight && llp->data.timeHeight->valid()) {
      const auto& lth = *llp->data.timeHeight;
      info.latestDisplayTime = lth.timeAt(static_cast<int>(lth.numTimes) - 1);
    }
  } else if (info.curIdx + 1 < info.count) {
    info.canLatest = true;
    info.latestIsFileJump = false;
    info.latestDisplayTime = th.timeAt(info.count - 1);
  }

  return info;
}

void wg_App::gotoTimeHeightFile(DisplayPane& pane, int layerIdx, const RecordEntry& targetRec,
                                SubTimeSnapMode snapMode, const RgTime& refTime)
{
  if (layerIdx < 0 || layerIdx >= static_cast<int>(pane.products.size())) return;
  if (targetRec.product.empty()) return;

  auto& layer = pane.products[layerIdx];
  layer.subTimeSnapMode = snapMode;
  layer.targetSubTime = refTime;
  layer.hasTargetSubTime = true;
  layer.lastSubTimeProductGen = 0;
  layer.pendingSyncSubTimeOnLoad = true;
  setLayerRecord(layer, targetRec);

  if (const LoadedProduct* lp = myData.requestProduct(layer.sourceName, layer.currentRecord);
      lp && lp->data.kind == RgProductData::Kind::TimeHeightGrid &&
      lp->data.timeHeight && lp->data.timeHeight->valid()) {
    syncLayerSubTimeToLoaded(layer, lp);
    layer.pendingSyncSubTimeOnLoad = false;
    setLayerSubTimeIndex(pane, layerIdx, layer.subTimeIdx, pane.timeHeight.syncSubTime, true);
  } else {
    pane.simTime = targetRec.time;
    pane.hasSimTime = true;
  }
}

void wg_App::setLayerSubTimeIndex(DisplayPane& pane, int layerIdx, int newSubIdx,
                                  bool syncOtherProducts, bool propagateToGroup)
{
  if (layerIdx < 0 || layerIdx >= static_cast<int>(pane.products.size())) return;
  auto& target = pane.products[layerIdx];
  if (!target.hasRecord) return;
  const LoadedProduct* lp = myData.requestProduct(target.sourceName, target.currentRecord);
  if (!lp || lp->data.kind != RgProductData::Kind::TimeHeightGrid ||
      !lp->data.timeHeight || !lp->data.timeHeight->valid()) {
    return;
  }
  const auto& th = *lp->data.timeHeight;
  const size_t clamped = th.clampTimeIndex(newSubIdx);
  const RgTime subT = th.timeAt(static_cast<int>(clamped));
  target.subTimeIdx = static_cast<int>(clamped);
  target.targetSubTime = subT;
  target.hasTargetSubTime = true;
  target.lastSubTimeProductGen = lp->generationId;

  if (syncOtherProducts) {
    pane.simTime = subT;
    pane.hasSimTime = true;

    for (size_t i = 0; i < pane.products.size(); ++i) {
      if (static_cast<int>(i) == layerIdx) continue;
      auto& other = pane.products[i];
      other.targetSubTime = subT;
      other.hasTargetSubTime = true;
      other.lastSubTimeProductGen = 0;

      RecordEntry syncedRec;
      const std::string catKey = other.subtype.empty() ? "default" : other.subtype;
      if (myData.findMostCurrentRecordAt(other.sourceName, other.productName, catKey, subT, syncedRec)) {
        setLayerRecord(other, syncedRec);
      } else if (other.hasRecord) {
        syncLayerSubTimeToLoaded(other, myData.getCachedProduct(other.sourceName, other.currentRecord));
      }
    }

    if (propagateToGroup && pane.syncGroup >= 0) {
      syncGroupTime(pane);
    }
  }
}

void wg_App::syncGroupHeightLayer(const DisplayPane& sourcePane, double heightKm, const std::string& sourceName)
{
  if (sourcePane.syncGroup < 0 || sourcePane.syncGroup >= kNumSyncGroups) return;
  const SyncGroupPrefs& sg = mySyncGroups[sourcePane.syncGroup];
  if (!sg.syncSubtype && !sg.syncSources) return;

  const std::string filterSource = sg.syncSources ? std::string() : sourceName;
  for (auto& p : myPanes) {
    if (p.id == sourcePane.id || p.syncGroup != sourcePane.syncGroup) continue;
    for (auto& pl : p.products) {
      if (!filterSource.empty() && pl.sourceName != filterSource) continue;
      if (!pl.hasRecord) continue;
      const LoadedProduct* lp = myData.getCachedProduct(pl.sourceName, pl.currentRecord);
      if (lp && lp->data.kind == RgProductData::Kind::LatLonHeightGrid && lp->data.heightGrid) {
        pl.heightLayerIdx = lp->data.heightGrid->nearestLayerForHeightKm(heightKm);
        pl.targetHeightKm = heightKm;
        pl.hasTargetHeightKm = true;
      } else if (!lp) {
        pl.targetHeightKm = heightKm;
        pl.hasTargetHeightKm = true;
      }
    }
  }
}

SliceSupportStatus wg_App::evaluateProductSliceSupport(const ProductLayer& layer, std::string& outDetail) const
{
  if (!layer.hasRecord) {
    outDetail = "No record loaded for " + myData.getShortName(layer.productName);
    return SliceSupportStatus::NoProduct;
  }

  const LoadedProduct* lp = const_cast<wg_DataManager&>(myData).requestProduct(layer.sourceName, layer.currentRecord);
  if (!lp) {
    if (myData.isProductLoading(layer.sourceName, layer.currentRecord)) {
      outDetail = "Loading " + myData.getShortName(layer.productName) + "...";
      return SliceSupportStatus::Loading;
    }
    outDetail = "Vertical Slice unavailable for " + myData.getShortName(layer.productName);
    return SliceSupportStatus::Unsupported;
  }

  if (!lp->data.isValid()) {
    outDetail = "Vertical Slice unavailable for " + myData.getShortName(layer.productName);
    return SliceSupportStatus::Unsupported;
  }

  if (lp->data.kind == RgProductData::Kind::Radial) {
    outDetail.clear();
    return SliceSupportStatus::Supported;
  }

  if (lp->data.kind == RgProductData::Kind::LatLonHeightGrid) {
    if (lp->data.heightGrid && lp->data.heightGrid->layers.size() > 1) {
      outDetail.clear();
      return SliceSupportStatus::Supported;
    }
    outDetail = "Vertical Slice unavailable for single-layer grid " + myData.getShortName(layer.productName);
    return SliceSupportStatus::Unsupported;
  }

  if (lp->data.kind == RgProductData::Kind::LatLonGrid) {
    const auto subtypes = myData.getSubtypesForProduct(layer.sourceName, layer.productName);
    if (subtypes.size() > 1) {
      outDetail.clear();
      return SliceSupportStatus::Supported;
    }
    outDetail = "Vertical Slice unavailable for 2D grid " + myData.getShortName(layer.productName);
    return SliceSupportStatus::Unsupported;
  }

  if (lp->data.kind == RgProductData::Kind::TimeHeightGrid) {
    outDetail = "TimeHeightGrid is a 2D Time-Height profile (use the Time-Height chart).";
    return SliceSupportStatus::Unsupported;
  }

  if (lp->data.kind == RgProductData::Kind::DataTable) {
    outDetail = "DataTable is a tabular geo-feature product (use the Data Table view).";
    return SliceSupportStatus::Unsupported;
  }

  outDetail = "Vertical Slice unavailable for " + myData.getShortName(layer.productName);
  return SliceSupportStatus::Unsupported;
}

void wg_App::updatePaneSliceVolumeAndBuffers(DisplayPane& pane, double dtSec)
{
  SliceProbe& probe = sliceProbeForPane(pane);
  PaneSliceState& ps = pane.slice;

  const bool needAnyVolume = ps.needsVolume() || pane.iso.enabled;
  if (!needAnyVolume && !ps.showSliceLine) {
    ps.supportStatus = SliceSupportStatus::NoProduct;
    ps.statusDetail.clear();
    ps.boundSourceName.clear();
    ps.boundProductName.clear();
    ps.volume.reset();
    ps.volumeLoading = false;
    return;
  }

  const ProductLayer* target = resolvePaneSliceTarget(pane);
  if (!target) {
    ps.supportStatus = SliceSupportStatus::NoProduct;
    ps.statusDetail = ps.pinProduct ? "Pinned product is no longer in pane" : "Select a product to slice";
    ps.boundSourceName.clear();
    ps.boundProductName.clear();
    ps.volume.reset();
    ps.volumeLoading = false;
    return;
  }

  ps.boundSourceName = target->sourceName;
  ps.boundProductName = target->productName;
  ps.boundRecord = target->currentRecord;

  std::string detail;
  ps.supportStatus = evaluateProductSliceSupport(*target, detail);
  ps.statusDetail = std::move(detail);

  if (ps.supportStatus != SliceSupportStatus::Supported) {
    ps.volume.reset();
    ps.volumeLoading = false;
    return;
  }

  if (!needAnyVolume) {
    return;
  }

  if ((ps.showWorldCappi && !ps.showCappiView) && pane.fbo.width > 0 && pane.fbo.height > 0) {
    const double aspect = static_cast<double>(pane.fbo.width) / static_cast<double>(pane.fbo.height);
    ps.cappiCamera.goToLocation(pane.camera.lonDeg(), pane.camera.latDeg(), pane.camera.heightKm(), 0.0, 0.0);
    ps.cappiCamera.setFlatProjection(true);
    ps.updateCAPPIBoundsFromCamera(probe, ps.cappiCamera, aspect, pane.fbo.width, pane.fbo.height);
  }

  const bool wantSrm = probe.applySrm &&
                       isVelocityProductName(target->productName) &&
                       (probe.srmDirectionDeg != 0.0f || probe.srmSpeedMs != 0.0f);

  RgVolumeRequest req;
  req.sourceName = target->sourceName;
  req.currentRec = target->currentRecord;
  req.activeProductName = target->productName;
  req.useVirtualVolume = probe.useVirtualVolume;
  req.applySrm = wantSrm;
  req.srmSpeedMs = probe.srmSpeedMs;
  req.srmDirectionDeg = probe.srmDirectionDeg;

  std::string reqSig = target->sourceName + "|" + target->productName + "|" +
                       target->currentRecord.subtype + "|" + target->currentRecord.timeStr + "|" +
                       (probe.useVirtualVolume ? "V|" : "T|");
  if (wantSrm) {
    char srmBuf[64];
    std::snprintf(srmBuf, sizeof(srmBuf), "SRM:%.2f:%.2f|", probe.srmDirectionDeg, probe.srmSpeedMs);
    reqSig += srmBuf;
  }

  bool loading = false;
  bool failed = false;
  std::shared_ptr<const LoadedVolume> vol;
  if (const LoadedProduct* targetLp = myData.getCachedProduct(target->sourceName, target->currentRecord)) {
    if (targetLp->data.kind == RgProductData::Kind::LatLonHeightGrid && targetLp->data.heightGrid) {
      vol = myVolumeCache.getOrCreateFromHeightGrid(*targetLp, reqSig);
      failed = (vol == nullptr);
    }
  }
  if (!vol && !failed) {
    vol = myVolumeCache.requestVolume(myBackend, req, reqSig, loading, failed);
  }
  ps.volumeLoading = loading;

  if (failed) {
    ps.supportStatus = SliceSupportStatus::Unsupported;
    ps.statusDetail = "Volume unavailable for " + myData.getShortName(target->productName);
    ps.volume.reset();
    return;
  }

  if (!vol) {
    return;
  }

  const bool volChanged = (ps.volume != vol) ||
                          (ps.lastSampledVolumeKey != vol->cacheKey) ||
                          (ps.boundApplySrm != wantSrm);
  ps.volume = vol;
  ps.boundApplySrm = wantSrm;

  probe.maxHeightKm = std::max(probe.maxHeightKm, vol->maxHeightKm);
  probe.vsliceHeightKm = std::clamp(probe.vsliceHeightKm, probe.minHeightKm, probe.maxHeightKm);
  probe.cappiHeightKm = std::clamp(probe.cappiHeightKm, probe.minHeightKm, probe.maxHeightKm);

  const bool needVSlice = (ps.showVerticalSlice || ps.showWorldVSlice) &&
                          (volChanged || ps.lastVSliceGeomGen != probe.vsliceGeomGen || ps.lastOptionsGen != probe.optionsGen);
  const bool needCappi = (ps.showCappiView || ps.showWorldCappi) && ps.cappiBoxValid &&
                         (volChanged || ps.lastCappiGeomGen != probe.cappiGeomGen || ps.lastOptionsGen != probe.optionsGen);

  if (volChanged) {
    ps.lastSampledVolumeKey = vol->cacheKey;
  }
  if (needVSlice) {
    ps.vsliceBuf.meshDirty = true;
    if (probe.mode == VSliceMode::LineFinished) {
      ps.requestSampleAndRefine(probe, false);
    }
    ps.lastVSliceGeomGen = probe.vsliceGeomGen;
  }
  if (needCappi) {
    ps.cappiBuf.meshDirty = true;
    ps.requestSampleAndRefine(probe, true);
    ps.lastCappiGeomGen = probe.cappiGeomGen;
  }
  ps.lastOptionsGen = probe.optionsGen;

  VSliceHighlight highlight;
  if (ps.showLayerOverlay) {
    highlight = computePaneVSliceHighlight(pane);
  }
  const int hs = std::clamp(myDisplayPrefs.heightScale, 1, 20);
  ps.stepRefinement(probe, dtSec, 12.0);
  ps.rebuildMeshIfNeeded(probe, false, pane.flatProjection, hs, highlight);
  ps.rebuildMeshIfNeeded(probe, true, pane.flatProjection, hs);
  myRenderer.syncSliceGPU(ps.vsliceGpu, ps.vsliceBuf.texW, ps.vsliceBuf.texH,
                          ps.vsliceBuf.rgba, ps.vsliceBuf.texGen,
                          ps.vsliceBuf.mesh, ps.vsliceBuf.meshGen);
  myRenderer.syncSliceGPU(ps.cappiGpu, ps.cappiBuf.texW, ps.cappiBuf.texH,
                          ps.cappiBuf.rgba, ps.cappiBuf.texGen,
                          ps.cappiBuf.mesh, ps.cappiBuf.meshGen);

  if (pane.iso.enabled) {
    if (!pane.iso.boxInitialized) {
      if (pane.camera.heightKm() > 2500.0) {
        fitIsoBoxToVolume(pane);
      } else {
        fitIsoBoxToView(pane);
      }
    }
    pane.iso.updateForVolume(*vol, pane.flatProjection, hs);
    for (int k = 0; k < kMaxIsoSurfaces; ++k) {
      myRenderer.syncIsoSlotGPU(pane.isoGpu.slots[k], pane.iso.slots[k].mesh, pane.iso.slots[k].meshGen);
      myRenderer.syncIsoSlotGPU(pane.isoGpu.chartSlots[k], pane.iso.slots[k].chartMesh, pane.iso.slots[k].chartMeshGen);
    }
    myRenderer.syncIsoFloorGPU(pane.isoGpu, pane.iso.floorW, pane.iso.floorH,
                               pane.iso.floorRgba, pane.iso.floorTexGen);
    myRenderer.syncIsoBoxGPU(pane.isoGpu, pane.iso.boxLineVerts, pane.iso.boxMeshGen);
  }
}

void wg_App::syncOtherCameras(const DisplayPane& sourcePane)
{
  const int groupMode = (sourcePane.syncGroup >= 0 && sourcePane.syncGroup < kNumSyncGroups)
                          ? mySyncGroups[sourcePane.syncGroup].howToSyncCamera
                          : 0;
  if (groupMode == static_cast<int>(CameraSyncMode::None)) return;

  double lon, lat, ht, rot, tilt;
  sourcePane.camera.getCamera(lon, lat, ht, rot, tilt);
  for (auto& p : myPanes) {
    if (p.id == sourcePane.id) continue;
    const bool sameGroup = (sourcePane.syncGroup >= 0 && p.syncGroup == sourcePane.syncGroup);
    if (!sameGroup) continue;

    double tLon, tLat, tHt, tRot, tTilt;
    p.camera.getCamera(tLon, tLat, tHt, tRot, tTilt);
    switch (static_cast<CameraSyncMode>(groupMode)) {
      case CameraSyncMode::FullCamera:
        p.camera.goToLocation(lon, lat, ht, rot, tilt);
        p.flatProjection = sourcePane.flatProjection;
        p.camera.setFlatProjection(sourcePane.flatProjection);
        break;
      case CameraSyncMode::LatLonOnly:
        p.camera.goToLocation(lon, lat, tHt, tRot, tTilt);
        break;
      case CameraSyncMode::HeightOnly:
        p.camera.goToLocation(tLon, tLat, ht, tRot, tTilt);
        break;
      case CameraSyncMode::LatLonHeight:
        p.camera.goToLocation(lon, lat, ht, tRot, tTilt);
        break;
      case CameraSyncMode::None:
      default:
        break;
    }
  }
}

void wg_App::notifyPaneCompassMoving(DisplayPane& pane, bool isDrag, float holdSec)
{
  auto markPane = [&](DisplayPane& target) {
    if (isDrag) {
      target.compassMoving = true;
    } else {
      target.compassHoldSec = std::max(target.compassHoldSec, holdSec);
    }
  };

  markPane(pane);

  const int groupMode = (pane.syncGroup >= 0 && pane.syncGroup < kNumSyncGroups)
                          ? mySyncGroups[pane.syncGroup].howToSyncCamera
                          : 0;
  if (groupMode == static_cast<int>(CameraSyncMode::None)) return;

  for (auto& p : myPanes) {
    if (p.id == pane.id) continue;
    if (pane.syncGroup >= 0 && p.syncGroup == pane.syncGroup) {
      markPane(p);
    }
  }
}

void wg_App::setPaneFlatProjection(DisplayPane& pane, bool flat)
{
  pane.flatProjection = flat;
  pane.camera.setFlatProjection(flat);
  if (flat) {
    pane.camera.planView();
  }
  syncOtherCameras(pane);
}

void wg_App::checkAutoExitFlatOnTilt(DisplayPane& pane)
{
  if (pane.flatProjection && pane.camera.tiltRad() >= kFlatTiltThresholdRad) {
    pane.flatProjection = false;
    pane.camera.setFlatProjection(false);
  }
}

void wg_App::setPaneSyncGroup(DisplayPane& pane, int groupId)
{
  const int normalized = (groupId >= 0 && groupId < kNumSyncGroups) ? groupId : -1;
  if (pane.syncGroup == normalized) return;
  pane.syncGroup = normalized;
  if (normalized < 0) return;

  const SyncGroupPrefs& sg = mySyncGroups[normalized];
  for (const auto& other : myPanes) {
    if (other.id == pane.id || other.syncGroup != normalized) continue;
    double lon = 0.0, lat = 0.0, ht = 0.0, rot = 0.0, tilt = 0.0;
    other.camera.getCamera(lon, lat, ht, rot, tilt);
    double tLon = 0.0, tLat = 0.0, tHt = 0.0, tRot = 0.0, tTilt = 0.0;
    pane.camera.getCamera(tLon, tLat, tHt, tRot, tTilt);
    switch (static_cast<CameraSyncMode>(sg.howToSyncCamera)) {
      case CameraSyncMode::FullCamera:
        pane.camera.goToLocation(lon, lat, ht, rot, tilt);
        pane.flatProjection = other.flatProjection;
        pane.camera.setFlatProjection(other.flatProjection);
        break;
      case CameraSyncMode::LatLonOnly:
        pane.camera.goToLocation(lon, lat, tHt, tRot, tTilt);
        break;
      case CameraSyncMode::HeightOnly:
        pane.camera.goToLocation(tLon, tLat, ht, tRot, tTilt);
        break;
      case CameraSyncMode::LatLonHeight:
        pane.camera.goToLocation(lon, lat, ht, tRot, tTilt);
        break;
      case CameraSyncMode::None:
      default:
        break;
    }
    if (sg.syncTime && other.hasSimTime) {
      setPaneSimTime(pane, other.simTime, false);
    }
    break;
  }
}

void wg_App::setPaneShowReadout(DisplayPane& pane, bool enabled)
{
  pane.showReadout = enabled;
}

void wg_App::setPaneSimTime(DisplayPane& pane, const RgTime& targetTime, bool propagateToGroup)
{
  pane.simTime = targetTime;
  pane.hasSimTime = true;

  for (size_t i = 0; i < pane.products.size(); ++i) {
    auto& pl = pane.products[i];
    pl.subTimeSnapMode = SubTimeSnapMode::Nearest;
    pl.pendingSyncSubTimeOnLoad = false;
    pl.targetSubTime = targetTime;
    pl.hasTargetSubTime = true;
    pl.lastSubTimeProductGen = 0;
    RecordEntry rec;
    const std::string catKey = pl.subtype.empty() ? "default" : pl.subtype;
    if (myData.findMostCurrentRecordAt(pl.sourceName, pl.productName, catKey, targetTime, rec)) {
      setLayerRecord(pl, rec);
    } else if (!pl.hasRecord) {
      auto times = myData.getTimesForSubtype(pl.sourceName, pl.productName, pl.subtype);
      if (!times.empty()) {
        setLayerRecord(pl, times.front());
      }
    } else {
      syncLayerSubTimeToLoaded(pl, myData.getCachedProduct(pl.sourceName, pl.currentRecord));
    }
  }

  if (propagateToGroup && pane.syncGroup >= 0) {
    syncGroupTime(pane);
  }
}

void wg_App::syncGroupTime(const DisplayPane& sourcePane)
{
  if (sourcePane.syncGroup < 0 || sourcePane.syncGroup >= kNumSyncGroups) return;
  if (!mySyncGroups[sourcePane.syncGroup].syncTime) return;
  const RgTime target = effectivePaneSimTime(sourcePane);
  for (auto& p : myPanes) {
    if (p.id == sourcePane.id || p.syncGroup != sourcePane.syncGroup) continue;
    setPaneSimTime(p, target, false);
  }
}

void wg_App::syncGroupSubtype(const DisplayPane& sourcePane, const std::string& subtype, const std::string& sourceName)
{
  if (sourcePane.syncGroup < 0 || sourcePane.syncGroup >= kNumSyncGroups || subtype.empty()) return;
  const SyncGroupPrefs& sg = mySyncGroups[sourcePane.syncGroup];
  if (!sg.syncSubtype && !sg.syncSources) return;

  const std::string filterSource = sg.syncSources ? std::string() : sourceName;
  const RgTime sim = effectivePaneSimTime(sourcePane);
  for (auto& p : myPanes) {
    if (p.id == sourcePane.id || p.syncGroup != sourcePane.syncGroup) continue;
    for (auto& pl : p.products) {
      if (!filterSource.empty() && pl.sourceName != filterSource) continue;
      const auto subs = myData.getSubtypesForProduct(pl.sourceName, pl.productName);
      if (std::find(subs.begin(), subs.end(), subtype) == subs.end()) continue;
      pl.subtype = subtype;
      RecordEntry rec;
      if (myData.findMostCurrentRecordAt(pl.sourceName, pl.productName, subtype, sim, rec)) {
        setLayerRecord(pl, rec);
      } else {
        auto times = myData.getTimesForSubtype(pl.sourceName, pl.productName, subtype);
        if (!times.empty()) {
          setLayerRecord(pl, times.front());
        }
      }
    }
  }
}

} // namespace w2sdl
