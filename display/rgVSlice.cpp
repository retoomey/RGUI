#include "rgVSlice.h"
#include "rgPicking.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace w2sdl
{

namespace
{

constexpr double kMinLineDegTol = 1e-7;

void clampLatLon(double& lat, double& lon)
{
  lat = std::clamp(lat, -89.4, 89.4);
  while (lon <= -180.0) lon += 360.0;
  while (lon > 180.0) lon -= 360.0;
}

double wrapDeltaLon(double dLon)
{
  while (dLon > 180.0) dLon -= 360.0;
  while (dLon < -180.0) dLon += 360.0;
  return dLon;
}

class RadialElevationVolume final : public VSliceVolume
{
public:
  struct Tilt
  {
    std::shared_ptr<RgRadialData> rs;
    double elevDeg = 0.0;
    double maxRangeKm = 0.0;
    double halfBwDeg = 0.6;
  };

  explicit RadialElevationVolume(std::vector<std::shared_ptr<RgRadialData>> slices)
  {
    for (auto& rs : slices) {
      if (!rs || rs->numRadials == 0 || rs->numGates == 0 || rs->values.empty()) continue;
      if (rs->azToRadialNum.empty()) {
        rs->buildAzimuthLUT(4);
      }
      Tilt t;
      t.rs = rs;
      t.elevDeg = rs->elevationDeg;
      const double minR = rs->distToFirstGateM * 0.001;
      const double gateW = rs->gateWidthKm;
      t.maxRangeKm = minR + static_cast<double>(rs->numGates) * gateW;
      if (!rs->beamWidths.empty() && rs->beamWidths[0] > 0.05f && rs->beamWidths[0] < 10.0f) {
        t.halfBwDeg = std::max(0.45, 0.55 * static_cast<double>(rs->beamWidths[0]));
      }
      myTilts.push_back(std::move(t));
    }

    std::sort(myTilts.begin(), myTilts.end(), [](const Tilt& a, const Tilt& b) {
      return a.elevDeg < b.elevDeg;
    });

    if (myTilts.empty()) return;

    const auto& rloc = myTilts.front().rs->radarLocation;
    myRadarLat = rloc.latDeg;
    myRadarLon = rloc.lonDeg;
    myRadarHeightKm = rloc.heightKm;
    myRadarOrigin = latLonHeightToECEF(myRadarLat, myRadarLon, myRadarHeightKm);
    myUz = myRadarOrigin.unit();
    myUx = Vec3d(0.0, 0.0, 1.0).cross(myUz).unit();
    myUy = myUz.cross(myUx);

    double maxTopKm = 20.0;
    for (const auto& t : myTilts) {
      const double top = myRadarHeightKm + t.maxRangeKm * std::sin(degToRad(std::max(0.0, t.elevDeg)));
      if (top > maxTopKm) maxTopKm = top;
    }
    myMaxHeightKm = std::clamp(maxTopKm, 10.0, 30.0);

    // Precompute O(1) elevation LUT mapped to [0, 90] deg with 0.01 deg resolution
    myElevTable.resize(kMaxElevBins);
    for (int i = 0; i < kMaxElevBins; ++i) {
      const double el = static_cast<double>(i) / static_cast<double>(kElevRes);
      ElevEntry entry;
      if (myTilts.size() == 1) {
        entry.lowIdx = 0;
        entry.highIdx = 0;
        entry.nearIdx = 0;
      } else {
        auto it = std::lower_bound(myTilts.begin(), myTilts.end(), el,
                                   [](const Tilt& t, double val) { return t.elevDeg < val; });
        if (it == myTilts.begin()) {
          entry.lowIdx = 0;
          entry.highIdx = 0;
          entry.nearIdx = 0;
        } else if (it == myTilts.end()) {
          const int last = static_cast<int>(myTilts.size()) - 1;
          entry.lowIdx = last;
          entry.highIdx = last;
          entry.nearIdx = last;
        } else {
          const int hi = static_cast<int>(std::distance(myTilts.begin(), it));
          const int lo = hi - 1;
          entry.lowIdx = lo;
          entry.highIdx = hi;
          const double dLo = std::abs(el - myTilts[lo].elevDeg);
          const double dHi = std::abs(myTilts[hi].elevDeg - el);
          entry.nearIdx = (dLo <= dHi) ? lo : hi;
        }
      }
      myElevTable[static_cast<size_t>(i)] = entry;
    }
  }

  bool empty() const { return myTilts.empty(); }
  double maxVolumeKmHeight() const override { return myMaxHeightKm; }

  double sample(double latDeg, double lonDeg, double heightKm, bool interpolate) const override
  {
    if (myTilts.empty()) return RgConstants::MissingData;

    const Vec3d p = latLonHeightToECEF(latDeg, lonDeg, heightKm);
    const Vec3d d = p - myRadarOrigin;
    const double east = d.dot(myUx);
    const double north = d.dot(myUy);
    const double up = d.dot(myUz);
    const double rH = std::hypot(east, north);
    const double rS = d.norm();
    if (rS <= 1e-6) return RgConstants::MissingData;

    const double elevDeg = radToDeg(std::atan2(up, rH));
    if (elevDeg < myTilts.front().elevDeg - myTilts.front().halfBwDeg ||
        elevDeg > myTilts.back().elevDeg + myTilts.back().halfBwDeg) {
      return RgConstants::MissingData;
    }

    double azDeg = radToDeg(std::atan2(east, north));
    if (azDeg < 0.0) azDeg += 360.0;
    if (azDeg >= 360.0) azDeg -= 360.0;

    const int lutIdx = std::clamp(static_cast<int>(elevDeg * kElevRes), 0, kMaxElevBins - 1);
    const ElevEntry entry = myElevTable[static_cast<size_t>(lutIdx)];

    auto sampleTilt = [&](int idx) -> double {
      const Tilt& t = myTilts[static_cast<size_t>(idx)];
      if (rS > t.maxRangeKm) return RgConstants::MissingData;
      double val = RgConstants::MissingData;
      int radNo = -1;
      int gateNo = -1;
      if (!t.rs->sampleAzRange(azDeg, rS, val, radNo, gateNo)) {
        return RgConstants::MissingData;
      }
      return val;
    };

    if (!interpolate || entry.lowIdx == entry.highIdx) {
      return sampleTilt(entry.nearIdx);
    }

    const double elLo = myTilts[static_cast<size_t>(entry.lowIdx)].elevDeg;
    const double elHi = myTilts[static_cast<size_t>(entry.highIdx)].elevDeg;
    const double span = elHi - elLo;
    if (span <= 1e-6) {
      return sampleTilt(entry.nearIdx);
    }

    const double vLo = sampleTilt(entry.lowIdx);
    const double vHi = sampleTilt(entry.highIdx);
    const bool goodLo = std::isfinite(vLo) && RgConstants::isGood(vLo);
    const bool goodHi = std::isfinite(vHi) && RgConstants::isGood(vHi);
    if (goodLo && goodHi) {
      const double f = std::clamp((elevDeg - elLo) / span, 0.0, 1.0);
      return vLo + f * (vHi - vLo);
    }
    const double nearDist = std::abs(elevDeg - myTilts[static_cast<size_t>(entry.nearIdx)].elevDeg);
    if (nearDist <= myTilts[static_cast<size_t>(entry.nearIdx)].halfBwDeg) {
      return (entry.nearIdx == entry.lowIdx) ? vLo : vHi;
    }
    return RgConstants::MissingData;
  }

private:
  static constexpr int kElevRes = 100;
  static constexpr int kMaxElevBins = 90 * kElevRes + 1;

  struct ElevEntry
  {
    int lowIdx = 0;
    int highIdx = 0;
    int nearIdx = 0;
  };

  std::vector<Tilt> myTilts;
  std::vector<ElevEntry> myElevTable;
  double myRadarLat = 0.0;
  double myRadarLon = 0.0;
  double myRadarHeightKm = 0.0;
  double myMaxHeightKm = 20.0;
  Vec3d myRadarOrigin;
  Vec3d myUx;
  Vec3d myUy;
  Vec3d myUz;
};

class LatLonHeightVolume final : public VSliceVolume
{
public:
  struct Level
  {
    std::shared_ptr<RgGridData> llg;
    double heightKm = 0.0;
  };

  explicit LatLonHeightVolume(std::vector<std::shared_ptr<RgGridData>> slices)
  {
    for (auto& g : slices) {
      if (!g || g->numLats == 0 || g->numLons == 0 || g->values.empty()) continue;
      Level lvl;
      lvl.llg = g;
      lvl.heightKm = g->origin.heightKm;
      myLevels.push_back(std::move(lvl));
    }
    std::sort(myLevels.begin(), myLevels.end(), [](const Level& a, const Level& b) {
      return a.heightKm < b.heightKm;
    });
    if (!myLevels.empty()) {
      myMaxHeightKm = std::max(1.0, myLevels.back().heightKm);
    }
  }

  bool empty() const { return myLevels.empty(); }
  double maxVolumeKmHeight() const override { return myMaxHeightKm; }

  double sample(double latDeg, double lonDeg, double heightKm, bool interpolate) const override
  {
    if (myLevels.empty()) return RgConstants::MissingData;
    if (myLevels.size() == 1) {
      if (std::abs(heightKm - myLevels[0].heightKm) > 1.0) {
        return RgConstants::MissingData;
      }
      return myLevels[0].llg->sampleLatLon(latDeg, lonDeg);
    }

    auto it = std::lower_bound(myLevels.begin(), myLevels.end(), heightKm,
                               [](const Level& lvl, double h) { return lvl.heightKm < h; });
    if (it == myLevels.begin()) {
      if (myLevels.front().heightKm - heightKm > 0.5) return RgConstants::MissingData;
      return myLevels.front().llg->sampleLatLon(latDeg, lonDeg);
    }
    if (it == myLevels.end()) {
      if (heightKm - myLevels.back().heightKm > 0.5) return RgConstants::MissingData;
      return myLevels.back().llg->sampleLatLon(latDeg, lonDeg);
    }

    const size_t hi = static_cast<size_t>(std::distance(myLevels.begin(), it));
    const size_t lo = hi - 1;
    const double hLo = myLevels[lo].heightKm;
    const double hHi = myLevels[hi].heightKm;
    if (!interpolate || std::abs(hHi - hLo) <= 1e-6) {
      const size_t nearIdx = (std::abs(heightKm - hLo) <= std::abs(hHi - heightKm)) ? lo : hi;
      return myLevels[nearIdx].llg->sampleLatLon(latDeg, lonDeg);
    }

    const double vLo = myLevels[lo].llg->sampleLatLon(latDeg, lonDeg);
    const double vHi = myLevels[hi].llg->sampleLatLon(latDeg, lonDeg);
    const bool goodLo = std::isfinite(vLo) && RgConstants::isGood(vLo);
    const bool goodHi = std::isfinite(vHi) && RgConstants::isGood(vHi);
    if (goodLo && goodHi) {
      const double f = std::clamp((heightKm - hLo) / (hHi - hLo), 0.0, 1.0);
      return vLo + f * (vHi - vLo);
    }
    const size_t nearIdx = (std::abs(heightKm - hLo) <= std::abs(hHi - heightKm)) ? lo : hi;
    return (nearIdx == lo) ? vLo : vHi;
  }

private:
  std::vector<Level> myLevels;
  double myMaxHeightKm = 20.0;
};

} // namespace

bool isVelocityProductName(const std::string& productName)
{
  std::string low;
  low.reserve(productName.size());
  for (char ch : productName) {
    low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  return (low.find("velocity") != std::string::npos) || (low == "srm") ||
         (low.find("srm_") == 0) || (low.find("vel") == 0);
}

bool evaluateRadialTiltHeightKm(const RgLLH& radarLoc, double elevationDeg,
                                double minRangeKm, double maxRangeKm,
                                double latDeg, double lonDeg,
                                double& outHeightKm)
{
  const double er = earthRadiusKm();
  const Vec3d rOrig = latLonHeightToECEF(radarLoc.latDeg, radarLoc.lonDeg, radarLoc.heightKm);
  const double R0 = rOrig.norm();
  const Vec3d uz = rOrig.unit();
  const Vec3d uP = latLonHeightToECEF(latDeg, lonDeg, 0.0).unit();
  const double gamma = std::acos(std::clamp(uP.dot(uz), -1.0, 1.0));
  const double elevRad = degToRad(elevationDeg);
  const double denom = std::cos(gamma + elevRad);
  if (denom <= 1e-6) return false;
  const double rangeKm = R0 * std::sin(gamma) / denom;
  if (rangeKm < minRangeKm || rangeKm > maxRangeKm) return false;
  outHeightKm = R0 * std::cos(elevRad) / denom - er;
  return std::isfinite(outHeightKm);
}

// ---------------------------------------------------------------------------
// LoadedVolume
// ---------------------------------------------------------------------------

bool LoadedVolume::sampleReadout(double latDeg, double lonDeg, double heightKm, bool interpolate,
                                 const std::string& displayProductName, const wg_DataManager& dm,
                                 ProductReadoutSample& out) const
{
  out = ProductReadoutSample{};
  if (!volume || !colorMap) return false;

  const std::string& prodStr = displayProductName.empty() ? productName : displayProductName;
  out.shortProductName = dm.getShortName(prodStr);

  const bool useInterp = interpolate && colorMap->canInterpolate;
  double rawVal = RgConstants::MissingData;
  try {
    rawVal = volume->sample(latDeg, lonDeg, heightKm, useInterp);
  } catch (...) {
    rawVal = RgConstants::MissingData;
  }

  std::string dispUnits = units;
  if (!colorMap->unit.empty()) dispUnits = colorMap->unit;
  out.backColor = colorForRawValue(rawVal);
  out.backColor.a = 255;

  if (hasRadarLoc) {
    const Vec3d origin = latLonHeightToECEF(radarLat, radarLon, radarHeightKm);
    const Vec3d uz = origin.unit();
    const Vec3d ux = Vec3d(0.0, 0.0, 1.0).cross(uz).unit();
    const Vec3d uy = uz.cross(ux);
    const Vec3d target = latLonHeightToECEF(latDeg, lonDeg, radarHeightKm);
    const Vec3d d = target - origin;
    double azDeg = radToDeg(std::atan2(d.dot(ux), d.dot(uy)));
    if (azDeg < 0.0) azDeg += 360.0;
    out.hasAzRan = true;
    out.azDeg = azDeg;
    out.rangeKm = rgSurfaceDistanceKm(radarLat, radarLon, latDeg, lonDeg);
    out.hasMslHeight = true;
    out.mslHeightKm = heightKm;
    out.hasArlHeight = true;
    out.arlHeightKm = heightKm - radarHeightKm;
  } else {
    out.hasMslHeight = true;
    out.mslHeightKm = heightKm;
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
  } else if (prodStr.rfind("HCA", 0) == 0) {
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
    const double val = colorMapUnitConv.apply(rawVal);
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

// ---------------------------------------------------------------------------
// wg_VolumeCache
// ---------------------------------------------------------------------------

void wg_VolumeCache::setCapacity(size_t cap)
{
  myCapacity = std::clamp<size_t>(cap, 1, 1000);
  while (myLru.size() > myCapacity && !myLru.empty()) {
    myMap.erase(myLru.back()->cacheKey);
    myLru.pop_back();
  }
}

std::shared_ptr<const LoadedVolume> wg_VolumeCache::requestVolume(IDataBackend& backend,
                                                                  const RgVolumeRequest& req,
                                                                  const std::string& reqSig,
                                                                  bool& outLoading,
                                                                  bool& outFailed)
{
  outLoading = false;
  outFailed = false;
  if (reqSig.empty()) {
    outFailed = true;
    return nullptr;
  }

  auto it = myMap.find(reqSig);
  if (it != myMap.end()) {
    myLru.splice(myLru.begin(), myLru, it->second);
    return *it->second;
  }

  if (myFailedSigs.find(reqSig) != myFailedSigs.end()) {
    outFailed = true;
    return nullptr;
  }

  if (myInFlightBySig.find(reqSig) != myInFlightBySig.end()) {
    outLoading = true;
    return nullptr;
  }

  const RequestId reqId = backend.requestVolume(req);
  if (reqId == kInvalidRequestId) {
    myFailedSigs[reqSig] = req.sourceName;
    outFailed = true;
    return nullptr;
  }

  myInFlightBySig[reqSig] = reqId;
  myInFlightById[reqId] = InFlightVolume{ reqSig, req.sourceName, req.activeProductName };
  outLoading = true;
  return nullptr;
}

void wg_VolumeCache::onVolumeLoaded(RequestId reqId, bool ok, bool unchanged, RgVolumeLoadResult&& res)
{
  auto idIt = myInFlightById.find(reqId);
  if (idIt == myInFlightById.end()) return;

  const InFlightVolume meta = std::move(idIt->second);
  myInFlightById.erase(idIt);
  myInFlightBySig.erase(meta.reqSig);

  if (!ok) {
    myFailedSigs[meta.reqSig] = meta.sourceName;
    return;
  }

  if (unchanged) {
    auto existingIt = myMap.find(meta.reqSig);
    if (existingIt != myMap.end()) {
      myLru.splice(myLru.begin(), myLru, existingIt->second);
    }
    return;
  }

  std::shared_ptr<VSliceVolume> newVol;
  if (!res.radialSlices.empty()) {
    auto ev = std::make_shared<RadialElevationVolume>(res.radialSlices);
    if (!ev->empty()) {
      newVol = ev;
    }
  } else if (!res.gridSlices.empty()) {
    auto lvg = std::make_shared<LatLonHeightVolume>(res.gridSlices);
    if (!lvg->empty()) {
      newVol = lvg;
    }
  }

  if (!newVol) {
    myFailedSigs[meta.reqSig] = meta.sourceName;
    return;
  }

  auto lv = std::make_shared<LoadedVolume>();
  lv->cacheKey = meta.reqSig;
  lv->volumeKey = std::move(res.volumeKey);
  lv->sourceName = meta.sourceName;
  lv->productName = meta.productName;
  lv->volume = std::move(newVol);
  lv->colorMap = std::move(res.colorMap);
  lv->colorMapUnitConv = res.colorMapUnitConv;
  lv->colorMapName = std::move(res.colorMapName);
  lv->rawUnit = std::move(res.rawUnit);
  lv->units = std::move(res.units);
  lv->radarLat = res.radarLat;
  lv->radarLon = res.radarLon;
  lv->radarHeightKm = res.radarHeightKm;
  lv->hasRadarLoc = res.hasRadarLoc;
  lv->maxHeightKm = std::max(1.0, lv->volume->maxVolumeKmHeight());
  lv->debugRecordLines = std::move(res.debugRecordLines);

  while (myLru.size() >= myCapacity && !myLru.empty()) {
    myMap.erase(myLru.back()->cacheKey);
    myLru.pop_back();
  }

  myLru.push_front(lv);
  myMap[meta.reqSig] = myLru.begin();
}

std::shared_ptr<const LoadedVolume> wg_VolumeCache::getOrCreateFromHeightGrid(
  const LoadedProduct& prod, const std::string& reqSig)
{
  if (reqSig.empty() || prod.data.kind != RgProductData::Kind::LatLonHeightGrid ||
      !prod.data.heightGrid || prod.data.heightGrid->layers.empty()) {
    return nullptr;
  }

  auto it = myMap.find(reqSig);
  if (it != myMap.end()) {
    myLru.splice(myLru.begin(), myLru, it->second);
    return *it->second;
  }

  const auto& hg = *prod.data.heightGrid;
  auto lvg = std::make_shared<LatLonHeightVolume>(hg.layers);
  if (lvg->empty()) {
    return nullptr;
  }

  auto lv = std::make_shared<LoadedVolume>();
  lv->cacheKey = reqSig;
  lv->volumeKey = reqSig;
  lv->sourceName = prod.sourceName;
  lv->productName = prod.productName;
  lv->volume = std::move(lvg);
  lv->colorMap = prod.colorMap;
  lv->colorMapUnitConv = prod.colorMapUnitConv;
  lv->colorMapName = prod.colorMapName;
  lv->rawUnit = prod.data.rawUnits;
  lv->units = (prod.colorMap && !prod.colorMap->unit.empty()) ? prod.colorMap->unit : prod.units;

  const auto& g0 = *hg.layers.front();
  lv->radarLat = g0.origin.latDeg - 0.5 * static_cast<double>(g0.numLats) * g0.latSpacingDeg;
  lv->radarLon = g0.origin.lonDeg + 0.5 * static_cast<double>(g0.numLons) * g0.lonSpacingDeg;
  lv->radarHeightKm = 0.0;
  lv->hasRadarLoc = true;
  lv->maxHeightKm = std::max(1.0, lv->volume->maxVolumeKmHeight());

  const std::string tStr = wg_DataManager::formatTimeFile(prod.time);
  lv->debugRecordLines.reserve(hg.layers.size());
  for (size_t k = 0; k < hg.layers.size(); ++k) {
    lv->debugRecordLines.push_back(prod.productName + " " + hg.formatLayerLabel(static_cast<int>(k), false) + " " + tStr);
  }

  while (myLru.size() >= myCapacity && !myLru.empty()) {
    myMap.erase(myLru.back()->cacheKey);
    myLru.pop_back();
  }
  myLru.push_front(lv);
  myMap[reqSig] = myLru.begin();
  return lv;
}

void wg_VolumeCache::clearForSource(IDataBackend& backend, const std::string& sourceName)
{
  for (auto it = myInFlightById.begin(); it != myInFlightById.end(); ) {
    if (it->second.sourceName == sourceName) {
      backend.cancelRequest(it->first);
      myInFlightBySig.erase(it->second.reqSig);
      it = myInFlightById.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = myFailedSigs.begin(); it != myFailedSigs.end(); ) {
    if (it->second == sourceName) {
      it = myFailedSigs.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = myLru.begin(); it != myLru.end(); ) {
    if ((*it)->sourceName == sourceName) {
      myMap.erase((*it)->cacheKey);
      it = myLru.erase(it);
    } else {
      ++it;
    }
  }
}

void wg_VolumeCache::clearAll(IDataBackend& backend)
{
  for (const auto& kv : myInFlightById) {
    backend.cancelRequest(kv.first);
  }
  myInFlightById.clear();
  myInFlightBySig.clear();
  myFailedSigs.clear();
  myMap.clear();
  myLru.clear();
}

// ---------------------------------------------------------------------------
// SliceProbe
// ---------------------------------------------------------------------------

void SliceProbe::resetLine()
{
  mode = VSliceMode::StartLine;
  draggingNewLine = false;
  activeHandle = VSliceControlHandle::None;
  hoveredHandle = VSliceControlHandle::None;
  dragOwnerPaneId = -1;
  touchVSliceGeom();
}

void SliceProbe::beginNewLine(double lat, double lon, int ownerPaneId)
{
  clampLatLon(lat, lon);
  startLat = endLat = lat;
  startLon = endLon = lon;
  draggingNewLine = true;
  activeHandle = VSliceControlHandle::End;
  dragOwnerPaneId = ownerPaneId;
  touchVSliceGeom();
}

void SliceProbe::orientVSlicePoints()
{
  const double dLon = wrapDeltaLon(endLon - startLon);
  if (dLon < 0.0) {
    std::swap(startLat, endLat);
    std::swap(startLon, endLon);
    switch (activeHandle) {
      case VSliceControlHandle::Start:   activeHandle = VSliceControlHandle::End; break;
      case VSliceControlHandle::End:     activeHandle = VSliceControlHandle::Start; break;
      case VSliceControlHandle::Rotate1: activeHandle = VSliceControlHandle::Rotate2; break;
      case VSliceControlHandle::Rotate2: activeHandle = VSliceControlHandle::Rotate1; break;
      default: break;
    }
  }
}

void SliceProbe::getVSliceControlPoints(Vec3d outEcef[5], bool flatMode) const
{
  (void)flatMode;
  constexpr double kLiftKm = 0.35;
  const double dLon = wrapDeltaLon(endLon - startLon);
  const double dLat = endLat - startLat;
  auto ptAt = [&](double t) -> Vec3d {
    double lat = startLat + dLat * t;
    double lon = startLon + dLon * t;
    clampLatLon(lat, lon);
    return latLonHeightToECEF(lat, lon, kLiftKm);
  };
  outEcef[0] = ptAt(0.0);
  outEcef[1] = ptAt(0.25);
  outEcef[2] = ptAt(0.50);
  outEcef[3] = ptAt(0.75);
  outEcef[4] = ptAt(1.0);
}

void SliceProbe::moveVSliceHandle(VSliceControlHandle handle, double targetLat, double targetLon)
{
  clampLatLon(targetLat, targetLon);
  const double dLon = wrapDeltaLon(endLon - startLon);
  const double midLat = 0.5 * (startLat + endLat);
  const double midLon = startLon + 0.5 * dLon;

  switch (handle) {
    case VSliceControlHandle::Start:
      startLat = targetLat;
      startLon = targetLon;
      orientVSlicePoints();
      break;
    case VSliceControlHandle::End:
      endLat = targetLat;
      endLon = targetLon;
      orientVSlicePoints();
      break;
    case VSliceControlHandle::Middle: {
      const double mLat = targetLat - midLat;
      const double mLon = wrapDeltaLon(targetLon - midLon);
      startLat += mLat;
      startLon += mLon;
      endLat += mLat;
      endLon += mLon;
      clampLatLon(startLat, startLon);
      clampLatLon(endLat, endLon);
      break;
    }
    case VSliceControlHandle::Rotate1:
    case VSliceControlHandle::Rotate2: {
      const double cosLat = std::max(0.15, std::cos(degToRad(midLat)));
      const double hx = 0.5 * dLon * cosLat;
      const double hy = 0.5 * (endLat - startLat);
      const double halfLen = std::hypot(hx, hy);

      double tx = wrapDeltaLon(targetLon - midLon) * cosLat;
      double ty = targetLat - midLat;
      if (handle == VSliceControlHandle::Rotate1) {
        tx = -tx;
        ty = -ty;
      }
      const double tLen = std::hypot(tx, ty);
      if (halfLen > kMinLineDegTol && tLen > kMinLineDegTol) {
        const double ux = tx / tLen;
        const double uy = ty / tLen;
        const double nDx = (ux * halfLen) / cosLat;
        const double nDy = uy * halfLen;
        startLat = midLat - nDy;
        startLon = midLon - nDx;
        endLat = midLat + nDy;
        endLon = midLon + nDx;
        clampLatLon(startLat, startLon);
        clampLatLon(endLat, endLon);
        orientVSlicePoints();
      }
      break;
    }
    case VSliceControlHandle::None:
      break;
  }
  touchVSliceGeom();
}

void SliceProbe::panVSliceOrtho(double dxPx, double dyPx, int viewW, int viewH, bool shiftDown)
{
  const double midLat = 0.5 * (startLat + endLat);
  const double cosLat = std::max(0.15, std::cos(degToRad(midLat)));
  const double dLon = wrapDeltaLon(endLon - startLon);
  const double dLat = endLat - startLat;
  const double spanKm = std::max(5.0, vsliceWidthKm());
  const double kmPerDegLat = 111.195;
  const double kmPerDegLon = kmPerDegLat * cosLat;

  const double vx = dLon * kmPerDegLon;
  const double vy = dLat * kmPerDegLat;
  const double vlen = std::hypot(vx, vy);
  if (vlen < 1e-6) return;

  const double tx = vx / vlen;
  const double ty = vy / vlen;
  const double nx = -ty;
  const double ny = tx;

  const double scaleKm = spanKm / std::max(100.0, static_cast<double>(std::max(viewW, viewH)));
  const double moveAlongKm = -dxPx * scaleKm;
  const double movePerpKm = shiftDown ? 0.0 : (dyPx * scaleKm);

  const double shiftKmX = tx * moveAlongKm + nx * movePerpKm;
  const double shiftKmY = ty * moveAlongKm + ny * movePerpKm;

  const double shiftLon = shiftKmX / kmPerDegLon;
  const double shiftLat = shiftKmY / kmPerDegLat;

  startLat += shiftLat;
  startLon += shiftLon;
  endLat += shiftLat;
  endLon += shiftLon;
  clampLatLon(startLat, startLon);
  clampLatLon(endLat, endLon);
  touchVSliceGeom();
}

void SliceProbe::zoomVSliceOrtho(double dyPx, bool shiftDown)
{
  if (shiftDown) {
    vsliceHeightKm = std::clamp(vsliceHeightKm - dyPx * 0.15, minHeightKm, maxHeightKm);
    touchVSliceGeom();
    return;
  }

  const double midLat = 0.5 * (startLat + endLat);
  const double dLon = wrapDeltaLon(endLon - startLon);
  const double midLon = startLon + 0.5 * dLon;
  const double curWidthKm = vsliceWidthKm();
  if (curWidthKm < 1e-3) return;

  const double factor = std::clamp(std::exp(dyPx * 0.008), 0.5, 1.5);
  double newHalfScale = 0.5 * factor;
  if (curWidthKm * factor < 2.0) {
    newHalfScale = 1.0 / curWidthKm;
  }
  const double halfDLat = (endLat - startLat) * newHalfScale;
  const double halfDLon = dLon * newHalfScale;
  startLat = midLat - halfDLat;
  startLon = midLon - halfDLon;
  endLat = midLat + halfDLat;
  endLon = midLon + halfDLon;
  clampLatLon(startLat, startLon);
  clampLatLon(endLat, endLon);
  touchVSliceGeom();
}

double SliceProbe::vsliceWidthKm() const
{
  double distM = 0.0, az = 0.0;
  computeSphericalDistAz(startLat, startLon, endLat, endLon, distM, az);
  return distM * 0.001;
}

bool SliceProbe::percentToVSliceLocation(double px, double py,
                                         double& outLat, double& outLon, double& outHeightKm) const
{
  if (mode != VSliceMode::LineFinished || vsliceWidthKm() < 0.05) return false;
  if (px < 0.0 || px > 1.0 || py < 0.0 || py > 1.0) return false;
  const double dLon = wrapDeltaLon(endLon - startLon);
  outLat = startLat + (endLat - startLat) * px;
  outLon = startLon + dLon * px;
  clampLatLon(outLat, outLon);
  outHeightKm = vsliceHeightKm * py;
  return true;
}

bool SliceProbe::vsliceLocationToPercent(double lat, double lon, double heightKm,
                                         double& outPx, double& outPy) const
{
  if (mode != VSliceMode::LineFinished || vsliceWidthKm() < 0.05) return false;
  const double dLat = endLat - startLat;
  const double dLon = wrapDeltaLon(endLon - startLon);
  const double denom = dLat * dLat + dLon * dLon;
  if (denom < 1e-12) return false;
  const double pLat = lat - startLat;
  const double pLon = wrapDeltaLon(lon - startLon);
  outPx = (pLat * dLat + pLon * dLon) / denom;
  outPy = (vsliceHeightKm > 1e-6) ? (heightKm / vsliceHeightKm) : 0.0;
  return (outPx >= 0.0 && outPx <= 1.0 && outPy >= 0.0 && outPy <= 1.0);
}

bool SliceProbe::intersectRayWithVSlicePlane(const Vec3d& rayOrigin, const Vec3d& rayDir,
                                             double& outLat, double& outLon, double& outHeightKm,
                                             Vec3d& outEcef, int heightScale) const
{
  if (mode != VSliceMode::LineFinished || vsliceWidthKm() < 0.05) return false;
  const Vec3d sp = latLonHeightToECEF(startLat, startLon, 0.0);
  const Vec3d ep = latLonHeightToECEF(endLat, endLon, 0.0);
  const Vec3d n = sp.cross(ep);
  const double nLen = n.norm();
  if (nLen < 1e-9) return false;
  const Vec3d unitN = n * (1.0 / nLen);
  const double denom = rayDir.dot(unitN);
  if (std::abs(denom) < 1e-6) return false;
  const double t = -rayOrigin.dot(unitN) / denom;
  if (t <= 0.0) return false;

  const Vec3d hit = rayOrigin + rayDir * t;
  const double er = earthRadiusKm();
  const double r = hit.norm();
  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));
  const double scaledHt = r - er;
  const double ht = scaledHt / hs;
  if (ht < 0.0 || ht > vsliceHeightKm) return false;

  double lat = 0.0, lon = 0.0;
  ecefToLatLon(hit, lat, lon);
  double px = 0.0, py = 0.0;
  if (!vsliceLocationToPercent(lat, lon, ht, px, py)) return false;

  outLat = lat;
  outLon = lon;
  outHeightKm = ht;
  outEcef = hit;
  return true;
}

void SliceProbe::setStormMotion(float dirDeg, float speedMs, bool enableSrm, bool englishUnits)
{
  srmDirectionDeg = dirDeg;
  srmSpeedMs = std::max(0.0f, speedMs);
  applySrm = enableSrm && (srmDirectionDeg != 0.0f || srmSpeedMs != 0.0f);
  syncStormMotionBuffers(englishUnits);
  touchOptions();
}

void SliceProbe::syncStormMotionBuffers(bool englishUnits)
{
  std::snprintf(srmDirBuf, sizeof(srmDirBuf), "%.1f", srmDirectionDeg);
  const float dispSpeed = englishUnits
                            ? static_cast<float>(srmSpeedMs / 0.5144444444444445)
                            : srmSpeedMs;
  std::snprintf(srmSpeedBuf, sizeof(srmSpeedBuf), "%.1f", dispSpeed);
}

// ---------------------------------------------------------------------------
// PaneSliceState
// ---------------------------------------------------------------------------

std::string PaneSliceState::activeDisplayProductName(const SliceProbe& probe, bool englishUnits) const
{
  if (boundProductName.empty()) return {};
  if (probe.applySrm && isVelocityProductName(boundProductName) &&
      (probe.srmDirectionDeg != 0.0f || probe.srmSpeedMs != 0.0f)) {
    char buf[96];
    if (englishUnits) {
      const float kt = static_cast<float>(probe.srmSpeedMs / 0.5144444444444445);
      std::snprintf(buf, sizeof(buf), "SRM (%.0f deg, %.1f kt)", probe.srmDirectionDeg, kt);
    } else {
      std::snprintf(buf, sizeof(buf), "SRM (%.0f deg, %.1f m/s)", probe.srmDirectionDeg, probe.srmSpeedMs);
    }
    return buf;
  }
  return boundProductName;
}

void PaneSliceState::updateCAPPIBoundsFromCamera(const SliceProbe& probe, const wg_Camera& cam,
                                                 double aspect, int viewW, int viewH)
{
  const double ndcCorners[4][2] = {
    {-1.0, 1.0}, {1.0, 1.0}, {-1.0, -1.0}, {1.0, -1.0}
  };
  double cornerLat[4] = {};
  double cornerLon[4] = {};
  bool allHit = true;
  for (int i = 0; i < 4; ++i) {
    if (!cam.screenToLatLon(ndcCorners[i][0], ndcCorners[i][1], aspect, cornerLat[i], cornerLon[i])) {
      allHit = false;
      break;
    }
  }

  double minLat = 0.0, maxLat = 0.0, minLon = 0.0, maxLon = 0.0;
  bool usedCorners = false;
  if (allHit) {
    minLat = cornerLat[0];
    maxLat = cornerLat[0];
    double minDLon = wrapDeltaLon(cornerLon[0] - cam.lonDeg());
    double maxDLon = minDLon;
    for (int i = 1; i < 4; ++i) {
      minLat = std::min(minLat, cornerLat[i]);
      maxLat = std::max(maxLat, cornerLat[i]);
      const double dLon = wrapDeltaLon(cornerLon[i] - cam.lonDeg());
      minDLon = std::min(minDLon, dLon);
      maxDLon = std::max(maxDLon, dLon);
    }
    if ((maxDLon - minDLon) > 1e-4 && (maxDLon - minDLon) < 90.0) {
      minLon = cam.lonDeg() + minDLon;
      maxLon = cam.lonDeg() + maxDLon;
      usedCorners = true;
    }
  }
  if (!usedCorners) {
    const double er = earthRadiusKm();
    const double halfV = radToDeg(std::atan(std::tan(degToRad(cam.fovDeg()) * 0.5) * cam.heightKm() / er));
    const double clampedV = std::clamp(halfV, 0.1, 25.0);
    const double cosLat = std::max(0.2, std::cos(degToRad(cam.latDeg())));
    const double clampedH = std::clamp((clampedV * std::max(aspect, 0.25)) / cosLat, 0.1, 25.0);
    minLat = std::clamp(cam.latDeg() - clampedV, -85.0, 85.0);
    maxLat = std::clamp(cam.latDeg() + clampedV, -85.0, 85.0);
    minLon = cam.lonDeg() - clampedH;
    maxLon = cam.lonDeg() + clampedH;
  }

  minLat = std::clamp(minLat, -85.0, 85.0);
  maxLat = std::clamp(maxLat, -85.0, 85.0);
  if (maxLat - minLat < 0.02) {
    const double mid = 0.5 * (minLat + maxLat);
    minLat = mid - 0.01;
    maxLat = mid + 0.01;
  }
  if (maxLon - minLon < 0.02) {
    const double mid = 0.5 * (minLon + maxLon);
    minLon = mid - 0.01;
    maxLon = mid + 0.01;
  }

  const bool changed = !cappiBoxValid ||
                       std::abs(minLat - cappiMinLat) > 1e-4 ||
                       std::abs(maxLat - cappiMaxLat) > 1e-4 ||
                       std::abs(minLon - cappiMinLon) > 1e-4 ||
                       std::abs(maxLon - cappiMaxLon) > 1e-4;
  if (changed) {
    cappiMinLat = minLat;
    cappiMaxLat = maxLat;
    cappiMinLon = minLon;
    cappiMaxLon = maxLon;
    cappiBoxValid = true;
    cappiBuf.meshDirty = true;
    cappiCameraIdleSec = 0.0;
    cappiPendingRefine = true;
    if (volume && volume->volume && volume->colorMap) {
      generateSampleNow(probe, true);
    }
    (void)viewW;
    (void)viewH;
  }
}

void PaneSliceState::requestSampleAndRefine(const SliceProbe& probe, bool isCAPPI)
{
  SliceBuffer& buf = isCAPPI ? cappiBuf : vsliceBuf;
  buf.needSample = true;
  buf.needRefine = true;
  if (volume && volume->volume && volume->colorMap) {
    generateSampleNow(probe, isCAPPI);
    if (isCAPPI) {
      cappiCameraIdleSec = 0.0;
      cappiPendingRefine = true;
    }
  }
}

void PaneSliceState::computeSliceRow(const SliceProbe& probe, bool isCAPPI,
                                     int row, int nx, int ny, uint8_t* outRowRgba) const
{
  if (!volume || !volume->volume || !volume->colorMap || nx <= 0 || ny <= 0) return;

  const RgColorMap& cm = *volume->colorMap;
  const bool useInterp = probe.interpolate && cm.canInterpolate;
  const VSliceVolume* vol = volume->volume.get();

  const double v = (static_cast<double>(row) + 0.5) / static_cast<double>(ny);

  if (!isCAPPI) {
    const double dLon = wrapDeltaLon(probe.endLon - probe.startLon);
    const double dLat = probe.endLat - probe.startLat;
    const double hKm = probe.vsliceHeightKm * (1.0 - v);
    for (int col = 0; col < nx; ++col) {
      const double u = (static_cast<double>(col) + 0.5) / static_cast<double>(nx);
      double lat = probe.startLat + dLat * u;
      double lon = probe.startLon + dLon * u;
      clampLatLon(lat, lon);
      const double val = vol->sample(lat, lon, hKm, useInterp);
      uint8_t* px = outRowRgba + static_cast<size_t>(col) * 4;
      if (RgConstants::isMissing(val)) {
        px[0] = 0; px[1] = 0; px[2] = 0;
        px[3] = probe.transparent ? 0 : 255;
      } else {
        const RgColor c = volume->colorForRawValue(val);
        px[0] = c.r; px[1] = c.g; px[2] = c.b;
        px[3] = (probe.transparent && c.a == 0) ? 0 : 255;
      }
    }
  } else {
    const double lat = cappiMaxLat - (cappiMaxLat - cappiMinLat) * v;
    const double latClamped = std::clamp(lat, -89.4, 89.4);
    const double lonSpan = cappiMaxLon - cappiMinLon;
    for (int col = 0; col < nx; ++col) {
      const double u = (static_cast<double>(col) + 0.5) / static_cast<double>(nx);
      double lon = cappiMinLon + lonSpan * u;
      while (lon <= -180.0) lon += 360.0;
      while (lon > 180.0) lon -= 360.0;
      const double val = vol->sample(latClamped, lon, probe.cappiHeightKm, useInterp);
      uint8_t* px = outRowRgba + static_cast<size_t>(col) * 4;
      if (RgConstants::isMissing(val)) {
        px[0] = 0; px[1] = 0; px[2] = 0;
        px[3] = probe.transparent ? 0 : 255;
      } else {
        const RgColor c = volume->colorForRawValue(val);
        px[0] = c.r; px[1] = c.g; px[2] = c.b;
        px[3] = (probe.transparent && c.a == 0) ? 0 : 255;
      }
    }
  }
}

void PaneSliceState::generateSampleNow(const SliceProbe& probe, bool isCAPPI)
{
  if (!volume || !volume->volume || !volume->colorMap) return;
  if (!isCAPPI && probe.vsliceWidthKm() < 0.05) return;
  if (isCAPPI && !cappiBoxValid) return;

  const int kSampleW = std::clamp(probe.sampleRes, 8, 200);
  const int kSampleH = std::clamp(probe.sampleRes, 8, 200);
  SliceBuffer& buf = isCAPPI ? cappiBuf : vsliceBuf;
  buf.texW = kSampleW;
  buf.texH = kSampleH;
  buf.rgba.resize(static_cast<size_t>(kSampleW) * static_cast<size_t>(kSampleH) * 4);
  for (int row = 0; row < kSampleH; ++row) {
    computeSliceRow(probe, isCAPPI, row, kSampleW, kSampleH,
                    buf.rgba.data() + static_cast<size_t>(row) * kSampleW * 4);
  }
  ++buf.texGen;
  buf.sampling = true;
  buf.refining = false;
  buf.needSample = false;
}

void PaneSliceState::startRefinement(const SliceProbe& probe, bool isCAPPI, int maxViewW, int maxViewH)
{
  if (!volume || !volume->volume || !volume->colorMap) return;
  if (!isCAPPI && (probe.mode != VSliceMode::LineFinished || probe.vsliceWidthKm() < 0.05)) return;
  if (isCAPPI && !cappiBoxValid) return;

  SliceBuffer& buf = isCAPPI ? cappiBuf : vsliceBuf;
  int tw = 320;
  int th = 240;
  if (!isCAPPI) {
    tw = std::clamp(static_cast<int>(std::ceil(probe.vsliceWidthKm() * 1.5)), 160, 400);
    th = 240;
  } else {
    tw = std::clamp(maxViewW > 0 ? maxViewW : 240, 120, 360);
    th = std::clamp(maxViewH > 0 ? maxViewH : 240, 120, 360);
  }

  buf.targetW = tw;
  buf.targetH = th;
  buf.refineRgba.assign(static_cast<size_t>(tw) * static_cast<size_t>(th) * 4, 0);

  if (buf.texW > 0 && buf.texH > 0 &&
      buf.rgba.size() >= static_cast<size_t>(buf.texW) * static_cast<size_t>(buf.texH) * 4) {
    for (int y = 0; y < th; ++y) {
      const int sy = std::clamp((y * buf.texH) / th, 0, buf.texH - 1);
      for (int x = 0; x < tw; ++x) {
        const int sx = std::clamp((x * buf.texW) / tw, 0, buf.texW - 1);
        const size_t srcIdx = (static_cast<size_t>(sy) * buf.texW + sx) * 4;
        const size_t dstIdx = (static_cast<size_t>(y) * tw + x) * 4;
        buf.refineRgba[dstIdx + 0] = buf.rgba[srcIdx + 0];
        buf.refineRgba[dstIdx + 1] = buf.rgba[srcIdx + 1];
        buf.refineRgba[dstIdx + 2] = buf.rgba[srcIdx + 2];
        buf.refineRgba[dstIdx + 3] = buf.rgba[srcIdx + 3];
      }
    }
  }

  buf.nextRefineRow = 0;
  buf.refining = true;
  buf.sampling = false;
  buf.needRefine = false;
}

void PaneSliceState::stepRefinement(const SliceProbe& probe, double dtSec, double budgetMs)
{
  if (!volume || !volume->volume || !volume->colorMap) return;

  cappiCameraIdleSec += dtSec;

  const bool vsliceDragging = probe.draggingNewLine || probe.draggingVSliceHeight ||
                              probe.draggingOrthoPan || probe.draggingOrthoZoom ||
                              probe.activeHandle != VSliceControlHandle::None;
  const bool cappiDragging = probe.draggingCAPPIHeight;

  if (vsliceBuf.needRefine && probe.mode == VSliceMode::LineFinished && !vsliceDragging) {
    startRefinement(probe, false, 400, 240);
  }
  if (cappiPendingRefine && cappiBoxValid && !cappiDragging && cappiCameraIdleSec >= 0.25) {
    cappiPendingRefine = false;
    startRefinement(probe, true, cappiFbo.width, cappiFbo.height);
  }

  if (!vsliceBuf.refining && !cappiBuf.refining) return;

  const auto startClock = std::chrono::steady_clock::now();
  int vRowsThisStep = 0;
  int cRowsThisStep = 0;
  bool turnCappi = false;

  while (vsliceBuf.refining || cappiBuf.refining) {
    if (turnCappi && cappiBuf.refining) {
      const int r = cappiBuf.nextRefineRow++;
      computeSliceRow(probe, true, r, cappiBuf.targetW, cappiBuf.targetH,
                      cappiBuf.refineRgba.data() + static_cast<size_t>(r) * cappiBuf.targetW * 4);
      ++cRowsThisStep;
      if (cappiBuf.nextRefineRow >= cappiBuf.targetH) {
        cappiBuf.texW = cappiBuf.targetW;
        cappiBuf.texH = cappiBuf.targetH;
        cappiBuf.rgba = cappiBuf.refineRgba;
        ++cappiBuf.texGen;
        cappiBuf.refining = false;
      }
    } else if (vsliceBuf.refining) {
      const int r = vsliceBuf.nextRefineRow++;
      computeSliceRow(probe, false, r, vsliceBuf.targetW, vsliceBuf.targetH,
                      vsliceBuf.refineRgba.data() + static_cast<size_t>(r) * vsliceBuf.targetW * 4);
      ++vRowsThisStep;
      if (vsliceBuf.nextRefineRow >= vsliceBuf.targetH) {
        vsliceBuf.texW = vsliceBuf.targetW;
        vsliceBuf.texH = vsliceBuf.targetH;
        vsliceBuf.rgba = vsliceBuf.refineRgba;
        ++vsliceBuf.texGen;
        vsliceBuf.refining = false;
      }
    }
    turnCappi = !turnCappi;

    const auto now = std::chrono::steady_clock::now();
    const double elapsedMs = std::chrono::duration<double, std::milli>(now - startClock).count();
    if (elapsedMs >= budgetMs) break;
  }

  if (vRowsThisStep > 0 && vsliceBuf.refining && (vsliceBuf.nextRefineRow % 32 == 0 || vRowsThisStep >= 32)) {
    vsliceBuf.texW = vsliceBuf.targetW;
    vsliceBuf.texH = vsliceBuf.targetH;
    vsliceBuf.rgba = vsliceBuf.refineRgba;
    ++vsliceBuf.texGen;
  }
  if (cRowsThisStep > 0 && cappiBuf.refining && (cappiBuf.nextRefineRow % 32 == 0 || cRowsThisStep >= 32)) {
    cappiBuf.texW = cappiBuf.targetW;
    cappiBuf.texH = cappiBuf.targetH;
    cappiBuf.rgba = cappiBuf.refineRgba;
    ++cappiBuf.texGen;
  }
}

void PaneSliceState::rebuildMeshIfNeeded(const SliceProbe& probe, bool isCAPPI, bool flatMode,
                                         int heightScale, const VSliceHighlight& highlight)
{
  SliceBuffer& buf = isCAPPI ? cappiBuf : vsliceBuf;
  const int clampedHs = std::clamp(heightScale, 1, 20);
  const double hs = static_cast<double>(clampedHs);
  const bool highlightChanged = (!isCAPPI && !buf.meshHighlight.approxEqual(highlight));
  if (!buf.meshDirty && buf.flatMeshMode == flatMode &&
      buf.meshHeightScale == clampedHs && !highlightChanged) return;

  buf.mesh.posUvVerts.clear();
  buf.mesh.indices.clear();
  buf.mesh.borderLineVerts.clear();
  buf.mesh.groundBorderLineVerts.clear();
  buf.mesh.highlightLineVerts.clear();

  if (!isCAPPI) {
    if ((probe.mode == VSliceMode::LineFinished || probe.draggingNewLine) && probe.vsliceWidthKm() >= 0.05) {
      constexpr int kSegsX = 48;
      constexpr int kSegsY = 12;
      const double dLon = wrapDeltaLon(probe.endLon - probe.startLon);
      const double dLat = probe.endLat - probe.startLat;
      buf.mesh.posUvVerts.reserve(static_cast<size_t>((kSegsX + 1) * (kSegsY + 1)) * 5);
      buf.mesh.indices.reserve(static_cast<size_t>(kSegsX * kSegsY) * 6);

      for (int iy = 0; iy <= kSegsY; ++iy) {
        const float v = static_cast<float>(iy) / static_cast<float>(kSegsY);
        const double hKm = probe.vsliceHeightKm * (1.0 - static_cast<double>(v));
        for (int ix = 0; ix <= kSegsX; ++ix) {
          const float u = static_cast<float>(ix) / static_cast<float>(kSegsX);
          double lat = probe.startLat + dLat * u;
          double lon = probe.startLon + dLon * u;
          clampLatLon(lat, lon);
          const Vec3d p = latLonHeightToECEF(lat, lon, std::max(0.25, hKm * hs));
          buf.mesh.posUvVerts.push_back(static_cast<float>(p.x));
          buf.mesh.posUvVerts.push_back(static_cast<float>(p.y));
          buf.mesh.posUvVerts.push_back(static_cast<float>(p.z));
          buf.mesh.posUvVerts.push_back(u);
          buf.mesh.posUvVerts.push_back(v);
        }
      }
      for (int iy = 0; iy < kSegsY; ++iy) {
        for (int ix = 0; ix < kSegsX; ++ix) {
          const uint32_t i0 = static_cast<uint32_t>(iy * (kSegsX + 1) + ix);
          const uint32_t i1 = i0 + static_cast<uint32_t>(kSegsX + 1);
          buf.mesh.indices.push_back(i0);
          buf.mesh.indices.push_back(i1);
          buf.mesh.indices.push_back(i0 + 1);
          buf.mesh.indices.push_back(i0 + 1);
          buf.mesh.indices.push_back(i1);
          buf.mesh.indices.push_back(i1 + 1);
        }
      }

      auto emitLineSegTo = [](std::vector<float>& dst, const Vec3d& a, const Vec3d& b) {
        dst.push_back(static_cast<float>(a.x));
        dst.push_back(static_cast<float>(a.y));
        dst.push_back(static_cast<float>(a.z));
        dst.push_back(static_cast<float>(b.x));
        dst.push_back(static_cast<float>(b.y));
        dst.push_back(static_cast<float>(b.z));
      };

      const double topKm = std::max(0.35, probe.vsliceHeightKm * hs);
      for (int ix = 0; ix < kSegsX; ++ix) {
        const double u0 = static_cast<double>(ix) / kSegsX;
        const double u1 = static_cast<double>(ix + 1) / kSegsX;
        double lat0 = probe.startLat + dLat * u0, lon0 = probe.startLon + dLon * u0;
        double lat1 = probe.startLat + dLat * u1, lon1 = probe.startLon + dLon * u1;
        clampLatLon(lat0, lon0);
        clampLatLon(lat1, lon1);
        emitLineSegTo(buf.mesh.borderLineVerts,
                      latLonHeightToECEF(lat0, lon0, topKm),
                      latLonHeightToECEF(lat1, lon1, topKm));
        emitLineSegTo(buf.mesh.borderLineVerts,
                      latLonHeightToECEF(lat0, lon0, 0.35),
                      latLonHeightToECEF(lat1, lon1, 0.35));
      }
      emitLineSegTo(buf.mesh.borderLineVerts,
                    latLonHeightToECEF(probe.startLat, probe.startLon, 0.35),
                    latLonHeightToECEF(probe.startLat, probe.startLon, topKm));
      emitLineSegTo(buf.mesh.borderLineVerts,
                    latLonHeightToECEF(probe.endLat, probe.endLon, 0.35),
                    latLonHeightToECEF(probe.endLat, probe.endLon, topKm));

      if (highlight.kind == VSliceHighlight::Kind::ConstantHeight &&
          highlight.heightKm >= 0.0 && highlight.heightKm <= probe.vsliceHeightKm + 1e-4) {
        const double hiKm = std::max(0.25, std::min(highlight.heightKm, probe.vsliceHeightKm) * hs);
        for (int ix = 0; ix < kSegsX; ++ix) {
          const double u0 = static_cast<double>(ix) / kSegsX;
          const double u1 = static_cast<double>(ix + 1) / kSegsX;
          double lat0 = probe.startLat + dLat * u0, lon0 = probe.startLon + dLon * u0;
          double lat1 = probe.startLat + dLat * u1, lon1 = probe.startLon + dLon * u1;
          clampLatLon(lat0, lon0);
          clampLatLon(lat1, lon1);
          emitLineSegTo(buf.mesh.highlightLineVerts,
                        latLonHeightToECEF(lat0, lon0, hiKm),
                        latLonHeightToECEF(lat1, lon1, hiKm));
        }
      } else if (highlight.kind == VSliceHighlight::Kind::RadialTilt && probe.vsliceHeightKm > 1e-6) {
        constexpr int kCurveSegs = 96;
        bool valid[kCurveSegs + 1];
        double rawH[kCurveSegs + 1];
        for (int ix = 0; ix <= kCurveSegs; ++ix) {
          const double u = static_cast<double>(ix) / static_cast<double>(kCurveSegs);
          double lat = probe.startLat + dLat * u;
          double lon = probe.startLon + dLon * u;
          clampLatLon(lat, lon);
          valid[ix] = evaluateRadialTiltHeightKm(highlight.radarLoc, highlight.elevationDeg,
                                                 highlight.minRangeKm, highlight.maxRangeKm,
                                                 lat, lon, rawH[ix]);
        }
        const double maxH = probe.vsliceHeightKm;
        for (int ix = 0; ix < kCurveSegs; ++ix) {
          if (!valid[ix] || !valid[ix + 1]) continue;
          double u0 = static_cast<double>(ix) / static_cast<double>(kCurveSegs);
          double u1 = static_cast<double>(ix + 1) / static_cast<double>(kCurveSegs);
          double h0 = rawH[ix];
          double h1 = rawH[ix + 1];
          if ((h0 < 0.0 && h1 < 0.0) || (h0 > maxH && h1 > maxH)) continue;
          const double dh = h1 - h0;
          if (std::abs(dh) > 1e-12) {
            if (h0 < 0.0) { const double t = (0.0 - h0) / dh; u0 += t * (u1 - u0); h0 = 0.0; }
            else if (h0 > maxH) { const double t = (maxH - h0) / dh; u0 += t * (u1 - u0); h0 = maxH; }
            const double dh2 = h1 - h0;
            if (std::abs(dh2) > 1e-12) {
              if (h1 < 0.0) { const double t = (0.0 - h0) / dh2; u1 = u0 + t * (u1 - u0); h1 = 0.0; }
              else if (h1 > maxH) { const double t = (maxH - h0) / dh2; u1 = u0 + t * (u1 - u0); h1 = maxH; }
            }
          }
          if (h0 < -1e-6 || h0 > maxH + 1e-6 || h1 < -1e-6 || h1 > maxH + 1e-6) continue;
          double latA = probe.startLat + dLat * u0, lonA = probe.startLon + dLon * u0;
          double latB = probe.startLat + dLat * u1, lonB = probe.startLon + dLon * u1;
          clampLatLon(latA, lonA);
          clampLatLon(latB, lonB);
          emitLineSegTo(buf.mesh.highlightLineVerts,
                        latLonHeightToECEF(latA, lonA, std::max(0.25, h0 * hs)),
                        latLonHeightToECEF(latB, lonB, std::max(0.25, h1 * hs)));
        }
      }
    }
  } else {
    if (cappiBoxValid) {
      constexpr int kSegs = 40;
      const double htKm = flatMode ? 0.35 : std::max(0.35, probe.cappiHeightKm * hs);
      buf.mesh.posUvVerts.reserve(static_cast<size_t>((kSegs + 1) * (kSegs + 1)) * 5);
      buf.mesh.indices.reserve(static_cast<size_t>(kSegs * kSegs) * 6);

      for (int iy = 0; iy <= kSegs; ++iy) {
        const float v = static_cast<float>(iy) / static_cast<float>(kSegs);
        const double lat = cappiMaxLat - (cappiMaxLat - cappiMinLat) * static_cast<double>(v);
        for (int ix = 0; ix <= kSegs; ++ix) {
          const float u = static_cast<float>(ix) / static_cast<float>(kSegs);
          double lon = cappiMinLon + (cappiMaxLon - cappiMinLon) * static_cast<double>(u);
          while (lon <= -180.0) lon += 360.0;
          while (lon > 180.0) lon -= 360.0;
          const Vec3d p = latLonHeightToECEF(lat, lon, htKm);
          buf.mesh.posUvVerts.push_back(static_cast<float>(p.x));
          buf.mesh.posUvVerts.push_back(static_cast<float>(p.y));
          buf.mesh.posUvVerts.push_back(static_cast<float>(p.z));
          buf.mesh.posUvVerts.push_back(u);
          buf.mesh.posUvVerts.push_back(v);
        }
      }
      for (int iy = 0; iy < kSegs; ++iy) {
        for (int ix = 0; ix < kSegs; ++ix) {
          const uint32_t i0 = static_cast<uint32_t>(iy * (kSegs + 1) + ix);
          const uint32_t i1 = i0 + static_cast<uint32_t>(kSegs + 1);
          buf.mesh.indices.push_back(i0);
          buf.mesh.indices.push_back(i1);
          buf.mesh.indices.push_back(i0 + 1);
          buf.mesh.indices.push_back(i0 + 1);
          buf.mesh.indices.push_back(i1);
          buf.mesh.indices.push_back(i1 + 1);
        }
      }

      auto emitPerimeter = [&](std::vector<float>& outLines, double hKm) {
        auto pushEdge = [&](double latA, double lonA, double latB, double lonB) {
          for (int k = 0; k < 12; ++k) {
            const double t0 = static_cast<double>(k) / 12.0;
            const double t1 = static_cast<double>(k + 1) / 12.0;
            double la0 = latA + (latB - latA) * t0, lo0 = lonA + (lonB - lonA) * t0;
            double la1 = latA + (latB - latA) * t1, lo1 = lonA + (lonB - lonA) * t1;
            clampLatLon(la0, lo0);
            clampLatLon(la1, lo1);
            const Vec3d p0 = latLonHeightToECEF(la0, lo0, hKm);
            const Vec3d p1 = latLonHeightToECEF(la1, lo1, hKm);
            outLines.push_back(static_cast<float>(p0.x));
            outLines.push_back(static_cast<float>(p0.y));
            outLines.push_back(static_cast<float>(p0.z));
            outLines.push_back(static_cast<float>(p1.x));
            outLines.push_back(static_cast<float>(p1.y));
            outLines.push_back(static_cast<float>(p1.z));
          }
        };
        pushEdge(cappiMaxLat, cappiMinLon, cappiMaxLat, cappiMaxLon);
        pushEdge(cappiMaxLat, cappiMaxLon, cappiMinLat, cappiMaxLon);
        pushEdge(cappiMinLat, cappiMaxLon, cappiMinLat, cappiMinLon);
        pushEdge(cappiMinLat, cappiMinLon, cappiMaxLat, cappiMinLon);
      };
      emitPerimeter(buf.mesh.borderLineVerts, htKm);
      emitPerimeter(buf.mesh.groundBorderLineVerts, 0.35);
    }
  }

  buf.flatMeshMode = flatMode;
  buf.meshHeightScale = clampedHs;
  buf.meshHighlight = highlight;
  buf.meshDirty = false;
  ++buf.meshGen;
}

double PaneSliceState::cappiWidthKm() const
{
  if (!cappiBoxValid) return 100.0;
  double distM = 0.0, az = 0.0;
  computeSphericalDistAz(cappiMinLat, cappiMinLon, cappiMinLat, cappiMaxLon, distM, az);
  return distM * 0.001;
}

double PaneSliceState::cappiLatDistKm() const
{
  if (!cappiBoxValid) return 100.0;
  double distM = 0.0, az = 0.0;
  computeSphericalDistAz(cappiMaxLat, cappiMinLon, cappiMinLat, cappiMinLon, distM, az);
  return distM * 0.001;
}

void PaneSliceState::getBorderColor(bool isCAPPI, float outRgba[4]) const
{
  const SliceBuffer& buf = isCAPPI ? cappiBuf : vsliceBuf;
  if (buf.sampling) {
    outRgba[0] = 1.0f; outRgba[1] = 0.0f; outRgba[2] = 0.0f; outRgba[3] = 1.0f;
  } else if (buf.refining) {
    outRgba[0] = 1.0f; outRgba[1] = 1.0f; outRgba[2] = 0.0f; outRgba[3] = 1.0f;
  } else {
    outRgba[0] = 1.0f; outRgba[1] = 1.0f; outRgba[2] = 1.0f; outRgba[3] = 1.0f;
  }
}

void PaneSliceState::clearBuffers()
{
  vsliceBuf.sampling = false;
  vsliceBuf.refining = false;
  vsliceBuf.needSample = false;
  vsliceBuf.needRefine = false;
  vsliceBuf.texW = 0;
  vsliceBuf.texH = 0;
  vsliceBuf.rgba.clear();
  ++vsliceBuf.texGen;
  vsliceBuf.meshDirty = true;

  cappiBuf.sampling = false;
  cappiBuf.refining = false;
  cappiBuf.needSample = false;
  cappiBuf.needRefine = false;
  cappiBuf.texW = 0;
  cappiBuf.texH = 0;
  cappiBuf.rgba.clear();
  ++cappiBuf.texGen;
  cappiBuf.meshDirty = true;

  cappiPendingRefine = false;
  lastSampledVolumeKey.clear();
}

} // namespace w2sdl
