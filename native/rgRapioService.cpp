#include "rgRapioService.h"
#include "rgPrefsNative.h"

#include <rColor.h>
#include <rColorMap.h>
#include <rConfig.h>
#include <rConfigColorMap.h>
#include <rConstants.h>
#include <rDataTable.h>
#include <rDataType.h>
#include <rEventLoop.h>
#include <rLatLonGrid.h>
#include <rLatLonHeightGrid.h>
#include <rLLHGridN2D.h>
#include <rPTreeData.h>
#include <rRadialSet.h>
#include <rTime.h>
#include <rTimeDuration.h>
#include <rTimeHeightGrid.h>
#include <rURL.h>
#include <rUnit.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace w2sdl
{

namespace
{

int32_t readBE32(const uint8_t* p)
{
  const uint32_t v =
    (static_cast<uint32_t>(p[0]) << 24) |
    (static_cast<uint32_t>(p[1]) << 16) |
    (static_cast<uint32_t>(p[2]) << 8) |
     static_cast<uint32_t>(p[3]);
  return static_cast<int32_t>(v);
}

int32_t readLE32(const uint8_t* p)
{
  const uint32_t v =
     static_cast<uint32_t>(p[0]) |
    (static_cast<uint32_t>(p[1]) << 8) |
    (static_cast<uint32_t>(p[2]) << 16) |
    (static_cast<uint32_t>(p[3]) << 24);
  return static_cast<int32_t>(v);
}

double readLE64(const uint8_t* p)
{
  uint64_t u = 0;
  for (int i = 0; i < 8; ++i) {
    u |= static_cast<uint64_t>(p[i]) << (8 * i);
  }
  double d = 0.0;
  std::memcpy(&d, &u, sizeof(d));
  return d;
}

std::string resolveShapefilePath(const std::string& shpPath)
{
  auto tryPath = [](const std::string& candidate) -> std::string {
    if (candidate.empty()) return {};
    std::ifstream probe(candidate, std::ios::binary);
    return probe.good() ? candidate : std::string{};
  };

  rapio::URL u(shpPath);
  std::string base = u.isLocal() ? u.getPath() : shpPath;
  if (auto found = tryPath(base); !found.empty()) return found;

  std::string cfg = rapio::Config::getConfigFile(base).getPath();
  if (auto found = tryPath(cfg); !found.empty()) return found;

  if (base.size() < 4 || base.compare(base.size() - 4, 4, ".shp") != 0) {
    if (auto found = tryPath(base + ".shp"); !found.empty()) return found;
    std::string cfgShp = rapio::Config::getConfigFile(base + ".shp").getPath();
    if (auto found = tryPath(cfgShp); !found.empty()) return found;
  }
  return {};
}

uint16_t readLE16(const uint8_t* p)
{
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

std::string trimAscii(std::string_view sv)
{
  size_t b = 0;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
  size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
  return std::string(sv.substr(b, e - b));
}

bool equalsIgnoreCase(std::string_view a, std::string_view b)
{
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

std::string deriveDbfPath(const std::string& shpPath)
{
  if (shpPath.size() < 4) return {};
  auto tryCandidate = [](const std::string& cand) -> std::string {
    std::ifstream probe(cand, std::ios::binary);
    return probe.good() ? cand : std::string{};
  };
  const std::string tail = shpPath.substr(shpPath.size() - 4);
  if (equalsIgnoreCase(tail, ".shp")) {
    const std::string stem = shpPath.substr(0, shpPath.size() - 4);
    if (auto p = tryCandidate(stem + ".dbf"); !p.empty()) return p;
    if (auto p = tryCandidate(stem + ".DBF"); !p.empty()) return p;
  }
  return {};
}

struct DbfFieldInfo
{
  std::string name;
  char type = 'C';
  uint8_t length = 0;
  size_t offset = 0;
};

bool parseDbfHeader(const uint8_t* data, size_t size,
                    uint32_t& outNumRecords,
                    uint16_t& outHeaderLen,
                    uint16_t& outRecordLen,
                    std::vector<DbfFieldInfo>& outFields)
{
  outFields.clear();
  if (!data || size < 32) return false;

  outNumRecords = static_cast<uint32_t>(readLE32(data + 4));
  outHeaderLen = readLE16(data + 8);
  outRecordLen = readLE16(data + 10);
  if (outHeaderLen < 33 || outRecordLen == 0) return false;

  size_t dataOffset = 1; // skip 1-byte deleted flag
  const size_t limit = std::min<size_t>(outHeaderLen, size);
  for (size_t off = 32; off + 32 <= limit; off += 32) {
    if (data[off] == 0x0D) break;
    size_t nameLen = 0;
    while (nameLen < 11 && data[off + nameLen] != 0) ++nameLen;
    DbfFieldInfo fi;
    fi.name = trimAscii(std::string_view(reinterpret_cast<const char*>(data + off), nameLen));
    fi.type = static_cast<char>(data[off + 11]);
    fi.length = data[off + 16];
    fi.offset = dataOffset;
    dataOffset += fi.length;
    if (!fi.name.empty() && fi.length > 0) {
      outFields.push_back(std::move(fi));
    }
  }
  return !outFields.empty();
}

std::string readDbfCell(const uint8_t* rowPtr, size_t rowLen, const DbfFieldInfo& f)
{
  if (f.offset >= rowLen) return {};
  const size_t avail = std::min<size_t>(f.length, rowLen - f.offset);
  return trimAscii(std::string_view(reinterpret_cast<const char*>(rowPtr + f.offset), avail));
}

bool parseDoubleStrict(const std::string& s, double& outVal)
{
  if (s.empty()) return false;
  char* endPtr = nullptr;
  const double v = std::strtod(s.c_str(), &endPtr);
  if (endPtr == s.c_str() || *endPtr != '\0' || !std::isfinite(v)) return false;
  outVal = v;
  return true;
}

struct ShpLabelAnchor
{
  bool valid = false;
  float lat = 0.0f;
  float lon = 0.0f;
  double priority = 0.0;
};

} // namespace

std::string RgRapioService::recordKey(const std::string& product,
                                      const std::string& subtype,
                                      const std::string& timeStr)
{
  return product + "|" + subtype + "|" + timeStr;
}

RecordEntry RgRapioService::toRecordEntry(const rapio::Record& r)
{
  RecordEntry entry;
  entry.time = RgTime(static_cast<int64_t>(r.getTime().getSecondsSinceEpoch()));
  entry.timeStr = r.getTimeString();
  entry.product = r.getDataType();
  entry.subtype = r.getSubType();
  entry.isData = r.isData();
  return entry;
}

void RgRapioService::buildSnapshot(NativeSource& src, RgSourceSnapshot& outSnap)
{
  outSnap = RgSourceSnapshot{};
  outSnap.name = src.name;
  outSnap.url = src.url;
  outSnap.historyMinutes = src.historyMinutes;
  outSnap.connected = src.history.isConnected();
  outSnap.statusText = src.history.getStatusText();
  outSnap.revision = src.history.getRevision();
  outSnap.latestTime = RgTime(static_cast<int64_t>(src.history.getLatestTime().getSecondsSinceEpoch()));
  outSnap.totalRecords = src.history.getTotalRecords();
  src.lastSeenRevision = outSnap.revision;
  src.recordByKey.clear();

  if (!outSnap.connected) {
    src.cachedSnapshot = outSnap;
    src.hasCachedSnapshot = true;
    return;
  }

  for (const auto& pkv : src.history.getProducts()) {
    const auto& srcCat = pkv.second;
    ProductCatalog& dstCat = outSnap.products[pkv.first];
    dstCat.productName = srcCat.productName;
    dstCat.subtypes = srcCat.subtypes;
    dstCat.latestTime = RgTime(static_cast<int64_t>(srcCat.latestTime.getSecondsSinceEpoch()));
    dstCat.latestSubtype = srcCat.latestSubtype;
    for (const auto& skv : srcCat.bySubtype) {
      auto& vec = dstCat.bySubtype[skv.first];
      vec.reserve(skv.second.size());
      for (const auto& r : skv.second) {
        RecordEntry entry = toRecordEntry(r);
        src.recordByKey[recordKey(entry.product, entry.subtype, entry.timeStr)] = r;
        vec.push_back(std::move(entry));
      }
    }
  }
  src.cachedSnapshot = outSnap;
  src.hasCachedSnapshot = true;
}

const RgRapioService::NativeSource* RgRapioService::findSource(const std::string& name) const
{
  for (const auto& s : mySources) {
    if (s->name == name) return s.get();
  }
  return nullptr;
}

RgRapioService::NativeSource* RgRapioService::findSourceMut(const std::string& name)
{
  for (auto& s : mySources) {
    if (s->name == name) return s.get();
  }
  return nullptr;
}

std::map<std::string, ProductTextStyle> RgRapioService::loadProdTextColors()
{
  std::map<std::string, ProductTextStyle> styles;
  auto doc = rapio::Config::huntXML("misc/prodTextColors.xml");
  if (!doc || !doc->getTree()) return styles;

  auto top = doc->getTree()->getChildOptional("prodTuples");
  if (!top) return styles;

  for (const auto& tp : top->getChildren("tuple")) {
    const std::string name = tp.getAttr("name", std::string(""));
    const std::string colStr = tp.getAttr("color", std::string(""));
    const std::string hidStr = tp.getAttr("hidden", std::string(""));
    const std::string abbrev = tp.getAttr("abbrev", std::string(""));
    if (name.empty()) continue;

    ProductTextStyle st;
    st.abbrev = abbrev.empty() ? name : abbrev;
    if (!colStr.empty()) {
      rapio::Color rc(st.color.r, st.color.g, st.color.b, st.color.a);
      rc = rapio::Color::fromString(colStr, rc);
      st.color = RgColor(rc.r, rc.g, rc.b, rc.a);
    }
    st.hidden = (hidStr == "true" || hidStr == "wgonly");
    styles[name] = std::move(st);
  }
  return styles;
}

std::vector<ProductGeoRule> RgRapioService::loadProductInfoRules()
{
  std::vector<ProductGeoRule> rules;
  auto doc = rapio::Config::huntXML("misc/wgproducts.xml");
  if (!doc || !doc->getTree()) return rules;

  auto top = doc->getTree()->getChildOptional("products");
  auto rootNode = top ? *top : *doc->getTree();
  auto products = rootNode.getChildren("product");
  if (products.empty()) {
    const std::string firstTag = doc->getTree()->getFirstChildName();
    if (!firstTag.empty()) {
      if (auto outer = doc->getTree()->getChildOptional(firstTag)) {
        products = outer->getChildren("product");
      }
    }
  }

  for (const auto& e : products) {
    const std::string name = e.getAttr("name", std::string(""));
    if (name.empty()) continue;

    const std::string prodGeoXStr = e.getAttr("geoX", std::string(""));
    const bool hasProdGeoX = !prodGeoXStr.empty();
    const bool prodGeoX = (prodGeoXStr == "true" || prodGeoXStr == "1");

    auto fields = e.getChildren("class");
    if (fields.empty()) continue;

    const auto& cls = fields[0];
    const std::string className = cls.getAttr("internal", std::string(""));
    if (className.empty()) continue;

    const std::string classGeoXStr = cls.getAttr("geoX", std::string(""));
    const bool hasClassGeoX = !classGeoXStr.empty();
    const bool classGeoX = (classGeoXStr == "true" || classGeoXStr == "1");

    bool wantsGeoX = false;
    if (hasClassGeoX) {
      wantsGeoX = classGeoX;
    } else if (hasProdGeoX) {
      wantsGeoX = prodGeoX;
    } else {
      wantsGeoX = (className == "basic" || className == "stormrelvel");
    }

    rules.push_back({name, className, wantsGeoX});
  }
  return rules;
}

std::vector<MapCatalogEntry> RgRapioService::loadMapsCatalog()
{
  return wg_Prefs::loadMapsCatalog();
}

std::string RgRapioService::defaultEarthMapId()
{
  if (!myDefaultEarthMapResolved) {
    myDefaultEarthMapId = rapio::Config::getConfigFile("maps/earth_1024.ppm").getPath();
    myDefaultEarthMapResolved = true;
  }
  return myDefaultEarthMapId;
}

bool RgRapioService::addOrReconnectSource(const std::string& name, const std::string& url,
                                          int historyMinutes, RgSourceSnapshot& outSnap)
{
  if (name.empty() || url.empty()) return false;

  NativeSource* src = findSourceMut(name);
  if (!src) {
    auto created = std::make_unique<NativeSource>();
    created->name = name;
    mySources.push_back(std::move(created));
    src = mySources.back().get();
  }
  src->url = url;
  src->historyMinutes = std::max(0, historyMinutes);
  src->history.setName(src->name);

  const rapio::TimeDuration hist = (src->historyMinutes > 0)
    ? rapio::TimeDuration::Minutes(src->historyMinutes)
    : rapio::TimeDuration();

  const bool ok = src->history.connect(src->url, hist, true, true);
  buildSnapshot(*src, outSnap);
  return ok;
}

void RgRapioService::disconnectSource(const std::string& name, RgSourceSnapshot& outSnap)
{
  NativeSource* src = findSourceMut(name);
  if (!src) return;
  src->history.disconnect();
  buildSnapshot(*src, outSnap);
}

bool RgRapioService::setSourceHistory(const std::string& name, int historyMinutes,
                                      RgSourceSnapshot& outSnap)
{
  NativeSource* src = findSourceMut(name);
  if (!src) return false;
  src->historyMinutes = std::max(0, historyMinutes);
  bool ok = true;
  if (src->history.isConnected()) {
    const rapio::TimeDuration hist = (src->historyMinutes > 0)
      ? rapio::TimeDuration::Minutes(src->historyMinutes)
      : rapio::TimeDuration();
    ok = src->history.setMaxHistory(hist);
  }
  buildSnapshot(*src, outSnap);
  return ok;
}

void RgRapioService::removeSource(const std::string& name)
{
  mySources.erase(
    std::remove_if(mySources.begin(), mySources.end(),
                   [&](const std::unique_ptr<NativeSource>& s) { return s->name == name; }),
    mySources.end());
}

void RgRapioService::removeAllSources()
{
  mySources.clear();
}

void RgRapioService::pollSources(std::vector<RgSourceSnapshot>& outUpdated)
{
  outUpdated.clear();
  rapio::EventLoop::poll();
  for (auto& src : mySources) {
    if (!src->hasCachedSnapshot || src->history.getRevision() != src->lastSeenRevision) {
      RgSourceSnapshot snap;
      buildSnapshot(*src, snap);
      outUpdated.push_back(std::move(snap));
    }
  }
}

std::vector<RgSourceSnapshot> RgRapioService::getSourceSnapshots()
{
  std::vector<RgSourceSnapshot> out;
  out.reserve(mySources.size());
  for (auto& src : mySources) {
    if (!src->hasCachedSnapshot || src->history.getRevision() != src->lastSeenRevision) {
      RgSourceSnapshot snap;
      buildSnapshot(*src, snap);
    }
    out.push_back(src->cachedSnapshot);
  }
  return out;
}

bool RgRapioService::getSourceSnapshot(const std::string& name, RgSourceSnapshot& outSnap)
{
  NativeSource* src = findSourceMut(name);
  if (!src) return false;
  if (!src->hasCachedSnapshot || src->history.getRevision() != src->lastSeenRevision) {
    buildSnapshot(*src, outSnap);
  } else {
    outSnap = src->cachedSnapshot;
  }
  return true;
}

bool RgRapioService::findInitialRecord(const std::string& sourceName,
                                       const std::string& productName,
                                       const std::string& preferredSubtype,
                                       RecordEntry& outEntry) const
{
  const NativeSource* src = findSource(sourceName);
  if (!src) return false;
  rapio::Record rec;
  if (!src->history.findInitialRecord(productName, preferredSubtype, rec)) {
    return false;
  }
  outEntry = toRecordEntry(rec);
  return true;
}

bool RgRapioService::findRecordByTimeStr(const std::string& sourceName,
                                         const std::string& productName,
                                         const std::string& category,
                                         const std::string& timeStr,
                                         RecordEntry& outEntry) const
{
  const NativeSource* src = findSource(sourceName);
  if (!src || !src->history.isConnected()) return false;
  rapio::Record rec;
  if (!src->history.findRecordByTimeStr(productName, category, timeStr, rec)) {
    return false;
  }
  outEntry = toRecordEntry(rec);
  return true;
}

bool RgRapioService::findMostCurrentRecordAt(const std::string& sourceName,
                                             const std::string& productName,
                                             const std::string& subtype,
                                             const RgTime& atTime,
                                             RecordEntry& outEntry) const
{
  const NativeSource* src = findSource(sourceName);
  if (!src || !src->history.isConnected()) return false;
  rapio::Record rec;
  const rapio::Time rTime(static_cast<time_t>(atTime.getSecondsSinceEpoch()));
  if (!src->history.findMostCurrentRecordAt(productName, subtype, rTime, rec)) {
    return false;
  }
  outEntry = toRecordEntry(rec);
  return true;
}

std::shared_ptr<RgColorMap> RgRapioService::loadColorMapByName(const std::string& name)
{
  if (name.empty()) return nullptr;
  std::shared_ptr<rapio::ColorMap> cm = rapio::ConfigColorMap::getColorMap(name);
  if (!cm) return nullptr;
  return convertColorMap(*cm);
}

std::shared_ptr<RgColorMap> RgRapioService::convertColorMap(const rapio::ColorMap& cm)
{
  auto out = std::make_shared<RgColorMap>();
  out->name = cm.getName();
  out->unit = cm.getUnit();
  out->canInterpolate = cm.canInterpolateBetweenValues();

  unsigned char r = 0, g = 0, b = 0, a = 255;
  cm.getColor(rapio::Constants::MissingData, r, g, b, a);
  out->missingColor = RgColor(r, g, b, a);
  cm.getColor(rapio::Constants::DataUnavailable, r, g, b, a);
  out->unavailableColor = RgColor(r, g, b, a);

  const auto& srcBins = cm.getBins();
  out->bins.reserve(srcBins.size());
  for (const auto& sb : srcBins) {
    RgColorBin db;
    db.label = sb.myLabel;
    db.isLinear = sb.myIsLinear;
    db.l = sb.l;
    db.u = sb.u;
    db.r = sb.r;
    db.g = sb.g;
    db.b = sb.b;
    db.a = sb.a;
    db.r2 = sb.r2;
    db.g2 = sb.g2;
    db.b2 = sb.b2;
    db.a2 = sb.a2;
    db.d = sb.d;
    out->bins.push_back(std::move(db));
  }
  if (out->bins.empty()) {
    // Fallback for NullColorMap so unknown colormap keys remain visible instead of transparent
    out->missingColor = RgColor(0, 0, 0, 0);
    out->unavailableColor = RgColor(0, 0, 255, 255);
    auto makeSolidBin = [](const std::string& lbl, double l, double u,
                           uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
      RgColorBin bin;
      bin.label = lbl;
      bin.isLinear = false;
      bin.l = l;
      bin.u = u;
      bin.r = bin.r2 = cr;
      bin.g = bin.g2 = cg;
      bin.b = bin.b2 = cb;
      bin.a = bin.a2 = ca;
      return bin;
    };
    const double kInf = HUGE_VAL;
    out->bins.push_back(makeSolidBin("RF", -kInf, -99900.5, 255, 255, 0, 255));
    out->bins.push_back(makeSolidBin("MD", -99900.5, -99899.5, 0, 0, 0, 0));
    out->bins.push_back(makeSolidBin("data", -99899.5, kInf, 0, 255, 0, 255));
  }
  out->buildIndex();
  return out;
}

RgUnitTransform RgRapioService::convertUnitTransform(const std::string& fromUnit,
                                                       const std::string& toUnit)
{
  RgUnitTransform out;
  if (fromUnit.empty() || fromUnit == "dimensionless" || fromUnit == "SI" ||
      toUnit.empty() || fromUnit == toUnit) {
    return out;
  }
  rapio::Unit::UnitConverter uc;
  if (rapio::Unit::getConverter(fromUnit, toUnit, uc)) {
    out.valid = true;
    out.slope = uc.slope;
    out.intercept = uc.intercept;
  }
  return out;
}

std::shared_ptr<RgRadialData> RgRapioService::convertRadialSet(const rapio::RadialSet& rs)
{
  const size_t nRad = rs.getNumRadials();
  const size_t nGate = rs.getNumGates();
  const auto data2D = rs.getFloat2DPtr();
  if (nRad == 0 || nGate == 0 || !data2D) return nullptr;

  auto out = std::make_shared<RgRadialData>();
  const rapio::LLH rloc = rs.getRadarLocation();
  out->radarLocation = RgLLH(rloc.getLatitudeDeg(), rloc.getLongitudeDeg(), rloc.getHeightKM());
  out->elevationDeg = static_cast<double>(rs.getElevationDegs());
  out->elevationCos = static_cast<double>(rs.getElevationCos());
  out->distToFirstGateM = rs.getDistanceToFirstGateM();
  out->gateWidthKm = static_cast<double>(rs.getGateWidthKMs());
  out->numRadials = nRad;
  out->numGates = nGate;

  if (const auto azPtr = rs.getFloat1DPtr(rapio::RadialSet::Azimuth)) {
    out->azimuths.assign(azPtr->begin(), azPtr->end());
  }
  if (const auto bwPtr = rs.getFloat1DPtr(rapio::RadialSet::BeamWidth)) {
    out->beamWidths.assign(bwPtr->begin(), bwPtr->end());
  }
  if (const auto spVec = const_cast<rapio::RadialSet&>(rs).getAzimuthSpacingVector()) {
    if (const auto* spPtr = spVec->ptr()) {
      out->azimuthSpacings.assign(spPtr->begin(), spPtr->end());
    }
  }

  out->values.resize(nRad * nGate);
  for (size_t r = 0; r < nRad; ++r) {
    std::copy_n(&(*data2D)[r][0], nGate, &out->values[r * nGate]);
  }
  out->buildAzimuthLUT(4);
  return out;
}

std::shared_ptr<RgGridData> RgRapioService::convertLatLonGrid(const rapio::LatLonGrid& llg)
{
  const size_t rows = llg.getNumLats();
  const size_t cols = llg.getNumLons();
  const auto data2D = llg.getFloat2DPtr();
  if (rows == 0 || cols == 0 || !data2D) return nullptr;

  auto out = std::make_shared<RgGridData>();
  const rapio::LLH orig = llg.getLocation();
  out->origin = RgLLH(orig.getLatitudeDeg(), orig.getLongitudeDeg(), orig.getHeightKM());
  out->latSpacingDeg = static_cast<double>(llg.getLatSpacing());
  out->lonSpacingDeg = static_cast<double>(llg.getLonSpacing());
  out->numLats = rows;
  out->numLons = cols;

  out->values.resize(rows * cols);
  for (size_t r = 0; r < rows; ++r) {
    std::copy_n(&(*data2D)[r][0], cols, &out->values[r * cols]);
  }
  return out;
}

std::shared_ptr<RgHeightGridData> RgRapioService::convertLatLonHeightGrid(const rapio::LatLonHeightGrid& llhg)
{
  const size_t numLayers = llhg.getNumLayers();
  const size_t rows = llhg.getNumLats();
  const size_t cols = llhg.getNumLons();
  if (numLayers == 0 || rows == 0 || cols == 0) return nullptr;

  const rapio::LLH orig = llhg.getLocation();
  const double origLat = orig.getLatitudeDeg();
  const double origLon = orig.getLongitudeDeg();
  const double dLat = static_cast<double>(llhg.getLatSpacing());
  const double dLon = static_cast<double>(llhg.getLonSpacing());
  const auto heightArr = llhg.getFloat1DPtr("Height");
  const auto data3D = llhg.getFloat3DPtr();
  const auto* n2d = dynamic_cast<const rapio::LLHGridN2D*>(&llhg);

  if (!data3D && !n2d) return nullptr;

  struct LayerPair
  {
    float heightKm = 0.0f;
    std::shared_ptr<RgGridData> grid;
  };
  std::vector<LayerPair> pairs;
  pairs.reserve(numLayers);

  for (size_t z = 0; z < numLayers; ++z) {
    float hMeters = 0.0f;
    if (heightArr && z < heightArr->size()) {
      hMeters = (*heightArr)[z];
    } else {
      hMeters = static_cast<float>(llhg.getLayerValue(z));
    }
    const float hKm = hMeters / 1000.0f;

    std::shared_ptr<RgGridData> layer;
    if (data3D) {
      layer = std::make_shared<RgGridData>();
      layer->origin = RgLLH(origLat, origLon, static_cast<double>(hKm));
      layer->latSpacingDeg = dLat;
      layer->lonSpacingDeg = dLon;
      layer->numLats = rows;
      layer->numLons = cols;
      layer->values.resize(rows * cols);
      for (size_t r = 0; r < rows; ++r) {
        std::copy_n(&(*data3D)[z][r][0], cols, &layer->values[r * cols]);
      }
    } else if (n2d) {
      auto g2d = const_cast<rapio::LLHGridN2D*>(n2d)->get(z);
      if (!g2d) continue;
      layer = convertLatLonGrid(*g2d);
      if (!layer) continue;
      layer->origin = RgLLH(origLat, origLon, static_cast<double>(hKm));
    }

    if (layer) {
      pairs.push_back({ hKm, std::move(layer) });
    }
  }

  if (pairs.empty()) return nullptr;

  std::sort(pairs.begin(), pairs.end(), [](const LayerPair& a, const LayerPair& b) {
    return a.heightKm < b.heightKm;
  });

  auto out = std::make_shared<RgHeightGridData>();
  out->origin = RgLLH(origLat, origLon, static_cast<double>(pairs.front().heightKm));
  out->latSpacingDeg = dLat;
  out->lonSpacingDeg = dLon;
  out->numLayers = pairs.size();
  out->numLats = rows;
  out->numLons = cols;
  out->heightsKm.reserve(pairs.size());
  out->layers.reserve(pairs.size());
  for (auto& p : pairs) {
    out->heightsKm.push_back(p.heightKm);
    out->layers.push_back(std::move(p.grid));
  }
  return out;
}

std::shared_ptr<RgTimeHeightData> RgRapioService::convertTimeHeightGrid(const rapio::TimeHeightGrid& thg)
{
  const size_t numTimes = thg.getNumTimes();
  const size_t numHeights = thg.getNumHeights();
  if (numTimes == 0 || numHeights == 0) return nullptr;

  const auto data2D = thg.getFloat2DPtr(rapio::Constants::PrimaryDataName);
  if (!data2D) return nullptr;

  const auto timeArr = thg.getFloat1DPtr("Time");
  const auto htArr = thg.getFloat1DPtr("Ht");

  std::vector<float> rawTimes(numTimes);
  std::vector<size_t> tOrder(numTimes);
  for (size_t t = 0; t < numTimes; ++t) {
    rawTimes[t] = (timeArr && t < timeArr->size()) ? (*timeArr)[t] : static_cast<float>(t * 300.0);
    tOrder[t] = t;
  }
  std::sort(tOrder.begin(), tOrder.end(), [&](size_t a, size_t b) {
    return rawTimes[a] < rawTimes[b];
  });

  std::vector<float> rawHeightsKm(numHeights);
  std::vector<size_t> hOrder(numHeights);
  for (size_t h = 0; h < numHeights; ++h) {
    const float hMeters = (htArr && h < htArr->size()) ? (*htArr)[h] : static_cast<float>(h * 500.0);
    rawHeightsKm[h] = hMeters / 1000.0f;
    hOrder[h] = h;
  }
  std::sort(hOrder.begin(), hOrder.end(), [&](size_t a, size_t b) {
    return rawHeightsKm[a] < rawHeightsKm[b];
  });

  auto out = std::make_shared<RgTimeHeightData>();
  const rapio::LLH loc = thg.getLocation();
  out->location = RgLLH(loc.getLatitudeDeg(), loc.getLongitudeDeg(), loc.getHeightKM());
  out->baseTime = RgTime(thg.getTime().getSecondsSinceEpoch());
  out->numTimes = numTimes;
  out->numHeights = numHeights;
  out->timeOffsetsSec.resize(numTimes);
  out->heightsKm.resize(numHeights);
  out->values.resize(numTimes * numHeights);

  for (size_t ti = 0; ti < numTimes; ++ti) {
    out->timeOffsetsSec[ti] = rawTimes[tOrder[ti]];
  }
  for (size_t hi = 0; hi < numHeights; ++hi) {
    out->heightsKm[hi] = rawHeightsKm[hOrder[hi]];
  }
  for (size_t ti = 0; ti < numTimes; ++ti) {
    const size_t srcT = tOrder[ti];
    for (size_t hi = 0; hi < numHeights; ++hi) {
      out->values[ti * numHeights + hi] = (*data2D)[srcT][hOrder[hi]];
    }
  }
  return out;
}

std::shared_ptr<RgDataTableData> RgRapioService::convertDataTable(const rapio::DataTable& dt)
{
  const auto& colNames = dt.getColumnNames();
  if (colNames.empty()) return nullptr;

  auto out = std::make_shared<RgDataTableData>();
  const rapio::LLH loc = dt.getLocation();
  out->origin = RgLLH(loc.getLatitudeDeg(), loc.getLongitudeDeg(), loc.getHeightKM());
  out->time = RgTime(dt.getTime().getSecondsSinceEpoch());
  out->numRows = dt.getRowCount();
  out->columns.reserve(colNames.size());

  for (const std::string& name : colNames) {
    const rapio::DataColumn& srcCol = dt.getColumn(name);
    RgTableColumn dst;
    dst.name = name;
    dst.units = srcCol.getUnits();
    if (dst.units == "dimensionless") dst.units.clear();

    switch (srcCol.getType()) {
      case rapio::DataColumn::Type::Integer: {
        dst.type = RgTableColumn::Type::Integer;
        const auto& srcVec = srcCol.getIntVector();
        dst.intVals.reserve(srcVec.size());
        for (int v : srcVec) dst.intVals.push_back(static_cast<int32_t>(v));
        break;
      }
      case rapio::DataColumn::Type::Float: {
        dst.type = RgTableColumn::Type::Float;
        dst.floatVals = srcCol.getFloatVector();
        break;
      }
      case rapio::DataColumn::Type::String:
      default: {
        dst.type = RgTableColumn::Type::String;
        dst.strVals = srcCol.getStringVector();
        break;
      }
    }
    out->columns.push_back(std::move(dst));
  }

  out->detectSemanticColumns();
  return out;
}

bool RgRapioService::resolveRecord(const std::string& sourceName, const RecordEntry& entry,
                                   rapio::Record& outRec) const
{
  outRec = rapio::Record{};
  const NativeSource* src = findSource(sourceName);
  if (!src) return false;

  const std::string key = recordKey(entry.product, entry.subtype, entry.timeStr);
  auto rit = src->recordByKey.find(key);
  if (rit != src->recordByKey.end()) {
    outRec = rit->second;
  } else {
    if (!src->history.findRecordByTimeStr(entry.product, entry.subtype, entry.timeStr, outRec)) {
      return false;
    }
  }
  return outRec.isData();
}

bool RgRapioService::loadProductFromRecord(const rapio::Record& rec, RgProductData& outData)
{
  outData = RgProductData{};
  if (!rec.isData()) return false;

  std::shared_ptr<rapio::DataType> dt = rec.createObject();
  if (!dt) return false;

  if (const auto* rs = dynamic_cast<const rapio::RadialSet*>(dt.get())) {
    outData.radial = convertRadialSet(*rs);
    if (!outData.radial) return false;
    outData.kind = RgProductData::Kind::Radial;
  } else if (const auto* llhg = dynamic_cast<const rapio::LatLonHeightGrid*>(dt.get())) {
    outData.heightGrid = convertLatLonHeightGrid(*llhg);
    if (!outData.heightGrid) return false;
    outData.kind = RgProductData::Kind::LatLonHeightGrid;
  } else if (const auto* thg = dynamic_cast<const rapio::TimeHeightGrid*>(dt.get())) {
    outData.timeHeight = convertTimeHeightGrid(*thg);
    if (!outData.timeHeight) return false;
    outData.kind = RgProductData::Kind::TimeHeightGrid;
  } else if (const auto* tab = dynamic_cast<const rapio::DataTable*>(dt.get())) {
    outData.dataTable = convertDataTable(*tab);
    if (!outData.dataTable) return false;
    outData.kind = RgProductData::Kind::DataTable;
  } else if (const auto* llg = dynamic_cast<const rapio::LatLonGrid*>(dt.get())) {
    outData.grid = convertLatLonGrid(*llg);
    if (!outData.grid) return false;
    outData.kind = RgProductData::Kind::LatLonGrid;
  } else {
    return false;
  }

  outData.typeName = dt->getTypeName();
  outData.rawUnits = dt->getUnits();
  dt->getString("vcp", outData.vcp);
  outData.expiryInterval = RgTimeDuration::Seconds(dt->getExpiryInterval().seconds());

  std::shared_ptr<rapio::ColorMap> cm = dt->getColorMap();
  outData.colorMapName = cm ? cm->getName() : dt->getColorMapName();
  if (cm) {
    outData.colorMap = convertColorMap(*cm);
    outData.colorMapUnitConv = convertUnitTransform(outData.rawUnits, cm->getUnit());
  }
  return true;
}

bool RgRapioService::loadProduct(const std::string& sourceName, const RecordEntry& entry,
                                 RgProductData& outData)
{
  outData = RgProductData{};
  rapio::Record rec;
  if (!resolveRecord(sourceName, entry, rec)) return false;
  return loadProductFromRecord(rec, outData);
}

bool RgRapioService::resolveVolumeRecords(const RgVolumeRequest& req,
                                          std::vector<rapio::Record>& outRecs,
                                          std::string& outVolumeKey,
                                          bool& outUnchanged) const
{
  outRecs.clear();
  outVolumeKey.clear();
  outUnchanged = false;

  const NativeSource* src = findSource(req.sourceName);
  if (!src) return false;

  const std::string key = recordKey(req.currentRec.product, req.currentRec.subtype, req.currentRec.timeStr);
  auto rit = src->recordByKey.find(key);
  rapio::Record startRec;
  if (rit != src->recordByKey.end()) {
    startRec = rit->second;
  } else if (!src->history.findRecordByTimeStr(req.currentRec.product, req.currentRec.subtype,
                                               req.currentRec.timeStr, startRec)) {
    return false;
  }
  if (startRec.getDataType().empty()) return false;

  bool fetched = false;
  if (req.useVirtualVolume) {
    rapio::Time cutoffTime;
    fetched = src->history.fetchVirtualVolume(startRec, outRecs, &cutoffTime);
    if (!fetched || outRecs.empty()) {
      outRecs.clear();
      fetched = src->history.fetchTraditionalVolume(startRec, outRecs);
    }
  } else {
    fetched = src->history.fetchTraditionalVolume(startRec, outRecs);
  }

  if (!fetched || outRecs.empty()) {
    outRecs.clear();
    outRecs.push_back(startRec);
  }

  std::ostringstream keyStream;
  keyStream << req.sourceName << "|" << req.activeProductName << "|"
            << (req.useVirtualVolume ? "V|" : "T|");
  if (req.applySrm) {
    keyStream << req.srmDirectionDeg << "," << req.srmSpeedMs << "|";
  }
  for (const auto& r : outRecs) {
    if (!r.getDataType().empty()) {
      keyStream << r.getDataType() << ":" << r.getSubType() << ":" << r.getTimeString() << ";";
    }
  }
  outVolumeKey = keyStream.str();
  if (!req.currentVolumeKey.empty() && outVolumeKey == req.currentVolumeKey) {
    outUnchanged = true;
    return true;
  }

  return true;
}

bool RgRapioService::loadVolumeFromRecords(const std::vector<rapio::Record>& volRecs,
                                           const std::string& volumeKey,
                                           const std::string& activeProductName,
                                           bool applySrm,
                                           float srmSpeedMs,
                                           float srmDirectionDeg,
                                           RgVolumeLoadResult& outVol)
{
  outVol = RgVolumeLoadResult{};
  if (volRecs.empty()) return false;

  std::vector<std::shared_ptr<rapio::RadialSet>> radialSlices;
  std::vector<std::shared_ptr<rapio::LatLonGrid>> llgSlices;
  std::shared_ptr<rapio::LatLonHeightGrid> singleLlhg;
  std::vector<std::string> recLines;
  recLines.reserve(volRecs.size());

  for (const auto& r : volRecs) {
    if (r.getDataType().empty()) continue;
    {
      std::string line = r.getDataType();
      if (!r.getSubType().empty()) {
        line += " ";
        line += r.getSubType();
      }
      if (!r.getTimeString().empty()) {
        line += " ";
        line += r.getTimeString();
      }
      if (!line.empty()) recLines.push_back(std::move(line));
    }

    std::shared_ptr<rapio::DataType> dt = r.createObject();
    if (!dt) continue;

    if (auto rs = std::dynamic_pointer_cast<rapio::RadialSet>(dt)) {
      if (rs->getNumRadials() == 0 || rs->getNumGates() == 0) continue;
      auto norm = rapio::RadialSet::Normalize(rs);
      if (!norm) continue;
      if (applySrm && (srmDirectionDeg != 0.0f || srmSpeedMs != 0.0f)) {
        norm->stormMotionAdjust(srmSpeedMs, srmDirectionDeg);
      }
      radialSlices.push_back(std::move(norm));
    } else if (auto llhg = std::dynamic_pointer_cast<rapio::LatLonHeightGrid>(dt)) {
      if (llhg->getNumLayers() > 0 && llhg->getNumLats() > 0 && llhg->getNumLons() > 0) {
        if (auto conv = convertLatLonHeightGrid(*llhg)) {
          outVol.gridSlices.reserve(outVol.gridSlices.size() + conv->layers.size());
          for (auto& slice : conv->layers) {
            outVol.gridSlices.push_back(std::move(slice));
          }
          if (!singleLlhg) singleLlhg = llhg;
        }
      }
    } else if (auto llg = std::dynamic_pointer_cast<rapio::LatLonGrid>(dt)) {
      if (llg->getNumLats() == 0 || llg->getNumLons() == 0) continue;
      llgSlices.push_back(std::move(llg));
    }
  }

  std::shared_ptr<rapio::DataType> firstDt;
  if (!radialSlices.empty()) {
    std::sort(radialSlices.begin(), radialSlices.end(),
              [](const std::shared_ptr<rapio::RadialSet>& a,
                 const std::shared_ptr<rapio::RadialSet>& b) {
                return a->getElevationDegs() < b->getElevationDegs();
              });
    for (const auto& rs : radialSlices) {
      if (auto conv = convertRadialSet(*rs)) {
        outVol.radialSlices.push_back(std::move(conv));
      }
    }
    if (!outVol.radialSlices.empty()) {
      firstDt = radialSlices.front();
      const auto& loc = outVol.radialSlices.front()->radarLocation;
      outVol.radarLat = loc.latDeg;
      outVol.radarLon = loc.lonDeg;
      outVol.radarHeightKm = loc.heightKm;
      outVol.hasRadarLoc = true;
    }
  } else if (!outVol.gridSlices.empty() || !llgSlices.empty()) {
    if (!llgSlices.empty()) {
      std::sort(llgSlices.begin(), llgSlices.end(),
                [](const std::shared_ptr<rapio::LatLonGrid>& a,
                   const std::shared_ptr<rapio::LatLonGrid>& b) {
                  return a->getLocation().getHeightKM() < b->getLocation().getHeightKM();
                });
      for (const auto& llg : llgSlices) {
        if (auto conv = convertLatLonGrid(*llg)) {
          outVol.gridSlices.push_back(std::move(conv));
        }
      }
      firstDt = llgSlices.front();
    } else if (singleLlhg) {
      std::sort(outVol.gridSlices.begin(), outVol.gridSlices.end(),
                [](const std::shared_ptr<RgGridData>& a,
                   const std::shared_ptr<RgGridData>& b) {
                  return a->origin.heightKm < b->origin.heightKm;
                });
      firstDt = singleLlhg;
    }
    if (!outVol.gridSlices.empty()) {
      const auto& g0 = *outVol.gridSlices.front();
      outVol.radarLat = g0.origin.latDeg - 0.5 * static_cast<double>(g0.numLats) * g0.latSpacingDeg;
      outVol.radarLon = g0.origin.lonDeg + 0.5 * static_cast<double>(g0.numLons) * g0.lonSpacingDeg;
      outVol.radarHeightKm = 0.0;
      outVol.hasRadarLoc = true;
    }
  }

  if (!firstDt || (outVol.radialSlices.empty() && outVol.gridSlices.empty())) {
    return false;
  }

  outVol.volumeKey = volumeKey;
  outVol.debugRecordLines = std::move(recLines);

  std::string cmKey = firstDt->getColorMapName();
  if (cmKey.empty()) cmKey = activeProductName;
  if (cmKey.empty()) cmKey = firstDt->getTypeName();

  std::shared_ptr<rapio::ColorMap> cm = !cmKey.empty()
    ? rapio::ConfigColorMap::getColorMap(cmKey)
    : firstDt->getColorMap();
  if (!cm) cm = firstDt->getColorMap();

  outVol.rawUnit = firstDt->getUnits();
  if (cm) {
    outVol.colorMap = convertColorMap(*cm);
    outVol.colorMapName = cm->getName();
    outVol.units = !cm->getUnit().empty() ? cm->getUnit() : outVol.rawUnit;
    outVol.colorMapUnitConv = convertUnitTransform(outVol.rawUnit, cm->getUnit());
  } else {
    outVol.units = outVol.rawUnit;
  }

  return true;
}

bool RgRapioService::loadVolume(const std::string& sourceName,
                                const RecordEntry& currentRec,
                                const std::string& activeProductName,
                                bool useVirtualVolume,
                                bool applySrm,
                                float srmSpeedMs,
                                float srmDirectionDeg,
                                const std::string& currentVolumeKey,
                                bool& outUnchanged,
                                RgVolumeLoadResult& outVol)
{
  outUnchanged = false;
  outVol = RgVolumeLoadResult{};

  RgVolumeRequest req;
  req.sourceName = sourceName;
  req.currentRec = currentRec;
  req.activeProductName = activeProductName;
  req.useVirtualVolume = useVirtualVolume;
  req.applySrm = applySrm;
  req.srmSpeedMs = srmSpeedMs;
  req.srmDirectionDeg = srmDirectionDeg;
  req.currentVolumeKey = currentVolumeKey;

  std::vector<rapio::Record> volRecs;
  std::string newKey;
  if (!resolveVolumeRecords(req, volRecs, newKey, outUnchanged)) {
    return false;
  }
  if (outUnchanged) {
    return true;
  }
  return loadVolumeFromRecords(volRecs, newKey, activeProductName,
                               applySrm, srmSpeedMs, srmDirectionDeg, outVol);
}

bool RgRapioService::loadEarthTexture(const std::string& mapId, RgEarthImage& outImg)
{
  outImg = RgEarthImage{};
  if (mapId.empty()) return false;

  std::ifstream tf(mapId, std::ios::in | std::ios::binary);
  if (!tf.good()) return false;

  std::string magic;
  int w = 0, h = 0, maxval = 0;
  tf >> magic >> w >> h >> maxval;
  if (magic != "P6" || w <= 0 || h <= 0 || maxval <= 0 || maxval > 255) {
    return false;
  }
  char sep = 0;
  tf.get(sep);

  const size_t rgbBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 3;
  std::vector<uint8_t> rgb(rgbBytes);
  tf.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgbBytes));
  if (!tf) return false;

  outImg.width = w;
  outImg.height = h;
  outImg.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
  const size_t nPix = static_cast<size_t>(w) * static_cast<size_t>(h);
  for (size_t i = 0; i < nPix; ++i) {
    outImg.rgba[i * 4 + 0] = rgb[i * 3 + 0];
    outImg.rgba[i * 4 + 1] = rgb[i * 3 + 1];
    outImg.rgba[i * 4 + 2] = rgb[i * 3 + 2];
    outImg.rgba[i * 4 + 3] = 255;
  }
  return true;
}

bool RgRapioService::loadShapefile(const std::string& mapId, RgPolylineSet& outPolylines)
{
  outPolylines = RgPolylineSet{};
  const std::string resolved = resolveShapefilePath(mapId);
  if (resolved.empty()) return false;

  std::ifstream ifs(resolved, std::ios::binary | std::ios::ate);
  if (!ifs.is_open()) return false;
  const std::streamoff fsize = ifs.tellg();
  if (fsize < 100) return false;
  ifs.seekg(0, std::ios::beg);

  std::vector<uint8_t> buf(static_cast<size_t>(fsize));
  if (!ifs.read(reinterpret_cast<char*>(buf.data()), fsize)) return false;

  // ESRI Shapefile main header (100 bytes): magic 9994 (BE), version 1000 (LE)
  if (readBE32(buf.data()) != 9994 || readLE32(buf.data() + 28) != 1000) {
    return false;
  }

  const int32_t fileShapeType = readLE32(buf.data() + 32);
  if (fileShapeType == 1 || fileShapeType == 11 || fileShapeType == 21) {
    outPolylines.shapeType = RgMapShapeType::Point;
  } else if (fileShapeType == 3 || fileShapeType == 13 || fileShapeType == 23) {
    outPolylines.shapeType = RgMapShapeType::PolyLine;
  } else if (fileShapeType == 5 || fileShapeType == 15 || fileShapeType == 25) {
    outPolylines.shapeType = RgMapShapeType::Polygon;
  }

  size_t pos = 100;
  while (pos + 8 <= buf.size()) {
    const int32_t contentWords = readBE32(buf.data() + pos + 4);
    pos += 8;
    if (contentWords < 2) break;
    const size_t contentBytes = static_cast<size_t>(contentWords) * 2;
    if (pos + contentBytes > buf.size()) break;

    const size_t recStart = pos;
    pos += contentBytes;

    const int32_t shapeType = readLE32(buf.data() + recStart);
    if (shapeType == 1 || shapeType == 11 || shapeType == 21) {
      if (contentBytes >= 20) {
        const double x = readLE64(buf.data() + recStart + 4);
        const double y = readLE64(buf.data() + recStart + 12);
        if (std::isfinite(x) && std::isfinite(y) &&
            y >= -90.0 && y <= 90.0 && x >= -180.0 && x <= 180.0) {
          outPolylines.points.push_back({ static_cast<float>(y), static_cast<float>(x) });
        }
      }
      continue;
    }

    if (shapeType != 3 && shapeType != 5 &&
        shapeType != 13 && shapeType != 15 &&
        shapeType != 23 && shapeType != 25) {
      continue;
    }

    if (contentBytes < 44) continue;
    const int32_t numParts = readLE32(buf.data() + recStart + 36);
    const int32_t numPoints = readLE32(buf.data() + recStart + 40);
    if (numParts <= 0 || numPoints < 2) continue;

    const size_t partsBytes = static_cast<size_t>(numParts) * 4;
    const size_t ptsOffset = recStart + 44 + partsBytes;
    const size_t ptsBytes = static_cast<size_t>(numPoints) * 16;
    if (44 + partsBytes + ptsBytes > contentBytes) continue;

    for (int32_t partIdx = 0; partIdx < numParts; ++partIdx) {
      const int32_t startPt = readLE32(buf.data() + recStart + 44 + static_cast<size_t>(partIdx) * 4);
      const int32_t endPt = (partIdx + 1 < numParts)
                              ? readLE32(buf.data() + recStart + 44 + static_cast<size_t>(partIdx + 1) * 4)
                              : numPoints;
      if (startPt < 0 || endPt > numPoints || startPt + 1 >= endPt) continue;
      for (int32_t pt = startPt; pt + 1 < endPt; ++pt) {
        const uint8_t* pA = buf.data() + ptsOffset + static_cast<size_t>(pt) * 16;
        const uint8_t* pB = buf.data() + ptsOffset + static_cast<size_t>(pt + 1) * 16;
        const double xA = readLE64(pA);
        const double yA = readLE64(pA + 8);
        const double xB = readLE64(pB);
        const double yB = readLE64(pB + 8);
        outPolylines.segments.push_back({
          static_cast<float>(yA), static_cast<float>(xA),
          static_cast<float>(yB), static_cast<float>(xB)
        });
      }
    }
  }

  if (outPolylines.shapeType == RgMapShapeType::Unknown) {
    if (!outPolylines.points.empty() && outPolylines.segments.empty()) {
      outPolylines.shapeType = RgMapShapeType::Point;
    } else if (!outPolylines.segments.empty()) {
      outPolylines.shapeType = RgMapShapeType::PolyLine;
    }
  }

  // Inspect sibling .dbf header (if present) for attribute column names
  if (const std::string dbfPath = deriveDbfPath(resolved); !dbfPath.empty()) {
    std::ifstream dbfs(dbfPath, std::ios::binary | std::ios::ate);
    if (dbfs.is_open()) {
      const std::streamoff dbfSize = dbfs.tellg();
      if (dbfSize >= 32) {
        const size_t readCap = static_cast<size_t>(std::min<std::streamoff>(dbfSize, 65536));
        std::vector<uint8_t> dbfHdr(readCap);
        dbfs.seekg(0, std::ios::beg);
        if (dbfs.read(reinterpret_cast<char*>(dbfHdr.data()), static_cast<std::streamsize>(readCap))) {
          uint32_t nRec = 0;
          uint16_t hdrLen = 0, recLen = 0;
          std::vector<DbfFieldInfo> fields;
          if (parseDbfHeader(dbfHdr.data(), dbfHdr.size(), nRec, hdrLen, recLen, fields)) {
            std::unordered_set<std::string> seen;
            for (const auto& f : fields) {
              if (seen.insert(f.name).second) {
                outPolylines.dbfFields.push_back(f.name);
              }
            }
          }
        }
      }
    }
  }

  return !outPolylines.empty();
}

bool RgRapioService::loadShapefileLabels(const std::string& mapId, const std::string& fieldName,
                                         RgMapLabelSet& outLabels)
{
  outLabels = RgMapLabelSet{};
  if (fieldName.empty()) return false;

  const std::string resolved = resolveShapefilePath(mapId);
  if (resolved.empty()) return false;
  const std::string dbfPath = deriveDbfPath(resolved);
  if (dbfPath.empty()) return false;

  std::vector<uint8_t> dbfBuf;
  {
    std::ifstream dbfs(dbfPath, std::ios::binary | std::ios::ate);
    if (!dbfs.is_open()) return false;
    const std::streamoff fsize = dbfs.tellg();
    if (fsize < 33) return false;
    dbfBuf.resize(static_cast<size_t>(fsize));
    dbfs.seekg(0, std::ios::beg);
    if (!dbfs.read(reinterpret_cast<char*>(dbfBuf.data()), fsize)) return false;
  }

  uint32_t numDbfRecs = 0;
  uint16_t headerLen = 0, recordLen = 0;
  std::vector<DbfFieldInfo> fields;
  if (!parseDbfHeader(dbfBuf.data(), dbfBuf.size(), numDbfRecs, headerLen, recordLen, fields)) {
    return false;
  }

  int targetIdx = -1;
  for (size_t i = 0; i < fields.size(); ++i) {
    if (fields[i].name == fieldName) {
      targetIdx = static_cast<int>(i);
      break;
    }
  }
  if (targetIdx < 0) {
    for (size_t i = 0; i < fields.size(); ++i) {
      if (equalsIgnoreCase(fields[i].name, fieldName)) {
        targetIdx = static_cast<int>(i);
        break;
      }
    }
  }
  if (targetIdx < 0) return false;

  int latIdx = -1, lonIdx = -1, popIdx = -1;
  static const char* kPopCandidates[] = { "POP_98", "POP1990", "POP_90", "POPULATION", "POP" };
  int bestPopRank = 999;
  for (size_t i = 0; i < fields.size(); ++i) {
    if (latIdx < 0 && equalsIgnoreCase(fields[i].name, "LAT")) latIdx = static_cast<int>(i);
    if (lonIdx < 0 && equalsIgnoreCase(fields[i].name, "LON")) lonIdx = static_cast<int>(i);
    for (int rank = 0; rank < 5; ++rank) {
      if (rank < bestPopRank && equalsIgnoreCase(fields[i].name, kPopCandidates[rank])) {
        bestPopRank = rank;
        popIdx = static_cast<int>(i);
      }
    }
  }

  // Parse .shp record anchors in order
  std::vector<ShpLabelAnchor> shpAnchors;
  {
    std::ifstream ifs(resolved, std::ios::binary | std::ios::ate);
    if (ifs.is_open()) {
      const std::streamoff fsize = ifs.tellg();
      if (fsize >= 100) {
        std::vector<uint8_t> buf(static_cast<size_t>(fsize));
        ifs.seekg(0, std::ios::beg);
        if (ifs.read(reinterpret_cast<char*>(buf.data()), fsize) &&
            readBE32(buf.data()) == 9994 && readLE32(buf.data() + 28) == 1000) {
          shpAnchors.reserve(numDbfRecs);
          size_t pos = 100;
          while (pos + 8 <= buf.size()) {
            const int32_t contentWords = readBE32(buf.data() + pos + 4);
            pos += 8;
            if (contentWords < 2) break;
            const size_t contentBytes = static_cast<size_t>(contentWords) * 2;
            if (pos + contentBytes > buf.size()) break;

            const size_t recStart = pos;
            pos += contentBytes;

            ShpLabelAnchor anchor;
            const int32_t shapeType = readLE32(buf.data() + recStart);
            if (shapeType == 1 || shapeType == 11 || shapeType == 21) {
              if (contentBytes >= 20) {
                const double x = readLE64(buf.data() + recStart + 4);
                const double y = readLE64(buf.data() + recStart + 12);
                if (std::isfinite(x) && std::isfinite(y) &&
                    y >= -90.0 && y <= 90.0 && x >= -180.0 && x <= 180.0) {
                  anchor.valid = true;
                  anchor.lat = static_cast<float>(y);
                  anchor.lon = static_cast<float>(x);
                }
              }
            } else if ((shapeType == 3 || shapeType == 5 ||
                        shapeType == 13 || shapeType == 15 ||
                        shapeType == 23 || shapeType == 25) &&
                       contentBytes >= 44) {
              const bool isPoly = (shapeType == 5 || shapeType == 15 || shapeType == 25);
              const double recXMin = readLE64(buf.data() + recStart + 4);
              const double recYMin = readLE64(buf.data() + recStart + 12);
              const double recXMax = readLE64(buf.data() + recStart + 20);
              const double recYMax = readLE64(buf.data() + recStart + 28);
              const int32_t numParts = readLE32(buf.data() + recStart + 36);
              const int32_t numPoints = readLE32(buf.data() + recStart + 40);
              const size_t partsBytes = (numParts > 0) ? static_cast<size_t>(numParts) * 4 : 0;
              const size_t ptsOffset = recStart + 44 + partsBytes;
              const size_t ptsBytes = (numPoints > 0) ? static_cast<size_t>(numPoints) * 16 : 0;

              if (numParts > 0 && numPoints > 0 && 44 + partsBytes + ptsBytes <= contentBytes) {
                if (isPoly) {
                  double bestArea = -1.0;
                  double bestCx = 0.0, bestCy = 0.0;
                  for (int32_t partIdx = 0; partIdx < numParts; ++partIdx) {
                    const int32_t startPt = readLE32(buf.data() + recStart + 44 + static_cast<size_t>(partIdx) * 4);
                    const int32_t endPt = (partIdx + 1 < numParts)
                                            ? readLE32(buf.data() + recStart + 44 + static_cast<size_t>(partIdx + 1) * 4)
                                            : numPoints;
                    if (startPt < 0 || endPt > numPoints || startPt >= endPt) continue;
                    double xmin = 1e9, ymin = 1e9, xmax = -1e9, ymax = -1e9;
                    for (int32_t pt = startPt; pt < endPt; ++pt) {
                      const uint8_t* p = buf.data() + ptsOffset + static_cast<size_t>(pt) * 16;
                      const double px = readLE64(p);
                      const double py = readLE64(p + 8);
                      xmin = std::min(xmin, px);
                      xmax = std::max(xmax, px);
                      ymin = std::min(ymin, py);
                      ymax = std::max(ymax, py);
                    }
                    const double area = std::max(0.0, xmax - xmin) * std::max(0.0, ymax - ymin);
                    if (area >= bestArea) {
                      bestArea = area;
                      bestCx = 0.5 * (xmin + xmax);
                      bestCy = 0.5 * (ymin + ymax);
                    }
                  }
                  if (bestArea >= 0.0 && std::isfinite(bestCx) && std::isfinite(bestCy)) {
                    anchor.valid = true;
                    anchor.lat = static_cast<float>(bestCy);
                    anchor.lon = static_cast<float>(bestCx);
                    anchor.priority = bestArea;
                  }
                } else {
                  double bestLen = -1.0;
                  double bestMidX = 0.0, bestMidY = 0.0;
                  for (int32_t partIdx = 0; partIdx < numParts; ++partIdx) {
                    const int32_t startPt = readLE32(buf.data() + recStart + 44 + static_cast<size_t>(partIdx) * 4);
                    const int32_t endPt = (partIdx + 1 < numParts)
                                            ? readLE32(buf.data() + recStart + 44 + static_cast<size_t>(partIdx + 1) * 4)
                                            : numPoints;
                    if (startPt < 0 || endPt > numPoints || startPt >= endPt) continue;
                    double partLen = 0.0;
                    for (int32_t pt = startPt + 1; pt < endPt; ++pt) {
                      const uint8_t* p0 = buf.data() + ptsOffset + static_cast<size_t>(pt - 1) * 16;
                      const uint8_t* p1 = buf.data() + ptsOffset + static_cast<size_t>(pt) * 16;
                      partLen += std::hypot(readLE64(p1) - readLE64(p0),
                                            readLE64(p1 + 8) - readLE64(p0 + 8));
                    }
                    if (partLen >= bestLen) {
                      bestLen = partLen;
                      const int32_t midPt = startPt + (endPt - startPt) / 2;
                      const uint8_t* pm = buf.data() + ptsOffset + static_cast<size_t>(midPt) * 16;
                      bestMidX = readLE64(pm);
                      bestMidY = readLE64(pm + 8);
                    }
                  }
                  if (bestLen >= 0.0 && std::isfinite(bestMidX) && std::isfinite(bestMidY)) {
                    anchor.valid = true;
                    anchor.lat = static_cast<float>(bestMidY);
                    anchor.lon = static_cast<float>(bestMidX);
                    anchor.priority = std::hypot(recXMax - recXMin, recYMax - recYMin);
                  }
                }
              } else if (std::isfinite(recXMin) && std::isfinite(recXMax) &&
                         std::isfinite(recYMin) && std::isfinite(recYMax)) {
                anchor.valid = true;
                anchor.lat = static_cast<float>(0.5 * (recYMin + recYMax));
                anchor.lon = static_cast<float>(0.5 * (recXMin + recXMax));
                anchor.priority = isPoly
                  ? std::max(0.0, recXMax - recXMin) * std::max(0.0, recYMax - recYMin)
                  : std::hypot(recXMax - recXMin, recYMax - recYMin);
              }
            }
            shpAnchors.push_back(anchor);
          }
        }
      }
    }
  }

  struct RankedLabel
  {
    RgMapLabel lbl;
    double priority = 0.0;
  };
  std::vector<RankedLabel> ranked;
  ranked.reserve(numDbfRecs);

  for (uint32_t row = 0; row < numDbfRecs; ++row) {
    const size_t rowOff = static_cast<size_t>(headerLen) + static_cast<size_t>(row) * static_cast<size_t>(recordLen);
    if (rowOff + recordLen > dbfBuf.size()) break;
    const uint8_t* rowPtr = dbfBuf.data() + rowOff;
    if (rowPtr[0] == '*') continue; // deleted dBASE record

    const std::string text = readDbfCell(rowPtr, recordLen, fields[static_cast<size_t>(targetIdx)]);
    if (text.empty()) continue;

    bool haveCoord = false;
    float lat = 0.0f, lon = 0.0f;
    if (latIdx >= 0 && lonIdx >= 0) {
      double dLat = 0.0, dLon = 0.0;
      if (parseDoubleStrict(readDbfCell(rowPtr, recordLen, fields[static_cast<size_t>(latIdx)]), dLat) &&
          parseDoubleStrict(readDbfCell(rowPtr, recordLen, fields[static_cast<size_t>(lonIdx)]), dLon) &&
          dLat >= -90.0 && dLat <= 90.0 && dLon >= -180.0 && dLon <= 180.0 &&
          !(dLat == 0.0 && dLon == 0.0)) {
        lat = static_cast<float>(dLat);
        lon = static_cast<float>(dLon);
        haveCoord = true;
      }
    }
    if (!haveCoord && row < shpAnchors.size() && shpAnchors[row].valid) {
      lat = shpAnchors[row].lat;
      lon = shpAnchors[row].lon;
      haveCoord = true;
    }
    if (!haveCoord) continue;

    double priority = (row < shpAnchors.size()) ? shpAnchors[row].priority : 0.0;
    if (popIdx >= 0) {
      double popVal = 0.0;
      if (parseDoubleStrict(readDbfCell(rowPtr, recordLen, fields[static_cast<size_t>(popIdx)]), popVal) &&
          popVal > 0.0) {
        priority = popVal;
      }
    }

    ranked.push_back({ RgMapLabel{ lat, lon, text }, priority });
  }

  std::stable_sort(ranked.begin(), ranked.end(),
                   [](const RankedLabel& a, const RankedLabel& b) {
                     return a.priority > b.priority;
                   });

  outLabels.fieldName = fields[static_cast<size_t>(targetIdx)].name;
  outLabels.labels.reserve(ranked.size());
  for (auto& rl : ranked) {
    outLabels.labels.push_back(std::move(rl.lbl));
  }
  return !outLabels.empty();
}

} // namespace w2sdl
