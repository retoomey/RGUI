#include "rgServer.h"
#include "rgJson.h"
#include "rgPrefsNative.h"
#include "rgWireCodec.h"

#include <rBOOST.h>
#include <rError.h>
#include <rEventLoop.h>
#include <rOS.h>
#include <rPluginWebserver.h>
#include <rStrings.h>
#include <rWebServer.h>

BOOST_WRAP_PUSH
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
BOOST_WRAP_POP

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace w2sdl
{

namespace
{

std::string getParam(const std::map<std::string, std::string>& params,
                     const std::string& key,
                     const std::string& defVal = {})
{
  auto it = params.find(key);
  return (it != params.end()) ? it->second : defVal;
}

bool parseBoolParam(const std::string& v, bool defVal = false)
{
  if (v.empty()) return defVal;
  std::string low;
  low.reserve(v.size());
  for (unsigned char c : v) low.push_back(static_cast<char>(std::tolower(c)));
  if (low == "1" || low == "true" || low == "yes") return true;
  if (low == "0" || low == "false" || low == "no") return false;
  return defVal;
}

bool isSafeRelativeId(const std::string& id)
{
  if (id.empty() || id.find('\0') != std::string::npos) return false;
  if (id.find("..") != std::string::npos) return false;
  if (id.front() == '/' || id.front() == '\\') return false;
  return true;
}

std::string sanitizePublicMapId(const MapCatalogEntry& entry, const std::string& requiredExt)
{
  std::string candidate = entry.location;
  while (!candidate.empty() && (candidate.front() == '/' || candidate.front() == '\\')) {
    candidate.erase(candidate.begin());
  }
  if (!isSafeRelativeId(candidate)) {
    candidate.clear();
    for (unsigned char ch : entry.name) {
      if (std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.') {
        candidate.push_back(static_cast<char>(ch));
      } else if (ch == ' ') {
        candidate.push_back('_');
      }
    }
    if (candidate.empty()) candidate = "map";
  }

  auto endsWithCaseInsensitive = [](const std::string& s, const std::string& ext) -> bool {
    if (s.size() < ext.size()) return false;
    const size_t off = s.size() - ext.size();
    for (size_t i = 0; i < ext.size(); ++i) {
      if (std::tolower(static_cast<unsigned char>(s[off + i])) !=
          std::tolower(static_cast<unsigned char>(ext[i]))) {
        return false;
      }
    }
    return true;
  };

  if (!requiredExt.empty() && !endsWithCaseInsensitive(candidate, requiredExt)) {
    candidate += requiredExt;
  }
  return candidate;
}

bool isDigitsOnly(const std::string& s)
{
  if (s.empty()) return false;
  for (unsigned char c : s) {
    if (!std::isdigit(c)) return false;
  }
  return true;
}

void sanitizePublicSnapshot(RgSourceSnapshot& snap)
{
  snap.url = "server://" + snap.name;
  if (!snap.connected) {
    snap.statusText = "Disconnected";
    return;
  }
  const size_t rb = snap.statusText.find(']');
  if (!snap.statusText.empty() && snap.statusText.front() == '[' && rb != std::string::npos) {
    snap.statusText = snap.statusText.substr(0, rb + 1) + " " + snap.url;
  } else {
    snap.statusText = "Connected (" + std::to_string(snap.totalRecords) + " records)";
  }
}

std::vector<std::string> splitSemicolonSpecs(const std::string& raw)
{
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= raw.size()) {
    const size_t pos = raw.find(';', start);
    const std::string part = (pos == std::string::npos)
      ? raw.substr(start)
      : raw.substr(start, pos - start);
    if (!part.empty()) out.push_back(part);
    if (pos == std::string::npos) break;
    start = pos + 1;
  }
  return out;
}

} // namespace

RguiServer::RguiServer()
  : RAPIOProgram("rgui_server")
{
}

std::string RguiServer::defaultWebRoot()
{
#ifdef RGUI_DEFAULT_WEBROOT
  {
    std::error_code ec;
    if (std::filesystem::is_directory(RGUI_DEFAULT_WEBROOT, ec)) {
      return RGUI_DEFAULT_WEBROOT;
    }
  }
#endif
  const std::string procDir = rapio::OS::getProcessPath();
  if (!procDir.empty()) {
    std::filesystem::path p = std::filesystem::path(procDir) / ".." / "share" / "rgui" / "web";
    std::error_code ec;
    if (std::filesystem::is_directory(p, ec)) {
      return std::filesystem::weakly_canonical(p, ec).string();
    }
  }
#ifdef RGUI_DEFAULT_WEBROOT
  return RGUI_DEFAULT_WEBROOT;
#else
  return "./web";
#endif
}

void RguiServer::addCliSourceSpec(const std::string& spec)
{
  if (!spec.empty()) {
    myRawCliSourceSpecs.push_back(spec);
  }
}

bool RguiServer::parseSourceSpec(const std::string& spec, ServerSourceSpec& outSpec)
{
  outSpec = ServerSourceSpec{};
  const size_t eq = spec.find('=');
  if (eq == std::string::npos || eq == 0 || eq + 1 >= spec.size()) {
    return false;
  }
  outSpec.name = spec.substr(0, eq);
  std::string rhs = spec.substr(eq + 1);
  const size_t at = rhs.rfind('@');
  if (at != std::string::npos && at > 0 && at + 1 < rhs.size()) {
    const std::string tail = rhs.substr(at + 1);
    if (isDigitsOnly(tail)) {
      outSpec.historyMinutes = std::max(0, std::atoi(tail.c_str()));
      rhs.resize(at);
    }
  }
  outSpec.url = std::move(rhs);
  return !outSpec.name.empty() && !outSpec.url.empty();
}

void RguiServer::addOrUpdateSourceSpec(ServerSourceSpec spec)
{
  if (spec.name.empty() || spec.url.empty()) return;
  auto it = std::find_if(mySourceSpecs.begin(), mySourceSpecs.end(),
                         [&](const ServerSourceSpec& s) { return s.name == spec.name; });
  if (it != mySourceSpecs.end()) {
    *it = std::move(spec);
  } else {
    mySourceSpecs.push_back(std::move(spec));
  }
}

void RguiServer::loadFromWgPref(const std::string& prefPath)
{
  PrefState prefs;
  if (!wg_Prefs::load(prefPath, prefs)) {
    if (!prefPath.empty()) {
      fLogSevere("rgui_server: could not load preferences from '{}'", prefPath);
    }
    return;
  }

  size_t addedSources = 0;
  for (const auto& ps : prefs.sources) {
    if (ps.name.empty() || ps.url.empty()) continue;
    addOrUpdateSourceSpec({ ps.name, ps.url, std::max(0, ps.historyMinutes) });
    ++addedSources;
  }

  for (const auto& win : prefs.windows) {
    for (const auto& pm : win.maps) {
      if (!pm.url.empty()) {
        myPrefMaps.push_back(pm);
      }
    }
  }

  fLogInfo("rgui_server: loaded {} source(s) and {} map ref(s) from '{}'",
           addedSources, myPrefMaps.size(), prefs.configFilePath);
}

void RguiServer::loadSourcesFromXml(const std::string& xmlPath)
{
  if (xmlPath.empty()) return;
  std::ifstream ifs(xmlPath);
  if (!ifs.good()) {
    fLogSevere("rgui_server: could not open sources XML '{}'", xmlPath);
    return;
  }
  bool loadedAny = false;
  try {
    boost::property_tree::ptree pt;
    boost::property_tree::read_xml(ifs, pt);

    auto readSourcesNode = [&](const boost::property_tree::ptree& node) {
      for (const auto& kv : node) {
        if (kv.first != "source") continue;
        auto attrs = kv.second.get_child_optional("<xmlattr>");
        if (!attrs) continue;
        ServerSourceSpec spec;
        spec.name = attrs->get<std::string>("name", "");
        spec.url = attrs->get<std::string>("url", "");
        spec.historyMinutes = std::max(0, attrs->get<int>("history", 0));
        if (!spec.name.empty() && !spec.url.empty()) {
          addOrUpdateSourceSpec(std::move(spec));
          loadedAny = true;
        }
      }
    };

    if (auto s = pt.get_child_optional("sources")) {
      readSourcesNode(*s);
    } else if (auto w2 = pt.get_child_optional("w2pref.sources")) {
      readSourcesNode(*w2);
    } else if (auto wg = pt.get_child_optional("wgpref.sources")) {
      readSourcesNode(*wg);
    } else if (auto wg2 = pt.get_child_optional("preferences.sources")) {
      readSourcesNode(*wg2);
    }
  } catch (const std::exception&) {
    loadedAny = false;
  }
  if (!loadedAny) {
    loadFromWgPref(xmlPath);
  }
}

void RguiServer::declarePlugins()
{
  rapio::PluginWebserver::declare(this, "port");
}

void RguiServer::declareOptions(rapio::RAPIOOptions& o)
{
  o.setDescription("RGUI Backend HTTP Server (RAPIO + rgui_web)");
  o.setAuthors("RGUI / RAPIO");
  o.setDefaultValue("port", "8080");

  o.optional("c", "", "WG/RGUI preference file to load sources/maps from (default ~/.wgpref when no --source/--sources-xml given)");
  o.optional("source", "", "Allow-listed source(s): name=url[@historyMin] (repeatable or ';'-separated)");
  o.optional("sources-xml", "", "XML file containing <sources> or <w2pref> (e.g. ~/.wgpref)");
  o.optional("webroot", defaultWebRoot(), "Static web asset root directory (default: <prefix>/share/rgui/web)");
}

void RguiServer::processOptions(rapio::RAPIOOptions& o)
{
  myWebRoot = o.getString("webroot");
  if (myWebRoot.empty()) {
    myWebRoot = defaultWebRoot();
  }
  std::error_code ec;
  std::filesystem::path canon = std::filesystem::weakly_canonical(myWebRoot, ec);
  myWebRootCanonical = ec ? myWebRoot : canon.string();

  myPrefPath = o.getString("c");
  mySourcesXmlPath = o.getString("sources-xml");
  const std::string optSource = o.getString("source");

  const bool hasExplicitSources =
    !mySourcesXmlPath.empty() || !myRawCliSourceSpecs.empty() || !optSource.empty();

  if (!myPrefPath.empty() || !hasExplicitSources) {
    loadFromWgPref(myPrefPath);
  }

  if (!mySourcesXmlPath.empty()) {
    loadSourcesFromXml(mySourcesXmlPath);
  }

  auto ingestSpecs = [&](const std::string& raw) {
    for (const auto& part : splitSemicolonSpecs(raw)) {
      ServerSourceSpec spec;
      if (!parseSourceSpec(part, spec)) {
        fLogSevere("rgui_server: ignoring invalid --source spec '{}'", part);
        continue;
      }
      addOrUpdateSourceSpec(std::move(spec));
    }
  };

  for (const auto& raw : myRawCliSourceSpecs) {
    ingestSpecs(raw);
  }
  if (!optSource.empty()) {
    ingestSpecs(optSource);
  }
}

void RguiServer::buildAllowListedMaps()
{
  myPublicMaps.clear();
  myAllowedEarthPaths.clear();
  myAllowedShapefilePaths.clear();
  myDefaultEarthPublicId.clear();

  const std::string rawDefaultEarth = myService.defaultEarthMapId();
  std::vector<MapCatalogEntry> catalog = myService.loadMapsCatalog();

  auto ensureUniqueId = [](const std::string& baseId,
                           const std::unordered_map<std::string, std::string>& existing,
                           const std::string& ext) -> std::string {
    if (existing.find(baseId) == existing.end()) return baseId;
    std::string stem = baseId;
    if (!ext.empty() && stem.size() > ext.size() &&
        stem.compare(stem.size() - ext.size(), ext.size(), ext) == 0) {
      stem.resize(stem.size() - ext.size());
    }
    for (int n = 2; n < 1000; ++n) {
      std::string cand = stem + "_" + std::to_string(n) + ext;
      if (existing.find(cand) == existing.end()) return cand;
    }
    return baseId;
  };

  for (auto entry : catalog) {
    if (entry.type == "earth") {
      if (entry.resolvedPath.empty()) continue;
      std::string pubId = sanitizePublicMapId(entry, ".ppm");
      pubId = ensureUniqueId(pubId, myAllowedEarthPaths, ".ppm");
      myAllowedEarthPaths[pubId] = entry.resolvedPath;
      if (!rawDefaultEarth.empty() && entry.resolvedPath == rawDefaultEarth && myDefaultEarthPublicId.empty()) {
        myDefaultEarthPublicId = pubId;
      }
      entry.location = pubId;
      entry.resolvedPath = pubId;
      myPublicMaps.push_back(std::move(entry));
    } else if (entry.type == "shp" || entry.type == "point") {
      if (entry.resolvedPath.empty()) continue;
      std::string pubId = sanitizePublicMapId(entry, ".shp");
      pubId = ensureUniqueId(pubId, myAllowedShapefilePaths, ".shp");
      myAllowedShapefilePaths[pubId] = entry.resolvedPath;
      entry.location = pubId;
      entry.resolvedPath = pubId;
      myPublicMaps.push_back(std::move(entry));
    }
  }

  if (myDefaultEarthPublicId.empty() && !rawDefaultEarth.empty()) {
    const std::string fallbackId = "maps/earth_1024.ppm";
    myDefaultEarthPublicId = ensureUniqueId(fallbackId, myAllowedEarthPaths, ".ppm");
    myAllowedEarthPaths[myDefaultEarthPublicId] = rawDefaultEarth;
  }

  // Register allow-listed local map/earth files referenced in loaded ~/.wgpref
  auto endsWithCI = [](const std::string& s, const std::string& ext) -> bool {
    if (s.size() < ext.size()) return false;
    const size_t off = s.size() - ext.size();
    for (size_t i = 0; i < ext.size(); ++i) {
      if (std::tolower(static_cast<unsigned char>(s[off + i])) !=
          std::tolower(static_cast<unsigned char>(ext[i]))) {
        return false;
      }
    }
    return true;
  };
  auto findExistingByPath = [](const std::unordered_map<std::string, std::string>& tbl,
                               const std::string& targetPath) -> std::string {
    for (const auto& kv : tbl) {
      if (kv.second == targetPath) return kv.first;
    }
    return {};
  };

  for (const auto& pm : myPrefMaps) {
    if (pm.url.empty()) continue;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(pm.url, ec)) continue;

    const std::string baseName = std::filesystem::path(pm.url).filename().string();
    if (baseName.empty()) continue;

    if (endsWithCI(pm.url, ".ppm")) {
      std::string existingId = findExistingByPath(myAllowedEarthPaths, pm.url);
      if (existingId.empty()) {
        MapCatalogEntry entry;
        entry.type = "earth";
        entry.name = pm.name.empty() ? "Earth" : pm.name;
        entry.location = "maps/" + baseName;
        std::string pubId = sanitizePublicMapId(entry, ".ppm");
        pubId = ensureUniqueId(pubId, myAllowedEarthPaths, ".ppm");
        myAllowedEarthPaths[pubId] = pm.url;
        entry.location = pubId;
        entry.resolvedPath = pubId;
        myPublicMaps.push_back(std::move(entry));
        existingId = pubId;
      }
      if (myDefaultEarthPublicId.empty()) {
        myDefaultEarthPublicId = existingId;
      }
    } else if (endsWithCI(pm.url, ".shp")) {
      if (findExistingByPath(myAllowedShapefilePaths, pm.url).empty()) {
        MapCatalogEntry entry;
        entry.type = "shp";
        entry.name = pm.name.empty() ? baseName : pm.name;
        entry.location = "maps/" + baseName;
        entry.r = pm.r;
        entry.g = pm.g;
        entry.b = pm.b;
        std::string pubId = sanitizePublicMapId(entry, ".shp");
        pubId = ensureUniqueId(pubId, myAllowedShapefilePaths, ".shp");
        myAllowedShapefilePaths[pubId] = pm.url;
        entry.location = pubId;
        entry.resolvedPath = pubId;
        myPublicMaps.push_back(std::move(entry));
      }
    }
  }

  if (myDefaultEarthPublicId.empty() && !myAllowedEarthPaths.empty()) {
    myDefaultEarthPublicId = myAllowedEarthPaths.begin()->first;
  }
}

void RguiServer::execute()
{
  for (const auto& spec : mySourceSpecs) {
    RgSourceSnapshot snap;
    const bool ok = myService.addOrReconnectSource(spec.name, spec.url, spec.historyMinutes, snap);
    fLogInfo("rgui_server: source '{}' -> {} (ok={}, records={})",
             spec.name, spec.url, ok ? "true" : "false", snap.totalRecords);
  }
  if (mySourceSpecs.empty()) {
    fLogInfo("rgui_server: started with no --source or --sources-xml definitions; serving empty source list.");
  }

  myProdTextColors = myService.loadProdTextColors();
  myProductRules = myService.loadProductInfoRules();
  buildAllowListedMaps();

  for (auto* p : myPlugins) {
    p->execute(this);
  }

  fLogInfo("rgui_server: webroot='{}' port={} sources={} earthMaps={} shpMaps={}",
           myWebRootCanonical, rapio::WebServer::port, mySourceSpecs.size(),
           myAllowedEarthPaths.size(), myAllowedShapefilePaths.size());

  mySignalSet = std::make_unique<boost::asio::signal_set>(
    rapio::EventLoop::io_context(), SIGINT, SIGTERM);
  mySignalSet->async_wait([](const boost::system::error_code& ec, int sig) {
    if (!ec) {
      fLogInfo("rgui_server: received signal {}, shutting down...", sig);
      rapio::EventLoop::exit(0);
    }
  });

  rapio::EventLoop::doEventLoop();
}

void RguiServer::sendJsonError(rapio::WebMessage& w, size_t status, const std::string& message)
{
  RgJsonValue j = RgJsonValue::object();
  j.set("error", RgJsonValue::string(message));
  j.set("status", RgJsonValue::integer(static_cast<int64_t>(status)));
  w.setError(status);
  w.setMessage(j.dump(), "application/json");
}

void RguiServer::handleApiSources(rapio::WebMessage& w)
{
  auto snaps = myService.getSourceSnapshots();
  for (auto& s : snaps) {
    sanitizePublicSnapshot(s);
  }
  w.setMessage(rgEncodeSourcesJson(snaps, myDefaultEarthPublicId), "application/json");
}

void RguiServer::handleApiCatalog(rapio::WebMessage& w)
{
  const auto& params = w.getMap();
  const std::string srcName = getParam(params, "source");
  const bool wantMeta = parseBoolParam(getParam(params, "meta", "1"), true);

  RgWireCatalogPayload payload;
  if (!srcName.empty()) {
    if (!myService.getSourceSnapshot(srcName, payload.source)) {
      sendJsonError(w, 404, "Unknown source: " + srcName);
      return;
    }
    sanitizePublicSnapshot(payload.source);
    payload.hasSource = true;
  }

  if (wantMeta) {
    payload.hasMetadata = true;
    payload.prodTextColors = myProdTextColors;
    payload.productRules = myProductRules;
    payload.maps = myPublicMaps;
    payload.defaultEarthMapId = myDefaultEarthPublicId;
  }

  w.setMessage(rgEncodeCatalogJson(payload), "application/json");
}

void RguiServer::handleApiProduct(rapio::WebMessage& w)
{
  const auto& params = w.getMap();
  const std::string srcName = getParam(params, "source");
  const std::string product = getParam(params, "product");
  const std::string subtype = getParam(params, "subtype");
  const std::string timeStr = getParam(params, "time");

  if (srcName.empty() || product.empty()) {
    sendJsonError(w, 400, "Missing 'source' or 'product' parameter");
    return;
  }

  RgSourceSnapshot snap;
  if (!myService.getSourceSnapshot(srcName, snap)) {
    sendJsonError(w, 404, "Unknown source: " + srcName);
    return;
  }

  const std::string cacheKey = srcName + "|" + product + "|" + subtype + "|" + timeStr;
  auto cit = myProductCache.find(cacheKey);
  if (cit != myProductCache.end()) {
    myProductLru.splice(myProductLru.begin(), myProductLru, cit->second.second);
    w.setMessage(cit->second.first, "application/octet-stream");
    return;
  }

  RecordEntry entry;
  entry.product = product;
  entry.subtype = subtype;
  entry.timeStr = timeStr;

  RgProductData data;
  rapio::Record rec;
  bool loaded = false;
  if (!timeStr.empty() && timeStr != "default" && timeStr != "latest" &&
      myService.resolveRecord(srcName, entry, rec)) {
    loaded = RgRapioService::loadProductFromRecord(rec, data);
  }
  if (!loaded) {
    RecordEntry resolvedEntry;
    const std::string queryTime = timeStr.empty() ? "default" : timeStr;
    if (myService.findRecordByTimeStr(srcName, product, subtype.empty() ? "default" : subtype,
                                      queryTime, resolvedEntry) &&
        myService.resolveRecord(srcName, resolvedEntry, rec)) {
      loaded = RgRapioService::loadProductFromRecord(rec, data);
    }
  }
  if (!loaded) {
    sendJsonError(w, 404, "Product record not found or failed to decode");
    return;
  }

  std::vector<uint8_t> gz;
  if (!rgEncodeProductBinary(data, gz)) {
    sendJsonError(w, 500, "Failed to encode product payload");
    return;
  }

  std::string body(reinterpret_cast<const char*>(gz.data()), gz.size());
  if (myProductCache.size() >= kProductCacheCap) {
    const std::string oldest = myProductLru.back();
    myProductLru.pop_back();
    myProductCache.erase(oldest);
  }
  myProductLru.push_front(cacheKey);
  myProductCache[cacheKey] = { body, myProductLru.begin() };

  w.setMessage(body, "application/octet-stream");
}

void RguiServer::handleApiVolume(rapio::WebMessage& w)
{
  const auto& params = w.getMap();
  const std::string srcName = getParam(params, "source");
  const std::string product = getParam(params, "product");
  const std::string subtype = getParam(params, "subtype");
  const std::string timeStr = getParam(params, "time");
  const std::string activeProd = getParam(params, "active", product);
  const bool useVirtual = parseBoolParam(getParam(params, "virtual", "1"), true);
  const std::string curKey = getParam(params, "key");
  const std::string srmStr = getParam(params, "srm");

  if (srcName.empty() || product.empty()) {
    sendJsonError(w, 400, "Missing 'source' or 'product' parameter");
    return;
  }

  RgSourceSnapshot snap;
  if (!myService.getSourceSnapshot(srcName, snap)) {
    sendJsonError(w, 404, "Unknown source: " + srcName);
    return;
  }

  bool applySrm = false;
  float srmDir = 0.0f;
  float srmSpd = 0.0f;
  if (!srmStr.empty()) {
    const size_t comma = srmStr.find(',');
    if (comma != std::string::npos) {
      srmDir = std::strtof(srmStr.substr(0, comma).c_str(), nullptr);
      srmSpd = std::strtof(srmStr.substr(comma + 1).c_str(), nullptr);
      applySrm = (srmDir != 0.0f || srmSpd != 0.0f);
    }
  }

  RecordEntry entry;
  entry.product = product;
  entry.subtype = subtype;
  entry.timeStr = timeStr;
  if (timeStr.empty() || timeStr == "default" || timeStr == "latest") {
    myService.findRecordByTimeStr(srcName, product, subtype.empty() ? "default" : subtype,
                                  timeStr.empty() ? "default" : timeStr, entry);
  }

  bool unchanged = false;
  RgVolumeLoadResult vol;
  if (!myService.loadVolume(srcName, entry, activeProd, useVirtual,
                            applySrm, srmSpd, srmDir, curKey, unchanged, vol)) {
    sendJsonError(w, 404, "Volume records not found or failed to decode");
    return;
  }

  std::vector<uint8_t> gz;
  if (!rgEncodeVolumeBinary(unchanged, vol, gz)) {
    sendJsonError(w, 500, "Failed to encode volume payload");
    return;
  }
  w.setMessage(std::string(reinterpret_cast<const char*>(gz.data()), gz.size()),
               "application/octet-stream");
}

void RguiServer::handleApiColorMap(rapio::WebMessage& w)
{
  const std::string name = getParam(w.getMap(), "name");
  if (name.empty()) {
    sendJsonError(w, 400, "Missing 'name' parameter");
    return;
  }

  auto cit = myColorMapCache.find(name);
  if (cit != myColorMapCache.end()) {
    w.setMessage(cit->second, "application/json");
    return;
  }

  auto cm = RgRapioService::loadColorMapByName(name);
  if (!cm) {
    sendJsonError(w, 404, "ColorMap not found: " + name);
    return;
  }

  const std::string json = rgColorMapToJson(*cm).dump();
  myColorMapCache[name] = json;
  w.setMessage(json, "application/json");
}

void RguiServer::handleApiEarth(rapio::WebMessage& w)
{
  const auto& params = w.getMap();
  std::string id = getParam(params, "id");
  if (id.empty()) {
    id = myDefaultEarthPublicId;
  }
  const std::string format = getParam(params, "format", "png");

  auto it = myAllowedEarthPaths.find(id);
  if (it == myAllowedEarthPaths.end()) {
    sendJsonError(w, 404, "Earth map id not in allow-list");
    return;
  }

  if (format == "rgba") {
    auto cit = myEarthBinCache.find(id);
    if (cit != myEarthBinCache.end()) {
      w.setMessage(cit->second, "application/octet-stream");
      return;
    }
    RgEarthImage img;
    if (!RgRapioService::loadEarthTexture(it->second, img)) {
      sendJsonError(w, 404, "Failed to load Earth texture");
      return;
    }
    std::vector<uint8_t> gz;
    if (!rgEncodeEarthImageBinary(img, gz)) {
      sendJsonError(w, 500, "Failed to encode Earth RGBA payload");
      return;
    }
    std::string body(reinterpret_cast<const char*>(gz.data()), gz.size());
    myEarthBinCache[id] = body;
    w.setMessage(body, "application/octet-stream");
    return;
  }

  auto pit = myEarthPngCache.find(id);
  if (pit != myEarthPngCache.end()) {
    w.setMessage(pit->second, "image/png");
    return;
  }
  RgEarthImage img;
  if (!RgRapioService::loadEarthTexture(it->second, img)) {
    sendJsonError(w, 404, "Failed to load Earth texture");
    return;
  }
  std::vector<uint8_t> png;
  if (!rgEncodePngRGBA(img.width, img.height, img.rgba.data(), png)) {
    sendJsonError(w, 500, "Failed to encode Earth PNG");
    return;
  }
  std::string body(reinterpret_cast<const char*>(png.data()), png.size());
  myEarthPngCache[id] = body;
  w.setMessage(body, "image/png");
}

void RguiServer::handleApiMap(rapio::WebMessage& w)
{
  const std::string id = getParam(w.getMap(), "id");
  if (id.empty()) {
    sendJsonError(w, 400, "Missing 'id' parameter");
    return;
  }

  auto it = myAllowedShapefilePaths.find(id);
  if (it == myAllowedShapefilePaths.end()) {
    sendJsonError(w, 404, "Shapefile id not in allow-list");
    return;
  }

  auto cit = myMapBinCache.find(id);
  if (cit != myMapBinCache.end()) {
    w.setMessage(cit->second, "application/octet-stream");
    return;
  }

  RgPolylineSet polylines;
  if (!RgRapioService::loadShapefile(it->second, polylines)) {
    sendJsonError(w, 404, "Failed to load shapefile");
    return;
  }

  std::vector<uint8_t> gz;
  if (!rgEncodePolylinesBinary(polylines, gz)) {
    sendJsonError(w, 500, "Failed to encode shapefile payload");
    return;
  }
  std::string body(reinterpret_cast<const char*>(gz.data()), gz.size());
  myMapBinCache[id] = body;
  w.setMessage(body, "application/octet-stream");
}

void RguiServer::handleApiMapLabels(rapio::WebMessage& w)
{
  const std::string id = getParam(w.getMap(), "id");
  const std::string field = getParam(w.getMap(), "field");
  if (id.empty() || field.empty()) {
    sendJsonError(w, 400, "Missing 'id' or 'field' parameter");
    return;
  }

  auto it = myAllowedShapefilePaths.find(id);
  if (it == myAllowedShapefilePaths.end()) {
    sendJsonError(w, 404, "Shapefile id not in allow-list");
    return;
  }

  const std::string cacheKey = id + "\n" + field;
  auto cit = myMapLabelsBinCache.find(cacheKey);
  if (cit != myMapLabelsBinCache.end()) {
    w.setMessage(cit->second, "application/octet-stream");
    return;
  }

  RgMapLabelSet labelSet;
  if (!RgRapioService::loadShapefileLabels(it->second, field, labelSet)) {
    sendJsonError(w, 404, "Failed to load shapefile labels");
    return;
  }

  std::vector<uint8_t> gz;
  if (!rgEncodeMapLabelsBinary(labelSet, gz)) {
    sendJsonError(w, 500, "Failed to encode shapefile labels payload");
    return;
  }
  std::string body(reinterpret_cast<const char*>(gz.data()), gz.size());
  myMapLabelsBinCache[cacheKey] = body;
  w.setMessage(body, "application/octet-stream");
}

void RguiServer::handleStaticFile(rapio::WebMessage& w)
{
  std::string reqPath = w.getPath();
  if (reqPath.find('\0') != std::string::npos || reqPath.find("..") != std::string::npos) {
    sendJsonError(w, 403, "Forbidden path");
    return;
  }
  if (reqPath.empty() || reqPath == "/") {
    reqPath = "/index.html";
  }
  while (!reqPath.empty() && reqPath.front() == '/') {
    reqPath.erase(reqPath.begin());
  }
  if (reqPath.empty()) {
    reqPath = "index.html";
  }

  std::error_code ec;
  const std::filesystem::path rootPath(myWebRootCanonical);
  const std::filesystem::path candidate = std::filesystem::weakly_canonical(rootPath / reqPath, ec);
  if (ec) {
    sendJsonError(w, 404, "Not found");
    return;
  }

  const std::string rootStr = rootPath.string();
  const std::string candStr = candidate.string();
  const bool insideRoot = (candStr == rootStr) ||
    (candStr.size() > rootStr.size() &&
     candStr.compare(0, rootStr.size(), rootStr) == 0 &&
     (rootStr.back() == '/' || candStr[rootStr.size()] == '/'));
  if (!insideRoot) {
    sendJsonError(w, 403, "Forbidden");
    return;
  }

  if (!std::filesystem::is_regular_file(candidate, ec)) {
    sendJsonError(w, 404, "File not found");
    return;
  }
  w.setFile(candStr);
}

void RguiServer::processWebMessage(std::shared_ptr<rapio::WebMessage> wsp)
{
  if (!wsp) return;
  auto& w = *wsp;
  const std::string path = w.getPath();

  if (path == "/api/sources") {
    handleApiSources(w);
  } else if (path == "/api/catalog") {
    handleApiCatalog(w);
  } else if (path == "/api/product") {
    handleApiProduct(w);
  } else if (path == "/api/volume") {
    handleApiVolume(w);
  } else if (path == "/api/colormap") {
    handleApiColorMap(w);
  } else if (path == "/api/earth") {
    handleApiEarth(w);
  } else if (path == "/api/map") {
    handleApiMap(w);
  } else if (path == "/api/map_labels") {
    handleApiMapLabels(w);
  } else if (path.rfind("/api/", 0) == 0) {
    sendJsonError(w, 404, "Unknown API endpoint");
  } else {
    handleStaticFile(w);
  }
}

} // namespace w2sdl
