#pragma once

#include "rgRapioService.h"

#include <rBOOST.h>
#include <rRAPIOProgram.h>

BOOST_WRAP_PUSH
#include <boost/asio/signal_set.hpp>
BOOST_WRAP_POP

#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace w2sdl
{

struct ServerSourceSpec
{
  std::string name;
  std::string url;
  int historyMinutes = 0;
};

class RguiServer final : public rapio::RAPIOProgram
{
public:
  RguiServer();
  ~RguiServer() override = default;

  void addCliSourceSpec(const std::string& spec);

  void declarePlugins() override;
  void declareOptions(rapio::RAPIOOptions& o) override;
  void processOptions(rapio::RAPIOOptions& o) override;
  void processWebMessage(std::shared_ptr<rapio::WebMessage> message) override;
  void execute() override;

private:
  static std::string defaultWebRoot();
  static bool parseSourceSpec(const std::string& spec, ServerSourceSpec& outSpec);
  void addOrUpdateSourceSpec(ServerSourceSpec spec);
  void loadFromWgPref(const std::string& prefPath);
  void loadSourcesFromXml(const std::string& xmlPath);
  void buildAllowListedMaps();

  void handleApiSources(rapio::WebMessage& w);
  void handleApiCatalog(rapio::WebMessage& w);
  void handleApiProduct(rapio::WebMessage& w);
  void handleApiVolume(rapio::WebMessage& w);
  void handleApiColorMap(rapio::WebMessage& w);
  void handleApiEarth(rapio::WebMessage& w);
  void handleApiMap(rapio::WebMessage& w);
  void handleApiMapLabels(rapio::WebMessage& w);
  void handleStaticFile(rapio::WebMessage& w);

  static void sendJsonError(rapio::WebMessage& w, size_t status, const std::string& message);

  std::vector<std::string> myRawCliSourceSpecs;
  std::vector<ServerSourceSpec> mySourceSpecs;
  std::vector<PrefMapObject> myPrefMaps;
  std::string myPrefPath;
  std::string mySourcesXmlPath;
  std::string myWebRoot;
  std::string myWebRootCanonical;

  RgRapioService myService;
  std::map<std::string, ProductTextStyle> myProdTextColors;
  std::vector<ProductGeoRule> myProductRules;
  std::vector<MapCatalogEntry> myPublicMaps;
  std::unordered_map<std::string, std::string> myAllowedEarthPaths;
  std::unordered_map<std::string, std::string> myAllowedShapefilePaths;
  std::string myDefaultEarthPublicId;

  // Server-side encoded response caches
  static constexpr size_t kProductCacheCap = 32;
  std::list<std::string> myProductLru;
  std::unordered_map<std::string, std::pair<std::string, std::list<std::string>::iterator>> myProductCache;

  std::unordered_map<std::string, std::string> myColorMapCache;
  std::unordered_map<std::string, std::string> myEarthPngCache;
  std::unordered_map<std::string, std::string> myEarthBinCache;
  std::unordered_map<std::string, std::string> myMapBinCache;
  std::unordered_map<std::string, std::string> myMapLabelsBinCache;

  std::unique_ptr<boost::asio::signal_set> mySignalSet;
};

} // namespace w2sdl
