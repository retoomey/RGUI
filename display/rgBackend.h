#pragma once

#include "rgPrefs.h"
#include "rgTypes.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace w2sdl
{

struct RecordEntry
{
  RgTime time;
  std::string timeStr;
  std::string product;
  std::string subtype;
  bool isData = false;
};

struct ProductCatalog
{
  std::string productName;
  std::vector<std::string> subtypes; // sorted ascending (numeric when possible)
  std::map<std::string, std::vector<RecordEntry>> bySubtype; // chronologically sorted
  RgTime latestTime;
  std::string latestSubtype;
};

struct ProductTextStyle
{
  std::string abbrev;
  RgColor color = RgColor(220, 220, 220, 255);
  bool hidden = false;
};

struct ProductGeoRule
{
  std::string pattern;
  std::string className;
  bool wantsGeoX = true;
};

struct RgSourceSnapshot
{
  std::string name;
  std::string url;
  int historyMinutes = 0;
  bool connected = false;
  std::string statusText;
  uint64_t revision = 0;
  std::map<std::string, ProductCatalog> products;
  RgTime latestTime;
  size_t totalRecords = 0;
};

struct RgVolumeLoadResult
{
  std::string volumeKey;
  std::vector<std::shared_ptr<RgRadialData>> radialSlices;
  std::vector<std::shared_ptr<RgGridData>> gridSlices;
  std::shared_ptr<RgColorMap> colorMap;
  RgUnitTransform colorMapUnitConv;
  std::string colorMapName;
  std::string rawUnit;
  std::string units;
  double radarLat = 0.0;
  double radarLon = 0.0;
  double radarHeightKm = 0.0;
  bool hasRadarLoc = false;
  std::vector<std::string> debugRecordLines;
};

using RequestId = uint64_t;
static constexpr RequestId kInvalidRequestId = 0;

struct RgVolumeRequest
{
  std::string sourceName;
  RecordEntry currentRec;
  std::string activeProductName;
  bool useVirtualVolume = true;
  bool applySrm = false;
  float srmSpeedMs = 0.0f;
  float srmDirectionDeg = 0.0f;
  std::string currentVolumeKey;
};

class IDataBackendEvents
{
public:
  virtual ~IDataBackendEvents() = default;

  virtual void onSourcesUpdated(std::vector<RgSourceSnapshot>&& updated) {}
  virtual void onCatalogMetadataUpdated() {}
  virtual void onProductLoaded(RequestId reqId, const std::string& sourceName,
                               const RecordEntry& entry, bool ok, RgProductData&& data) {}
  virtual void onVolumeLoaded(RequestId reqId, bool ok, bool unchanged,
                              RgVolumeLoadResult&& vol) {}
  virtual void onEarthTextureLoaded(RequestId reqId, const std::string& mapId,
                                    bool ok, RgEarthImage&& img) {}
  virtual void onShapefileLoaded(RequestId reqId, const std::string& mapId,
                                 bool ok, RgPolylineSet&& polylines) {}
  virtual void onShapefileLabelsLoaded(RequestId reqId, const std::string& mapId,
                                       const std::string& fieldName, bool ok,
                                       RgMapLabelSet&& labels) {}
};

class IDataBackend
{
public:
  virtual ~IDataBackend() = default;

  virtual std::map<std::string, ProductTextStyle> loadProdTextColors() = 0;
  virtual std::vector<ProductGeoRule> loadProductInfoRules() = 0;
  virtual std::vector<MapCatalogEntry> loadMapsCatalog() = 0;
  virtual std::string defaultEarthMapId() = 0;

  virtual bool addOrReconnectSource(const std::string& name, const std::string& url,
                                    int historyMinutes, RgSourceSnapshot& outSnap) = 0;
  virtual void disconnectSource(const std::string& name, RgSourceSnapshot& outSnap) = 0;
  virtual bool setSourceHistory(const std::string& name, int historyMinutes,
                                RgSourceSnapshot& outSnap) = 0;
  virtual void removeSource(const std::string& name) = 0;
  virtual void removeAllSources() = 0;

  virtual bool findInitialRecord(const std::string& sourceName,
                                 const std::string& productName,
                                 const std::string& preferredSubtype,
                                 RecordEntry& outEntry) const = 0;
  virtual bool findRecordByTimeStr(const std::string& sourceName,
                                   const std::string& productName,
                                   const std::string& category,
                                   const std::string& timeStr,
                                   RecordEntry& outEntry) const = 0;
  virtual bool findMostCurrentRecordAt(const std::string& sourceName,
                                       const std::string& productName,
                                       const std::string& subtype,
                                       const RgTime& atTime,
                                       RecordEntry& outEntry) const = 0;

  virtual void requestSourcePoll() = 0;
  virtual RequestId requestProduct(const std::string& sourceName, const RecordEntry& entry) = 0;
  virtual RequestId requestVolume(const RgVolumeRequest& req) = 0;
  virtual RequestId requestEarthTexture(const std::string& mapId) = 0;
  virtual RequestId requestShapefile(const std::string& mapId) = 0;
  virtual RequestId requestShapefileLabels(const std::string& mapId,
                                           const std::string& fieldName) = 0;
  virtual void cancelRequest(RequestId reqId) = 0;
  virtual void poll(IDataBackendEvents& events) = 0;
};

class IPlatform
{
public:
  virtual ~IPlatform() = default;

  virtual std::string defaultPrefPath() const = 0;
  virtual bool loadPrefs(const std::string& customPath, PrefState& outState) = 0;
  virtual bool savePrefs(const PrefState& state) = 0;

  virtual bool saveSnapshotRGBA(const std::string& path, int w, int h,
                                const std::vector<uint8_t>& topDownRGBA) = 0;
  virtual bool saveTextFile(const std::string& path,
                            const std::string& content,
                            const std::string& mimeType = "text/plain;charset=utf-8") = 0;
  virtual std::string resolveNextSnapshotPath(const std::string& directory,
                                              const std::string& filenamePattern,
                                              const std::string& winToken,
                                              const std::string& timeToken,
                                              const std::string& prodToken,
                                              const std::string& subToken) const = 0;

  virtual std::string currentWorkingDirectory() const = 0;
  virtual std::string defaultTempDirectory() const = 0;
  virtual std::string configLocationDisplay() const = 0;
  virtual bool isWebPlatform() const = 0;
};

} // namespace w2sdl
