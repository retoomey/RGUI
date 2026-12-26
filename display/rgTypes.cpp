#include "rgTypes.h"

#include <cctype>
#include <ctime>

namespace w2sdl
{

namespace
{

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

void splitUtcEpoch(int64_t epochSec, std::tm& outTm)
{
  std::time_t t = static_cast<std::time_t>(epochSec);
#if defined(_WIN32)
  gmtime_s(&outTm, &t);
#else
  gmtime_r(&t, &outTm);
#endif
}

} // namespace

double rgSurfaceDistanceKm(double lat1Deg, double lon1Deg, double lat2Deg, double lon2Deg)
{
  const double lat1 = lat1Deg * kDegToRad;
  const double lon1 = lon1Deg * kDegToRad;
  const double lat2 = lat2Deg * kDegToRad;
  const double lon2 = lon2Deg * kDegToRad;
  const double dLat = lat2 - lat1;
  const double dLon = lon2 - lon1;

  const double shLat = std::sin(dLat * 0.5);
  const double shLon = std::sin(dLon * 0.5);
  const double a = shLat * shLat + std::cos(lat1) * std::cos(lat2) * shLon * shLon;
  const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
  return RgConstants::EarthRadiusKM * c;
}

int RgTime::getYear() const
{
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  return tmVal.tm_year + 1900;
}

int RgTime::getMonth() const
{
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  return tmVal.tm_mon + 1;
}

int RgTime::getDay() const
{
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  return tmVal.tm_mday;
}

int RgTime::getHour() const
{
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  return tmVal.tm_hour;
}

int RgTime::getMinute() const
{
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  return tmVal.tm_min;
}

int RgTime::getSecond() const
{
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  return tmVal.tm_sec;
}

std::string RgTime::formatUTC(const char* fmt) const
{
  if (!fmt) return {};
  std::tm tmVal{};
  splitUtcEpoch(epochSec, tmVal);
  char buf[128];
  const size_t n = std::strftime(buf, sizeof(buf), fmt, &tmVal);
  return (n > 0) ? std::string(buf, n) : std::string();
}

void RgColorMap::buildIndex()
{
  upperBounds.resize(bins.size());
  for (size_t i = 0; i < bins.size(); ++i) {
    bins[i].d = std::abs(bins[i].u - bins[i].l);
    upperBounds[i] = bins[i].u;
  }
}

void RgColorMap::getDataColor(double v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) const
{
  if (bins.empty()) {
    r = g = b = a = 0;
    return;
  }

  auto it = std::upper_bound(upperBounds.begin(), upperBounds.end(), v);
  const size_t index = (it != upperBounds.end())
                         ? static_cast<size_t>(it - upperBounds.begin())
                         : (bins.size() - 1);
  const RgColorBin& z = bins[index];

  if (z.isLinear && z.d > 0.0) {
    double wt = (v - z.l) / z.d;
    if (wt < 0.0) wt = 0.0;
    if (wt > 1.0) wt = 1.0;
    const double nwt = 1.0 - wt;
    r = static_cast<uint8_t>(0.5 + nwt * z.r + wt * z.r2);
    g = static_cast<uint8_t>(0.5 + nwt * z.g + wt * z.g2);
    b = static_cast<uint8_t>(0.5 + nwt * z.b + wt * z.b2);
    a = static_cast<uint8_t>(0.5 + nwt * z.a + wt * z.a2);
  } else {
    r = z.r;
    g = z.g;
    b = z.b;
    a = z.a;
  }
}

void RgColorMap::getColor(double v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) const
{
  if (RgConstants::isMissing(v)) {
    r = missingColor.r;
    g = missingColor.g;
    b = missingColor.b;
    a = missingColor.a;
    return;
  }
  if (RgConstants::isUnavailable(v)) {
    r = unavailableColor.r;
    g = unavailableColor.g;
    b = unavailableColor.b;
    a = unavailableColor.a;
    return;
  }
  getDataColor(v, r, g, b, a);
}

RgColor RgColorMap::getColor(double v) const
{
  RgColor c(0, 0, 0, 0);
  getColor(v, c.r, c.g, c.b, c.a);
  return c;
}

void RgRadialData::buildAzimuthLUT(int accuracy)
{
  lutAccuracy = std::max(1, accuracy);
  lutAccuracy360 = 360 * lutAccuracy;
  azToRadialNum.assign(static_cast<size_t>(367 * lutAccuracy + 1), -1);

  if (numRadials == 0) return;

  const int maxSize = static_cast<int>(azToRadialNum.size());
  const float defaultBw = 360.0f / static_cast<float>(numRadials);

  for (size_t i = 0; i < numRadials; ++i) {
    const float az = (i < azimuths.size()) ? azimuths[i] : (static_cast<float>(i) * defaultBw);
    const size_t nexti = (i + 1 == numRadials) ? 0 : (i + 1);
    const float bw = (i < beamWidths.size()) ? beamWidths[i] : defaultBw;
    const float nextAzF = (nexti < azimuths.size()) ? azimuths[nexti] : (static_cast<float>(nexti) * defaultBw);

    const int minaz = static_cast<int>(lutAccuracy * az);
    int maxaz = static_cast<int>(lutAccuracy * (bw + az) + 0.5);
    int nextaz = static_cast<int>(lutAccuracy * nextAzF);

    if (nextaz < minaz) {
      nextaz += lutAccuracy360;
    }

    if ((maxaz > minaz) && (nextaz > maxaz) && ((nextaz - maxaz) < lutAccuracy)) {
      maxaz = nextaz;
    }

    if ((minaz < 0) || (minaz >= maxSize) || (maxaz < 0) || (maxaz >= maxSize)) {
      continue;
    }

    if (maxaz > minaz) {
      for (int j = minaz; j < maxaz; ++j) {
        azToRadialNum[static_cast<size_t>(j)] = static_cast<int>(i);
      }
    } else {
      for (int j = maxaz; j < minaz; ++j) {
        azToRadialNum[static_cast<size_t>(j)] = static_cast<int>(i);
      }
    }
  }

  for (size_t i = static_cast<size_t>(lutAccuracy360); i < azToRadialNum.size(); ++i) {
    if (azToRadialNum[i] >= 0) {
      azToRadialNum[i - static_cast<size_t>(lutAccuracy360)] = azToRadialNum[i];
    }
  }
}

bool RgRadialData::azRangeToRadialGate(double azDeg, double rangeKm, int& radialNo, int& gateNo) const
{
  radialNo = -1;
  gateNo = -1;
  if (numRadials == 0 || numGates == 0 || gateWidthKm <= 0.0) return false;

  const double rnMeters = rangeKm * 1000.0;
  const double gateWidthM = gateWidthKm * 1000.0;
  const double distToLastGateM = distToFirstGateM + static_cast<double>(numGates) * gateWidthM;
  if (rnMeters < distToFirstGateM || rnMeters >= distToLastGateM) {
    return false;
  }

  if (azToRadialNum.empty()) return false;
  double normAz = std::fmod(azDeg, 360.0);
  if (normAz < 0.0) normAz += 360.0;
  const int azNo = static_cast<int>(normAz * lutAccuracy) % lutAccuracy360;
  if (azNo < 0 || azNo >= static_cast<int>(azToRadialNum.size())) {
    return false;
  }
  radialNo = azToRadialNum[static_cast<size_t>(azNo)];
  if (radialNo < 0 || static_cast<size_t>(radialNo) >= numRadials) {
    return false;
  }

  gateNo = static_cast<int>((rnMeters - distToFirstGateM) / gateWidthM);
  if (gateNo < 0 || static_cast<size_t>(gateNo) >= numGates) {
    return false;
  }
  return true;
}

bool RgRadialData::sampleAzRange(double azDeg, double rangeKm, double& outVal, int& radialNo, int& gateNo) const
{
  radialNo = -1;
  gateNo = -1;
  if (numRadials == 0 || numGates == 0 || gateWidthKm <= 0.0) return false;

  const double rnMeters = rangeKm * 1000.0;
  const double gateWidthM = gateWidthKm * 1000.0;
  const double distToLastGateM = distToFirstGateM + static_cast<double>(numGates) * gateWidthM;
  if (rnMeters < distToFirstGateM || rnMeters >= distToLastGateM) {
    return false;
  }

  if (azToRadialNum.empty()) return false;
  double normAz = std::fmod(azDeg, 360.0);
  if (normAz < 0.0) normAz += 360.0;
  const int azNo = static_cast<int>(normAz * lutAccuracy) % lutAccuracy360;
  if (azNo < 0 || azNo >= static_cast<int>(azToRadialNum.size())) {
    return false;
  }
  radialNo = azToRadialNum[static_cast<size_t>(azNo)];
  const bool validRadial = (radialNo >= 0) && (static_cast<size_t>(radialNo) < numRadials);

  gateNo = static_cast<int>((rnMeters - distToFirstGateM) / gateWidthM);
  if (gateNo < 0 || static_cast<size_t>(gateNo) >= numGates) {
    return false;
  }

  outVal = validRadial
             ? static_cast<double>(valueAt(static_cast<size_t>(radialNo), static_cast<size_t>(gateNo)))
             : RgConstants::DataUnavailable;
  return validRadial;
}

double RgGridData::sampleLatLon(double latDeg, double lonDeg) const
{
  if (numLats == 0 || numLons == 0 || std::abs(latSpacingDeg) < 1e-12 || std::abs(lonSpacingDeg) < 1e-12) {
    return RgConstants::DataUnavailable;
  }

  const double xd = (origin.latDeg - latDeg) / latSpacingDeg;
  const int row = static_cast<int>(xd + 0.5);
  if (row < 0 || row >= static_cast<int>(numLats)) {
    return RgConstants::DataUnavailable;
  }

  double lon = lonDeg;
  if (lon < origin.lonDeg) {
    lon += 360.0;
  } else if (lon > (origin.lonDeg + lonSpacingDeg * static_cast<double>(numLons))) {
    lon -= 360.0;
  }

  const double yd = (lon - origin.lonDeg) / lonSpacingDeg;
  const int col = static_cast<int>(yd + 0.5);
  if (col < 0 || col >= static_cast<int>(numLons)) {
    return RgConstants::DataUnavailable;
  }

  return static_cast<double>(valueAt(static_cast<size_t>(row), static_cast<size_t>(col)));
}

size_t RgHeightGridData::clampLayer(int idx) const
{
  if (layers.empty()) return 0;
  if (idx <= 0) return 0;
  const size_t s = static_cast<size_t>(idx);
  return (s < layers.size()) ? s : (layers.size() - 1);
}

const RgGridData* RgHeightGridData::layerGrid(int idx) const
{
  if (layers.empty()) return nullptr;
  return layers[clampLayer(idx)].get();
}

int RgHeightGridData::nearestLayerForHeightKm(double targetKm) const
{
  if (heightsKm.empty()) return 0;
  size_t bestIdx = 0;
  double bestDiff = std::fabs(static_cast<double>(heightsKm[0]) - targetKm);
  for (size_t i = 1; i < heightsKm.size(); ++i) {
    const double diff = std::fabs(static_cast<double>(heightsKm[i]) - targetKm);
    if (diff < bestDiff) {
      bestDiff = diff;
      bestIdx = i;
    }
  }
  return static_cast<int>(bestIdx);
}

std::string RgHeightGridData::formatLayerLabel(int idx, bool englishUnits) const
{
  if (heightsKm.empty()) return "None";
  const size_t k = std::min(clampLayer(idx), heightsKm.size() - 1);
  const double km = static_cast<double>(heightsKm[k]);
  char buf[48];
  if (englishUnits) {
    const double kft = km * 3.280839895013123;
    std::snprintf(buf, sizeof(buf), "%.1f Kft", kft);
  } else {
    std::snprintf(buf, sizeof(buf), "%.2f km", km);
  }
  return buf;
}

void computeLatLonGridLines(const RgGridData& llg, int spacingMode, int divisions, float stepDeg,
                            std::vector<double>& outLats, std::vector<double>& outLons)
{
  outLats.clear();
  outLons.clear();
  if (llg.numLats == 0 || llg.numLons == 0) return;

  const double latNW = llg.origin.latDeg;
  const double lonNW = llg.origin.lonDeg;
  const double latSE = latNW - static_cast<double>(llg.numLats) * llg.latSpacingDeg;
  const double lonSE = lonNW + static_cast<double>(llg.numLons) * llg.lonSpacingDeg;

  const double minLat = std::min(latNW, latSE);
  const double maxLat = std::max(latNW, latSE);
  const double minLon = std::min(lonNW, lonSE);
  const double maxLon = std::max(lonNW, lonSE);
  const double spanLat = maxLat - minLat;
  const double spanLon = maxLon - minLon;
  if (spanLat <= 1e-9 || spanLon <= 1e-9) return;

  if (spacingMode == 0) {
    const int n = std::clamp(divisions, 1, 40);
    outLats.reserve(static_cast<size_t>(n) + 1);
    outLons.reserve(static_cast<size_t>(n) + 1);
    for (int i = 0; i <= n; ++i) {
      const double t = static_cast<double>(i) / static_cast<double>(n);
      outLats.push_back(minLat + spanLat * t);
      outLons.push_back(minLon + spanLon * t);
    }
  } else {
    double step = std::clamp<double>(stepDeg, 0.05, 30.0);
    const double maxSpan = std::max(spanLat, spanLon);
    while (maxSpan / step > 100.0) {
      step *= 2.0;
    }
    const double eps = step * 1e-4;

    auto fillAxis = [&](double lo, double hi, std::vector<double>& out) {
      out.push_back(lo);
      const long long firstK = static_cast<long long>(std::ceil((lo + eps) / step));
      const long long lastK = static_cast<long long>(std::floor((hi - eps) / step));
      for (long long k = firstK; k <= lastK; ++k) {
        const double v = static_cast<double>(k) * step;
        if (v > lo + eps && v < hi - eps) {
          out.push_back(v);
        }
      }
      out.push_back(hi);
    };

    fillAxis(minLat, maxLat, outLats);
    fillAxis(minLon, maxLon, outLons);
  }
}

bool rgWildcardMatch(std::string_view pattern, std::string_view text)
{
  size_t pi = 0;
  size_t ti = 0;
  size_t starIdx = std::string_view::npos;
  size_t matchIdx = 0;

  auto eqChar = [](char a, char b) {
    return std::tolower(static_cast<unsigned char>(a)) ==
           std::tolower(static_cast<unsigned char>(b));
  };

  while (ti < text.size()) {
    if (pi < pattern.size() && (pattern[pi] == '?' || eqChar(pattern[pi], text[ti]))) {
      ++pi;
      ++ti;
    } else if (pi < pattern.size() && pattern[pi] == '*') {
      starIdx = pi;
      matchIdx = ti;
      ++pi;
    } else if (starIdx != std::string_view::npos) {
      pi = starIdx + 1;
      ++matchIdx;
      ti = matchIdx;
    } else {
      return false;
    }
  }

  while (pi < pattern.size() && pattern[pi] == '*') {
    ++pi;
  }
  return pi == pattern.size();
}

} // namespace w2sdl
