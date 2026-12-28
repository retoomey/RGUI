#include "rgTypes.h"

#include <cctype>
#include <cstdlib>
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

double RgTimeHeightData::medianTimeStepSec() const
{
  if (timeOffsetsSec.size() < 2) return 300.0;
  std::vector<double> dts;
  dts.reserve(timeOffsetsSec.size() - 1);
  for (size_t i = 1; i < timeOffsetsSec.size(); ++i) {
    const double dt = static_cast<double>(timeOffsetsSec[i]) - static_cast<double>(timeOffsetsSec[i - 1]);
    if (std::isfinite(dt) && dt > 1e-3) {
      dts.push_back(dt);
    }
  }
  if (dts.empty()) return 300.0;
  std::sort(dts.begin(), dts.end());
  const size_t mid = dts.size() / 2;
  return (dts.size() % 2 == 1) ? dts[mid] : 0.5 * (dts[mid - 1] + dts[mid]);
}

size_t RgTimeHeightData::clampTimeIndex(int idx) const
{
  if (timeOffsetsSec.empty()) return 0;
  if (idx < 0) return 0;
  const size_t u = static_cast<size_t>(idx);
  return (u >= timeOffsetsSec.size()) ? (timeOffsetsSec.size() - 1) : u;
}

RgTime RgTimeHeightData::timeAt(int idx) const
{
  if (timeOffsetsSec.empty()) return baseTime;
  const size_t k = clampTimeIndex(idx);
  return RgTime(baseTime.epochSec + static_cast<int64_t>(std::llround(static_cast<double>(timeOffsetsSec[k]))));
}

int RgTimeHeightData::nearestTimeIndexForTime(const RgTime& target) const
{
  if (timeOffsetsSec.empty()) return 0;
  const double targetOff = static_cast<double>(target.epochSec - baseTime.epochSec);
  const auto it = std::lower_bound(timeOffsetsSec.begin(), timeOffsetsSec.end(),
                                   static_cast<float>(targetOff));
  if (it == timeOffsetsSec.begin()) return 0;
  if (it == timeOffsetsSec.end()) return static_cast<int>(timeOffsetsSec.size() - 1);
  const size_t hi = static_cast<size_t>(it - timeOffsetsSec.begin());
  const size_t lo = hi - 1;
  const double dLo = std::fabs(static_cast<double>(timeOffsetsSec[lo]) - targetOff);
  const double dHi = std::fabs(static_cast<double>(timeOffsetsSec[hi]) - targetOff);
  return static_cast<int>((dLo <= dHi) ? lo : hi);
}

int RgTimeHeightData::firstTimeIndexAfter(const RgTime& target) const
{
  if (timeOffsetsSec.empty()) return 0;
  for (size_t i = 0; i < timeOffsetsSec.size(); ++i) {
    if (timeAt(static_cast<int>(i)) > target) {
      return static_cast<int>(i);
    }
  }
  return 0;
}

int RgTimeHeightData::lastTimeIndexBefore(const RgTime& target) const
{
  if (timeOffsetsSec.empty()) return 0;
  for (size_t i = timeOffsetsSec.size(); i > 0; --i) {
    if (timeAt(static_cast<int>(i - 1)) < target) {
      return static_cast<int>(i - 1);
    }
  }
  return static_cast<int>(timeOffsetsSec.size() - 1);
}

std::string RgTimeHeightData::formatSubTimeLabel(int idx, bool relative) const
{
  if (timeOffsetsSec.empty()) return "None";
  const size_t k = clampTimeIndex(idx);
  const double offSec = static_cast<double>(timeOffsetsSec[k]);
  char buf[64];
  if (relative) {
    if (std::fabs(offSec - std::round(offSec / 60.0) * 60.0) > 1.0) {
      const long long s = static_cast<long long>(std::llround(offSec));
      const char* sign = (s >= 0) ? "+" : "-";
      const long long absS = (s >= 0) ? s : -s;
      std::snprintf(buf, sizeof(buf), "%s%lld:%02lld", sign, absS / 60, absS % 60);
    } else {
      const long long m = static_cast<long long>(std::llround(offSec / 60.0));
      std::snprintf(buf, sizeof(buf), "%+lldm", m);
    }
    return buf;
  }

  const RgTime t = timeAt(static_cast<int>(k));
  const bool showSec = (medianTimeStepSec() < 60.0);
  const std::string hm = t.formatUTC(showSec ? "%H:%M:%S" : "%H:%M");
  const long long m = static_cast<long long>(std::llround(offSec / 60.0));
  std::snprintf(buf, sizeof(buf), "%sZ (%+lldm)", hm.c_str(), m);
  return buf;
}

std::string RgTimeHeightData::formatSubTimeHMS(int idx) const
{
  return timeAt(idx).formatUTC("%H:%M:%S");
}

double RgTimeHeightData::sampleNearest(double tSec, double hKm, double maxTimeGapSec,
                                       size_t* outTIdx, size_t* outHIdx) const
{
  if (outTIdx) *outTIdx = 0;
  if (outHIdx) *outHIdx = 0;
  if (!valid()) return RgConstants::MissingData;

  // Time axis Voronoi lookup
  const auto tit = std::lower_bound(timeOffsetsSec.begin(), timeOffsetsSec.end(),
                                    static_cast<float>(tSec));
  size_t ti = 0;
  if (tit == timeOffsetsSec.begin()) {
    ti = 0;
  } else if (tit == timeOffsetsSec.end()) {
    ti = numTimes - 1;
  } else {
    const size_t hi = static_cast<size_t>(tit - timeOffsetsSec.begin());
    const size_t lo = hi - 1;
    ti = (std::fabs(tSec - timeOffsetsSec[lo]) <= std::fabs(timeOffsetsSec[hi] - tSec)) ? lo : hi;
  }

  // Height axis Voronoi lookup
  const auto hit = std::lower_bound(heightsKm.begin(), heightsKm.end(),
                                    static_cast<float>(hKm));
  size_t hi = 0;
  if (hit == heightsKm.begin()) {
    hi = 0;
  } else if (hit == heightsKm.end()) {
    hi = numHeights - 1;
  } else {
    const size_t upper = static_cast<size_t>(hit - heightsKm.begin());
    const size_t lower = upper - 1;
    hi = (std::fabs(hKm - heightsKm[lower]) <= std::fabs(heightsKm[upper] - hKm)) ? lower : upper;
  }

  if (outTIdx) *outTIdx = ti;
  if (outHIdx) *outHIdx = hi;

  // Bounds / gap masking
  const double edgeHalfT = (numTimes > 1)
    ? std::max(60.0, (maxTimeGapSec > 0.0 ? std::min(0.5 * medianTimeStepSec(), 0.5 * maxTimeGapSec) : 0.5 * medianTimeStepSec()))
    : 150.0;
  if (tSec < static_cast<double>(timeOffsetsSec.front()) - edgeHalfT ||
      tSec > static_cast<double>(timeOffsetsSec.back()) + edgeHalfT) {
    return RgConstants::MissingData;
  }
  if (maxTimeGapSec > 0.0 && std::fabs(tSec - static_cast<double>(timeOffsetsSec[ti])) > 0.5 * maxTimeGapSec) {
    return RgConstants::MissingData;
  }

  double edgeHalfH = 0.25;
  if (numHeights > 1) {
    edgeHalfH = 0.5 * std::max(0.05, static_cast<double>(
      (hi == 0) ? (heightsKm[1] - heightsKm[0])
                : (heightsKm[hi] - heightsKm[hi - 1])));
  }
  if (hKm < static_cast<double>(heightsKm.front()) - edgeHalfH ||
      hKm > static_cast<double>(heightsKm.back()) + edgeHalfH) {
    return RgConstants::MissingData;
  }

  return static_cast<double>(valueAt(ti, hi));
}

double RgTimeHeightData::sampleLinear(double tSec, double hKm, double maxTimeGapSec,
                                      size_t* outTIdx, size_t* outHIdx) const
{
  if (outTIdx) *outTIdx = 0;
  if (outHIdx) *outHIdx = 0;
  if (!valid()) return RgConstants::MissingData;

  if (numTimes == 1 || numHeights == 1) {
    return sampleNearest(tSec, hKm, maxTimeGapSec, outTIdx, outHIdx);
  }

  if (tSec < static_cast<double>(timeOffsetsSec.front()) ||
      tSec > static_cast<double>(timeOffsetsSec.back()) ||
      hKm < static_cast<double>(heightsKm.front()) ||
      hKm > static_cast<double>(heightsKm.back())) {
    return RgConstants::MissingData;
  }

  auto tit = std::upper_bound(timeOffsetsSec.begin(), timeOffsetsSec.end(), static_cast<float>(tSec));
  size_t t1 = static_cast<size_t>(tit - timeOffsetsSec.begin());
  if (t1 == 0) t1 = 1;
  if (t1 >= numTimes) t1 = numTimes - 1;
  const size_t t0 = t1 - 1;

  auto hit = std::upper_bound(heightsKm.begin(), heightsKm.end(), static_cast<float>(hKm));
  size_t h1 = static_cast<size_t>(hit - heightsKm.begin());
  if (h1 == 0) h1 = 1;
  if (h1 >= numHeights) h1 = numHeights - 1;
  const size_t h0 = h1 - 1;

  const double dt = static_cast<double>(timeOffsetsSec[t1]) - static_cast<double>(timeOffsetsSec[t0]);
  const double dh = static_cast<double>(heightsKm[h1]) - static_cast<double>(heightsKm[h0]);
  const double ft = (dt > 1e-6) ? std::clamp((tSec - timeOffsetsSec[t0]) / dt, 0.0, 1.0) : 0.0;
  const double fh = (dh > 1e-6) ? std::clamp((hKm - heightsKm[h0]) / dh, 0.0, 1.0) : 0.0;

  if (outTIdx) *outTIdx = (ft < 0.5) ? t0 : t1;
  if (outHIdx) *outHIdx = (fh < 0.5) ? h0 : h1;

  if (maxTimeGapSec > 0.0 && dt > maxTimeGapSec) {
    const double edgeGrace = 0.5 * std::min(medianTimeStepSec(), maxTimeGapSec);
    const double distTo0 = tSec - static_cast<double>(timeOffsetsSec[t0]);
    const double distTo1 = static_cast<double>(timeOffsetsSec[t1]) - tSec;
    if (distTo0 > edgeGrace && distTo1 > edgeGrace) {
      return RgConstants::MissingData;
    }
    const size_t te = (distTo0 <= distTo1) ? t0 : t1;
    const double v0 = static_cast<double>(valueAt(te, h0));
    const double v1 = static_cast<double>(valueAt(te, h1));
    const bool g0 = RgConstants::isGood(v0);
    const bool g1 = RgConstants::isGood(v1);
    if (g0 && g1) return v0 * (1.0 - fh) + v1 * fh;
    if (g0 && fh <= 0.5) return v0;
    if (g1 && fh > 0.5) return v1;
    return RgConstants::MissingData;
  }

  const double v00 = static_cast<double>(valueAt(t0, h0));
  const double v10 = static_cast<double>(valueAt(t1, h0));
  const double v01 = static_cast<double>(valueAt(t0, h1));
  const double v11 = static_cast<double>(valueAt(t1, h1));
  const double w00 = (1.0 - ft) * (1.0 - fh);
  const double w10 = ft * (1.0 - fh);
  const double w01 = (1.0 - ft) * fh;
  const double w11 = ft * fh;

  double sum = 0.0;
  double wSum = 0.0;
  if (RgConstants::isGood(v00)) { sum += w00 * v00; wSum += w00; }
  if (RgConstants::isGood(v10)) { sum += w10 * v10; wSum += w10; }
  if (RgConstants::isGood(v01)) { sum += w01 * v01; wSum += w01; }
  if (RgConstants::isGood(v11)) { sum += w11 * v11; wSum += w11; }

  if (wSum >= 0.5) {
    return sum / wSum;
  }

  const size_t nt = (ft < 0.5) ? t0 : t1;
  const size_t nh = (fh < 0.5) ? h0 : h1;
  const double nv = static_cast<double>(valueAt(nt, nh));
  if (RgConstants::isRangeFolded(nv)) return nv;
  return RgConstants::MissingData;
}

namespace
{
std::string toLowerCopy(std::string_view sv)
{
  std::string out;
  out.reserve(sv.size());
  for (char ch : sv) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  return out;
}
} // namespace

double RgTableColumn::asDouble(size_t row, bool& outValid) const
{
  outValid = false;
  if (row >= size()) return 0.0;
  if (type == Type::Integer) {
    const double v = static_cast<double>(intVals[row]);
    if (RgConstants::isMissing(v) || RgConstants::isUnavailable(v)) return 0.0;
    outValid = true;
    return v;
  }
  if (type == Type::Float) {
    const double v = static_cast<double>(floatVals[row]);
    if (!std::isfinite(v) || RgConstants::isMissing(v) || RgConstants::isUnavailable(v)) return 0.0;
    outValid = true;
    return v;
  }
  // Try parsing numeric string
  const std::string& s = strVals[row];
  if (s.empty()) return 0.0;
  char* endPtr = nullptr;
  const double v = std::strtod(s.c_str(), &endPtr);
  if (endPtr == s.c_str() || !std::isfinite(v) ||
      RgConstants::isMissing(v) || RgConstants::isUnavailable(v)) {
    return 0.0;
  }
  outValid = true;
  return v;
}

std::string RgTableColumn::asString(size_t row) const
{
  if (row >= size()) return "";
  if (type == Type::String) {
    return strVals[row];
  }
  if (type == Type::Integer) {
    const double v = static_cast<double>(intVals[row]);
    if (RgConstants::isMissing(v) || RgConstants::isUnavailable(v)) return "---";
    return std::to_string(intVals[row]);
  }
  const float fv = floatVals[row];
  const double dv = static_cast<double>(fv);
  if (!std::isfinite(dv) || RgConstants::isMissing(dv) || RgConstants::isUnavailable(dv)) {
    return "---";
  }
  const std::string low = toLowerCopy(name);
  char buf[48];
  if (low == "latitude" || low == "lat" || low == "longitude" || low == "lon" || low == "long") {
    std::snprintf(buf, sizeof(buf), "%.4f", dv);
  } else if (std::fabs(dv - std::round(dv)) < 0.005 && std::fabs(dv) < 1e7) {
    std::snprintf(buf, sizeof(buf), "%.0f", dv);
  } else if (std::fabs(dv) >= 100.0) {
    std::snprintf(buf, sizeof(buf), "%.1f", dv);
  } else {
    std::snprintf(buf, sizeof(buf), "%.2f", dv);
  }
  return buf;
}

void RgDataTableData::detectSemanticColumns()
{
  latCol = -1;
  lonCol = -1;
  heightCol = -1;
  idCol = -1;
  dirCol = -1;
  speedCol = -1;
  uCol = -1;
  vCol = -1;
  defaultColorCol = -1;

  auto findExact = [&](std::initializer_list<const char*> names, bool requireNumeric) -> int {
    for (const char* target : names) {
      for (size_t i = 0; i < columns.size(); ++i) {
        if (requireNumeric && !columns[i].isNumeric()) continue;
        if (toLowerCopy(columns[i].name) == target) {
          return static_cast<int>(i);
        }
      }
    }
    return -1;
  };

  latCol = findExact({ "latitude", "lat" }, true);
  lonCol = findExact({ "longitude", "lon", "long" }, true);
  heightCol = findExact({ "height", "ht", "altitude", "alt", "mxrefht" }, true);
  idCol = findExact({ "stormid", "rowname", "cellid", "trackid", "id", "name", "station", "stid" }, false);
  dirCol = findExact({ "motiondir", "direction_avg", "direction", "dir", "heading" }, true);
  speedCol = findExact({ "motionspeed", "speed_avg", "speed", "spd" }, true);
  uCol = findExact({ "u_motion", "motion_u", "umotion", "u" }, true);
  vCol = findExact({ "v_motion", "motion_v", "vmotion", "v" }, true);

  defaultColorCol = findExact(
    { "maxrefl", "maxdbz", "dbz", "mesh", "vil", "poh", "posh",
      "probsevere", "probtor", "probhail", "probwind", "maxshear",
      "azshear", "dv", "rank", "algrank" },
    true);

  if (defaultColorCol < 0) {
    for (size_t i = 0; i < columns.size(); ++i) {
      const int idx = static_cast<int>(i);
      if (!columns[i].isNumeric()) continue;
      if (idx == latCol || idx == lonCol || idx == dirCol || idx == speedCol ||
          idx == uCol || idx == vCol) {
        continue;
      }
      defaultColorCol = idx;
      break;
    }
  }
}

bool RgDataTableData::rowLatLonHeight(size_t row, double& outLat, double& outLon, double& outHtKm) const
{
  outLat = 0.0;
  outLon = 0.0;
  outHtKm = 0.25;
  if (latCol < 0 || lonCol < 0) return false;
  bool okLat = false, okLon = false;
  const double lat = columns[static_cast<size_t>(latCol)].asDouble(row, okLat);
  const double lon = columns[static_cast<size_t>(lonCol)].asDouble(row, okLon);
  if (!okLat || !okLon || lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) {
    return false;
  }
  outLat = lat;
  outLon = lon;
  if (heightCol >= 0) {
    bool okHt = false;
    const auto& hc = columns[static_cast<size_t>(heightCol)];
    double ht = hc.asDouble(row, okHt);
    if (okHt && ht >= 0.0) {
      const std::string u = toLowerCopy(hc.units);
      if (u == "m" || u == "meter" || u == "meters") {
        ht *= 0.001;
      } else if (u == "kft") {
        ht *= 0.3048;
      } else if (u == "ft" || u == "feet") {
        ht *= 0.0003048;
      }
      outHtKm = std::clamp(ht, 0.0, 30.0);
    }
  }
  return true;
}

bool RgDataTableData::rowMotionKmPerHr(size_t row, double& outEastKmHr, double& outNorthKmHr) const
{
  outEastKmHr = 0.0;
  outNorthKmHr = 0.0;
  auto speedScaleToKmHr = [](const std::string& units) -> double {
    const std::string u = toLowerCopy(units);
    if (u == "kts" || u == "kt" || u == "knots" || u == "knot") return 1.852;
    if (u == "km/h" || u == "kmh" || u == "kph") return 1.0;
    if (u == "mph") return 1.60934;
    return 3.6; // default m/s
  };

  if (uCol >= 0 && vCol >= 0) {
    bool okU = false, okV = false;
    const double u = columns[static_cast<size_t>(uCol)].asDouble(row, okU);
    const double v = columns[static_cast<size_t>(vCol)].asDouble(row, okV);
    if (okU && okV) {
      const double sc = speedScaleToKmHr(columns[static_cast<size_t>(uCol)].units);
      outEastKmHr = u * sc;
      outNorthKmHr = v * sc;
      return std::hypot(outEastKmHr, outNorthKmHr) > 0.25;
    }
  }

  if (dirCol >= 0 && speedCol >= 0) {
    bool okD = false, okS = false;
    const double dirDeg = columns[static_cast<size_t>(dirCol)].asDouble(row, okD);
    const double spd = columns[static_cast<size_t>(speedCol)].asDouble(row, okS);
    if (okD && okS && dirDeg >= -360.0 && dirDeg <= 360.0 && spd > 0.05 && spd < 500.0) {
      const double sc = speedScaleToKmHr(columns[static_cast<size_t>(speedCol)].units);
      const double spdKmHr = spd * sc;
      // Meteorological storm motion direction is "coming FROM" (e.g. 240 deg = from WSW, moving toward 060 deg ENE).
      // Convert to travel heading (TOWARD) by adding 180 degrees.
      const double toDeg = dirDeg + 180.0;
      const double rad = toDeg * 3.14159265358979323846 / 180.0;
      outEastKmHr = std::sin(rad) * spdKmHr;
      outNorthKmHr = std::cos(rad) * spdKmHr;
      return std::hypot(outEastKmHr, outNorthKmHr) > 0.25;
    }
  }
  return false;
}

bool RgDataTableData::columnMinMax(int colIdx, double& outMin, double& outMax) const
{
  outMin = 0.0;
  outMax = 1.0;
  if (colIdx < 0 || static_cast<size_t>(colIdx) >= columns.size()) return false;
  const auto& col = columns[static_cast<size_t>(colIdx)];
  if (!col.isNumeric()) return false;
  bool found = false;
  double mn = 0.0, mx = 0.0;
  const size_t n = std::min(numRows, col.size());
  for (size_t r = 0; r < n; ++r) {
    bool ok = false;
    const double v = col.asDouble(r, ok);
    if (!ok) continue;
    if (!found) {
      mn = mx = v;
      found = true;
    } else {
      mn = std::min(mn, v);
      mx = std::max(mx, v);
    }
  }
  if (!found) return false;
  outMin = mn;
  outMax = mx;
  return true;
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
