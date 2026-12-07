#pragma once

#include "rgBackend.h"

#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

struct emscripten_fetch_t;

namespace w2sdl
{

/**
 * Emscripten IDataBackend communicating over same-origin HTTP (/api/ endpoints)
 * with rgui_server via emscripten_fetch().
 */
class RgWebBackend final : public IDataBackend
{
public:
  RgWebBackend();
  ~RgWebBackend() override;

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
  struct FetchContext
  {
    enum class Kind
    {
      Sources,
      Catalog,
      Product,
      Volume,
      Earth,
      Shapefile,
      ShapefileLabels
    };
    std::shared_ptr<bool> alive;
    RgWebBackend* owner = nullptr;
    RequestId reqId = kInvalidRequestId;
    Kind kind = Kind::Sources;
    bool cancelled = false;
    std::string sourceName;
    RecordEntry entry;
    std::string mapId;
    std::string fieldName;
  };

  struct CompletedEvent
  {
    enum class Type
    {
      Sources,
      CatalogMetadata,
      Product,
      Volume,
      Earth,
      Shapefile,
      ShapefileLabels
    };
    Type type = Type::Sources;
    RequestId reqId = kInvalidRequestId;
    bool ok = false;
    bool unchanged = false;
    std::vector<RgSourceSnapshot> sources;
    std::string sourceName;
    RecordEntry entry;
    RgProductData productData;
    RgVolumeLoadResult volumeData;
    std::string mapId;
    std::string fieldName;
    RgEarthImage earthImg;
    RgPolylineSet polylines;
    RgMapLabelSet mapLabels;
  };

  static std::string urlEncode(const std::string& s);
  static void onFetchSuccess(::emscripten_fetch_t* fetch);
  static void onFetchError(::emscripten_fetch_t* fetch);

  void handleFetchDone(FetchContext* ctx, bool httpOk, int httpStatus,
                       const uint8_t* data, size_t size);
  void startFetch(FetchContext* ctx, const std::string& url);
  void requestCatalogForSource(const std::string& sourceName, bool includeMetadata);

  const RgSourceSnapshot* findSource(const std::string& name) const;
  RgSourceSnapshot* findSourceMut(const std::string& name);
  static std::string resolveCategory(const ProductCatalog& cat, const std::string& category);

  std::shared_ptr<bool> myAlive;
  RequestId myNextRequestId = 1;
  bool mySourcesPollInFlight = false;
  bool myMetadataLoaded = false;

  std::vector<RgSourceSnapshot> mySources;
  std::set<std::string> myInFlightCatalogSources;
  std::unordered_map<RequestId, FetchContext*> myActiveFetches;
  std::deque<CompletedEvent> myCompletedEvents;

  std::map<std::string, ProductTextStyle> myProdTextColors;
  std::vector<ProductGeoRule> myProductRules;
  std::vector<MapCatalogEntry> myMapsCatalog;
  std::string myDefaultEarthMapId;
};

} // namespace w2sdl
