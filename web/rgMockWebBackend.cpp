#include "rgMockWebBackend.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace w2sdl
{

namespace
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;

// KTLX (Oklahoma City / Norman WSR-88D)
constexpr double kKtlxLatDeg = 35.3331;
constexpr double kKtlxLonDeg = -97.2778;
constexpr double kKtlxHeightKm = 0.384;

// May 4, 1999 01:45:00 UTC + 5 min steps (6 frames)
constexpr int64_t kBaseEpochSec = 925782300LL;
constexpr int kNumTimeSteps = 6;
constexpr int64_t kTimeStepSec = 300LL;

const std::vector<std::string> kRadialTilts = {
  "00.50", "01.45", "02.40", "03.35", "04.30", "06.00"
};

std::string formatTimeStr(const RgTime& t)
{
  return t.formatUTC("%Y%m%d-%H%M%S");
}

void pushPolyline(RgPolylineSet& out, const std::vector<std::pair<double, double>>& pts)
{
  for (size_t i = 1; i < pts.size(); ++i) {
    RgSegmentLL seg;
    seg.latA = static_cast<float>(pts[i - 1].first);
    seg.lonA = static_cast<float>(pts[i - 1].second);
    seg.latB = static_cast<float>(pts[i].first);
    seg.lonB = static_cast<float>(pts[i].second);
    out.segments.push_back(seg);
  }
}

void pushCircleOverlay(RgPolylineSet& out, double centerLatDeg, double centerLonDeg,
                       double radiusKm, int segs = 72)
{
  const double dLatPerKm = 1.0 / 111.195;
  const double dLonPerKm = 1.0 / (111.195 * std::cos(centerLatDeg * kDegToRad));
  std::vector<std::pair<double, double>> pts;
  pts.reserve(static_cast<size_t>(segs + 1));
  for (int i = 0; i <= segs; ++i) {
    const double ang = (2.0 * kPi * static_cast<double>(i)) / static_cast<double>(segs);
    pts.emplace_back(centerLatDeg + std::cos(ang) * radiusKm * dLatPerKm,
                     centerLonDeg + std::sin(ang) * radiusKm * dLonPerKm);
  }
  pushPolyline(out, pts);
}

// Smooth ellipse blob helper in local km relative to KTLX
double gaussianEllipticalCore(double dxKm, double dyKm,
                              double cxKm, double cyKm,
                              double rxKm, double ryKm,
                              double rotRad, double peak)
{
  const double vx = dxKm - cxKm;
  const double vy = dyKm - cyKm;
  const double cs = std::cos(rotRad);
  const double sn = std::sin(rotRad);
  const double ux = vx * cs + vy * sn;
  const double uy = -vx * sn + vy * cs;
  const double q = (ux * ux) / (rxKm * rxKm) + (uy * uy) / (ryKm * ryKm);
  return peak * std::exp(-0.5 * q);
}

// Rough continent mask for procedural Earth texture so CONUS & global landmasses read clearly
bool isContinentPoint(double latDeg, double lonDeg, double& outElevationFactor)
{
  auto inEllip = [&](double cLat, double cLon, double rLat, double rLon) -> double {
    const double a = (latDeg - cLat) / rLat;
    const double b = (lonDeg - cLon) / rLon;
    return a * a + b * b;
  };

  double best = 999.0;
  // North America
  best = std::min(best, inEllip(42.0, -98.0, 18.0, 26.0));
  best = std::min(best, inEllip(57.0, -110.0, 14.0, 26.0));
  best = std::min(best, inEllip(23.0, -101.0, 9.0, 7.0));
  best = std::min(best, inEllip(64.0, -148.0, 6.0, 14.0));
  // South America
  best = std::min(best, inEllip(-8.0, -60.0, 14.0, 15.0));
  best = std::min(best, inEllip(-28.0, -64.0, 15.0, 7.0));
  // Europe + Africa + Asia + Australia
  best = std::min(best, inEllip(50.0, 18.0, 11.0, 20.0));
  best = std::min(best, inEllip(10.0, 20.0, 24.0, 18.0));
  best = std::min(best, inEllip(48.0, 88.0, 20.0, 44.0));
  best = std::min(best, inEllip(24.0, 78.0, 12.0, 14.0));
  best = std::min(best, inEllip(-25.0, 134.0, 11.0, 16.0));
  // Greenland & Antarctica
  best = std::min(best, inEllip(72.0, -42.0, 9.0, 14.0));
  if (latDeg < -72.0) best = std::min(best, 0.5);

  if (best < 1.0) {
    outElevationFactor = std::clamp(1.0 - best, 0.0, 1.0);
    return true;
  }
  outElevationFactor = 0.0;
  return false;
}

} // namespace

RgMockWebBackend::RgMockWebBackend()
{
  myReflColorMap = makeReflectivityColorMap();
}

std::map<std::string, ProductTextStyle> RgMockWebBackend::loadProdTextColors()
{
  std::map<std::string, ProductTextStyle> styles;
  styles["Reflectivity"] = ProductTextStyle{ "REFL", RgColor(110, 235, 130, 255), false };
  styles["MergedReflectivityQCComposite"] = ProductTextStyle{ "CREF", RgColor(110, 200, 255, 255), false };
  return styles;
}

std::vector<ProductGeoRule> RgMockWebBackend::loadProductInfoRules()
{
  return {
    { "Reflectivity*", "RadialSet", true },
    { "Merged*", "LatLonGrid", true },
    { "*", "Generic", true }
  };
}

std::vector<MapCatalogEntry> RgMockWebBackend::loadMapsCatalog()
{
  return {
    { "earth", "Earth (Procedural)", "mock://earth.ppm", "mock://earth.ppm", 255, 255, 255 },
    { "shp", "US Plains States & Range Rings", "mock://us_states.shp", "mock://us_states.shp", 230, 230, 180 },
    { "point", "Demo Plains Cities", "mock://cities.shp", "mock://cities.shp", 255, 220, 110 }
  };
}

std::string RgMockWebBackend::defaultEarthMapId()
{
  return "mock://earth.ppm";
}

void RgMockWebBackend::populateDemoCatalog(MockSource& src)
{
  src.products.clear();
  src.totalRecords = 0;
  src.latestTime = RgTime();

  // 1. RadialSet product: Reflectivity across 6 elevations x 6 times
  {
    ProductCatalog cat;
    cat.productName = "Reflectivity";
    cat.subtypes = kRadialTilts;
    for (const auto& sub : kRadialTilts) {
      auto& vec = cat.bySubtype[sub];
      for (int ti = 0; ti < kNumTimeSteps; ++ti) {
        RecordEntry rec;
        rec.time = RgTime(kBaseEpochSec + static_cast<int64_t>(ti) * kTimeStepSec);
        rec.timeStr = formatTimeStr(rec.time);
        rec.product = "Reflectivity";
        rec.subtype = sub;
        rec.isData = true;
        vec.push_back(rec);
        ++src.totalRecords;
        if (rec.time > cat.latestTime) {
          cat.latestTime = rec.time;
        }
      }
    }
    cat.latestSubtype = kRadialTilts.front();
    if (cat.latestTime > src.latestTime) {
      src.latestTime = cat.latestTime;
    }
    src.products.emplace(cat.productName, std::move(cat));
  }

  // 2. LatLonGrid product: MergedReflectivityQCComposite
  {
    ProductCatalog cat;
    cat.productName = "MergedReflectivityQCComposite";
    cat.subtypes = { "00.00" };
    auto& vec = cat.bySubtype["00.00"];
    for (int ti = 0; ti < kNumTimeSteps; ++ti) {
      RecordEntry rec;
      rec.time = RgTime(kBaseEpochSec + static_cast<int64_t>(ti) * kTimeStepSec);
      rec.timeStr = formatTimeStr(rec.time);
      rec.product = "MergedReflectivityQCComposite";
      rec.subtype = "00.00";
      rec.isData = true;
      vec.push_back(rec);
      ++src.totalRecords;
      if (rec.time > cat.latestTime) {
        cat.latestTime = rec.time;
      }
    }
    cat.latestSubtype = "00.00";
    if (cat.latestTime > src.latestTime) {
      src.latestTime = cat.latestTime;
    }
    src.products.emplace(cat.productName, std::move(cat));
  }
}

RgSourceSnapshot RgMockWebBackend::makeSnapshot(const MockSource& src) const
{
  RgSourceSnapshot snap;
  snap.name = src.name;
  snap.url = src.url;
  snap.historyMinutes = src.historyMinutes;
  snap.connected = src.connected;
  snap.statusText = src.connected ? "Connected (Mock Demo)" : "Disconnected";
  snap.revision = src.revision;
  snap.products = src.products;
  snap.latestTime = src.latestTime;
  snap.totalRecords = src.totalRecords;
  return snap;
}

const RgMockWebBackend::MockSource* RgMockWebBackend::findSource(const std::string& name) const
{
  for (const auto& s : mySources) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

RgMockWebBackend::MockSource* RgMockWebBackend::findSourceMut(const std::string& name)
{
  for (auto& s : mySources) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

bool RgMockWebBackend::addOrReconnectSource(const std::string& name, const std::string& url,
                                            int historyMinutes, RgSourceSnapshot& outSnap)
{
  MockSource* src = findSourceMut(name);
  if (!src) {
    mySources.push_back(MockSource{});
    src = &mySources.back();
    src->name = name;
  }
  src->url = url.empty() ? "mock://ktlx-demo" : url;
  src->historyMinutes = std::max(0, historyMinutes);
  src->connected = true;
  ++src->revision;
  populateDemoCatalog(*src);
  outSnap = makeSnapshot(*src);
  return true;
}

void RgMockWebBackend::disconnectSource(const std::string& name, RgSourceSnapshot& outSnap)
{
  MockSource* src = findSourceMut(name);
  if (!src) return;
  src->connected = false;
  src->products.clear();
  src->totalRecords = 0;
  src->latestTime = RgTime();
  ++src->revision;
  outSnap = makeSnapshot(*src);
}

bool RgMockWebBackend::setSourceHistory(const std::string& name, int historyMinutes,
                                        RgSourceSnapshot& outSnap)
{
  MockSource* src = findSourceMut(name);
  if (!src) return false;
  src->historyMinutes = std::max(0, historyMinutes);
  ++src->revision;
  outSnap = makeSnapshot(*src);
  return true;
}

void RgMockWebBackend::removeSource(const std::string& name)
{
  mySources.erase(
    std::remove_if(mySources.begin(), mySources.end(),
                   [&](const MockSource& s) { return s.name == name; }),
    mySources.end());
}

void RgMockWebBackend::removeAllSources()
{
  mySources.clear();
}

bool RgMockWebBackend::findInitialRecord(const std::string& sourceName,
                                         const std::string& productName,
                                         const std::string& preferredSubtype,
                                         RecordEntry& outEntry) const
{
  const MockSource* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return false;
  const auto& cat = pit->second;
  if (cat.subtypes.empty()) return false;

  std::string chosen = preferredSubtype;
  if (chosen.empty() || cat.bySubtype.find(chosen) == cat.bySubtype.end()) {
    chosen = cat.subtypes.front();
  }
  auto sit = cat.bySubtype.find(chosen);
  if (sit == cat.bySubtype.end() || sit->second.empty()) return false;
  outEntry = sit->second.back();
  return true;
}

bool RgMockWebBackend::findRecordByTimeStr(const std::string& sourceName,
                                           const std::string& productName,
                                           const std::string& category,
                                           const std::string& timeStr,
                                           RecordEntry& outEntry) const
{
  const MockSource* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return false;
  auto sit = pit->second.bySubtype.find(category);
  if (sit == pit->second.bySubtype.end()) return false;
  for (const auto& rec : sit->second) {
    if (rec.timeStr == timeStr) {
      outEntry = rec;
      return true;
    }
  }
  return false;
}

bool RgMockWebBackend::findMostCurrentRecordAt(const std::string& sourceName,
                                               const std::string& productName,
                                               const std::string& subtype,
                                               const RgTime& atTime,
                                               RecordEntry& outEntry) const
{
  const MockSource* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return false;
  auto sit = pit->second.bySubtype.find(subtype);
  if (sit == pit->second.bySubtype.end() || sit->second.empty()) return false;

  const auto& vec = sit->second;
  const RecordEntry* best = &vec.front();
  for (const auto& rec : vec) {
    if (rec.time <= atTime) {
      best = &rec;
    }
  }
  outEntry = *best;
  return true;
}

void RgMockWebBackend::requestSourcePoll()
{
  myPollSourcesRequested = true;
}

RequestId RgMockWebBackend::requestProduct(const std::string& sourceName, const RecordEntry& entry)
{
  PendingRequest req;
  req.id = myNextRequestId++;
  req.kind = PendingRequest::Kind::Product;
  req.sourceName = sourceName;
  req.entry = entry;
  myPendingQueue.push_back(std::move(req));
  return myPendingQueue.back().id;
}

RequestId RgMockWebBackend::requestVolume(const RgVolumeRequest& req)
{
  PendingRequest item;
  item.id = myNextRequestId++;
  item.kind = PendingRequest::Kind::Volume;
  item.volumeReq = req;
  myPendingQueue.push_back(std::move(item));
  return myPendingQueue.back().id;
}

RequestId RgMockWebBackend::requestEarthTexture(const std::string& mapId)
{
  PendingRequest item;
  item.id = myNextRequestId++;
  item.kind = PendingRequest::Kind::Earth;
  item.mapId = mapId;
  myPendingQueue.push_back(std::move(item));
  return myPendingQueue.back().id;
}

RequestId RgMockWebBackend::requestShapefile(const std::string& mapId)
{
  PendingRequest item;
  item.id = myNextRequestId++;
  item.kind = PendingRequest::Kind::Shapefile;
  item.mapId = mapId;
  myPendingQueue.push_back(std::move(item));
  return myPendingQueue.back().id;
}

RequestId RgMockWebBackend::requestShapefileLabels(const std::string& mapId,
                                                 const std::string& fieldName)
{
  PendingRequest item;
  item.id = myNextRequestId++;
  item.kind = PendingRequest::Kind::ShapefileLabels;
  item.mapId = mapId;
  item.fieldName = fieldName;
  myPendingQueue.push_back(std::move(item));
  return myPendingQueue.back().id;
}

void RgMockWebBackend::cancelRequest(RequestId reqId)
{
  if (reqId != kInvalidRequestId) {
    myCancelledReqs.insert(reqId);
  }
}

void RgMockWebBackend::poll(IDataBackendEvents& events)
{
  if (myPollSourcesRequested) {
    myPollSourcesRequested = false;
    std::vector<RgSourceSnapshot> snaps;
    snaps.reserve(mySources.size());
    for (auto& src : mySources) {
      if (src.connected) {
        ++src.revision;
      }
      snaps.push_back(makeSnapshot(src));
    }
    events.onSourcesUpdated(std::move(snaps));
  }

  // Process currently queued items once per frame (items added during callbacks wait for next poll)
  const size_t count = myPendingQueue.size();
  for (size_t i = 0; i < count; ++i) {
    PendingRequest req = std::move(myPendingQueue.front());
    myPendingQueue.pop_front();

    if (myCancelledReqs.erase(req.id) > 0) {
      continue;
    }

    switch (req.kind) {
      case PendingRequest::Kind::Product: {
        RgProductData prod;
        bool ok = false;
        const MockSource* src = findSource(req.sourceName);
        if (src && src->connected) {
          const int ti = timeIndexFromStr(req.entry.timeStr);
          if (req.entry.product == "Reflectivity") {
            const double elevDeg = std::strtod(req.entry.subtype.c_str(), nullptr);
            prod.kind = RgProductData::Kind::Radial;
            prod.typeName = "Reflectivity";
            prod.rawUnits = "dBZ";
            prod.vcp = "11";
            prod.colorMapName = "Reflectivity";
            prod.expiryInterval = RgTimeDuration::Minutes(15);
            prod.radial = generateRadialTilt(elevDeg, ti);
            prod.colorMap = myReflColorMap;
            ok = (prod.radial != nullptr);
          } else if (req.entry.product == "MergedReflectivityQCComposite") {
            prod.kind = RgProductData::Kind::LatLonGrid;
            prod.typeName = "MergedReflectivityQCComposite";
            prod.rawUnits = "dBZ";
            prod.vcp = "Mosaic";
            prod.colorMapName = "Reflectivity";
            prod.expiryInterval = RgTimeDuration::Minutes(15);
            prod.grid = generateCompositeGrid(ti);
            prod.colorMap = myReflColorMap;
            ok = (prod.grid != nullptr);
          }
        }
        events.onProductLoaded(req.id, req.sourceName, req.entry, ok, std::move(prod));
        break;
      }
      case PendingRequest::Kind::Volume: {
        const MockSource* src = findSource(req.volumeReq.sourceName);
        if (!src || !src->connected) {
          events.onVolumeLoaded(req.id, false, false, RgVolumeLoadResult{});
          break;
        }
        std::ostringstream keyStream;
        keyStream << req.volumeReq.sourceName << "|" << req.volumeReq.activeProductName << "|"
                  << req.volumeReq.currentRec.timeStr;
        if (req.volumeReq.applySrm) {
          keyStream << "|" << req.volumeReq.srmDirectionDeg << "," << req.volumeReq.srmSpeedMs;
        }
        const std::string key = keyStream.str();
        if (!req.volumeReq.currentVolumeKey.empty() && key == req.volumeReq.currentVolumeKey) {
          events.onVolumeLoaded(req.id, true, true, RgVolumeLoadResult{});
          break;
        }

        const int ti = timeIndexFromStr(req.volumeReq.currentRec.timeStr);
        RgVolumeLoadResult vol;
        vol.volumeKey = key;
        vol.colorMap = myReflColorMap;
        vol.colorMapName = "Reflectivity";
        vol.rawUnit = "dBZ";
        vol.units = "dBZ";
        vol.radarLat = kKtlxLatDeg;
        vol.radarLon = kKtlxLonDeg;
        vol.radarHeightKm = kKtlxHeightKm;
        vol.hasRadarLoc = true;

        for (const auto& sub : kRadialTilts) {
          const double elev = std::strtod(sub.c_str(), nullptr);
          if (auto rs = generateRadialTilt(elev, ti)) {
            vol.radialSlices.push_back(std::move(rs));
            vol.debugRecordLines.push_back("Reflectivity " + sub + " " + req.volumeReq.currentRec.timeStr);
          }
        }
        events.onVolumeLoaded(req.id, !vol.radialSlices.empty(), false, std::move(vol));
        break;
      }
      case PendingRequest::Kind::Earth: {
        RgEarthImage img = generateEarthImage();
        events.onEarthTextureLoaded(req.id, req.mapId, img.valid(), std::move(img));
        break;
      }
      case PendingRequest::Kind::Shapefile: {
        RgPolylineSet polys = (req.mapId == "mock://cities.shp")
          ? generateDemoCitiesPoints()
          : generateStatesPolylines();
        events.onShapefileLoaded(req.id, req.mapId, !polys.empty(), std::move(polys));
        break;
      }
      case PendingRequest::Kind::ShapefileLabels: {
        RgMapLabelSet lbls = generateDemoLabels(req.mapId, req.fieldName);
        events.onShapefileLabelsLoaded(req.id, req.mapId, req.fieldName, !lbls.empty(),
                                       std::move(lbls));
        break;
      }
    }
  }
}

int RgMockWebBackend::timeIndexFromStr(const std::string& timeStr) const
{
  for (int ti = 0; ti < kNumTimeSteps; ++ti) {
    const RgTime t(kBaseEpochSec + static_cast<int64_t>(ti) * kTimeStepSec);
    if (formatTimeStr(t) == timeStr) {
      return ti;
    }
  }
  return kNumTimeSteps - 1;
}

double RgMockWebBackend::evalStormDbz(double latDeg, double lonDeg, double altKm, int timeIdx) const
{
  // Local coordinates in km relative to KTLX
  const double kmPerLat = 111.195;
  const double kmPerLon = 111.195 * std::cos(kKtlxLatDeg * kDegToRad);
  const double dxKm = (lonDeg - kKtlxLonDeg) * kmPerLon;
  const double dyKm = (latDeg - kKtlxLatDeg) * kmPerLat;

  // Storm motion ENE across central OK over the 6 frames
  const double tShift = static_cast<double>(timeIdx - 3);
  const double mx = tShift * 8.5;
  const double my = tShift * 6.0;

  // Altitude profile: convective core peaks ~4-7 km, overhangs aloft to 14-16 km
  const double coreAltEnv = std::exp(-0.5 * std::pow((altKm - 4.5) / 5.5, 2.0));
  const double anvilAltEnv = std::exp(-0.5 * std::pow((altKm - 9.0) / 4.0, 2.0));

  // Primary KTLX supercell (SW of radar moving toward Moore/OKC) + hook appendage + forward flank
  const double core1 = gaussianEllipticalCore(dxKm, dyKm, -22.0 + mx, -16.0 + my, 12.0, 8.5, 0.55, 68.0) * coreAltEnv;
  const double hook1 = gaussianEllipticalCore(dxKm, dyKm, -30.0 + mx, -25.0 + my, 4.5, 6.0, -0.3, 56.0) *
                       std::exp(-0.5 * std::pow((altKm - 2.5) / 4.2, 2.0));
  const double flank1 = gaussianEllipticalCore(dxKm, dyKm, -8.0 + mx, -4.0 + my, 22.0, 12.0, 0.45, 44.0) *
                        std::max(coreAltEnv, 0.75 * anvilAltEnv);
  const double anvil1 = gaussianEllipticalCore(dxKm, dyKm, 6.0 + mx, 8.0 + my, 34.0, 20.0, 0.42, 31.0) * anvilAltEnv;

  // Secondary supercell NE of KTLX
  const double core2 = gaussianEllipticalCore(dxKm, dyKm, 28.0 + mx * 0.9, 26.0 + my * 0.9, 10.0, 7.5, 0.6, 61.0) * coreAltEnv;
  const double flank2 = gaussianEllipticalCore(dxKm, dyKm, 38.0 + mx * 0.9, 34.0 + my * 0.9, 19.0, 11.0, 0.5, 38.0) *
                        std::max(coreAltEnv, 0.7 * anvilAltEnv);

  // Trailing convective cell SW
  const double core3 = gaussianEllipticalCore(dxKm, dyKm, -56.0 + mx, -48.0 + my, 11.0, 9.0, 0.4, 55.0) * coreAltEnv;

  // Light stratiform shield connecting cells
  const double shield = gaussianEllipticalCore(dxKm, dyKm, -6.0 + mx, 0.0 + my, 58.0, 28.0, 0.52, 23.0) *
                        std::max(0.55 * coreAltEnv, 0.85 * anvilAltEnv);

  const double dbz = std::max({ core1, hook1, flank1, anvil1, core2, flank2, core3, shield });
  if (dbz < 5.0 || altKm > 17.5) {
    return RgConstants::MissingData;
  }
  return std::min(dbz, 74.0);
}

std::shared_ptr<RgRadialData> RgMockWebBackend::generateRadialTilt(double elevDeg, int timeIdx) const
{
  auto rs = std::make_shared<RgRadialData>();
  rs->radarLocation = RgLLH(kKtlxLatDeg, kKtlxLonDeg, kKtlxHeightKm);
  rs->elevationDeg = elevDeg;
  rs->elevationCos = std::cos(elevDeg * kDegToRad);
  rs->distToFirstGateM = 2000.0;
  rs->gateWidthKm = 0.5;
  rs->numRadials = 360;
  rs->numGates = 240;

  rs->azimuths.resize(rs->numRadials);
  rs->azimuthSpacings.assign(rs->numRadials, 1.0f);
  rs->beamWidths.assign(rs->numRadials, 0.95f);
  rs->values.assign(rs->numRadials * rs->numGates, static_cast<float>(RgConstants::MissingData));

  const double sinElev = std::sin(elevDeg * kDegToRad);
  const double cosElev = rs->elevationCos;
  const double kmPerLat = 111.195;
  const double kmPerLon = 111.195 * std::cos(kKtlxLatDeg * kDegToRad);

  for (size_t r = 0; r < rs->numRadials; ++r) {
    const double azDeg = static_cast<double>(r) + 0.5;
    rs->azimuths[r] = static_cast<float>(azDeg);
    const double azRad = azDeg * kDegToRad;
    const double sinAz = std::sin(azRad);
    const double cosAz = std::cos(azRad);

    for (size_t g = 0; g < rs->numGates; ++g) {
      const double slantKm = (rs->distToFirstGateM * 0.001) + (static_cast<double>(g) + 0.5) * rs->gateWidthKm;
      const double horizKm = slantKm * cosElev;
      // Standard 4/3 Earth refraction approximation
      const double altKm = kKtlxHeightKm + slantKm * sinElev +
                           (slantKm * slantKm) / (2.0 * 1.3333 * RgConstants::EarthRadiusKM);
      const double dxKm = horizKm * sinAz;
      const double dyKm = horizKm * cosAz;
      const double latDeg = kKtlxLatDeg + dyKm / kmPerLat;
      const double lonDeg = kKtlxLonDeg + dxKm / kmPerLon;

      const double v = evalStormDbz(latDeg, lonDeg, altKm, timeIdx);
      if (RgConstants::isGood(v)) {
        rs->values[r * rs->numGates + g] = static_cast<float>(v);
      }
    }
  }

  rs->buildAzimuthLUT(4);
  return rs;
}

std::shared_ptr<RgGridData> RgMockWebBackend::generateCompositeGrid(int timeIdx) const
{
  auto grid = std::make_shared<RgGridData>();
  // Origin is NW corner (see RgGridData::sampleLatLon)
  grid->origin = RgLLH(40.0, -103.0, 0.0);
  grid->latSpacingDeg = 0.05;
  grid->lonSpacingDeg = 0.05;
  grid->numLats = 180; // 40.0 down to 31.05
  grid->numLons = 220; // -103.0 to -92.05
  grid->values.assign(grid->numLats * grid->numLons, static_cast<float>(RgConstants::MissingData));

  for (size_t row = 0; row < grid->numLats; ++row) {
    const double latDeg = grid->origin.latDeg - static_cast<double>(row) * grid->latSpacingDeg;
    for (size_t col = 0; col < grid->numLons; ++col) {
      const double lonDeg = grid->origin.lonDeg + static_cast<double>(col) * grid->lonSpacingDeg;
      double colMax = RgConstants::MissingData;
      for (double alt = 1.5; alt <= 11.5; alt += 2.5) {
        const double v = evalStormDbz(latDeg, lonDeg, alt, timeIdx);
        if (RgConstants::isGood(v)) {
          colMax = RgConstants::isGood(colMax) ? std::max(colMax, v) : v;
        }
      }
      if (RgConstants::isGood(colMax)) {
        grid->values[row * grid->numLons + col] = static_cast<float>(colMax);
      }
    }
  }
  return grid;
}

RgEarthImage RgMockWebBackend::generateEarthImage() const
{
  RgEarthImage img;
  img.width = 512;
  img.height = 256;
  img.rgba.resize(static_cast<size_t>(img.width) * static_cast<size_t>(img.height) * 4);

  for (int y = 0; y < img.height; ++y) {
    const double v = (static_cast<double>(y) + 0.5) / static_cast<double>(img.height);
    const double lat = 90.0 - 180.0 * v;
    const bool nearLatGrid = (std::abs(std::fmod(lat + 90.0, 15.0)) < 0.75);

    for (int x = 0; x < img.width; ++x) {
      const double u = (static_cast<double>(x) + 0.5) / static_cast<double>(img.width);
      const double lon = -180.0 + 360.0 * u;
      const bool nearLonGrid = (std::abs(std::fmod(lon + 180.0, 15.0)) < 0.75);

      double elev = 0.0;
      uint8_t r = 0, g = 0, b = 0;
      if (isContinentPoint(lat, lon, elev)) {
        const double absLat = std::abs(lat);
        if (absLat > 66.0) {
          r = 175; g = 185; b = 195;
        } else {
          // Dark muted topographic land shading so radar echoes pop
          const double shade = 0.75 + 0.35 * elev;
          r = static_cast<uint8_t>(std::clamp(44.0 * shade + 18.0 * elev, 0.0, 255.0));
          g = static_cast<uint8_t>(std::clamp(64.0 * shade + 10.0 * elev, 0.0, 255.0));
          b = static_cast<uint8_t>(std::clamp(46.0 * shade + 4.0 * elev, 0.0, 255.0));
        }
      } else {
        // Deep marine ocean gradient
        const double depthShade = 0.8 + 0.2 * std::cos(lat * kDegToRad);
        r = static_cast<uint8_t>(12.0 * depthShade);
        g = static_cast<uint8_t>(26.0 * depthShade);
        b = static_cast<uint8_t>(52.0 * depthShade);
      }

      if (nearLatGrid || nearLonGrid) {
        r = static_cast<uint8_t>(std::min(255, static_cast<int>(r) + 12));
        g = static_cast<uint8_t>(std::min(255, static_cast<int>(g) + 16));
        b = static_cast<uint8_t>(std::min(255, static_cast<int>(b) + 20));
      }

      const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(img.width) + static_cast<size_t>(x)) * 4;
      img.rgba[idx + 0] = r;
      img.rgba[idx + 1] = g;
      img.rgba[idx + 2] = b;
      img.rgba[idx + 3] = 255;
    }
  }
  return img;
}

RgPolylineSet RgMockWebBackend::generateStatesPolylines() const
{
  RgPolylineSet out;
  out.shapeType = RgMapShapeType::PolyLine;
  out.dbfFields = { "STATE" };

  // Oklahoma (including Panhandle)
  pushPolyline(out, {
    { 37.00, -103.00 }, { 37.00, -94.62 }, { 36.50, -94.62 }, { 35.39, -94.43 },
    { 33.64, -94.48 }, { 33.84, -95.22 }, { 33.88, -96.40 }, { 33.75, -97.10 },
    { 34.10, -98.05 }, { 34.25, -99.18 }, { 34.56, -100.00 }, { 36.50, -100.00 },
    { 36.50, -103.00 }, { 37.00, -103.00 }
  });

  // Kansas
  pushPolyline(out, {
    { 40.00, -102.05 }, { 40.00, -95.31 }, { 39.10, -94.61 }, { 37.00, -94.62 },
    { 37.00, -102.05 }, { 40.00, -102.05 }
  });

  // Texas Panhandle & North Texas outline
  pushPolyline(out, {
    { 36.50, -103.00 }, { 36.50, -100.00 }, { 34.56, -100.00 }, { 34.25, -99.18 },
    { 33.75, -97.10 }, { 33.64, -94.48 }, { 33.55, -94.04 }, { 31.90, -94.04 },
    { 29.70, -94.80 }, { 29.30, -96.50 }, { 29.50, -100.90 }, { 31.78, -106.52 },
    { 32.00, -103.04 }, { 36.50, -103.00 }
  });

  // Colorado
  pushPolyline(out, {
    { 41.00, -109.05 }, { 41.00, -102.05 }, { 37.00, -102.05 }, { 37.00, -109.05 },
    { 41.00, -109.05 }
  });

  // New Mexico
  pushPolyline(out, {
    { 37.00, -109.05 }, { 37.00, -103.00 }, { 32.00, -103.00 }, { 31.78, -106.52 },
    { 31.33, -109.05 }, { 37.00, -109.05 }
  });

  // Arkansas
  pushPolyline(out, {
    { 36.50, -94.62 }, { 36.50, -90.15 }, { 35.95, -89.70 }, { 34.40, -90.55 },
    { 33.00, -91.15 }, { 33.00, -94.04 }, { 33.64, -94.48 }, { 35.39, -94.43 },
    { 36.50, -94.62 }
  });

  // Missouri
  pushPolyline(out, {
    { 40.58, -95.76 }, { 40.61, -91.72 }, { 38.80, -90.12 }, { 36.50, -89.54 },
    { 36.50, -94.62 }, { 39.10, -94.61 }, { 40.00, -95.31 }, { 40.58, -95.76 }
  });

  // Subtle radar range rings around KTLX (50 km and 100 km)
  pushCircleOverlay(out, kKtlxLatDeg, kKtlxLonDeg, 50.0, 64);
  pushCircleOverlay(out, kKtlxLatDeg, kKtlxLonDeg, 100.0, 72);

  return out;
}

RgPolylineSet RgMockWebBackend::generateDemoCitiesPoints() const
{
  RgPolylineSet out;
  out.shapeType = RgMapShapeType::Point;
  out.dbfFields = { "CITY_NAME" };
  out.points = {
    { 35.4676f, -97.5164f }, // Oklahoma City
    { 35.2226f, -97.4395f }, // Norman
    { 35.3395f, -97.4867f }, // Moore
    { 36.1540f, -95.9928f }, // Tulsa
    { 34.6036f, -98.3959f }, // Lawton
    { 35.6528f, -97.4781f }, // Edmond
    { 37.6872f, -97.3301f }, // Wichita
    { 32.7767f, -96.7970f }  // Dallas
  };
  return out;
}

RgMapLabelSet RgMockWebBackend::generateDemoLabels(const std::string& mapId,
                                                   const std::string& fieldName) const
{
  RgMapLabelSet out;
  if (mapId == "mock://cities.shp" && fieldName == "CITY_NAME") {
    out.fieldName = "CITY_NAME";
    out.labels = {
      { 35.4676f, -97.5164f, "Oklahoma City" },
      { 32.7767f, -96.7970f, "Dallas" },
      { 36.1540f, -95.9928f, "Tulsa" },
      { 37.6872f, -97.3301f, "Wichita" },
      { 35.2226f, -97.4395f, "Norman" },
      { 34.6036f, -98.3959f, "Lawton" },
      { 35.3395f, -97.4867f, "Moore" },
      { 35.6528f, -97.4781f, "Edmond" }
    };
  } else if (fieldName == "STATE") {
    out.fieldName = "STATE";
    out.labels = {
      { 35.50f, -97.50f, "Oklahoma" },
      { 38.50f, -98.30f, "Kansas" },
      { 32.80f, -98.80f, "Texas" },
      { 39.00f, -105.50f, "Colorado" },
      { 34.50f, -106.00f, "New Mexico" },
      { 34.80f, -92.30f, "Arkansas" },
      { 38.50f, -92.50f, "Missouri" }
    };
  }
  return out;
}

std::shared_ptr<RgColorMap> RgMockWebBackend::makeReflectivityColorMap() const
{
  auto cm = std::make_shared<RgColorMap>();
  cm->name = "Reflectivity";
  cm->unit = "dBZ";
  cm->canInterpolate = true;
  cm->missingColor = RgColor(0, 0, 0, 0);
  cm->unavailableColor = RgColor(70, 70, 80, 120);

  struct BinSpec
  {
    double l, u;
    uint8_t r, g, b;
    const char* label;
  };
  static const BinSpec kBins[] = {
    {  5.0, 10.0,   4, 233, 231, "5" },
    { 10.0, 15.0,   1, 159, 244, "10" },
    { 15.0, 20.0,   3,   0, 244, "15" },
    { 20.0, 25.0,   2, 253,   2, "20" },
    { 25.0, 30.0,   1, 197,   1, "25" },
    { 30.0, 35.0,   0, 142,   0, "30" },
    { 35.0, 40.0, 253, 248,   2, "35" },
    { 40.0, 45.0, 229, 188,   0, "40" },
    { 45.0, 50.0, 253, 149,   0, "45" },
    { 50.0, 55.0, 253,   0,   0, "50" },
    { 55.0, 60.0, 212,   0,   0, "55" },
    { 60.0, 65.0, 188,   0,   0, "60" },
    { 65.0, 70.0, 248,   0, 253, "65" },
    { 70.0, 75.0, 152,  84, 198, "70" },
    { 75.0, 95.0, 253, 253, 253, "75+" }
  };

  for (size_t i = 0; i < sizeof(kBins) / sizeof(kBins[0]); ++i) {
    const auto& s = kBins[i];
    RgColorBin b;
    b.label = s.label;
    b.isLinear = true;
    b.l = s.l;
    b.u = s.u;
    b.r = s.r;
    b.g = s.g;
    b.b = s.b;
    b.a = 225;
    if (i + 1 < sizeof(kBins) / sizeof(kBins[0])) {
      b.r2 = kBins[i + 1].r;
      b.g2 = kBins[i + 1].g;
      b.b2 = kBins[i + 1].b;
      b.a2 = 235;
    } else {
      b.r2 = s.r;
      b.g2 = s.g;
      b.b2 = s.b;
      b.a2 = 240;
    }
    cm->bins.push_back(std::move(b));
  }
  cm->buildIndex();
  return cm;
}

} // namespace w2sdl
