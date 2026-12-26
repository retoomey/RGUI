#pragma once

#include "rgBackend.h"
#include "rgTypes.h"

#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace w2sdl
{

struct DataSource
{
  std::string name;
  std::string url;
  int historyMinutes = 0;
  bool connected = false;
  std::string statusText;
  uint64_t lastSeenRevision = 0;
  std::map<std::string, ProductCatalog> products;
  RgTime latestTime;
  size_t totalRecords = 0;
};

struct CategoryRow
{
  std::string category;
  std::string latestTimeStr;
  RgTime latestTime;
};

struct LoadedProduct
{
  std::string cacheKey;
  std::string sourceName;
  std::string productName;
  std::string subtype;
  RgTime time;
  std::string vcp;
  std::string units;
  std::string colorMapName;
  RgTimeDuration expiryInterval = RgTimeDuration::Minutes(15);
  RgProductData data;
  std::shared_ptr<RgColorMap> colorMap;
  RgUnitTransform colorMapUnitConv;
  uint64_t generationId = 0;

  double toColorMapValue(double rawVal) const
  {
    return colorMapUnitConv.apply(rawVal);
  }

  RgColor colorForRawValue(double rawVal) const
  {
    if (colorMap) {
      return colorMap->getColor(toColorMapValue(rawVal));
    }
    return RgColor(0, 0, 0, 0);
  }
};

struct NavResult
{
  bool valid = false;
  bool isOld = false;
  RecordEntry entry;
};

struct NavInfo
{
  bool hasCurrent = false;
  RecordEntry current;
  NavResult prevTime;
  NavResult nextTime;
  NavResult latestTime;
  NavResult nextSubtype;      // higher elevation
  NavResult prevSubtype;      // lower elevation
  NavResult baseSubtype;      // lowest elevation at current volume
  NavResult latestNextSubtype;
  NavResult latestPrevSubtype;
  NavResult latestBaseSubtype;
};

struct ProductReadoutSample
{
  bool valid = false;
  bool isMissing = false;
  std::string valueText;        // e.g. "32.50", "missing", "RF", "unavail", or HCA class name
  std::string units;            // display units (empty when isMissing)
  std::string shortProductName; // from prodTextColors.xml abbrev or full product name
  RgColor backColor = RgColor(0, 0, 0, 255);
  bool hasAzRan = false;
  double azDeg = 0.0;
  double rangeKm = 0.0;
  bool hasMslHeight = false;
  double mslHeightKm = 0.0;
  bool hasArlHeight = false;
  double arlHeightKm = 0.0;
};

class wg_DataManager
{
public:
  explicit wg_DataManager(IDataBackend& backend);

  IDataBackend& backend() { return myBackend; }
  const IDataBackend& backend() const { return myBackend; }

  void loadProdTextColors();
  void loadProductInfo();
  bool productWantsGeoX(const std::string& productName) const;
  std::string getShortName(const std::string& fullName) const;
  RgColor getProductTextColor(const std::string& fullName) const;
  bool isProductHidden(const std::string& fullName) const;

  bool addSource(const std::string& name, const std::string& urlStr, int historyMinutes = 0);
  bool reconnectSource(const std::string& name);
  void disconnectSource(const std::string& name);
  bool setSourceHistory(const std::string& name, int historyMinutes);
  void removeSource(const std::string& name);
  void removeAllSources();

  void requestSourcePoll();
  void applySourceSnapshots(const std::vector<RgSourceSnapshot>& updated, bool allowAddNew = false);

  const std::vector<DataSource>& sources() const { return mySources; }
  const DataSource* findSource(const std::string& name) const;
  DataSource* findSourceMut(const std::string& name);

  RgTime globalLatestTime() const;

  // Find initial/latest record for a product (and optional preferred subtype)
  bool findInitialRecord(const std::string& sourceName,
                         const std::string& productName,
                         const std::string& preferredSubtype,
                         RecordEntry& outEntry) const;

  // Compute full 4x4 navigation info around (source, product, subtype, time)
  NavInfo computeNavInfo(const std::string& sourceName,
                         const std::string& productName,
                         const std::string& subtype,
                         const RgTime& currentTime) const;

  std::vector<RecordEntry> getTimesForSubtype(const std::string& sourceName,
                                              const std::string& productName,
                                              const std::string& subtype) const;

  std::vector<std::string> getSubtypesForProduct(const std::string& sourceName,
                                                 const std::string& productName) const;

  std::vector<CategoryRow> getCategoriesForProduct(const std::string& sourceName,
                                                   const std::string& productName) const;

  bool findRecordByTimeStr(const std::string& sourceName,
                           const std::string& productName,
                           const std::string& category,
                           const std::string& timeStr,
                           RecordEntry& outEntry) const;

  bool findMostCurrentRecordAt(const std::string& sourceName,
                               const std::string& productName,
                               const std::string& subtype,
                               const RgTime& atTime,
                               RecordEntry& outEntry) const;

  // Non-blocking cached Product + ColorMap access
  const LoadedProduct* requestProduct(const std::string& sourceName, const RecordEntry& entry);
  const LoadedProduct* getCachedProduct(const std::string& sourceName, const RecordEntry& entry) const;
  bool isProductLoading(const std::string& sourceName, const RecordEntry& entry) const;
  bool hasPendingProductRequests() const { return !myInFlightByKey.empty(); }
  const LoadedProduct* onProductLoaded(RequestId reqId,
                                       const std::string& sourceName,
                                       const RecordEntry& entry,
                                       bool ok,
                                       RgProductData&& prodData);
  void clearCacheForSource(const std::string& sourceName);
  void clearAllCache();
  void setCacheCapacity(size_t cap);
  size_t cacheSize() const { return myCacheLru.size(); }
  size_t cacheCapacity() const { return myMaxCachedProducts; }

  // Sample data value at lat/lon
  bool sampleValue(const RgProductData& dt, double latDeg, double lonDeg,
                   float& outVal, std::string& outFormatted,
                   int heightLayerIdx = 0) const;

  // Sample unit-converted, color-coded readout with az/range and MSL/ARL heights
  bool sampleReadout(const LoadedProduct& prod,
                     double latDeg, double lonDeg, double heightKm,
                     ProductReadoutSample& out,
                     int heightLayerIdx = 0) const;
  static double standardRefractionHeightKm(const RgLLH& radarLoc,
                                           double targetLatDeg,
                                           double targetLonDeg,
                                           double elevDeg);

  static std::string formatTimeFull(const RgTime& t);
  static std::string formatTimeHMS(const RgTime& t);
  static std::string formatTimeFile(const RgTime& t);

private:
  struct InFlightProduct
  {
    std::string key;
    std::string sourceName;
  };

  static void applySnapshot(DataSource& dst, const RgSourceSnapshot& snap);
  void cancelRequestsForSource(const std::string& sourceName);
  void cancelAllRequests();

  IDataBackend& myBackend;
  std::vector<DataSource> mySources;
  std::map<std::string, ProductTextStyle> myTextStyles;
  std::vector<ProductGeoRule> myProductRules;

  size_t myMaxCachedProducts = 50;
  std::list<LoadedProduct> myCacheLru;
  std::unordered_map<std::string, std::list<LoadedProduct>::iterator> myCacheMap;
  std::unordered_map<RequestId, InFlightProduct> myInFlightById;
  std::unordered_map<std::string, RequestId> myInFlightByKey;
  std::unordered_map<std::string, std::string> myFailedKeys; // cacheKey -> sourceName
  uint64_t myNextGeneration = 1;
};

} // namespace w2sdl
