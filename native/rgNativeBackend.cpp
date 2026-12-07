#include "rgNativeBackend.h"

#include <algorithm>

namespace w2sdl
{

RgNativeBackend::RgNativeBackend()
{
  myWorker = std::thread(&RgNativeBackend::workerLoop, this);
}

RgNativeBackend::~RgNativeBackend()
{
  stopWorker();
}

void RgNativeBackend::stopWorker()
{
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    myStopping = true;
    myWorkQueue.clear();
    myCompletedEvents.clear();
    myCancelledReqs.clear();
  }
  myWorkCv.notify_all();
  if (myWorker.joinable()) {
    myWorker.join();
  }
}

std::map<std::string, ProductTextStyle> RgNativeBackend::loadProdTextColors()
{
  return myService.loadProdTextColors();
}

std::vector<ProductGeoRule> RgNativeBackend::loadProductInfoRules()
{
  return myService.loadProductInfoRules();
}

std::vector<MapCatalogEntry> RgNativeBackend::loadMapsCatalog()
{
  return myService.loadMapsCatalog();
}

std::string RgNativeBackend::defaultEarthMapId()
{
  return myService.defaultEarthMapId();
}

bool RgNativeBackend::addOrReconnectSource(const std::string& name, const std::string& url,
                                           int historyMinutes, RgSourceSnapshot& outSnap)
{
  return myService.addOrReconnectSource(name, url, historyMinutes, outSnap);
}

void RgNativeBackend::disconnectSource(const std::string& name, RgSourceSnapshot& outSnap)
{
  myService.disconnectSource(name, outSnap);
}

bool RgNativeBackend::setSourceHistory(const std::string& name, int historyMinutes,
                                       RgSourceSnapshot& outSnap)
{
  return myService.setSourceHistory(name, historyMinutes, outSnap);
}

void RgNativeBackend::removeSource(const std::string& name)
{
  myService.removeSource(name);
}

void RgNativeBackend::removeAllSources()
{
  myService.removeAllSources();
}

bool RgNativeBackend::findInitialRecord(const std::string& sourceName,
                                        const std::string& productName,
                                        const std::string& preferredSubtype,
                                        RecordEntry& outEntry) const
{
  return myService.findInitialRecord(sourceName, productName, preferredSubtype, outEntry);
}

bool RgNativeBackend::findRecordByTimeStr(const std::string& sourceName,
                                          const std::string& productName,
                                          const std::string& category,
                                          const std::string& timeStr,
                                          RecordEntry& outEntry) const
{
  return myService.findRecordByTimeStr(sourceName, productName, category, timeStr, outEntry);
}

bool RgNativeBackend::findMostCurrentRecordAt(const std::string& sourceName,
                                              const std::string& productName,
                                              const std::string& subtype,
                                              const RgTime& atTime,
                                              RecordEntry& outEntry) const
{
  return myService.findMostCurrentRecordAt(sourceName, productName, subtype, atTime, outEntry);
}

void RgNativeBackend::requestSourcePoll()
{
  myPollSourcesRequested = true;
}

RequestId RgNativeBackend::requestProduct(const std::string& sourceName, const RecordEntry& entry)
{
  rapio::Record rec;
  const bool resolved = myService.resolveRecord(sourceName, entry, rec);

  RequestId id = kInvalidRequestId;
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    id = myNextRequestId++;
    if (!resolved) {
      CompletedEvent ev;
      ev.id = id;
      ev.kind = WorkItem::Kind::Product;
      ev.ok = false;
      ev.sourceName = sourceName;
      ev.entry = entry;
      myCompletedEvents.push_back(std::move(ev));
      return id;
    }

    WorkItem item;
    item.id = id;
    item.kind = WorkItem::Kind::Product;
    item.sourceName = sourceName;
    item.entry = entry;
    item.resolvedRecord = std::move(rec);
    myWorkQueue.push_back(std::move(item));
  }
  myWorkCv.notify_one();
  return id;
}

RequestId RgNativeBackend::requestVolume(const RgVolumeRequest& req)
{
  std::vector<rapio::Record> volRecs;
  std::string volumeKey;
  bool unchanged = false;
  const bool resolved = myService.resolveVolumeRecords(req, volRecs, volumeKey, unchanged);

  RequestId id = kInvalidRequestId;
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    id = myNextRequestId++;
    if (!resolved || unchanged) {
      CompletedEvent ev;
      ev.id = id;
      ev.kind = WorkItem::Kind::Volume;
      ev.ok = resolved;
      ev.unchanged = unchanged;
      myCompletedEvents.push_back(std::move(ev));
      return id;
    }

    WorkItem item;
    item.id = id;
    item.kind = WorkItem::Kind::Volume;
    item.volReq = req;
    item.resolvedVolRecords = std::move(volRecs);
    item.resolvedVolumeKey = std::move(volumeKey);
    myWorkQueue.push_back(std::move(item));
  }
  myWorkCv.notify_one();
  return id;
}

RequestId RgNativeBackend::requestEarthTexture(const std::string& mapId)
{
  RequestId id = kInvalidRequestId;
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    id = myNextRequestId++;
    WorkItem item;
    item.id = id;
    item.kind = WorkItem::Kind::EarthTexture;
    item.mapId = mapId;
    myWorkQueue.push_back(std::move(item));
  }
  myWorkCv.notify_one();
  return id;
}

RequestId RgNativeBackend::requestShapefile(const std::string& mapId)
{
  RequestId id = kInvalidRequestId;
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    id = myNextRequestId++;
    WorkItem item;
    item.id = id;
    item.kind = WorkItem::Kind::Shapefile;
    item.mapId = mapId;
    myWorkQueue.push_back(std::move(item));
  }
  myWorkCv.notify_one();
  return id;
}

RequestId RgNativeBackend::requestShapefileLabels(const std::string& mapId,
                                                const std::string& fieldName)
{
  RequestId id = kInvalidRequestId;
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    id = myNextRequestId++;
    WorkItem item;
    item.id = id;
    item.kind = WorkItem::Kind::ShapefileLabels;
    item.mapId = mapId;
    item.fieldName = fieldName;
    myWorkQueue.push_back(std::move(item));
  }
  myWorkCv.notify_one();
  return id;
}

void RgNativeBackend::cancelRequest(RequestId reqId)
{
  if (reqId == kInvalidRequestId) return;
  std::lock_guard<std::mutex> lock(myQueueMutex);

  bool removedPending = false;
  for (auto it = myWorkQueue.begin(); it != myWorkQueue.end(); ) {
    if (it->id == reqId) {
      it = myWorkQueue.erase(it);
      removedPending = true;
    } else {
      ++it;
    }
  }
  for (auto it = myCompletedEvents.begin(); it != myCompletedEvents.end(); ) {
    if (it->id == reqId) {
      it = myCompletedEvents.erase(it);
    } else {
      ++it;
    }
  }
  if (!removedPending && myWorkerBusy) {
    myCancelledReqs.insert(reqId);
  }
}

void RgNativeBackend::workerLoop()
{
  while (true) {
    WorkItem item;
    {
      std::unique_lock<std::mutex> lock(myQueueMutex);
      myWorkCv.wait(lock, [&]() { return myStopping || !myWorkQueue.empty(); });
      if (myStopping) break;

      item = std::move(myWorkQueue.front());
      myWorkQueue.pop_front();

      if (myCancelledReqs.erase(item.id) > 0) {
        if (myWorkQueue.empty()) {
          myCancelledReqs.clear();
        }
        continue;
      }
      myWorkerBusy = true;
    }

    CompletedEvent ev;
    ev.id = item.id;
    ev.kind = item.kind;

    switch (item.kind) {
      case WorkItem::Kind::Product:
        ev.sourceName = std::move(item.sourceName);
        ev.entry = std::move(item.entry);
        ev.ok = RgRapioService::loadProductFromRecord(item.resolvedRecord, ev.productData);
        break;
      case WorkItem::Kind::Volume:
        ev.ok = RgRapioService::loadVolumeFromRecords(
          item.resolvedVolRecords, item.resolvedVolumeKey,
          item.volReq.activeProductName, item.volReq.applySrm,
          item.volReq.srmSpeedMs, item.volReq.srmDirectionDeg,
          ev.volumeResult);
        ev.unchanged = false;
        break;
      case WorkItem::Kind::EarthTexture:
        ev.mapId = std::move(item.mapId);
        ev.ok = RgRapioService::loadEarthTexture(ev.mapId, ev.earthImg);
        break;
      case WorkItem::Kind::Shapefile:
        ev.mapId = std::move(item.mapId);
        ev.ok = RgRapioService::loadShapefile(ev.mapId, ev.polylines);
        break;
      case WorkItem::Kind::ShapefileLabels:
        ev.mapId = std::move(item.mapId);
        ev.fieldName = std::move(item.fieldName);
        ev.ok = RgRapioService::loadShapefileLabels(ev.mapId, ev.fieldName, ev.mapLabels);
        break;
    }

    {
      std::lock_guard<std::mutex> lock(myQueueMutex);
      myWorkerBusy = false;
      const bool cancelled = (myCancelledReqs.erase(ev.id) > 0);
      if (!myStopping && !cancelled) {
        myCompletedEvents.push_back(std::move(ev));
      }
      if (myWorkQueue.empty()) {
        myCancelledReqs.clear();
      }
    }
  }
}

void RgNativeBackend::poll(IDataBackendEvents& events)
{
  if (myPollSourcesRequested) {
    myPollSourcesRequested = false;
    std::vector<RgSourceSnapshot> updated;
    myService.pollSources(updated);
    if (!updated.empty()) {
      events.onSourcesUpdated(std::move(updated));
    }
  }

  std::deque<CompletedEvent> ready;
  {
    std::lock_guard<std::mutex> lock(myQueueMutex);
    ready.swap(myCompletedEvents);
  }

  for (auto& ev : ready) {
    switch (ev.kind) {
      case WorkItem::Kind::Product:
        events.onProductLoaded(ev.id, ev.sourceName, ev.entry, ev.ok, std::move(ev.productData));
        break;
      case WorkItem::Kind::Volume:
        events.onVolumeLoaded(ev.id, ev.ok, ev.unchanged, std::move(ev.volumeResult));
        break;
      case WorkItem::Kind::EarthTexture:
        events.onEarthTextureLoaded(ev.id, ev.mapId, ev.ok, std::move(ev.earthImg));
        break;
      case WorkItem::Kind::Shapefile:
        events.onShapefileLoaded(ev.id, ev.mapId, ev.ok, std::move(ev.polylines));
        break;
      case WorkItem::Kind::ShapefileLabels:
        events.onShapefileLabelsLoaded(ev.id, ev.mapId, ev.fieldName, ev.ok, std::move(ev.mapLabels));
        break;
    }
  }
}

} // namespace w2sdl
