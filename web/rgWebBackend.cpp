#include "rgWebBackend.h"
#include "rgWireCodec.h"

#include <emscripten/fetch.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace w2sdl
{

RgWebBackend::RgWebBackend()
  : myAlive(std::make_shared<bool>(true))
{
}

RgWebBackend::~RgWebBackend()
{
  *myAlive = false;
  for (auto& kv : myActiveFetches) {
    if (kv.second) {
      kv.second->cancelled = true;
    }
  }
  myActiveFetches.clear();
}

std::string RgWebBackend::urlEncode(const std::string& s)
{
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(s.size() * 3);
  for (unsigned char c : s) {
    const bool unreserved =
      (c >= 'A' && c <= 'Z') ||
      (c >= 'a' && c <= 'z') ||
      (c >= '0' && c <= '9') ||
      c == '-' || c == '_' || c == '.' || c == '~';
    if (unreserved) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0F]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

std::map<std::string, ProductTextStyle> RgWebBackend::loadProdTextColors()
{
  return myProdTextColors;
}

std::vector<ProductGeoRule> RgWebBackend::loadProductInfoRules()
{
  return myProductRules;
}

std::vector<MapCatalogEntry> RgWebBackend::loadMapsCatalog()
{
  return myMapsCatalog;
}

std::string RgWebBackend::defaultEarthMapId()
{
  return myDefaultEarthMapId;
}

const RgSourceSnapshot* RgWebBackend::findSource(const std::string& name) const
{
  for (const auto& s : mySources) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

RgSourceSnapshot* RgWebBackend::findSourceMut(const std::string& name)
{
  for (auto& s : mySources) {
    if (s.name == name) return &s;
  }
  return nullptr;
}

std::string RgWebBackend::resolveCategory(const ProductCatalog& cat, const std::string& category)
{
  if (cat.subtypes.empty()) return {};
  if (category.empty() || category == "default" || category == "lowest") {
    return cat.subtypes.front();
  }
  if (cat.bySubtype.find(category) != cat.bySubtype.end()) {
    return category;
  }
  char* endPtr = nullptr;
  const double targetVal = std::strtod(category.c_str(), &endPtr);
  if (endPtr != category.c_str() && *endPtr == '\0') {
    std::string best = cat.subtypes.front();
    double bestDiff = 1e18;
    for (const auto& s : cat.subtypes) {
      char* sEnd = nullptr;
      const double sv = std::strtod(s.c_str(), &sEnd);
      if (sEnd != s.c_str() && *sEnd == '\0') {
        const double d = std::fabs(sv - targetVal);
        if (d < bestDiff) {
          bestDiff = d;
          best = s;
        }
      }
    }
    return best;
  }
  return cat.subtypes.front();
}

bool RgWebBackend::addOrReconnectSource(const std::string& name, const std::string& url,
                                        int historyMinutes, RgSourceSnapshot& outSnap)
{
  if (name.empty()) return false;
  RgSourceSnapshot* src = findSourceMut(name);
  if (!src) {
    RgSourceSnapshot created;
    created.name = name;
    created.url = url.empty() ? ("server://" + name) : url;
    created.historyMinutes = std::max(0, historyMinutes);
    created.connected = false;
    created.statusText = "Waiting for server...";
    mySources.push_back(std::move(created));
    src = &mySources.back();
  }
  outSnap = *src;
  requestSourcePoll();
  return true;
}

void RgWebBackend::disconnectSource(const std::string& name, RgSourceSnapshot& outSnap)
{
  if (RgSourceSnapshot* src = findSourceMut(name)) {
    outSnap = *src;
  }
}

bool RgWebBackend::setSourceHistory(const std::string& name, int historyMinutes,
                                    RgSourceSnapshot& outSnap)
{
  if (RgSourceSnapshot* src = findSourceMut(name)) {
    outSnap = *src;
    return true;
  }
  return false;
}

void RgWebBackend::removeSource(const std::string& /*name*/)
{
}

void RgWebBackend::removeAllSources()
{
}

bool RgWebBackend::findInitialRecord(const std::string& sourceName,
                                     const std::string& productName,
                                     const std::string& preferredSubtype,
                                     RecordEntry& outEntry) const
{
  const RgSourceSnapshot* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return false;
  const auto& cat = pit->second;
  if (cat.subtypes.empty()) return false;

  const std::string chosen = resolveCategory(cat, preferredSubtype);
  auto sit = cat.bySubtype.find(chosen);
  if (sit == cat.bySubtype.end() || sit->second.empty()) return false;
  outEntry = sit->second.back();
  return true;
}

bool RgWebBackend::findRecordByTimeStr(const std::string& sourceName,
                                       const std::string& productName,
                                       const std::string& category,
                                       const std::string& timeStr,
                                       RecordEntry& outEntry) const
{
  const RgSourceSnapshot* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return false;
  const auto& cat = pit->second;

  const std::string chosen = resolveCategory(cat, category);
  auto sit = cat.bySubtype.find(chosen);
  if (sit == cat.bySubtype.end() || sit->second.empty()) return false;

  if (timeStr.empty() || timeStr == "default" || timeStr == "latest") {
    outEntry = sit->second.back();
    return true;
  }
  for (const auto& rec : sit->second) {
    if (rec.timeStr == timeStr) {
      outEntry = rec;
      return true;
    }
  }
  return false;
}

bool RgWebBackend::findMostCurrentRecordAt(const std::string& sourceName,
                                           const std::string& productName,
                                           const std::string& subtype,
                                           const RgTime& atTime,
                                           RecordEntry& outEntry) const
{
  const RgSourceSnapshot* src = findSource(sourceName);
  if (!src || !src->connected) return false;
  auto pit = src->products.find(productName);
  if (pit == src->products.end()) return false;
  const auto& cat = pit->second;

  const std::string chosen = resolveCategory(cat, subtype);
  auto sit = cat.bySubtype.find(chosen);
  if (sit == cat.bySubtype.end() || sit->second.empty()) return false;

  const auto& vec = sit->second;
  const RecordEntry* best = nullptr;
  for (const auto& r : vec) {
    if (r.time <= atTime) {
      best = &r;
    }
  }
  if (!best) best = &vec.front();
  outEntry = *best;
  return true;
}

void RgWebBackend::onFetchSuccess(emscripten_fetch_t* fetch)
{
  auto* ctx = static_cast<FetchContext*>(fetch->userData);
  const bool alive = ctx && ctx->alive && *(ctx->alive);
  if (alive && !ctx->cancelled && ctx->owner) {
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(fetch->data);
    const size_t sz = static_cast<size_t>(fetch->numBytes);
    const bool httpOk = (fetch->status >= 200 && fetch->status < 300);
    ctx->owner->handleFetchDone(ctx, httpOk, static_cast<int>(fetch->status), ptr, sz);
  }
  emscripten_fetch_close(fetch);
  delete ctx;
}

void RgWebBackend::onFetchError(emscripten_fetch_t* fetch)
{
  auto* ctx = static_cast<FetchContext*>(fetch->userData);
  const bool alive = ctx && ctx->alive && *(ctx->alive);
  if (alive && !ctx->cancelled && ctx->owner) {
    ctx->owner->handleFetchDone(ctx, false, static_cast<int>(fetch->status), nullptr, 0);
  }
  emscripten_fetch_close(fetch);
  delete ctx;
}

void RgWebBackend::startFetch(FetchContext* ctx, const std::string& url)
{
  if (ctx->reqId != kInvalidRequestId) {
    myActiveFetches[ctx->reqId] = ctx;
  }

  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  std::snprintf(attr.requestMethod, sizeof(attr.requestMethod), "GET");
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY | EMSCRIPTEN_FETCH_REPLACE;
  attr.userData = ctx;
  attr.onsuccess = &RgWebBackend::onFetchSuccess;
  attr.onerror = &RgWebBackend::onFetchError;
  emscripten_fetch(&attr, url.c_str());
}

void RgWebBackend::requestCatalogForSource(const std::string& sourceName, bool includeMetadata)
{
  if (!sourceName.empty() &&
      myInFlightCatalogSources.find(sourceName) != myInFlightCatalogSources.end()) {
    return;
  }
  if (!sourceName.empty()) {
    myInFlightCatalogSources.insert(sourceName);
  }

  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = kInvalidRequestId;
  ctx->kind = FetchContext::Kind::Catalog;
  ctx->sourceName = sourceName;

  std::string url = "/api/catalog?meta=" + std::string(includeMetadata ? "1" : "0");
  if (!sourceName.empty()) {
    url += "&source=" + urlEncode(sourceName);
  }
  startFetch(ctx, url);
}

void RgWebBackend::requestSourcePoll()
{
  if (mySourcesPollInFlight) return;
  mySourcesPollInFlight = true;

  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = kInvalidRequestId;
  ctx->kind = FetchContext::Kind::Sources;
  startFetch(ctx, "/api/sources");
}

RequestId RgWebBackend::requestProduct(const std::string& sourceName, const RecordEntry& entry)
{
  const RequestId reqId = myNextRequestId++;
  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = reqId;
  ctx->kind = FetchContext::Kind::Product;
  ctx->sourceName = sourceName;
  ctx->entry = entry;

  std::string url = "/api/product?source=" + urlEncode(sourceName) +
                    "&product=" + urlEncode(entry.product) +
                    "&subtype=" + urlEncode(entry.subtype) +
                    "&time=" + urlEncode(entry.timeStr);
  startFetch(ctx, url);
  return reqId;
}

RequestId RgWebBackend::requestVolume(const RgVolumeRequest& req)
{
  const RequestId reqId = myNextRequestId++;
  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = reqId;
  ctx->kind = FetchContext::Kind::Volume;
  ctx->sourceName = req.sourceName;
  ctx->entry = req.currentRec;

  std::string url = "/api/volume?source=" + urlEncode(req.sourceName) +
                    "&product=" + urlEncode(req.currentRec.product) +
                    "&subtype=" + urlEncode(req.currentRec.subtype) +
                    "&time=" + urlEncode(req.currentRec.timeStr) +
                    "&active=" + urlEncode(req.activeProductName) +
                    "&virtual=" + std::string(req.useVirtualVolume ? "1" : "0");
  if (req.applySrm) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4f,%.4f", req.srmDirectionDeg, req.srmSpeedMs);
    url += "&srm=" + urlEncode(buf);
  }
  if (!req.currentVolumeKey.empty()) {
    url += "&key=" + urlEncode(req.currentVolumeKey);
  }
  startFetch(ctx, url);
  return reqId;
}

RequestId RgWebBackend::requestEarthTexture(const std::string& mapId)
{
  const RequestId reqId = myNextRequestId++;
  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = reqId;
  ctx->kind = FetchContext::Kind::Earth;
  ctx->mapId = mapId;

  std::string url = "/api/earth?format=rgba";
  if (!mapId.empty()) {
    url += "&id=" + urlEncode(mapId);
  }
  startFetch(ctx, url);
  return reqId;
}

RequestId RgWebBackend::requestShapefile(const std::string& mapId)
{
  const RequestId reqId = myNextRequestId++;
  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = reqId;
  ctx->kind = FetchContext::Kind::Shapefile;
  ctx->mapId = mapId;

  std::string url = "/api/map?id=" + urlEncode(mapId);
  startFetch(ctx, url);
  return reqId;
}

RequestId RgWebBackend::requestShapefileLabels(const std::string& mapId,
                                             const std::string& fieldName)
{
  const RequestId reqId = myNextRequestId++;
  auto* ctx = new FetchContext();
  ctx->alive = myAlive;
  ctx->owner = this;
  ctx->reqId = reqId;
  ctx->kind = FetchContext::Kind::ShapefileLabels;
  ctx->mapId = mapId;
  ctx->fieldName = fieldName;

  std::string url = "/api/map_labels?id=" + urlEncode(mapId) + "&field=" + urlEncode(fieldName);
  startFetch(ctx, url);
  return reqId;
}

void RgWebBackend::cancelRequest(RequestId reqId)
{
  if (reqId == kInvalidRequestId) return;
  auto it = myActiveFetches.find(reqId);
  if (it != myActiveFetches.end()) {
    if (it->second) {
      it->second->cancelled = true;
    }
    myActiveFetches.erase(it);
  }
}

void RgWebBackend::handleFetchDone(FetchContext* ctx, bool httpOk, int /*httpStatus*/,
                                   const uint8_t* data, size_t size)
{
  if (ctx->reqId != kInvalidRequestId) {
    myActiveFetches.erase(ctx->reqId);
  }

  switch (ctx->kind) {
    case FetchContext::Kind::Sources: {
      mySourcesPollInFlight = false;
      if (!httpOk || !data || size == 0) return;

      std::vector<RgWireSourceSummary> summaries;
      std::string defEarthId;
      if (!rgDecodeSourcesJson(std::string_view(reinterpret_cast<const char*>(data), size),
                               summaries, defEarthId)) {
        return;
      }

      if (!defEarthId.empty() && myDefaultEarthMapId != defEarthId) {
        myDefaultEarthMapId = defEarthId;
        CompletedEvent metaEv;
        metaEv.type = CompletedEvent::Type::CatalogMetadata;
        myCompletedEvents.push_back(std::move(metaEv));
      }

      if (summaries.empty() && !myMetadataLoaded) {
        requestCatalogForSource("", true);
      }

      bool anyUpdatedSummary = false;
      for (const auto& s : summaries) {
        RgSourceSnapshot* existing = findSourceMut(s.name);
        const bool needsCatalog =
          !existing ||
          (existing->revision != s.revision) ||
          (existing->connected != s.connected) ||
          (s.connected && existing->products.empty());

        if (!existing) {
          RgSourceSnapshot created;
          created.name = s.name;
          created.url = s.url;
          created.historyMinutes = s.historyMinutes;
          created.connected = s.connected;
          created.statusText = s.statusText;
          created.revision = 0; // keep 0 until catalog arrives
          created.latestTime = s.latestTime;
          created.totalRecords = s.totalRecords;
          mySources.push_back(std::move(created));
          anyUpdatedSummary = true;
        } else if (!needsCatalog) {
          existing->url = s.url;
          existing->historyMinutes = s.historyMinutes;
          existing->statusText = s.statusText;
          existing->latestTime = s.latestTime;
          existing->totalRecords = s.totalRecords;
        }

        if (needsCatalog) {
          requestCatalogForSource(s.name, !myMetadataLoaded);
        }
      }

      if (anyUpdatedSummary) {
        CompletedEvent ev;
        ev.type = CompletedEvent::Type::Sources;
        ev.sources = mySources;
        myCompletedEvents.push_back(std::move(ev));
      }
      break;
    }

    case FetchContext::Kind::Catalog: {
      if (!ctx->sourceName.empty()) {
        myInFlightCatalogSources.erase(ctx->sourceName);
      }
      if (!httpOk || !data || size == 0) return;

      RgWireCatalogPayload payload;
      if (!rgDecodeCatalogJson(std::string_view(reinterpret_cast<const char*>(data), size),
                               payload)) {
        return;
      }

      if (payload.hasMetadata) {
        myProdTextColors = std::move(payload.prodTextColors);
        myProductRules = std::move(payload.productRules);
        myMapsCatalog = std::move(payload.maps);
        if (!payload.defaultEarthMapId.empty()) {
          myDefaultEarthMapId = payload.defaultEarthMapId;
        }
        myMetadataLoaded = true;

        CompletedEvent metaEv;
        metaEv.type = CompletedEvent::Type::CatalogMetadata;
        myCompletedEvents.push_back(std::move(metaEv));
      }

      if (payload.hasSource && !payload.source.name.empty()) {
        if (RgSourceSnapshot* existing = findSourceMut(payload.source.name)) {
          *existing = payload.source;
        } else {
          mySources.push_back(payload.source);
        }

        CompletedEvent srcEv;
        srcEv.type = CompletedEvent::Type::Sources;
        srcEv.sources.push_back(std::move(payload.source));
        myCompletedEvents.push_back(std::move(srcEv));
      }
      break;
    }

    case FetchContext::Kind::Product: {
      CompletedEvent ev;
      ev.type = CompletedEvent::Type::Product;
      ev.reqId = ctx->reqId;
      ev.sourceName = ctx->sourceName;
      ev.entry = ctx->entry;
      ev.ok = httpOk && data && size > 0 && rgDecodeProductBinary(data, size, ev.productData);
      myCompletedEvents.push_back(std::move(ev));
      break;
    }

    case FetchContext::Kind::Volume: {
      CompletedEvent ev;
      ev.type = CompletedEvent::Type::Volume;
      ev.reqId = ctx->reqId;
      ev.ok = httpOk && data && size > 0 &&
              rgDecodeVolumeBinary(data, size, ev.unchanged, ev.volumeData);
      myCompletedEvents.push_back(std::move(ev));
      break;
    }

    case FetchContext::Kind::Earth: {
      CompletedEvent ev;
      ev.type = CompletedEvent::Type::Earth;
      ev.reqId = ctx->reqId;
      ev.mapId = ctx->mapId;
      ev.ok = httpOk && data && size > 0 && rgDecodeEarthImageBinary(data, size, ev.earthImg);
      myCompletedEvents.push_back(std::move(ev));
      break;
    }

    case FetchContext::Kind::Shapefile: {
      CompletedEvent ev;
      ev.type = CompletedEvent::Type::Shapefile;
      ev.reqId = ctx->reqId;
      ev.mapId = ctx->mapId;
      ev.ok = httpOk && data && size > 0 && rgDecodePolylinesBinary(data, size, ev.polylines);
      myCompletedEvents.push_back(std::move(ev));
      break;
    }

    case FetchContext::Kind::ShapefileLabels: {
      CompletedEvent ev;
      ev.type = CompletedEvent::Type::ShapefileLabels;
      ev.reqId = ctx->reqId;
      ev.mapId = ctx->mapId;
      ev.fieldName = ctx->fieldName;
      ev.ok = httpOk && data && size > 0 && rgDecodeMapLabelsBinary(data, size, ev.mapLabels);
      myCompletedEvents.push_back(std::move(ev));
      break;
    }
  }
}

void RgWebBackend::poll(IDataBackendEvents& events)
{
  while (!myCompletedEvents.empty()) {
    CompletedEvent ev = std::move(myCompletedEvents.front());
    myCompletedEvents.pop_front();

    switch (ev.type) {
      case CompletedEvent::Type::CatalogMetadata:
        events.onCatalogMetadataUpdated();
        break;
      case CompletedEvent::Type::Sources:
        events.onSourcesUpdated(std::move(ev.sources));
        break;
      case CompletedEvent::Type::Product:
        events.onProductLoaded(ev.reqId, ev.sourceName, ev.entry, ev.ok,
                               std::move(ev.productData));
        break;
      case CompletedEvent::Type::Volume:
        events.onVolumeLoaded(ev.reqId, ev.ok, ev.unchanged, std::move(ev.volumeData));
        break;
      case CompletedEvent::Type::Earth:
        events.onEarthTextureLoaded(ev.reqId, ev.mapId, ev.ok, std::move(ev.earthImg));
        break;
      case CompletedEvent::Type::Shapefile:
        events.onShapefileLoaded(ev.reqId, ev.mapId, ev.ok, std::move(ev.polylines));
        break;
      case CompletedEvent::Type::ShapefileLabels:
        events.onShapefileLabelsLoaded(ev.reqId, ev.mapId, ev.fieldName, ev.ok,
                                       std::move(ev.mapLabels));
        break;
    }
  }
}

} // namespace w2sdl
