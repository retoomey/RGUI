#pragma once

#include "rgBackend.h"
#include "rgRapioService.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>

namespace w2sdl
{

class RgNativeBackend final : public IDataBackend
{
public:
  RgNativeBackend();
  ~RgNativeBackend() override;

  RgNativeBackend(const RgNativeBackend&) = delete;
  RgNativeBackend& operator=(const RgNativeBackend&) = delete;
  RgNativeBackend(RgNativeBackend&&) = delete;
  RgNativeBackend& operator=(RgNativeBackend&&) = delete;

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
  struct WorkItem
  {
    enum class Kind
    {
      Product,
      Volume,
      EarthTexture,
      Shapefile,
      ShapefileLabels
    };

    RequestId id = kInvalidRequestId;
    Kind kind = Kind::Product;

    // Product fields
    std::string sourceName;
    RecordEntry entry;
    rapio::Record resolvedRecord;

    // Volume fields
    RgVolumeRequest volReq;
    std::vector<rapio::Record> resolvedVolRecords;
    std::string resolvedVolumeKey;

    // Map fields
    std::string mapId;
    std::string fieldName;
  };

  struct CompletedEvent
  {
    RequestId id = kInvalidRequestId;
    WorkItem::Kind kind = WorkItem::Kind::Product;
    bool ok = false;
    bool unchanged = false;

    std::string sourceName;
    RecordEntry entry;
    RgProductData productData;

    RgVolumeLoadResult volumeResult;

    std::string mapId;
    std::string fieldName;
    RgEarthImage earthImg;
    RgPolylineSet polylines;
    RgMapLabelSet mapLabels;
  };

  void workerLoop();
  void stopWorker();

  // Strictly accessed on main thread only (rapio::IndexHistory / EventLoop are single-threaded).
  RgRapioService myService;
  bool myPollSourcesRequested = false;

  std::mutex myQueueMutex;
  std::condition_variable myWorkCv;
  std::thread myWorker;
  std::deque<WorkItem> myWorkQueue;
  std::deque<CompletedEvent> myCompletedEvents;
  std::unordered_set<RequestId> myCancelledReqs;
  RequestId myNextRequestId = 1;
  bool myStopping = false;
  bool myWorkerBusy = false;
};

} // namespace w2sdl
