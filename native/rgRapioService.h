#pragma once

#include "rgBackend.h"

#include <rIndexHistory.h>
#include <rRecord.h>

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace rapio
{
class ColorMap;
class DataTable;
class LatLonGrid;
class LatLonHeightGrid;
class RadialSet;
class TimeHeightGrid;
} // namespace rapio

namespace w2sdl
{

class RgRapioService
{
public:
  std::map<std::string, ProductTextStyle> loadProdTextColors();
  std::vector<ProductGeoRule> loadProductInfoRules();
  std::vector<MapCatalogEntry> loadMapsCatalog();
  std::string defaultEarthMapId();

  bool addOrReconnectSource(const std::string& name, const std::string& url,
                            int historyMinutes, RgSourceSnapshot& outSnap);
  void disconnectSource(const std::string& name, RgSourceSnapshot& outSnap);
  bool setSourceHistory(const std::string& name, int historyMinutes,
                        RgSourceSnapshot& outSnap);
  void removeSource(const std::string& name);
  void removeAllSources();
  void pollSources(std::vector<RgSourceSnapshot>& outUpdated);
  std::vector<RgSourceSnapshot> getSourceSnapshots();
  bool getSourceSnapshot(const std::string& name, RgSourceSnapshot& outSnap);

  bool findInitialRecord(const std::string& sourceName,
                         const std::string& productName,
                         const std::string& preferredSubtype,
                         RecordEntry& outEntry) const;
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

  bool resolveRecord(const std::string& sourceName, const RecordEntry& entry,
                     rapio::Record& outRec) const;
  static bool loadProductFromRecord(const rapio::Record& rec, RgProductData& outData);
  bool loadProduct(const std::string& sourceName, const RecordEntry& entry,
                   RgProductData& outData);

  bool resolveVolumeRecords(const RgVolumeRequest& req,
                            std::vector<rapio::Record>& outRecs,
                            std::string& outVolumeKey,
                            bool& outUnchanged) const;
  static bool loadVolumeFromRecords(const std::vector<rapio::Record>& volRecs,
                                    const std::string& volumeKey,
                                    const std::string& activeProductName,
                                    bool applySrm,
                                    float srmSpeedMs,
                                    float srmDirectionDeg,
                                    RgVolumeLoadResult& outVol);
  bool loadVolume(const std::string& sourceName,
                  const RecordEntry& currentRec,
                  const std::string& activeProductName,
                  bool useVirtualVolume,
                  bool applySrm,
                  float srmSpeedMs,
                  float srmDirectionDeg,
                  const std::string& currentVolumeKey,
                  bool& outUnchanged,
                  RgVolumeLoadResult& outVol);

  static bool loadEarthTexture(const std::string& mapId, RgEarthImage& outImg);
  static bool loadShapefile(const std::string& mapId, RgPolylineSet& outPolylines);
  static bool loadShapefileLabels(const std::string& mapId, const std::string& fieldName,
                                  RgMapLabelSet& outLabels);
  static std::shared_ptr<RgColorMap> loadColorMapByName(const std::string& name);

  static std::shared_ptr<RgColorMap> convertColorMap(const rapio::ColorMap& cm);
  static RgUnitTransform convertUnitTransform(const std::string& fromUnit,
                                              const std::string& toUnit);
  static std::shared_ptr<RgRadialData> convertRadialSet(const rapio::RadialSet& rs);
  static std::shared_ptr<RgGridData> convertLatLonGrid(const rapio::LatLonGrid& llg);
  static std::shared_ptr<RgHeightGridData> convertLatLonHeightGrid(const rapio::LatLonHeightGrid& llhg);
  static std::shared_ptr<RgTimeHeightData> convertTimeHeightGrid(const rapio::TimeHeightGrid& thg);
  static std::shared_ptr<RgDataTableData> convertDataTable(const rapio::DataTable& dt);

private:
  struct NativeSource
  {
    std::string name;
    std::string url;
    int historyMinutes = 0;
    rapio::IndexHistory history;
    uint64_t lastSeenRevision = 0;
    std::unordered_map<std::string, rapio::Record> recordByKey;
    RgSourceSnapshot cachedSnapshot;
    bool hasCachedSnapshot = false;
  };

  static std::string recordKey(const std::string& product,
                               const std::string& subtype,
                               const std::string& timeStr);
  static RecordEntry toRecordEntry(const rapio::Record& r);
  static void buildSnapshot(NativeSource& src, RgSourceSnapshot& outSnap);

  const NativeSource* findSource(const std::string& name) const;
  NativeSource* findSourceMut(const std::string& name);

  std::vector<std::unique_ptr<NativeSource>> mySources;
  std::string myDefaultEarthMapId;
  bool myDefaultEarthMapResolved = false;
};

} // namespace w2sdl
