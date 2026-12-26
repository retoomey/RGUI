#include "rgDataManager.h"
#include "rgPicking.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace w2sdl
{

namespace
{

std::string buildRecordCacheKey(const std::string& sourceName, const RecordEntry& entry)
{
  return sourceName + "|" + entry.product + "|" + entry.subtype + "|" + entry.timeStr;
}

const RecordEntry* findClosestInTime(const std::vector<RecordEntry>& vec,
                                     const RgTime& target,
                                     double maxWindowSec = 1e12)
{
  if (vec.empty()) return nullptr;
  auto it = std::lower_bound(vec.begin(), vec.end(), target,
                             [](const RecordEntry& r, const RgTime& t) {
                               return r.time < t;
                             });
  const RecordEntry* best = nullptr;
  double bestDiff = maxWindowSec;

  if (it != vec.end()) {
    const double diff = std::abs((it->time - target).seconds());
    if (diff <= bestDiff) {
      bestDiff = diff;
      best = &(*it);
    }
  }
  if (it != vec.begin()) {
    auto prev = std::prev(it);
    const double diff = std::abs((prev->time - target).seconds());
    if (diff <= bestDiff) {
      bestDiff = diff;
      best = &(*prev);
    }
  }
  return best;
}

} // namespace

wg_DataManager::wg_DataManager(IDataBackend& backend)
  : myBackend(backend)
{
  loadProdTextColors();
  loadProductInfo();
}

void wg_DataManager::loadProdTextColors()
{
  myTextStyles = myBackend.loadProdTextColors();
}

void wg_DataManager::loadProductInfo()
{
  myProductRules = myBackend.loadProductInfoRules();
}

bool wg_DataManager::productWantsGeoX(const std::string& productName) const
{
  for (const auto& rule : myProductRules) {
    if (rgWildcardMatch(rule.pattern, productName)) {
      return rule.wantsGeoX;
    }
  }
  return true;
}

std::string wg_DataManager::getShortName(const std::string& fullName) const
{
  auto it = myTextStyles.find(fullName);
  if (it != myTextStyles.end() && !it->second.abbrev.empty()) {
    return it->second.abbrev;
  }
  return fullName;
}

RgColor wg_DataManager::getProductTextColor(const std::string& fullName) const
{
  auto it = myTextStyles.find(fullName);
  if (it != myTextStyles.end()) {
    return it->second.color;
  }
  return RgColor(220, 220, 220, 255);
}

bool wg_DataManager::isProductHidden(const std::string& fullName) const
{
  auto it = myTextStyles.find(fullName);
  if (it != myTextStyles.end()) return it->second.hidden;
  return false;
}

void wg_DataManager::applySnapshot(DataSource& dst, const RgSourceSnapshot& snap)
{
  dst.url = snap.url;
  dst.historyMinutes = snap.historyMinutes;
  dst.connected = snap.connected;
  dst.statusText = snap.statusText;
  dst.lastSeenRevision = snap.revision;
  dst.products = snap.products;
  dst.latestTime = snap.latestTime;
  dst.totalRecords = snap.totalRecords;
}

bool wg_DataManager::addSource(const std::string& name, const std::string& urlStr, int historyMinutes)
{
  if (name.empty() || urlStr.empty()) return false;

  DataSource* existing = findSourceMut(name);
  if (!existing) {
    DataSource src;
    src.name = name;
    mySources.push_back(std::move(src));
    existing = &mySources.back();
  }
  existing->url = urlStr;
  existing->historyMinutes = std::max(0, historyMinutes);
  return reconnectSource(name);
}

bool wg_DataManager::reconnectSource(const std::string& name)
{
  DataSource* src = findSourceMut(name);
  if (!src) return false;

  src->products.clear();
  src->totalRecords = 0;
  src->latestTime = RgTime();
  src->connected = false;

  RgSourceSnapshot snap;
  const bool ok = myBackend.addOrReconnectSource(src->name, src->url, src->historyMinutes, snap);
  applySnapshot(*src, snap);
  return ok;
}

void wg_DataManager::disconnectSource(const std::string& name)
{
  DataSource* src = findSourceMut(name);
  if (!src) return;
  cancelRequestsForSource(name);
  RgSourceSnapshot snap;
  myBackend.disconnectSource(name, snap);
  applySnapshot(*src, snap);
}

bool wg_DataManager::setSourceHistory(const std::string& name, int historyMinutes)
{
  DataSource* src = findSourceMut(name);
  if (!src) return false;
  src->historyMinutes = std::max(0, historyMinutes);
  RgSourceSnapshot snap;
  const bool ok = myBackend.setSourceHistory(name, src->historyMinutes, snap);
  applySnapshot(*src, snap);
  return ok;
}

void wg_DataManager::removeSource(const std::string& name)
{
  clearCacheForSource(name);
  myBackend.removeSource(name);
  mySources.erase(
    std::remove_if(mySources.begin(), mySources.end(),
                   [&](const DataSource& s) { return s.name == name; }),
    mySources.end());
}

void wg_DataManager::removeAllSources()
{
  clearAllCache();
  myBackend.removeAllSources();
  mySources.clear();
}

void wg_DataManager::requestSourcePoll()
{
  myBackend.requestSourcePoll();
}

void wg_DataManager::applySourceSnapshots(const std::vector<RgSourceSnapshot>& updated, bool allowAddNew)
{
  for (const auto& snap : updated) {
    DataSource* src = findSourceMut(snap.name);
    if (!src && allowAddNew && !snap.name.empty()) {
      DataSource created;
      created.name = snap.name;
      mySources.push_back(std::move(created));
      src = &mySources.back();
    }
    if (src) {
      applySnapshot(*src, snap);
    }
  }
}

const DataSource* wg_DataManager::findSource(const std::string& name) const
{
  for (const auto& s : mySources) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

DataSource* wg_DataManager::findSourceMut(const std::string& name)
{
  for (auto& s : mySources) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

RgTime wg_DataManager::globalLatestTime() const
{
  RgTime latest;
  for (const auto& s : mySources) {
    if (s.latestTime > latest) latest = s.latestTime;
  }
  return latest;
}

bool wg_DataManager::findInitialRecord(const std::string& sourceName,
                                       const std::string& productName,
                                       const std::string& preferredSubtype,
                                       RecordEntry& outEntry) const
{
  if (!findSource(sourceName)) return false;
  return myBackend.findInitialRecord(sourceName, productName, preferredSubtype, outEntry);
}

NavInfo wg_DataManager::computeNavInfo(const std::string& sourceName,
                                       const std::string& productName,
                                       const std::string& subtype,
                                       const RgTime& currentTime) const
{
  NavInfo info;
  const DataSource* src = findSource(sourceName);
  if (!src) return info;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return info;
  const auto& cat = pit->second;

  auto sit = cat.bySubtype.find(subtype);
  if (sit != cat.bySubtype.end() && !sit->second.empty()) {
    const auto& vec = sit->second;
    size_t curIdx = 0;
    double bestDiff = 1e18;
    for (size_t i = 0; i < vec.size(); ++i) {
      const double d = std::abs((vec[i].time - currentTime).seconds());
      if (d < bestDiff) {
        bestDiff = d;
        curIdx = i;
      }
    }
    info.hasCurrent = true;
    info.current = vec[curIdx];

    if (curIdx > 0) {
      info.prevTime.valid = true;
      info.prevTime.entry = vec[curIdx - 1];
    }
    if (curIdx + 1 < vec.size()) {
      info.nextTime.valid = true;
      info.nextTime.entry = vec[curIdx + 1];
      info.latestTime.valid = true;
      info.latestTime.entry = vec.back();
    }
  }

  auto subIt = std::find(cat.subtypes.begin(), cat.subtypes.end(), subtype);
  int subIdx = (subIt != cat.subtypes.end()) ? static_cast<int>(subIt - cat.subtypes.begin()) : -1;

  auto fillSubtypeNav = [&](int targetIdx, NavResult& volRes, NavResult& latRes) {
    if (targetIdx < 0 || targetIdx >= static_cast<int>(cat.subtypes.size())) return;
    const std::string& targetSub = cat.subtypes[static_cast<size_t>(targetIdx)];
    auto it = cat.bySubtype.find(targetSub);
    if (it == cat.bySubtype.end() || it->second.empty()) return;
    const auto& vec = it->second;

    if (const RecordEntry* closest = findClosestInTime(vec, currentTime, 420.0)) {
      volRes.valid = true;
      volRes.entry = *closest;
    } else if (const RecordEntry* fallback = findClosestInTime(vec, currentTime)) {
      volRes.valid = true;
      volRes.entry = *fallback;
    }

    latRes.valid = true;
    latRes.entry = vec.back();
    const double ageDiff = std::abs((cat.latestTime - vec.back().time).seconds());
    latRes.isOld = (ageDiff > 420.0);
  };

  if (subIdx >= 0) {
    if (subIdx + 1 < static_cast<int>(cat.subtypes.size())) {
      fillSubtypeNav(subIdx + 1, info.nextSubtype, info.latestNextSubtype);
    }
    if (subIdx - 1 >= 0) {
      fillSubtypeNav(subIdx - 1, info.prevSubtype, info.latestPrevSubtype);
    }
  }
  if (!cat.subtypes.empty()) {
    fillSubtypeNav(0, info.baseSubtype, info.latestBaseSubtype);
  }

  return info;
}

std::vector<RecordEntry> wg_DataManager::getTimesForSubtype(const std::string& sourceName,
                                                              const std::string& productName,
                                                              const std::string& subtype) const
{
  const DataSource* src = findSource(sourceName);
  if (!src) return {};
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return {};
  auto sit = pit->second.bySubtype.find(subtype);
  if (sit == pit->second.bySubtype.end()) return {};
  return sit->second;
}

std::vector<std::string> wg_DataManager::getSubtypesForProduct(const std::string& sourceName,
                                                               const std::string& productName) const
{
  const DataSource* src = findSource(sourceName);
  if (!src) return {};
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return {};
  return pit->second.subtypes;
}

std::vector<CategoryRow> wg_DataManager::getCategoriesForProduct(const std::string& sourceName,
                                                                 const std::string& productName) const
{
  std::vector<CategoryRow> out;
  const DataSource* src = findSource(sourceName);
  if (!src || !src->connected) return out;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return out;

  const auto& cat = pit->second;
  for (const auto& sub : cat.subtypes) {
    auto sit = cat.bySubtype.find(sub);
    if (sit == cat.bySubtype.end() || sit->second.empty()) continue;
    const RecordEntry& latest = sit->second.back();
    CategoryRow row;
    row.category = sub.empty() ? "default" : sub;
    row.latestTimeStr = latest.timeStr;
    row.latestTime = latest.time;
    out.push_back(std::move(row));
  }
  return out;
}

bool wg_DataManager::findRecordByTimeStr(const std::string& sourceName,
                                         const std::string& productName,
                                         const std::string& category,
                                         const std::string& timeStr,
                                         RecordEntry& outEntry) const
{
  const DataSource* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  return myBackend.findRecordByTimeStr(sourceName, productName, category, timeStr, outEntry);
}

bool wg_DataManager::findMostCurrentRecordAt(const std::string& sourceName,
                                             const std::string& productName,
                                             const std::string& subtype,
                                             const RgTime& atTime,
                                             RecordEntry& outEntry) const
{
  const DataSource* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  return myBackend.findMostCurrentRecordAt(sourceName, productName, subtype, atTime, outEntry);
}

const LoadedProduct* wg_DataManager::getCachedProduct(const std::string& sourceName,
                                                        const RecordEntry& entry) const
{
  if (!entry.isData) return nullptr;
  const std::string key = buildRecordCacheKey(sourceName, entry);
  auto mapIt = myCacheMap.find(key);
  if (mapIt == myCacheMap.end()) return nullptr;
  return &(*mapIt->second);
}

bool wg_DataManager::isProductLoading(const std::string& sourceName, const RecordEntry& entry) const
{
  if (!entry.isData) return false;
  const std::string key = buildRecordCacheKey(sourceName, entry);
  return myInFlightByKey.find(key) != myInFlightByKey.end();
}

const LoadedProduct* wg_DataManager::requestProduct(const std::string& sourceName, const RecordEntry& entry)
{
  if (!entry.isData) return nullptr;
  const std::string key = buildRecordCacheKey(sourceName, entry);

  auto mapIt = myCacheMap.find(key);
  if (mapIt != myCacheMap.end()) {
    myCacheLru.splice(myCacheLru.begin(), myCacheLru, mapIt->second);
    return &(*myCacheLru.begin());
  }

  if (myInFlightByKey.find(key) != myInFlightByKey.end()) {
    return nullptr;
  }
  if (myFailedKeys.find(key) != myFailedKeys.end()) {
    return nullptr;
  }

  const RequestId reqId = myBackend.requestProduct(sourceName, entry);
  if (reqId != kInvalidRequestId) {
    myInFlightByKey[key] = reqId;
    myInFlightById[reqId] = InFlightProduct{key, sourceName};
  }
  return nullptr;
}

const LoadedProduct* wg_DataManager::onProductLoaded(RequestId reqId,
                                                     const std::string& sourceName,
                                                     const RecordEntry& entry,
                                                     bool ok,
                                                     RgProductData&& prodData)
{
  auto idIt = myInFlightById.find(reqId);
  if (idIt == myInFlightById.end()) {
    return nullptr;
  }

  const std::string key = idIt->second.key;
  myInFlightById.erase(idIt);
  myInFlightByKey.erase(key);

  if (!ok || !prodData.isValid()) {
    myFailedKeys[key] = sourceName;
    return nullptr;
  }

  auto existingIt = myCacheMap.find(key);
  if (existingIt != myCacheMap.end()) {
    myCacheLru.splice(myCacheLru.begin(), myCacheLru, existingIt->second);
    return &(*myCacheLru.begin());
  }

  LoadedProduct lp;
  lp.cacheKey = key;
  lp.sourceName = sourceName;
  lp.productName = entry.product;
  lp.subtype = entry.subtype;
  lp.time = entry.time;
  lp.vcp = prodData.vcp;
  lp.expiryInterval = prodData.expiryInterval;
  lp.colorMap = prodData.colorMap;
  lp.colorMapName = prodData.colorMapName;
  lp.colorMapUnitConv = prodData.colorMapUnitConv;
  lp.units = (lp.colorMap && !lp.colorMap->unit.empty())
               ? lp.colorMap->unit
               : prodData.rawUnits;
  lp.generationId = myNextGeneration++;
  lp.data = std::move(prodData);

  while (myCacheLru.size() >= myMaxCachedProducts && !myCacheLru.empty()) {
    const std::string& oldKey = myCacheLru.back().cacheKey;
    myCacheMap.erase(oldKey);
    myCacheLru.pop_back();
  }

  myCacheLru.push_front(std::move(lp));
  myCacheMap[key] = myCacheLru.begin();
  return &(*myCacheLru.begin());
}

void wg_DataManager::cancelRequestsForSource(const std::string& sourceName)
{
  for (auto it = myInFlightById.begin(); it != myInFlightById.end(); ) {
    if (it->second.sourceName == sourceName) {
      myBackend.cancelRequest(it->first);
      myInFlightByKey.erase(it->second.key);
      it = myInFlightById.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = myFailedKeys.begin(); it != myFailedKeys.end(); ) {
    if (it->second == sourceName) {
      it = myFailedKeys.erase(it);
    } else {
      ++it;
    }
  }
}

void wg_DataManager::cancelAllRequests()
{
  for (const auto& kv : myInFlightById) {
    myBackend.cancelRequest(kv.first);
  }
  myInFlightById.clear();
  myInFlightByKey.clear();
  myFailedKeys.clear();
}

void wg_DataManager::clearCacheForSource(const std::string& sourceName)
{
  cancelRequestsForSource(sourceName);
  for (auto it = myCacheLru.begin(); it != myCacheLru.end(); ) {
    if (it->sourceName == sourceName) {
      myCacheMap.erase(it->cacheKey);
      it = myCacheLru.erase(it);
    } else {
      ++it;
    }
  }
}

void wg_DataManager::clearAllCache()
{
  cancelAllRequests();
  myCacheMap.clear();
  myCacheLru.clear();
}

void wg_DataManager::setCacheCapacity(size_t cap)
{
  myMaxCachedProducts = std::clamp<size_t>(cap, 1, 1000);
  while (myCacheLru.size() > myMaxCachedProducts && !myCacheLru.empty()) {
    myCacheMap.erase(myCacheLru.back().cacheKey);
    myCacheLru.pop_back();
  }
}

bool wg_DataManager::sampleValue(const RgProductData& dt, double latDeg, double lonDeg,
                                 float& outVal, std::string& outFormatted,
                                 int heightLayerIdx) const
{
  outVal = static_cast<float>(RgConstants::MissingData);
  outFormatted.clear();

  if (dt.kind == RgProductData::Kind::Radial && dt.radial) {
    const auto& rs = *dt.radial;
    if (rs.numRadials == 0 || rs.numGates == 0 || rs.azimuths.empty()) return false;

    double distM = 0.0;
    double azDeg = 0.0;
    computeSphericalDistAz(rs.radarLocation.latDeg, rs.radarLocation.lonDeg,
                           latDeg, lonDeg, distM, azDeg);

    const double distFirstKm = rs.distToFirstGateM * 0.001;
    const double gateWKm = rs.gateWidthKm;
    if (gateWKm <= 1e-6) return false;

    const double cosElev = std::max(0.01, std::abs(rs.elevationCos));
    const double rangeKm = (distM * 0.001) / cosElev;
    if (rangeKm < distFirstKm) return false;
    const int gateIdx = static_cast<int>((rangeKm - distFirstKm) / gateWKm);
    if (gateIdx < 0 || static_cast<size_t>(gateIdx) >= rs.numGates) return false;

    double targetAzDeg = azDeg;
    while (targetAzDeg < 0.0) targetAzDeg += 360.0;
    while (targetAzDeg >= 360.0) targetAzDeg -= 360.0;

    int bestRad = -1;
    double bestAzDiff = 3.0;
    const size_t nAz = std::min(rs.numRadials, rs.azimuths.size());
    for (size_t i = 0; i < nAz; ++i) {
      double rAz = rs.azimuths[i];
      double diff = std::abs(rAz - targetAzDeg);
      if (diff > 180.0) diff = 360.0 - diff;
      if (diff < bestAzDiff) {
        bestAzDiff = diff;
        bestRad = static_cast<int>(i);
      }
    }
    if (bestRad < 0 || static_cast<size_t>(bestRad) >= rs.numRadials) return false;
    outVal = rs.valueAt(static_cast<size_t>(bestRad), static_cast<size_t>(gateIdx));
  } else if (const RgGridData* llg = dt.activeGrid(heightLayerIdx)) {
    outVal = static_cast<float>(llg->sampleLatLon(latDeg, lonDeg));
  } else {
    return false;
  }

  if (RgConstants::isMissing(outVal) || RgConstants::isUnavailable(outVal)) {
    outFormatted = "Missing";
    return true;
  }
  if (RgConstants::isRangeFolded(outVal)) {
    outFormatted = "Range Folded";
    return true;
  }
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.1f", outVal);
  outFormatted = buf;
  return true;
}

double wg_DataManager::standardRefractionHeightKm(const RgLLH& radarLoc,
                                                  double targetLatDeg,
                                                  double targetLonDeg,
                                                  double elevDeg)
{
  const double R1 = (4.0 / 3.0) * RgConstants::EarthRadiusKM;
  double distM = 0.0;
  double azDeg = 0.0;
  computeSphericalDistAz(radarLoc.latDeg, radarLoc.lonDeg,
                         targetLatDeg, targetLonDeg, distM, azDeg);
  const double elevRad = degToRad(elevDeg);
  const double r = (distM * 0.001) / std::max(0.01, std::cos(elevRad));
  return std::sqrt(r * r + R1 * R1 + 2.0 * r * R1 * std::sin(elevRad))
         - R1 + radarLoc.heightKm;
}

bool wg_DataManager::sampleReadout(const LoadedProduct& prod,
                                   double latDeg, double lonDeg, double heightKm,
                                   ProductReadoutSample& out,
                                   int heightLayerIdx) const
{
  out = ProductReadoutSample{};
  out.shortProductName = getShortName(prod.productName);
  if (!prod.data.isValid()) return false;

  double rawVal = RgConstants::MissingData;
  bool supported = false;

  if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
    const auto& rs = *prod.data.radial;
    if (rs.numRadials == 0 || rs.numGates == 0) return false;
    supported = true;
    const RgLLH& radarLoc = rs.radarLocation;
    const double elevDeg = rs.elevationDeg;
    double distM = 0.0;
    double azDeg = 0.0;
    computeSphericalDistAz(radarLoc.latDeg, radarLoc.lonDeg,
                           latDeg, lonDeg, distM, azDeg);
    const double elevRad = degToRad(elevDeg);
    const double rangeKm = (distM * 0.001) / std::max(0.01, std::cos(elevRad));

    out.hasAzRan = true;
    out.azDeg = azDeg;
    out.rangeKm = rangeKm;

    const double mslKm = standardRefractionHeightKm(radarLoc, latDeg, lonDeg, elevDeg);
    out.hasMslHeight = true;
    out.mslHeightKm = mslKm;
    if (std::abs(radarLoc.latDeg) > 1e-6 ||
        std::abs(radarLoc.lonDeg) > 1e-6 ||
        std::abs(radarLoc.heightKm) > 1e-6) {
      out.hasArlHeight = true;
      out.arlHeightKm = mslKm - radarLoc.heightKm;
    }

    double sampled = RgConstants::MissingData;
    int radNo = -1, gateNo = -1;
    if (rs.sampleAzRange(azDeg, rangeKm, sampled, radNo, gateNo)) {
      rawVal = sampled;
    }
  } else if (const RgGridData* llgPtr = prod.data.activeGrid(heightLayerIdx)) {
    supported = true;
    const auto& llg = *llgPtr;
    rawVal = llg.sampleLatLon(latDeg, lonDeg);
    const double gridHt = llg.origin.heightKm;
    out.hasMslHeight = true;
    out.mslHeightKm = (std::abs(gridHt) > 1e-6) ? gridHt : heightKm;
  }

  if (!supported) return false;

  std::string dispUnits = prod.units;
  if (prod.colorMap) {
    if (!prod.colorMap->unit.empty()) {
      dispUnits = prod.colorMap->unit;
    }
    out.backColor = prod.colorForRawValue(rawVal);
    out.backColor.a = 255;
  }

  if (RgConstants::isMissing(rawVal)) {
    out.isMissing = true;
    out.valueText = "missing";
    out.units.clear();
    out.backColor = RgColor(0, 0, 0, 255);
  } else if (RgConstants::isRangeFolded(rawVal)) {
    out.valueText = "RF";
    out.units = dispUnits;
  } else if (RgConstants::isUnavailable(rawVal)) {
    out.valueText = "unavail";
    out.units = dispUnits;
  } else if (prod.productName.rfind("HCA", 0) == 0) {
    const char* s = "Unknown";
    switch (static_cast<int>(rawVal)) {
      case 0: s = "No Data"; break;
      case 1: s = "Biological"; break;
      case 2: s = "Clutter"; break;
      case 3: s = "IceCrystals"; break;
      case 4: s = "Graupel"; break;
      case 5: s = "WetSnow"; break;
      case 6: s = "DrySnow"; break;
      case 7: s = "Rain"; break;
      case 8: s = "HeavyRain"; break;
      case 9: s = "BigDrops"; break;
      case 10: s = "Hail"; break;
      case 15: s = "RF"; break;
      default: s = "Unknown"; break;
    }
    out.valueText = s;
    out.units = dispUnits;
  } else {
    const double val = prod.toColorMapValue(rawVal);
    char buf[48];
    if (std::fabs(val) > 1.0) {
      std::snprintf(buf, sizeof(buf), "%0.2f", val);
    } else {
      std::snprintf(buf, sizeof(buf), "%0.5f", val);
    }
    out.valueText = buf;
    out.units = dispUnits;
  }

  out.valid = true;
  return true;
}

std::string wg_DataManager::formatTimeFull(const RgTime& t)
{
  if (t.getSecondsSinceEpoch() == 0) return "---- --/-- --:--:-- UTC";
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%04d %02d/%02d %02d:%02d:%02d UTC",
                t.getYear(), t.getMonth(), t.getDay(),
                t.getHour(), t.getMinute(), t.getSecond());
  return buf;
}

std::string wg_DataManager::formatTimeHMS(const RgTime& t)
{
  if (t.getSecondsSinceEpoch() == 0) return "None";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
                t.getHour(), t.getMinute(), t.getSecond());
  return buf;
}

std::string wg_DataManager::formatTimeFile(const RgTime& t)
{
  if (t.getSecondsSinceEpoch() == 0) return "00000000-000000";
  return t.formatUTC("%Y%m%d-%H%M%S");
}

} // namespace w2sdl
