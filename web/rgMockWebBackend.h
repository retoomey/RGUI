#pragma once

#include "rgBackend.h"

#include <deque>
#include <set>
#include <string>
#include <vector>

namespace w2sdl
{

/**
 * Phase 3 self-contained mock IDataBackend for Emscripten/WebGL2.
 * Generates an interactive May 4, 1999 KTLX supercell radar volume,
 * a LatLonGrid composite mosaic, a procedural Earth texture, and US state
 * boundary polylines with async request/cancel/poll delivery.
 */
class RgMockWebBackend final : public IDataBackend
{
public:
  RgMockWebBackend();
  ~RgMockWebBackend() override = default;

  std::map<std::string, ProductTextStyle> loadProdTextColors() override;
  std::vector<ProductGeoRule> loadProductInfoRules() override;
  std::vector<MapCatalogEntry> loadMapsCatalog() override;
  std::string defaultEarthMapId() override;

  bool addOrReconnectSource(const std::string& name, const std::string& url,
                            int historyMinutes, RgSourceSnapshot& outSnap) override;
  void disconnectSource(const std::string& name, RgSourceSnapshot& outSnap) override;
  bool setSourceHistory(const std::string& name, int historyMinutes,
                        RgSourceSnapshot& outSnap) override;
  void removeSource(const std::string& name) override;
  void removeAllSources() override;

  bool findInitialRecord(const std::string& sourceName,
                         const std::string& productName,
                         const std::string& preferredSubtype,
                         RecordEntry& outEntry) const override;
  bool findRecordByTimeStr(const std::string& sourceName,
                           const std::string& productName,
                           const std::string& category,
                           const std::string& timeStr,
                           RecordEntry& outEntry) const override;
  bool findMostCurrentRecordAt(const std::string& sourceName,
                               const std::string& productName,
                               const std::string& subtype,
                               const RgTime& atTime,
                               RecordEntry& outEntry) const override;

  void requestSourcePoll() override;
  RequestId requestProduct(const std::string& sourceName, const RecordEntry& entry) override;
  RequestId requestVolume(const RgVolumeRequest& req) override;
  RequestId requestEarthTexture(const std::string& mapId) override;
  RequestId requestShapefile(const std::string& mapId) override;
  RequestId requestShapefileLabels(const std::string& mapId,
                                   const std::string& fieldName) override;
  void cancelRequest(RequestId reqId) override;
  void poll(IDataBackendEvents& events) override;

private:
  struct MockSource
  {
    std::string name;
    std::string url;
    int historyMinutes = 0;
    bool connected = false;
    uint64_t revision = 1;
    std::map<std::string, ProductCatalog> products;
    RgTime latestTime;
    size_t totalRecords = 0;
  };

  struct PendingRequest
  {
    enum class Kind
    {
      Product,
      Volume,
      Earth,
      Shapefile,
      ShapefileLabels
    };
    RequestId id = kInvalidRequestId;
    Kind kind = Kind::Product;
    std::string sourceName;
    RecordEntry entry;
    RgVolumeRequest volumeReq;
    std::string mapId;
    std::string fieldName;
  };

  void populateDemoCatalog(MockSource& src);
  RgSourceSnapshot makeSnapshot(const MockSource& src) const;
  const MockSource* findSource(const std::string& name) const;
  MockSource* findSourceMut(const std::string& name);

  std::shared_ptr<RgColorMap> makeReflectivityColorMap() const;
  int timeIndexFromStr(const std::string& timeStr) const;
  double evalStormDbz(double latDeg, double lonDeg, double altKm, int timeIdx) const;
  std::shared_ptr<RgRadialData> generateRadialTilt(double elevDeg, int timeIdx) const;
  std::shared_ptr<RgGridData> generateCompositeGrid(int timeIdx) const;
  RgEarthImage generateEarthImage() const;
  RgPolylineSet generateStatesPolylines() const;
  RgPolylineSet generateDemoCitiesPoints() const;
  RgMapLabelSet generateDemoLabels(const std::string& mapId, const std::string& fieldName) const;

  std::vector<MockSource> mySources;
  std::deque<PendingRequest> myPendingQueue;
  std::set<RequestId> myCancelledReqs;
  bool myPollSourcesRequested = false;
  RequestId myNextRequestId = 1;
  std::shared_ptr<RgColorMap> myReflColorMap;
};

} // namespace w2sdl
