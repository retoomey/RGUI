#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace w2sdl
{

struct RgConstants
{
  static constexpr double EarthRadiusKM = 6378.0;
  static constexpr double EarthRadiusM = 6378000.0;

  static constexpr double MissingData = -99900.0;
  static constexpr double RangeFolded = -99901.0;
  static constexpr double DataUnavailable = -99903.0;
  static constexpr double SentinelTol = 0.0001;

  static constexpr const char* PrimaryDataName = "primary";

  static inline bool isMissing(double v)
  {
    return !std::isfinite(v) || std::fabs(v - MissingData) <= SentinelTol;
  }

  static inline bool isRangeFolded(double v)
  {
    return std::isfinite(v) && std::fabs(v - RangeFolded) <= SentinelTol;
  }

  static inline bool isUnavailable(double v)
  {
    return std::isfinite(v) && std::fabs(v - DataUnavailable) <= SentinelTol;
  }

  static inline bool isGood(double v)
  {
    if (!std::isfinite(v)) return false;
    if (v > -99899.0) return true;
    return !isMissing(v) && !isUnavailable(v) && !isRangeFolded(v);
  }

  static inline bool isGoodApprox(double v)
  {
    return std::isfinite(v) && (v > -99899.0);
  }
};

struct RgColor
{
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  uint8_t a = 255;

  constexpr RgColor() = default;
  constexpr RgColor(uint8_t rr, uint8_t gg, uint8_t bb, uint8_t aa = 255)
    : r(rr), g(gg), b(bb), a(aa) {}

  RgColor getContrastingColor() const
  {
    const double luma = 0.299 * r + 0.587 * g + 0.114 * b;
    return (luma > 128.0) ? RgColor(0, 0, 0, 255) : RgColor(255, 255, 255, 255);
  }
};

struct RgLLH
{
  double latDeg = 0.0;
  double lonDeg = 0.0;
  double heightKm = 0.0;

  constexpr RgLLH() = default;
  constexpr RgLLH(double lat, double lon, double ht = 0.0)
    : latDeg(lat), lonDeg(lon), heightKm(ht) {}

  double getLatitudeDeg() const { return latDeg; }
  double getLongitudeDeg() const { return lonDeg; }
  double getHeightKM() const { return heightKm; }
};

double rgSurfaceDistanceKm(double lat1Deg, double lon1Deg, double lat2Deg, double lon2Deg);

struct RgTimeDuration
{
  int64_t millis = 0;

  constexpr RgTimeDuration() = default;
  explicit constexpr RgTimeDuration(int64_t ms) : millis(ms) {}

  static RgTimeDuration Seconds(double s)
  {
    return RgTimeDuration(static_cast<int64_t>(std::llround(s * 1000.0)));
  }
  static constexpr RgTimeDuration Minutes(int64_t m)
  {
    return RgTimeDuration(m * 60LL * 1000LL);
  }
  static constexpr RgTimeDuration Hours(int64_t h)
  {
    return RgTimeDuration(h * 3600LL * 1000LL);
  }

  double seconds() const { return static_cast<double>(millis) / 1000.0; }

  bool operator==(const RgTimeDuration& o) const { return millis == o.millis; }
  bool operator!=(const RgTimeDuration& o) const { return millis != o.millis; }
  bool operator<(const RgTimeDuration& o) const { return millis < o.millis; }
  bool operator<=(const RgTimeDuration& o) const { return millis <= o.millis; }
  bool operator>(const RgTimeDuration& o) const { return millis > o.millis; }
  bool operator>=(const RgTimeDuration& o) const { return millis >= o.millis; }
};

struct RgTime
{
  int64_t epochSec = 0;

  constexpr RgTime() = default;
  explicit constexpr RgTime(int64_t sec) : epochSec(sec) {}

  int64_t getSecondsSinceEpoch() const { return epochSec; }

  int getYear() const;
  int getMonth() const;
  int getDay() const;
  int getHour() const;
  int getMinute() const;
  int getSecond() const;
  std::string formatUTC(const char* fmt) const;

  bool operator==(const RgTime& o) const { return epochSec == o.epochSec; }
  bool operator!=(const RgTime& o) const { return epochSec != o.epochSec; }
  bool operator<(const RgTime& o) const { return epochSec < o.epochSec; }
  bool operator<=(const RgTime& o) const { return epochSec <= o.epochSec; }
  bool operator>(const RgTime& o) const { return epochSec > o.epochSec; }
  bool operator>=(const RgTime& o) const { return epochSec >= o.epochSec; }

  RgTimeDuration operator-(const RgTime& o) const
  {
    return RgTimeDuration((epochSec - o.epochSec) * 1000LL);
  }
  RgTime operator+(const RgTimeDuration& d) const
  {
    return RgTime(epochSec + static_cast<int64_t>(std::llround(d.seconds())));
  }
  RgTime operator-(const RgTimeDuration& d) const
  {
    return RgTime(epochSec - static_cast<int64_t>(std::llround(d.seconds())));
  }
};

struct RgUnitTransform
{
  bool valid = false;
  double slope = 1.0;
  double intercept = 0.0;

  double apply(double v) const
  {
    if (valid && RgConstants::isGood(v)) {
      return slope * v + intercept;
    }
    return v;
  }
};

struct RgColorBin
{
  std::string label;
  bool isLinear = false;
  double l = 0.0;
  double u = 0.0;
  uint8_t r = 0, g = 0, b = 0, a = 255;
  uint8_t r2 = 0, g2 = 0, b2 = 0, a2 = 255;
  double d = 0.0;
};

struct RgColorMap
{
  std::string name;
  std::string unit;
  bool canInterpolate = true;
  RgColor missingColor = RgColor(0, 0, 255, 255);
  RgColor unavailableColor = RgColor(0, 255, 255, 255);
  std::vector<RgColorBin> bins;
  std::vector<double> upperBounds;

  void buildIndex();
  void getDataColor(double v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) const;
  void getColor(double v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) const;
  RgColor getColor(double v) const;
};

struct RgRadialData
{
  RgLLH radarLocation;
  double elevationDeg = 0.0;
  double elevationCos = 1.0;
  double distToFirstGateM = 0.0;
  double gateWidthKm = 0.0;
  size_t numRadials = 0;
  size_t numGates = 0;

  std::vector<float> azimuths;
  std::vector<float> azimuthSpacings;
  std::vector<float> beamWidths;
  std::vector<float> values; // row-major [rad * numGates + gate]

  // O(1) azimuth lookup table (accuracy bins per degree)
  int lutAccuracy = 4;
  int lutAccuracy360 = 1440;
  std::vector<int> azToRadialNum;

  void buildAzimuthLUT(int accuracy = 4);

  float valueAt(size_t rad, size_t gate) const
  {
    if (rad >= numRadials || gate >= numGates) {
      return static_cast<float>(RgConstants::MissingData);
    }
    return values[rad * numGates + gate];
  }

  bool azRangeToRadialGate(double azDeg, double rangeKm, int& radialNo, int& gateNo) const;
  bool sampleAzRange(double azDeg, double rangeKm, double& outVal, int& radialNo, int& gateNo) const;
};

struct RgGridData
{
  RgLLH origin;
  double latSpacingDeg = 0.0;
  double lonSpacingDeg = 0.0;
  size_t numLats = 0;
  size_t numLons = 0;
  std::vector<float> values; // row-major [row * numLons + col]

  float valueAt(size_t row, size_t col) const
  {
    if (row >= numLats || col >= numLons) {
      return static_cast<float>(RgConstants::MissingData);
    }
    return values[row * numLons + col];
  }

  double sampleLatLon(double latDeg, double lonDeg) const;
};

struct RgHeightGridData
{
  RgLLH origin;
  double latSpacingDeg = 0.0;
  double lonSpacingDeg = 0.0;
  size_t numLayers = 0;
  size_t numLats = 0;
  size_t numLons = 0;
  std::vector<float> heightsKm;                    // sorted ascending, size == numLayers
  std::vector<std::shared_ptr<RgGridData>> layers; // size == numLayers, each has origin.heightKm = heightsKm[k]

  size_t clampLayer(int idx) const;
  const RgGridData* layerGrid(int idx) const;
  int nearestLayerForHeightKm(double targetKm) const;
  std::string formatLayerLabel(int idx, bool englishUnits = false) const;
};

struct RgTimeHeightData
{
  RgLLH location;
  RgTime baseTime;
  size_t numTimes = 0;
  size_t numHeights = 0;
  std::vector<float> timeOffsetsSec; // sorted ascending, size == numTimes
  std::vector<float> heightsKm;      // sorted ascending, size == numHeights (km MSL)
  std::vector<float> values;         // row-major [t * numHeights + h]

  bool valid() const
  {
    return numTimes > 0 && numHeights > 0 &&
           timeOffsetsSec.size() == numTimes &&
           heightsKm.size() == numHeights &&
           values.size() == numTimes * numHeights;
  }

  float valueAt(size_t tIdx, size_t hIdx) const
  {
    if (tIdx >= numTimes || hIdx >= numHeights) {
      return static_cast<float>(RgConstants::MissingData);
    }
    return values[tIdx * numHeights + hIdx];
  }

  double medianTimeStepSec() const;
  size_t clampTimeIndex(int idx) const;
  RgTime timeAt(int idx) const;
  int nearestTimeIndexForTime(const RgTime& target) const;
  int firstTimeIndexAfter(const RgTime& target) const;
  int lastTimeIndexBefore(const RgTime& target) const;
  std::string formatSubTimeLabel(int idx, bool relative = false) const;
  std::string formatSubTimeHMS(int idx) const;
  double sampleNearest(double tSec, double hKm, double maxTimeGapSec,
                       size_t* outTIdx = nullptr, size_t* outHIdx = nullptr) const;
  double sampleLinear(double tSec, double hKm, double maxTimeGapSec,
                      size_t* outTIdx = nullptr, size_t* outHIdx = nullptr) const;
};

struct RgTableColumn
{
  enum class Type : uint8_t
  {
    Integer = 0,
    Float = 1,
    String = 2
  };

  std::string name;
  std::string units;
  Type type = Type::String;
  std::vector<int32_t> intVals;
  std::vector<float> floatVals;
  std::vector<std::string> strVals;

  size_t size() const
  {
    switch (type) {
      case Type::Integer: return intVals.size();
      case Type::Float:   return floatVals.size();
      case Type::String:  return strVals.size();
    }
    return 0;
  }

  bool isNumeric() const { return type == Type::Integer || type == Type::Float; }
  double asDouble(size_t row, bool& outValid) const;
  std::string asString(size_t row) const;
};

struct RgDataTableData
{
  RgLLH origin;
  RgTime time;
  size_t numRows = 0;
  std::vector<RgTableColumn> columns;

  // Auto-detected semantic column indices (-1 if absent)
  int latCol = -1;
  int lonCol = -1;
  int heightCol = -1;
  int idCol = -1;
  int dirCol = -1;
  int speedCol = -1;
  int uCol = -1;
  int vCol = -1;
  int defaultColorCol = -1;

  bool valid() const { return !columns.empty(); }
  bool hasGeo() const { return latCol >= 0 && lonCol >= 0; }
  void detectSemanticColumns();
  bool rowLatLonHeight(size_t row, double& outLat, double& outLon, double& outHtKm) const;
  bool rowMotionKmPerHr(size_t row, double& outEastKmHr, double& outNorthKmHr) const;
  bool columnMinMax(int colIdx, double& outMin, double& outMax) const;
};

void computeLatLonGridLines(const RgGridData& llg, int spacingMode, int divisions, float stepDeg,
                            std::vector<double>& outLats, std::vector<double>& outLons);

struct RgProductData
{
  enum class Kind
  {
    None = 0,
    Radial = 1,
    LatLonGrid = 2,
    LatLonHeightGrid = 3,
    TimeHeightGrid = 4,
    DataTable = 5
  };

  Kind kind = Kind::None;
  std::string typeName;
  std::string rawUnits;
  std::string vcp;
  std::string colorMapName;
  RgTimeDuration expiryInterval = RgTimeDuration::Minutes(15);

  std::shared_ptr<RgRadialData> radial;
  std::shared_ptr<RgGridData> grid;
  std::shared_ptr<RgHeightGridData> heightGrid;
  std::shared_ptr<RgTimeHeightData> timeHeight;
  std::shared_ptr<RgDataTableData> dataTable;
  std::shared_ptr<RgColorMap> colorMap;
  RgUnitTransform colorMapUnitConv;

  bool isValid() const
  {
    return (kind == Kind::Radial && radial != nullptr) ||
           (kind == Kind::LatLonGrid && grid != nullptr) ||
           (kind == Kind::LatLonHeightGrid && heightGrid != nullptr && !heightGrid->layers.empty()) ||
           (kind == Kind::TimeHeightGrid && timeHeight != nullptr && timeHeight->valid()) ||
           (kind == Kind::DataTable && dataTable != nullptr && dataTable->valid());
  }

  const RgGridData* activeGrid(int heightLayerIdx = 0) const
  {
    if (kind == Kind::LatLonGrid) {
      return grid.get();
    }
    if (kind == Kind::LatLonHeightGrid && heightGrid) {
      return heightGrid->layerGrid(heightLayerIdx);
    }
    return nullptr;
  }

  bool isGridLike() const
  {
    return activeGrid(0) != nullptr;
  }
};

struct RgEarthImage
{
  int width = 0;
  int height = 0;
  std::vector<uint8_t> rgba;
  bool valid() const { return width > 0 && height > 0 && rgba.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4; }
};

struct RgSegmentLL
{
  float latA = 0.0f;
  float lonA = 0.0f;
  float latB = 0.0f;
  float lonB = 0.0f;
};

enum class RgMapShapeType : uint8_t
{
  Unknown = 0,
  Point = 1,
  PolyLine = 3,
  Polygon = 5
};

struct RgPointLL
{
  float lat = 0.0f;
  float lon = 0.0f;
};

struct RgPolylineSet
{
  RgMapShapeType shapeType = RgMapShapeType::Unknown;
  std::vector<RgSegmentLL> segments;
  std::vector<RgPointLL> points;
  std::vector<std::string> dbfFields;
  bool empty() const { return segments.empty() && points.empty(); }
};

struct RgMapLabel
{
  float lat = 0.0f;
  float lon = 0.0f;
  std::string text;
};

struct RgMapLabelSet
{
  std::string fieldName;
  std::vector<RgMapLabel> labels;
  bool empty() const { return labels.empty(); }
};

bool rgWildcardMatch(std::string_view pattern, std::string_view text);

} // namespace w2sdl
