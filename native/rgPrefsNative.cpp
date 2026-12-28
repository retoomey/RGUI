#include "rgPrefsNative.h"
#include "rgThemes.h"

#include <rBOOST.h>
#include <rColor.h>
#include <rConfig.h>
#include <rURL.h>

BOOST_WRAP_PUSH
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>
BOOST_WRAP_POP

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <unistd.h>

namespace w2sdl
{

namespace
{

using boost::property_tree::ptree;

std::string formatFloat(double v, const char* fmt)
{
  char buf[64];
  std::snprintf(buf, sizeof(buf), fmt, v);
  return std::string(buf);
}

void normalizeCameraBookmark(PrefCameraBookmark& bm)
{
  constexpr double kPi = 3.14159265358979323846;
  constexpr double kTwoPi = 2.0 * kPi;
  constexpr double kMaxTilt = kPi * 0.5 - 0.05;

  if (!std::isfinite(bm.latitude)) bm.latitude = 38.0;
  bm.latitude = std::clamp(bm.latitude, -89.4, 89.4);

  if (!std::isfinite(bm.longitude)) {
    bm.longitude = -97.0;
  } else {
    bm.longitude = std::fmod(bm.longitude, 360.0);
    while (bm.longitude <= -180.0) bm.longitude += 360.0;
    while (bm.longitude > 180.0) bm.longitude -= 360.0;
  }

  if (!std::isfinite(bm.viewHeightKm)) bm.viewHeightKm = 2500.0;
  bm.viewHeightKm = std::clamp(bm.viewHeightKm, 1.0, 6371.0 * 3.0);

  if (!std::isfinite(bm.rotateRad)) {
    bm.rotateRad = 0.0;
  } else {
    bm.rotateRad = std::fmod(bm.rotateRad, kTwoPi);
    if (bm.rotateRad < 0.0) bm.rotateRad += kTwoPi;
  }

  if (!std::isfinite(bm.tiltRad)) bm.tiltRad = 0.0;
  bm.tiltRad = std::clamp(bm.tiltRad, 0.0, kMaxTilt);

  if (bm.flatProjection && bm.tiltRad >= 0.02) {
    bm.tiltRad = 0.0;
    bm.rotateRad = 0.0;
  }
}

bool parseBoolStr(const std::string& s, bool& out)
{
  if (s.empty()) return false;
  std::string lower;
  lower.reserve(s.size());
  for (unsigned char ch : s) {
    lower.push_back(static_cast<char>(std::tolower(ch)));
  }
  if (lower == "1" || lower == "true" || lower == "yes") {
    out = true;
    return true;
  }
  if (lower == "0" || lower == "false" || lower == "no") {
    out = false;
    return true;
  }
  char* endPtr = nullptr;
  long v = std::strtol(s.c_str(), &endPtr, 10);
  if (endPtr != s.c_str() && *endPtr == '\0') {
    out = (v != 0);
    return true;
  }
  return false;
}

bool hasAttr(const ptree& node, const char* attr)
{
  auto attrs = node.get_child_optional("<xmlattr>");
  if (!attrs) return false;
  return attrs->find(attr) != attrs->not_found();
}

bool readAttrString(const ptree& node, const char* attr, std::string& out)
{
  auto attrs = node.get_child_optional("<xmlattr>");
  if (!attrs) return false;
  auto it = attrs->find(attr);
  if (it == attrs->not_found()) return false;
  out = it->second.get_value<std::string>();
  return true;
}

bool readAttrInt(const ptree& node, const char* attr, int& out)
{
  std::string s;
  if (!readAttrString(node, attr, s) || s.empty()) return false;
  char* endPtr = nullptr;
  long v = std::strtol(s.c_str(), &endPtr, 10);
  if (endPtr != s.c_str() && *endPtr == '\0') {
    out = static_cast<int>(v);
    return true;
  }
  return false;
}

bool readAttrFloat(const ptree& node, const char* attr, float& out)
{
  std::string s;
  if (!readAttrString(node, attr, s) || s.empty()) return false;
  char* endPtr = nullptr;
  double v = std::strtod(s.c_str(), &endPtr);
  if (endPtr != s.c_str() && *endPtr == '\0') {
    out = static_cast<float>(v);
    return true;
  }
  return false;
}

bool readAttrDouble(const ptree& node, const char* attr, double& out)
{
  std::string s;
  if (!readAttrString(node, attr, s) || s.empty()) return false;
  char* endPtr = nullptr;
  double v = std::strtod(s.c_str(), &endPtr);
  if (endPtr != s.c_str() && *endPtr == '\0') {
    out = v;
    return true;
  }
  return false;
}

bool readAttrBool(const ptree& node, const char* attr, bool& out)
{
  std::string s;
  if (!readAttrString(node, attr, s)) return false;
  return parseBoolStr(s, out);
}

bool readBoolValueChild(const ptree& parent, const char* tag, bool& target)
{
  bool found = false;
  for (const auto& kv : parent) {
    if (kv.first != tag) continue;
    bool b = target;
    if (readAttrBool(kv.second, "value", b)) {
      target = b;
      found = true;
    }
  }
  return found;
}

bool readIntValueChild(const ptree& parent, const char* tag, int& target)
{
  bool found = false;
  for (const auto& kv : parent) {
    if (kv.first != tag) continue;
    int iv = target;
    if (readAttrInt(kv.second, "value", iv)) {
      target = iv;
      found = true;
    }
  }
  return found;
}

bool readFloatValueChild(const ptree& parent, const char* tag, float& target)
{
  bool found = false;
  for (const auto& kv : parent) {
    if (kv.first != tag) continue;
    float fv = target;
    if (readAttrFloat(kv.second, "value", fv)) {
      target = fv;
      found = true;
    }
  }
  return found;
}

bool readDoubleValueChild(const ptree& parent, const char* tag, double& target)
{
  bool found = false;
  for (const auto& kv : parent) {
    if (kv.first != tag) continue;
    double dv = target;
    if (readAttrDouble(kv.second, "value", dv)) {
      target = dv;
      found = true;
    }
  }
  return found;
}

bool readStringValueChild(const ptree& parent, const char* tag, std::string& target)
{
  bool found = false;
  for (const auto& kv : parent) {
    if (kv.first != tag) continue;
    if (hasAttr(kv.second, "value")) {
      std::string sv;
      readAttrString(kv.second, "value", sv);
      target = sv;
      found = true;
    }
  }
  return found;
}

bool readColorChild(const ptree& parent,
                    const char* tag,
                    unsigned char& r, unsigned char& g,
                    unsigned char& b, unsigned char& a)
{
  bool found = false;
  for (const auto& kv : parent) {
    if (kv.first != tag) continue;
    int ir = r, ig = g, ib = b, ia = a;
    bool ok = false;
    if (readAttrInt(kv.second, "r", ir)) ok = true;
    if (readAttrInt(kv.second, "g", ig)) ok = true;
    if (readAttrInt(kv.second, "b", ib)) ok = true;
    if (readAttrInt(kv.second, "a", ia)) ok = true;
    if (ok) {
      r = static_cast<unsigned char>(std::clamp(ir, 0, 255));
      g = static_cast<unsigned char>(std::clamp(ig, 0, 255));
      b = static_cast<unsigned char>(std::clamp(ib, 0, 255));
      a = static_cast<unsigned char>(std::clamp(ia, 0, 255));
      found = true;
    }
  }
  return found;
}

ptree& ensureOptionPath(ptree& root, std::initializer_list<const char*> path)
{
  ptree* cur = &root;
  for (const char* tag : path) {
    auto opt = cur->get_child_optional(tag);
    if (!opt) {
      cur = &cur->add_child(tag, ptree{});
    } else {
      cur = &(*opt);
    }
  }
  return *cur;
}

void setOptionInt(ptree& optionsElem, std::initializer_list<const char*> path, int value)
{
  ptree& leaf = ensureOptionPath(optionsElem, path);
  leaf.put("<xmlattr>.type", "integer");
  leaf.put("<xmlattr>.value", value);
}

void setOptionBool(ptree& optionsElem, std::initializer_list<const char*> path, bool value)
{
  ptree& leaf = ensureOptionPath(optionsElem, path);
  leaf.put("<xmlattr>.type", "boolean");
  leaf.put("<xmlattr>.value", value ? 1 : 0);
}

void setOptionFloat(ptree& optionsElem, std::initializer_list<const char*> path, float value)
{
  ptree& leaf = ensureOptionPath(optionsElem, path);
  leaf.put("<xmlattr>.type", "float");
  leaf.put("<xmlattr>.value", formatFloat(static_cast<double>(value), "%.6f"));
}

void setOptionDouble(ptree& optionsElem, std::initializer_list<const char*> path, double value)
{
  ptree& leaf = ensureOptionPath(optionsElem, path);
  leaf.put("<xmlattr>.type", "float");
  leaf.put("<xmlattr>.value", formatFloat(value, "%.6f"));
}

void setOptionString(ptree& optionsElem, std::initializer_list<const char*> path, const std::string& value)
{
  ptree& leaf = ensureOptionPath(optionsElem, path);
  leaf.put("<xmlattr>.type", "string");
  leaf.put("<xmlattr>.value", value);
}

void setOptionColor(ptree& optionsElem,
                    std::initializer_list<const char*> path,
                    unsigned char r, unsigned char g,
                    unsigned char b, unsigned char a)
{
  ptree& leaf = ensureOptionPath(optionsElem, path);
  leaf.put("<xmlattr>.type", "color");
  leaf.put("<xmlattr>.r", static_cast<int>(r));
  leaf.put("<xmlattr>.g", static_cast<int>(g));
  leaf.put("<xmlattr>.b", static_cast<int>(b));
  leaf.put("<xmlattr>.a", static_cast<int>(a));
}

bool parseXmlString(const std::string& xmlStr, ptree& outTree)
{
  try {
    std::istringstream iss(xmlStr);
    boost::property_tree::read_xml(
      iss, outTree,
      boost::property_tree::xml_parser::no_comments |
      boost::property_tree::xml_parser::trim_whitespace);
    return true;
  } catch (...) {
    return false;
  }
}

std::string serializePtreeSubtree(const std::string& rootName, const ptree& node)
{
  ptree wrapper;
  wrapper.add_child(rootName, node);
  std::ostringstream oss;
  try {
    boost::property_tree::write_xml(oss, wrapper);
  } catch (...) {
    return {};
  }
  return oss.str();
}

} // namespace

std::string wg_Prefs::defaultPrefPath()
{
  const char* home = std::getenv("HOME");
  if (home && *home) {
    return std::string(home) + "/.wgpref";
  }
  return ".wgpref";
}

bool wg_Prefs::load(const std::string& customPath, PrefState& outState)
{
  outState = PrefState{};
  outState.configFilePath = customPath.empty() ? defaultPrefPath() : customPath;

  std::string content;
  {
    std::ifstream ifs(outState.configFilePath);
    if (ifs.good()) {
      std::ostringstream ss;
      ss << ifs.rdbuf();
      content = ss.str();
    } else if (customPath.empty()) {
      rapio::URL fallback = rapio::Config::getConfigFile("misc/wgpref");
      const std::string fpath = fallback.getPath();
      if (!fpath.empty()) {
        std::ifstream ffs(fpath);
        if (ffs.good()) {
          std::ostringstream ss;
          ss << ffs.rdbuf();
          content = ss.str();
        }
      }
    }
  }

  bool loadedXml = false;
  ptree docTree;
  if (!content.empty() && parseXmlString(content, docTree)) {
    if (auto rootOpt = docTree.get_child_optional("w2pref")) {
      const ptree& root = *rootOpt;
      loadedXml = true;

      // Sources
      for (const auto& snKv : root) {
        if (snKv.first != "sources") continue;
        for (const auto& sKv : snKv.second) {
          if (sKv.first != "source") continue;
          PrefSource ps;
          ps.historyMinutes = 30;
          readAttrString(sKv.second, "name", ps.name);
          readAttrString(sKv.second, "url", ps.url);
          readAttrInt(sKv.second, "history", ps.historyMinutes);
          if (!ps.name.empty() && !ps.url.empty()) {
            outState.sources.push_back(std::move(ps));
          }
        }
      }

      // Options -> Preserve full <options> XML & extract all sections
      bool hasOptionsLayout = false;
      bool hasOptionsLoop = false;
      bool hasRemoteUrl = false;
      bool savedOptionsOnce = false;

      for (const auto& optKv : root) {
        if (optKv.first != "options") continue;
        const ptree& optNode = optKv.second;
        if (!savedOptionsOnce) {
          outState.preservedOptionsXml = serializePtreeSubtree("options", optNode);
          savedOptionsOnce = true;
        }

        // <cache>
        for (const auto& cnKv : optNode) {
          if (cnKv.first != "cache") continue;
          int v = 0;
          if (readIntValueChild(cnKv.second, "size", v)) {
            outState.cache.productCacheSize = std::clamp(v, 0, 1000);
          }
          if (readIntValueChild(cnKv.second, "vslice-size", v)) {
            outState.cache.vsliceCacheSize = std::clamp(v, 0, 1000);
          }
          if (readIntValueChild(cnKv.second, "max-disk-megs", v)) {
            outState.cache.maxDiskMegs = std::clamp(v, 1, 10000);
          }
        }

        // <data>
        for (const auto& dnKv : optNode) {
          if (dnKv.first != "data") continue;
          const ptree& dn = dnKv.second;
          for (const auto& subKv : dn) {
            if (subKv.first == "radialset") {
              int v = 10;
              if (readIntValueChild(subKv.second, "radials-per-degree", v)) {
                outState.dataRes.radialSetRadialsPerDeg = std::clamp(v, 1, 15);
              }
            } else if (subKv.first == "slice") {
              int v = 40;
              if (readIntValueChild(subKv.second, "min-resolution", v)) {
                outState.dataRes.sliceMinResolution = std::clamp(v, 1, 200);
              }
              for (const auto& sSub : subKv.second) {
                if (sSub.first == "cappi") {
                  float fv = 2.0f;
                  if (readFloatValueChild(sSub.second, "last-set-height-km", fv)) {
                    outState.dataRes.cappiLastHeightKm = std::clamp(fv, 0.1f, 30.0f);
                  }
                } else if (sSub.first == "vertical") {
                  float fv = 20.0f;
                  if (readFloatValueChild(sSub.second, "last-set-height-km", fv)) {
                    outState.dataRes.vsliceLastHeightKm = std::clamp(fv, 0.5f, 30.0f);
                  }
                } else if (sSub.first == "probe") {
                  readBoolValueChild(sSub.second, "has-line", outState.sliceProbe.hasLine);
                  readDoubleValueChild(sSub.second, "start-lat", outState.sliceProbe.startLat);
                  readDoubleValueChild(sSub.second, "start-lon", outState.sliceProbe.startLon);
                  readDoubleValueChild(sSub.second, "end-lat", outState.sliceProbe.endLat);
                  readDoubleValueChild(sSub.second, "end-lon", outState.sliceProbe.endLon);
                  readBoolValueChild(sSub.second, "interpolate", outState.sliceProbe.interpolate);
                  readBoolValueChild(sSub.second, "transparent", outState.sliceProbe.transparent);
                  readBoolValueChild(sSub.second, "use-virtual-volume", outState.sliceProbe.useVirtualVolume);
                  readBoolValueChild(sSub.second, "apply-srm", outState.sliceProbe.applySrm);
                  readFloatValueChild(sSub.second, "srm-dir-deg", outState.sliceProbe.srmDirectionDeg);
                  readFloatValueChild(sSub.second, "srm-speed-ms", outState.sliceProbe.srmSpeedMs);
                }
              }
            } else if (subKv.first == "volume") {
              int v = 60;
              if (readIntValueChild(subKv.second, "sample-grid-resolution", v)) {
                outState.dataRes.volumeSampleGridRes = std::clamp(v, 1, 100);
              }
              if (readIntValueChild(subKv.second, "drag-resolution", v)) {
                outState.dataRes.volumeDragRes = std::clamp(v, 1, 20);
              }
            }
          }
        }

        // <debug>
        for (const auto& dbgKv : optNode) {
          if (dbgKv.first != "debug") continue;
          readBoolValueChild(dbgKv.second, "experimental-features", outState.debug.experimentalFeatures);
          for (const auto& nnKv : dbgKv.second) {
            if (nnKv.first != "notifications") continue;
            readBoolValueChild(nnKv.second, "whine-on-lag", outState.debug.whineOnLag);
            int v = 1;
            if (readIntValueChild(nnKv.second, "whine-after-seconds", v)) {
              outState.debug.whineAfterSeconds = std::clamp(v, 0, 100);
            }
          }
        }

        // <display>
        for (const auto& dispKv : optNode) {
          if (dispKv.first != "display") continue;
          const ptree& dispNode = dispKv.second;
          int iv = 0;
          if (readIntValueChild(dispNode, "font-size", iv)) {
            outState.display.fontSize = std::clamp(iv, 10, 24);
          }
          if (readIntValueChild(dispNode, "height-scale", iv)) {
            outState.display.heightScale = std::clamp(iv, 1, 20);
          }
          readBoolValueChild(dispNode, "show-title-views", outState.display.showTitleViews);
          readBoolValueChild(dispNode, "use-lod-for-icons", outState.display.useLodForIcons);

          float fv = 1.0f;
          double dv = 0.0;
          unsigned char dummyA = 255;
          if (readFloatValueChild(dispNode, "earth-brightness", fv)) {
            outState.display.earthBrightness = std::clamp(fv, 0.15f, 1.0f);
          }
          readColorChild(dispNode, "bg-color",
                         outState.display.bgColorR, outState.display.bgColorG,
                         outState.display.bgColorB, dummyA);
          readBoolValueChild(dispNode, "show-active-pane-border", outState.display.showActivePaneBorder);
          if (readFloatValueChild(dispNode, "active-pane-border-width", fv)) {
            outState.display.activePaneBorderWidth = std::clamp(fv, 1.0f, 4.0f);
          }
          readColorChild(dispNode, "active-pane-border-color",
                         outState.display.activeBorderR, outState.display.activeBorderG,
                         outState.display.activeBorderB, dummyA);
          if (readIntValueChild(dispNode, "colorkey-position", iv)) {
            outState.display.colorKeyPosition = std::clamp(iv, 0, 3);
          }
          if (readIntValueChild(dispNode, "colorkey-height", iv)) {
            outState.display.colorKeyHeight = std::clamp(iv, 18, 40);
          }
          readBoolValueChild(dispNode, "default-flat-projection", outState.display.defaultFlatProjection);
          readBoolValueChild(dispNode, "default-show-earth", outState.display.defaultShowEarth);
          readBoolValueChild(dispNode, "default-show-colorkey", outState.display.defaultShowColorKey);
          readBoolValueChild(dispNode, "default-show-readout", outState.display.defaultShowReadout);
          readBoolValueChild(dispNode, "default-auto-update", outState.display.defaultAutoUpdate);
          if (readDoubleValueChild(dispNode, "default-home-lat", dv)) {
            outState.display.defaultHomeLat = std::clamp(dv, -89.0, 89.0);
          }
          if (readDoubleValueChild(dispNode, "default-home-lon", dv)) {
            outState.display.defaultHomeLon = std::clamp(dv, -180.0, 180.0);
          }
          if (readDoubleValueChild(dispNode, "default-home-height-km", dv)) {
            outState.display.defaultHomeHeightKm = std::clamp(dv, 10.0, 25000.0);
          }
          if (readFloatValueChild(dispNode, "default-product-opacity", fv)) {
            outState.display.defaultProductOpacity = std::clamp(fv, 0.1f, 1.0f);
          }
          if (readFloatValueChild(dispNode, "zoom-wheel-speed", fv)) {
            outState.display.zoomWheelSpeed = std::clamp(fv, 0.25f, 3.0f);
          }
          readBoolValueChild(dispNode, "invert-zoom-wheel", outState.display.invertZoomWheel);
          readBoolValueChild(dispNode, "vsync", outState.display.vsync);
          readBoolValueChild(dispNode, "show-space-backdrop", outState.display.showSpaceBackdrop);
          readBoolValueChild(dispNode, "show-space-satellites", outState.display.showSpaceSatellites);
          if (readIntValueChild(dispNode, "compass-mode", iv)) {
            outState.display.compassMode = std::clamp(iv, 0, 1);
          }
          if (readFloatValueChild(dispNode, "compass-scale", fv)) {
            outState.display.compassScale = std::clamp(fv, 0.5f, 2.5f);
          }

          for (const auto& dSub : dispNode) {
            if (dSub.first == "legends") {
              if (readIntValueChild(dSub.second, "grid-gap", iv)) {
                outState.legend.gridGapKm = static_cast<float>(std::clamp(iv, 2, 1000));
              }
              if (readIntValueChild(dSub.second, "line-size", iv)) {
                outState.legend.lineSize = std::clamp(iv, 1, 5);
              }
              readColorChild(dSub.second, "line-color",
                             outState.legend.colorR, outState.legend.colorG,
                             outState.legend.colorB, outState.legend.colorA);
              readBoolValueChild(dSub.second, "show-labels", outState.legend.showLabels);
            } else if (dSub.first == "llggrid") {
              if (readIntValueChild(dSub.second, "spacing-mode", iv)) {
                outState.llgGrid.spacingMode = std::clamp(iv, 0, 1);
              }
              if (readIntValueChild(dSub.second, "divisions", iv)) {
                outState.llgGrid.divisions = std::clamp(iv, 1, 40);
              }
              if (readFloatValueChild(dSub.second, "step-deg", fv)) {
                outState.llgGrid.stepDeg = std::clamp(fv, 0.05f, 30.0f);
              }
              if (readIntValueChild(dSub.second, "line-size", iv)) {
                outState.llgGrid.lineSize = std::clamp(iv, 1, 5);
              }
              readColorChild(dSub.second, "line-color",
                             outState.llgGrid.colorR, outState.llgGrid.colorG,
                             outState.llgGrid.colorB, outState.llgGrid.colorA);
              readBoolValueChild(dSub.second, "show-labels", outState.llgGrid.showLabels);
            } else if (dSub.first == "opengl") {
              readBoolValueChild(dSub.second, "use-compression", outState.display.openglUseCompression);
              readBoolValueChild(dSub.second, "use-shaders", outState.display.openglUseShaders);
              readBoolValueChild(dSub.second, "use-triangles", outState.display.openglUseTriangles);
            } else if (dSub.first == "statustext") {
              if (readIntValueChild(dSub.second, "type", iv)) {
                outState.statusText.type = (iv == 2) ? 2 : 1;
              }
              readBoolValueChild(dSub.second, "override-snapshot", outState.statusText.overrideSnapshot);
              readStringValueChild(dSub.second, "window-pattern", outState.statusText.windowPattern);
              readStringValueChild(dSub.second, "snapshot-pattern", outState.statusText.snapshotPattern);
              readStringValueChild(dSub.second, "toolbar-pattern", outState.statusText.toolbarPattern);
            }
          }
        }

        // <layout>
        for (const auto& layKv : optNode) {
          if (layKv.first != "layout") continue;
          const ptree& layNode = layKv.second;
          hasOptionsLayout = true;
          int v = 0;
          if (readIntValueChild(layNode, "mode", v)) {
            outState.layoutMode = std::clamp(v, 0, 3);
          }
          if (readIntValueChild(layNode, "bar1", v)) {
            outState.layoutThumbWidth = std::clamp(v, 140, 600);
          }
          if (readIntValueChild(layNode, "bar2", v)) {
            outState.layoutControlHeight = std::clamp(v, 160, 700);
          }
          int wx = outState.windowX, wy = outState.windowY;
          int ww = 0, wh = 0;
          readIntValueChild(layNode, "x", wx);
          readIntValueChild(layNode, "y", wy);
          if (readIntValueChild(layNode, "width", ww) &&
              readIntValueChild(layNode, "height", wh) &&
              ww > 100 && wh > 100) {
            outState.hasWindowGeom = true;
            outState.windowX = wx;
            outState.windowY = wy;
            outState.windowWidth = ww;
            outState.windowHeight = wh;
          }
          readBoolValueChild(layNode, "fullscreen", outState.fullscreen);
          readBoolValueChild(layNode, "toolbar", outState.showToolbar);
          if (readIntValueChild(layNode, "control_tab", v)) {
            outState.controlTab = std::clamp(v, 0, 3);
          }
          if (readIntValueChild(layNode, "selected_view", v)) {
            outState.selectedViewIdx = std::clamp(v, 0, 4);
          }
        }

        // <loop>
        for (const auto& lpKv : optNode) {
          if (lpKv.first != "loop") continue;
          const ptree& lpNode = lpKv.second;
          int iv = 0;
          if (readIntValueChild(lpNode, "millisec-per-frame", iv)) {
            hasOptionsLoop = true;
            outState.loop.millisecPerFrame = std::clamp(iv, 50, 3000);
          }
          if (readIntValueChild(lpNode, "min-per-frame", iv)) {
            outState.loop.minPerFrame = std::clamp(iv, 1, 100);
          }
          if (readIntValueChild(lpNode, "number-of-frames", iv)) {
            outState.loop.numberOfFrames = std::clamp(iv, 2, 100);
          }
          if (readIntValueChild(lpNode, "number-of-first-dwell", iv)) {
            outState.loop.firstDwellSec = std::clamp(iv, 0, 25);
          }
          if (readIntValueChild(lpNode, "number-of-end-dwell", iv)) {
            outState.loop.endDwellSec = std::clamp(iv, 0, 25);
          }
          if (readIntValueChild(lpNode, "time-minutes", iv)) {
            outState.loop.timeMinutes = std::max(1, iv);
          }
          if (readIntValueChild(lpNode, "type", iv)) {
            outState.loop.type = (iv != 0) ? 1 : 0;
          }
        }

        // <path>
        for (const auto& pnKv : optNode) {
          if (pnKv.first != "path") continue;
          readStringValueChild(pnKv.second, "cache-directory", outState.cache.cacheDirectory);
          readStringValueChild(pnKv.second, "snapshot-directory", outState.snapshot.directory);
          if (readStringValueChild(pnKv.second, "remote-sourcelist-url", outState.paths.remoteSourceListUrl)) {
            hasRemoteUrl = true;
          }
        }

        // <readout>
        for (const auto& roKv : optNode) {
          if (roKv.first != "readout") continue;
          readBoolValueChild(roKv.second, "az_ran", outState.readout.showAzRan);
          readBoolValueChild(roKv.second, "ht_radar", outState.readout.showHtRadar);
          readBoolValueChild(roKv.second, "ht_surf", outState.readout.showHtSurface);
          readBoolValueChild(roKv.second, "is_english_units", outState.readout.englishUnits);
          readBoolValueChild(roKv.second, "lat_lon", outState.readout.showLatLon);
          readBoolValueChild(roKv.second, "rawData", outState.readout.showRaw);
          int dm = outState.readout.displayMode;
          if (readIntValueChild(roKv.second, "mode", dm)) {
            outState.readout.displayMode = std::clamp(dm, 0, 2);
          }
          readBoolValueChild(roKv.second, "show-crosshair", outState.readout.showCrosshair);
          int cs = outState.readout.crosshairSizePx;
          if (readIntValueChild(roKv.second, "crosshair-size", cs)) {
            outState.readout.crosshairSizePx = std::clamp(cs, 3, 16);
          }
          unsigned char dummyA = 255;
          readColorChild(roKv.second, "crosshair-color",
                         outState.readout.crosshairR, outState.readout.crosshairG,
                         outState.readout.crosshairB, dummyA);
          float bo = outState.readout.boxBgOpacity;
          if (readFloatValueChild(roKv.second, "box-bg-opacity", bo)) {
            outState.readout.boxBgOpacity = std::clamp(bo, 0.20f, 1.0f);
          }
          int rp = outState.readout.placement;
          if (readIntValueChild(roKv.second, "placement", rp)) {
            outState.readout.placement = std::clamp(rp, 0, 4);
          }
        }

        // <snapshot>
        for (const auto& snKv : optNode) {
          if (snKv.first != "snapshot") continue;
          readBoolValueChild(snKv.second, "autoopen", outState.snapshot.autoOpen);
          readBoolValueChild(snKv.second, "customsize", outState.snapshot.customSize);
          readBoolValueChild(snKv.second, "offscreen", outState.snapshot.offscreen);
          readStringValueChild(snKv.second, "filename", outState.snapshot.filenamePattern);
          readStringValueChild(snKv.second, "program", outState.snapshot.viewerProgram);
          int iv = 500;
          if (readIntValueChild(snKv.second, "width", iv)) {
            outState.snapshot.width = std::clamp(iv, 100, 8192);
          }
          if (readIntValueChild(snKv.second, "height", iv)) {
            outState.snapshot.height = std::clamp(iv, 100, 8192);
          }
        }

        // <syncgroup>
        for (const auto& sgnKv : optNode) {
          if (sgnKv.first != "syncgroup") continue;
          for (int g = 0; g < 10; ++g) {
            char grpTag[16];
            std::snprintf(grpTag, sizeof(grpTag), "group%02d", g);
            for (const auto& gnKv : sgnKv.second) {
              if (gnKv.first != grpTag) continue;
              int cam = 0;
              if (readIntValueChild(gnKv.second, "howToSyncCamera", cam)) {
                outState.syncGroups[g].howToSyncCamera = std::clamp(cam, 0, 4);
              }
              readBoolValueChild(gnKv.second, "sources", outState.syncGroups[g].syncSources);
              readBoolValueChild(gnKv.second, "subtype", outState.syncGroups[g].syncSubtype);
              readBoolValueChild(gnKv.second, "time", outState.syncGroups[g].syncTime);
              readBoolValueChild(gnKv.second, "cursor", outState.syncGroups[g].syncCursor);
            }
          }
        }

        // <ui> (Dear ImGui preferences)
        for (const auto& uinKv : optNode) {
          if (uinKv.first != "ui") continue;
          int iv = 0;
          float fv = 1.0f;
          if (readIntValueChild(uinKv.second, "font-size", iv)) {
            outState.gui.fontSize = std::clamp(iv, 10, 24);
          }
          if (readFloatValueChild(uinKv.second, "scale", fv)) {
            outState.gui.displayScale = std::clamp(fv, 0.75f, 2.0f);
          }
          if (readIntValueChild(uinKv.second, "font-family", iv)) {
            outState.gui.fontFamily = std::max(0, iv);
          }
          if (readIntValueChild(uinKv.second, "theme", iv)) {
            outState.gui.theme = clampGuiThemeIndex(iv);
          }
          if (readFloatValueChild(uinKv.second, "frame-rounding", fv)) {
            outState.gui.frameRounding = std::clamp(fv, 0.0f, 8.0f);
          }
          readBoolValueChild(uinKv.second, "compact", outState.gui.compactLayout);
          readBoolValueChild(uinKv.second, "confirm-on-exit", outState.gui.confirmOnExit);
          readBoolValueChild(uinKv.second, "show-fps-overlay", outState.gui.showFpsOverlay);
          if (readFloatValueChild(uinKv.second, "source-poll-interval-sec", fv)) {
            outState.gui.sourcePollIntervalSec = std::clamp(fv, 0.5f, 300.0f);
          }
        }
      }

      // Fallback for older legacy misc/wgpref root-level <layout> / <loop> / <remoteSourceList>
      if (!hasOptionsLayout) {
        for (const auto& lKv : root) {
          if (lKv.first != "layout") continue;
          int v = 0;
          if (readAttrInt(lKv.second, "mode", v)) outState.layoutMode = std::clamp(v, 0, 3);
          if (readAttrInt(lKv.second, "bar1", v)) outState.layoutThumbWidth = std::clamp(v, 140, 600);
          if (readAttrInt(lKv.second, "bar2", v)) outState.layoutControlHeight = std::clamp(v, 160, 700);
          int wx = 0, wy = 0, ww = 0, wh = 0;
          readAttrInt(lKv.second, "x", wx);
          readAttrInt(lKv.second, "y", wy);
          if (readAttrInt(lKv.second, "width", ww) && readAttrInt(lKv.second, "height", wh) &&
              ww > 100 && wh > 100) {
            outState.hasWindowGeom = true;
            outState.windowX = wx;
            outState.windowY = wy;
            outState.windowWidth = ww;
            outState.windowHeight = wh;
          }
        }
      }
      if (!hasOptionsLoop) {
        for (const auto& lpKv : root) {
          if (lpKv.first != "loop") continue;
          int v = 0;
          if (readAttrInt(lpKv.second, "speed", v) && v > 0) {
            outState.loop.millisecPerFrame = std::clamp(v, 50, 3000);
          }
          if (readAttrInt(lpKv.second, "finterval", v)) {
            outState.loop.minPerFrame = std::clamp(v, 1, 100);
          }
          if (readAttrInt(lpKv.second, "frames", v)) {
            outState.loop.numberOfFrames = std::clamp(v, 2, 100);
          }
          if (readAttrInt(lpKv.second, "fdwell", v)) {
            outState.loop.firstDwellSec = std::clamp(v, 0, 25);
          }
          if (readAttrInt(lpKv.second, "dwell", v)) {
            outState.loop.endDwellSec = std::clamp(v, 0, 25);
          }
          if (readAttrInt(lpKv.second, "time", v)) {
            outState.loop.timeMinutes = std::max(1, v);
          }
          if (readAttrInt(lpKv.second, "type", v)) {
            outState.loop.type = (v != 0) ? 1 : 0;
          }
        }
      }
      if (!hasRemoteUrl) {
        for (const auto& rnKv : root) {
          if (rnKv.first != "remoteSourceList") continue;
          std::string u;
          if (readAttrString(rnKv.second, "url", u) && !u.empty()) {
            outState.paths.remoteSourceListUrl = u;
          }
        }
      }

      // Windows & Bookmarks
      for (const auto& wnKv : root) {
        if (wnKv.first != "windows") continue;
        for (const auto& childKv : wnKv.second) {
          if (childKv.first == "bookmark") {
            const ptree& b = childKv.second;
            PrefCameraBookmark pb;
            readAttrString(b, "name", pb.name);
            if (pb.name.empty()) continue;
            readAttrDouble(b, "latitude", pb.latitude);
            readAttrDouble(b, "longitude", pb.longitude);
            readAttrDouble(b, "viewheight", pb.viewHeightKm);
            readAttrDouble(b, "rotate", pb.rotateRad);
            readAttrDouble(b, "tilt", pb.tiltRad);
            const bool hasFlatAttr = readAttrBool(b, "flat", pb.flatProjection);
            if (!hasFlatAttr) {
              pb.flatProjection = (pb.tiltRad < 0.02);
            }
            normalizeCameraBookmark(pb);
            outState.cameraBookmarks.push_back(std::move(pb));
          } else if (childKv.first == "window") {
            const ptree& w = childKv.second;
            PrefWindow pw;
            pw.showTitleBar = outState.display.showTitleViews;
            readAttrString(w, "name", pw.name);
            readAttrDouble(w, "latitude", pw.latitude);
            readAttrDouble(w, "longitude", pw.longitude);
            readAttrDouble(w, "viewheight", pw.viewHeightKm);
            readAttrDouble(w, "rotate", pw.rotateRad);
            readAttrDouble(w, "tilt", pw.tiltRad);
            readAttrBool(w, "colorkey", pw.colorKey);
            readAttrBool(w, "autoupdate", pw.autoUpdate);
            int grp = -1;
            if (readAttrInt(w, "group", grp)) pw.syncGroup = (grp >= 0 && grp < 10) ? grp : -1;
            readAttrBool(w, "earth", pw.showEarth);
            const bool hasFlatAttr = readAttrBool(w, "flat", pw.flatProjection);
            if (!hasFlatAttr) {
              pw.flatProjection = (pw.tiltRad < 0.02);
            } else if (pw.flatProjection && pw.tiltRad >= 0.02) {
              pw.tiltRad = 0.0;
              pw.rotateRad = 0.0;
            }
            readAttrBool(w, "table2d", pw.show2DTable);
            float splitF = pw.tableSplitFrac;
            if (readAttrFloat(w, "tablesplit", splitF)) {
              pw.tableSplitFrac = std::clamp(splitF, 0.15f, 0.85f);
            }
            readAttrBool(w, "table_tracker", pw.showTableTracker);
            float ttOp = pw.tableTrackerOpacity;
            if (readAttrFloat(w, "table_tracker_opacity", ttOp)) {
              pw.tableTrackerOpacity = std::clamp(ttOp, 0.1f, 1.0f);
            }
            int tMode = 0;
            if (readAttrInt(w, "table_track_mode", tMode)) {
              pw.tableTrackMode = std::clamp(tMode, 0, 2);
            } else {
              bool legacyPin = false;
              if (readAttrBool(w, "table_pin", legacyPin)) {
                pw.tableTrackMode = legacyPin ? 1 : 0;
              }
            }
            readAttrDouble(w, "table_pin_lat", pw.tablePinLat);
            readAttrDouble(w, "table_pin_lon", pw.tablePinLon);
            readAttrBool(w, "titlebar", pw.showTitleBar);
            readAttrBool(w, "loopbar", pw.showLoopBar);
            readAttrBool(w, "readout", pw.showReadout);
            readAttrBool(w, "statustext", pw.showStatusText);
            readAttrBool(w, "compass", pw.showCompass);
            readAttrBool(w, "legend", pw.showLegend);
            readAttrBool(w, "llggrid", pw.showLatLonGrid);
            int ovIdx = pw.selectedOverlayIdx;
            if (readAttrInt(w, "selected_overlay", ovIdx)) {
              pw.selectedOverlayIdx = std::max(0, ovIdx);
            }
            std::string ovOrderStr;
            if (readAttrString(w, "overlay_order", ovOrderStr) && !ovOrderStr.empty()) {
              size_t start = 0;
              while (start <= ovOrderStr.size()) {
                const size_t comma = ovOrderStr.find(',', start);
                std::string tok = (comma == std::string::npos)
                  ? ovOrderStr.substr(start)
                  : ovOrderStr.substr(start, comma - start);
                const size_t first = tok.find_first_not_of(" \t\r\n");
                const size_t last = tok.find_last_not_of(" \t\r\n");
                if (first != std::string::npos && last != std::string::npos) {
                  pw.overlayOrder.push_back(tok.substr(first, last - first + 1));
                }
                if (comma == std::string::npos) break;
                start = comma + 1;
              }
            }
            readAttrBool(w, "vslice_view", pw.showVerticalSlice);
            readAttrBool(w, "cappi_view", pw.showCappiView);
            readAttrBool(w, "ppi_view", pw.showPpiView);
            readAttrBool(w, "vdebug_view", pw.showVolumeDebug);
            readAttrBool(w, "vslice_line", pw.showSliceLine);
            readAttrBool(w, "vslice_world", pw.showWorldVSlice);
            readAttrBool(w, "cappi_world", pw.showWorldCappi);
            readAttrBool(w, "vslice_depth_intersect", pw.vsliceDepthIntersect);
            readAttrBool(w, "vslice_layer_overlay", pw.showVSliceLayerOverlay);
            float vsOp = pw.worldVSliceOpacity;
            if (readAttrFloat(w, "vslice_opacity", vsOp)) {
              pw.worldVSliceOpacity = std::clamp(vsOp, 0.1f, 1.0f);
            }
            float capOp = pw.worldCappiOpacity;
            if (readAttrFloat(w, "cappi_opacity", capOp)) {
              pw.worldCappiOpacity = std::clamp(capOp, 0.1f, 1.0f);
            }
            readAttrBool(w, "slice_pin", pw.slicePinProduct);
            readAttrString(w, "slice_pin_source", pw.slicePinnedSource);
            readAttrString(w, "slice_pin_product", pw.slicePinnedProduct);
            readAttrInt(w, "selected_product", pw.selectedProductIdx);

            for (const auto& objKv : w) {
              if (objKv.first != "object") continue;
              const ptree& obj = objKv.second;
              std::string objGrp;
              readAttrString(obj, "group", objGrp);
              if (objGrp == "maps") {
                PrefMapObject pm;
                readAttrString(obj, "name", pm.name);
                readAttrString(obj, "url", pm.url);
                readAttrBool(obj, "visible", pm.visible);
                readAttrBool(obj, "only", pm.only);
                readAttrInt(obj, "line", pm.lineWidth);
                pm.lineWidth = std::clamp(pm.lineWidth, 1, 5);
                readAttrString(obj, "label_field", pm.labelField);
                if (!readAttrBool(obj, "show_labels", pm.showLabels)) {
                  pm.showLabels = !pm.labelField.empty();
                }
                int ir = 255, ig = 255, ib = 255;
                if (readAttrInt(obj, "red", ir)) pm.r = static_cast<unsigned char>(ir);
                if (readAttrInt(obj, "green", ig)) pm.g = static_cast<unsigned char>(ig);
                if (readAttrInt(obj, "blue", ib)) pm.b = static_cast<unsigned char>(ib);
                float op = 1.0f;
                if (readAttrFloat(obj, "opacity", op)) {
                  pm.opacity = std::clamp(op, 0.1f, 1.0f);
                }
                pw.maps.push_back(std::move(pm));
              } else if (objGrp == "product") {
                PrefProductObject pp;
                std::string fullName;
                readAttrString(obj, "name", fullName);
                readAttrString(obj, "subtype", pp.subtype);
                readAttrBool(obj, "visible", pp.visible);
                readAttrBool(obj, "only", pp.only);
                readAttrBool(obj, "legend", pp.legend);
                float op = 1.0f;
                if (readAttrFloat(obj, "opacity", op)) {
                  pp.opacity = std::clamp(op, 0.1f, 1.0f);
                }
                int hl = 0;
                if (readAttrInt(obj, "height_layer", hl)) {
                  pp.heightLayerIdx = std::max(0, hl);
                }
                int hs = 1;
                if (readAttrInt(obj, "height_stride", hs)) {
                  pp.heightLayerStride = std::clamp(hs, 1, 20);
                }
                const auto sp = fullName.find(' ');
                if (sp != std::string::npos) {
                  pp.sourceName = fullName.substr(0, sp);
                  pp.productName = fullName.substr(sp + 1);
                  pw.products.push_back(std::move(pp));
                }
              }
            }
            outState.windows.push_back(std::move(pw));
          }
        }
      }
    }
  }

  if (outState.windows.empty()) {
    PrefWindow defWin;
    defWin.name = "#1";
    defWin.latitude = 38.0;
    defWin.longitude = -97.0;
    defWin.viewHeightKm = 2500.0;
    defWin.flatProjection = true;
    defWin.showTitleBar = outState.display.showTitleViews;
    rapio::URL earthUrl = rapio::Config::getConfigFile("maps/earth_1024.ppm");
    if (!earthUrl.getPath().empty()) {
      PrefMapObject earthMap;
      earthMap.name = "Earth";
      earthMap.url = earthUrl.getPath();
      earthMap.visible = true;
      defWin.maps.push_back(earthMap);
    }
    outState.windows.push_back(std::move(defWin));
  }

  return loadedXml;
}

bool wg_Prefs::save(const PrefState& state)
{
  const std::string path = state.configFilePath.empty() ? defaultPrefPath() : state.configFilePath;

  ptree top;

  // <sources>
  ptree sourcesElem;
  for (const auto& s : state.sources) {
    ptree se;
    se.put("<xmlattr>.history", s.historyMinutes);
    se.put("<xmlattr>.name", s.name);
    se.put("<xmlattr>.url", s.url);
    sourcesElem.add_child("source", se);
  }
  top.add_child("sources", sourcesElem);

  // <windows>
  ptree windowsElem;
  for (const auto& w : state.windows) {
    ptree we;
    we.put("<xmlattr>.autosnapshot", 0);
    we.put("<xmlattr>.autoupdate", w.autoUpdate ? 1 : 0);
    we.put("<xmlattr>.colorkey", w.colorKey ? 1 : 0);
    we.put("<xmlattr>.earth", w.showEarth ? 1 : 0);
    we.put("<xmlattr>.flat", w.flatProjection ? 1 : 0);
    we.put("<xmlattr>.group", w.syncGroup);
    we.put("<xmlattr>.latitude", formatFloat(w.latitude, "%.6f"));
    we.put("<xmlattr>.longitude", formatFloat(w.longitude, "%.6f"));
    we.put("<xmlattr>.loopbar", w.showLoopBar ? 1 : 0);
    we.put("<xmlattr>.name", w.name);
    we.put("<xmlattr>.readout", w.showReadout ? 1 : 0);
    we.put("<xmlattr>.statustext", w.showStatusText ? 1 : 0);
    we.put("<xmlattr>.compass", w.showCompass ? 1 : 0);
    we.put("<xmlattr>.legend", w.showLegend ? 1 : 0);
    we.put("<xmlattr>.llggrid", w.showLatLonGrid ? 1 : 0);
    we.put("<xmlattr>.selected_overlay", std::max(0, w.selectedOverlayIdx));
    if (!w.overlayOrder.empty()) {
      std::string joined;
      for (size_t i = 0; i < w.overlayOrder.size(); ++i) {
        if (i > 0) joined += ',';
        joined += w.overlayOrder[i];
      }
      we.put("<xmlattr>.overlay_order", joined);
    }
    we.put("<xmlattr>.vslice_view", w.showVerticalSlice ? 1 : 0);
    we.put("<xmlattr>.cappi_view", w.showCappiView ? 1 : 0);
    we.put("<xmlattr>.ppi_view", w.showPpiView ? 1 : 0);
    we.put("<xmlattr>.vdebug_view", w.showVolumeDebug ? 1 : 0);
    we.put("<xmlattr>.vslice_line", w.showSliceLine ? 1 : 0);
    we.put("<xmlattr>.vslice_world", w.showWorldVSlice ? 1 : 0);
    we.put("<xmlattr>.cappi_world", w.showWorldCappi ? 1 : 0);
    we.put("<xmlattr>.vslice_depth_intersect", w.vsliceDepthIntersect ? 1 : 0);
    we.put("<xmlattr>.vslice_layer_overlay", w.showVSliceLayerOverlay ? 1 : 0);
    we.put("<xmlattr>.vslice_opacity", formatFloat(std::clamp(w.worldVSliceOpacity, 0.1f, 1.0f), "%.3f"));
    we.put("<xmlattr>.cappi_opacity", formatFloat(std::clamp(w.worldCappiOpacity, 0.1f, 1.0f), "%.3f"));
    we.put("<xmlattr>.slice_pin", w.slicePinProduct ? 1 : 0);
    if (w.slicePinProduct && !w.slicePinnedSource.empty() && !w.slicePinnedProduct.empty()) {
      we.put("<xmlattr>.slice_pin_source", w.slicePinnedSource);
      we.put("<xmlattr>.slice_pin_product", w.slicePinnedProduct);
    }
    we.put("<xmlattr>.rotate", formatFloat(w.rotateRad, "%.6f"));
    we.put("<xmlattr>.selected_product", w.selectedProductIdx);
    we.put("<xmlattr>.table2d", w.show2DTable ? 1 : 0);
    we.put("<xmlattr>.tablesplit", formatFloat(w.tableSplitFrac, "%.3f"));
    we.put("<xmlattr>.table_tracker", w.showTableTracker ? 1 : 0);
    we.put("<xmlattr>.table_tracker_opacity", formatFloat(std::clamp(w.tableTrackerOpacity, 0.1f, 1.0f), "%.3f"));
    const int clampedTrackMode = std::clamp(w.tableTrackMode, 0, 2);
    we.put("<xmlattr>.table_track_mode", clampedTrackMode);
    if (clampedTrackMode == 1 || std::abs(w.tablePinLat) > 1e-9 || std::abs(w.tablePinLon) > 1e-9) {
      we.put("<xmlattr>.table_pin_lat", formatFloat(w.tablePinLat, "%.6f"));
      we.put("<xmlattr>.table_pin_lon", formatFloat(w.tablePinLon, "%.6f"));
    }
    we.put("<xmlattr>.tilt", formatFloat(w.tiltRad, "%.6f"));
    we.put("<xmlattr>.titlebar", w.showTitleBar ? 1 : 0);
    we.put("<xmlattr>.viewheight", formatFloat(w.viewHeightKm, "%.6f"));

    for (const auto& m : w.maps) {
      ptree mo;
      mo.put("<xmlattr>.blue", int(m.b));
      mo.put("<xmlattr>.green", int(m.g));
      mo.put("<xmlattr>.group", "maps");
      if (!m.labelField.empty()) {
        mo.put("<xmlattr>.label_field", m.labelField);
      }
      if (!m.labelField.empty() || m.showLabels) {
        mo.put("<xmlattr>.show_labels", m.showLabels ? "true" : "false");
      }
      mo.put("<xmlattr>.line", std::clamp(m.lineWidth, 1, 5));
      mo.put("<xmlattr>.name", m.name);
      mo.put("<xmlattr>.only", m.only ? "true" : "false");
      mo.put("<xmlattr>.opacity", formatFloat(std::clamp(m.opacity, 0.1f, 1.0f), "%.3f"));
      mo.put("<xmlattr>.red", int(m.r));
      mo.put("<xmlattr>.url", m.url);
      mo.put("<xmlattr>.visible", m.visible ? "true" : "false");
      we.add_child("object", mo);
    }
    for (const auto& p : w.products) {
      ptree po;
      po.put("<xmlattr>.group", "product");
      po.put("<xmlattr>.legend", p.legend ? "true" : "false");
      po.put("<xmlattr>.name", p.sourceName + " " + p.productName);
      po.put("<xmlattr>.only", p.only ? "true" : "false");
      po.put("<xmlattr>.opacity", formatFloat(std::clamp(p.opacity, 0.1f, 1.0f), "%.3f"));
      if (p.heightLayerIdx > 0) {
        po.put("<xmlattr>.height_layer", p.heightLayerIdx);
      }
      if (p.heightLayerStride > 1) {
        po.put("<xmlattr>.height_stride", std::clamp(p.heightLayerStride, 1, 20));
      }
      po.put("<xmlattr>.subtype", p.subtype);
      po.put("<xmlattr>.visible", p.visible ? "true" : "false");
      we.add_child("object", po);
    }
    windowsElem.add_child("window", we);
  }
  for (const auto& rawBm : state.cameraBookmarks) {
    if (rawBm.name.empty()) continue;
    PrefCameraBookmark bm = rawBm;
    normalizeCameraBookmark(bm);
    ptree be;
    be.put("<xmlattr>.flat", bm.flatProjection ? 1 : 0);
    be.put("<xmlattr>.latitude", formatFloat(bm.latitude, "%.6f"));
    be.put("<xmlattr>.longitude", formatFloat(bm.longitude, "%.6f"));
    be.put("<xmlattr>.name", bm.name);
    be.put("<xmlattr>.rotate", formatFloat(bm.rotateRad, "%.6f"));
    be.put("<xmlattr>.tilt", formatFloat(bm.tiltRad, "%.6f"));
    be.put("<xmlattr>.viewheight", formatFloat(bm.viewHeightKm, "%.6f"));
    windowsElem.add_child("bookmark", be);
  }
  top.add_child("windows", windowsElem);

  // <options> — preserve any unknown legacy sections and write all managed sections
  ptree optionsElem;
  if (!state.preservedOptionsXml.empty()) {
    ptree optDoc;
    if (parseXmlString(state.preservedOptionsXml, optDoc)) {
      if (auto optRoot = optDoc.get_child_optional("options")) {
        optionsElem = *optRoot;
      }
    }
  }

  // <cache>
  setOptionInt(optionsElem, {"cache", "max-disk-megs"}, std::clamp(state.cache.maxDiskMegs, 1, 10000));
  setOptionInt(optionsElem, {"cache", "size"}, std::clamp(state.cache.productCacheSize, 0, 1000));
  setOptionInt(optionsElem, {"cache", "vslice-size"}, std::clamp(state.cache.vsliceCacheSize, 0, 1000));

  // <data>
  setOptionInt(optionsElem, {"data", "radialset", "radials-per-degree"}, std::clamp(state.dataRes.radialSetRadialsPerDeg, 1, 15));
  setOptionFloat(optionsElem, {"data", "slice", "cappi", "last-set-height-km"}, state.dataRes.cappiLastHeightKm);
  setOptionInt(optionsElem, {"data", "slice", "min-resolution"}, std::clamp(state.dataRes.sliceMinResolution, 1, 200));
  setOptionFloat(optionsElem, {"data", "slice", "vertical", "last-set-height-km"}, state.dataRes.vsliceLastHeightKm);
  setOptionBool(optionsElem, {"data", "slice", "probe", "has-line"}, state.sliceProbe.hasLine);
  setOptionDouble(optionsElem, {"data", "slice", "probe", "start-lat"}, state.sliceProbe.startLat);
  setOptionDouble(optionsElem, {"data", "slice", "probe", "start-lon"}, state.sliceProbe.startLon);
  setOptionDouble(optionsElem, {"data", "slice", "probe", "end-lat"}, state.sliceProbe.endLat);
  setOptionDouble(optionsElem, {"data", "slice", "probe", "end-lon"}, state.sliceProbe.endLon);
  setOptionBool(optionsElem, {"data", "slice", "probe", "interpolate"}, state.sliceProbe.interpolate);
  setOptionBool(optionsElem, {"data", "slice", "probe", "transparent"}, state.sliceProbe.transparent);
  setOptionBool(optionsElem, {"data", "slice", "probe", "use-virtual-volume"}, state.sliceProbe.useVirtualVolume);
  setOptionBool(optionsElem, {"data", "slice", "probe", "apply-srm"}, state.sliceProbe.applySrm);
  setOptionFloat(optionsElem, {"data", "slice", "probe", "srm-dir-deg"}, state.sliceProbe.srmDirectionDeg);
  setOptionFloat(optionsElem, {"data", "slice", "probe", "srm-speed-ms"}, state.sliceProbe.srmSpeedMs);
  setOptionInt(optionsElem, {"data", "volume", "drag-resolution"}, std::clamp(state.dataRes.volumeDragRes, 1, 20));
  setOptionInt(optionsElem, {"data", "volume", "sample-grid-resolution"}, std::clamp(state.dataRes.volumeSampleGridRes, 1, 100));

  // <debug>
  setOptionBool(optionsElem, {"debug", "experimental-features"}, state.debug.experimentalFeatures);
  setOptionInt(optionsElem, {"debug", "notifications", "whine-after-seconds"}, std::clamp(state.debug.whineAfterSeconds, 0, 100));
  setOptionBool(optionsElem, {"debug", "notifications", "whine-on-lag"}, state.debug.whineOnLag);

  // <display>
  setOptionInt(optionsElem, {"display", "font-size"}, std::clamp(state.display.fontSize, 10, 24));
  setOptionInt(optionsElem, {"display", "height-scale"}, std::clamp(state.display.heightScale, 1, 20));
  setOptionInt(optionsElem, {"display", "legends", "grid-gap"},
               std::clamp(static_cast<int>(std::lround(state.legend.gridGapKm)), 2, 1000));
  setOptionColor(optionsElem, {"display", "legends", "line-color"},
                 state.legend.colorR, state.legend.colorG, state.legend.colorB, state.legend.colorA);
  setOptionInt(optionsElem, {"display", "legends", "line-size"}, std::clamp(state.legend.lineSize, 1, 5));
  setOptionBool(optionsElem, {"display", "legends", "show-labels"}, state.legend.showLabels);
  setOptionInt(optionsElem, {"display", "llggrid", "spacing-mode"}, std::clamp(state.llgGrid.spacingMode, 0, 1));
  setOptionInt(optionsElem, {"display", "llggrid", "divisions"}, std::clamp(state.llgGrid.divisions, 1, 40));
  setOptionFloat(optionsElem, {"display", "llggrid", "step-deg"}, std::clamp(state.llgGrid.stepDeg, 0.05f, 30.0f));
  setOptionColor(optionsElem, {"display", "llggrid", "line-color"},
                 state.llgGrid.colorR, state.llgGrid.colorG, state.llgGrid.colorB, state.llgGrid.colorA);
  setOptionInt(optionsElem, {"display", "llggrid", "line-size"}, std::clamp(state.llgGrid.lineSize, 1, 5));
  setOptionBool(optionsElem, {"display", "llggrid", "show-labels"}, state.llgGrid.showLabels);
  setOptionBool(optionsElem, {"display", "opengl", "use-compression"}, state.display.openglUseCompression);
  setOptionBool(optionsElem, {"display", "opengl", "use-shaders"}, state.display.openglUseShaders);
  setOptionBool(optionsElem, {"display", "opengl", "use-triangles"}, state.display.openglUseTriangles);
  setOptionBool(optionsElem, {"display", "show-title-views"}, state.display.showTitleViews);
  setOptionBool(optionsElem, {"display", "statustext", "override-snapshot"}, state.statusText.overrideSnapshot);
  setOptionString(optionsElem, {"display", "statustext", "snapshot-pattern"}, state.statusText.snapshotPattern);
  setOptionString(optionsElem, {"display", "statustext", "toolbar-pattern"}, state.statusText.toolbarPattern);
  setOptionInt(optionsElem, {"display", "statustext", "type"}, (state.statusText.type == 2) ? 2 : 1);
  setOptionString(optionsElem, {"display", "statustext", "window-pattern"}, state.statusText.windowPattern);
  setOptionBool(optionsElem, {"display", "use-lod-for-icons"}, state.display.useLodForIcons);
  setOptionFloat(optionsElem, {"display", "earth-brightness"}, std::clamp(state.display.earthBrightness, 0.15f, 1.0f));
  setOptionColor(optionsElem, {"display", "bg-color"},
                 state.display.bgColorR, state.display.bgColorG, state.display.bgColorB, 255);
  setOptionBool(optionsElem, {"display", "show-space-backdrop"}, state.display.showSpaceBackdrop);
  setOptionBool(optionsElem, {"display", "show-space-satellites"}, state.display.showSpaceSatellites);
  setOptionInt(optionsElem, {"display", "compass-mode"}, std::clamp(state.display.compassMode, 0, 1));
  setOptionFloat(optionsElem, {"display", "compass-scale"}, std::clamp(state.display.compassScale, 0.5f, 2.5f));
  setOptionBool(optionsElem, {"display", "show-active-pane-border"}, state.display.showActivePaneBorder);
  setOptionFloat(optionsElem, {"display", "active-pane-border-width"}, std::clamp(state.display.activePaneBorderWidth, 1.0f, 4.0f));
  setOptionColor(optionsElem, {"display", "active-pane-border-color"},
                 state.display.activeBorderR, state.display.activeBorderG, state.display.activeBorderB, 255);
  setOptionInt(optionsElem, {"display", "colorkey-position"}, std::clamp(state.display.colorKeyPosition, 0, 3));
  setOptionInt(optionsElem, {"display", "colorkey-height"}, std::clamp(state.display.colorKeyHeight, 18, 40));
  setOptionBool(optionsElem, {"display", "default-flat-projection"}, state.display.defaultFlatProjection);
  setOptionBool(optionsElem, {"display", "default-show-earth"}, state.display.defaultShowEarth);
  setOptionBool(optionsElem, {"display", "default-show-colorkey"}, state.display.defaultShowColorKey);
  setOptionBool(optionsElem, {"display", "default-show-readout"}, state.display.defaultShowReadout);
  setOptionBool(optionsElem, {"display", "default-auto-update"}, state.display.defaultAutoUpdate);
  setOptionDouble(optionsElem, {"display", "default-home-lat"}, std::clamp(state.display.defaultHomeLat, -89.0, 89.0));
  setOptionDouble(optionsElem, {"display", "default-home-lon"}, std::clamp(state.display.defaultHomeLon, -180.0, 180.0));
  setOptionDouble(optionsElem, {"display", "default-home-height-km"}, std::clamp(state.display.defaultHomeHeightKm, 10.0, 25000.0));
  setOptionFloat(optionsElem, {"display", "default-product-opacity"}, std::clamp(state.display.defaultProductOpacity, 0.1f, 1.0f));
  setOptionFloat(optionsElem, {"display", "zoom-wheel-speed"}, std::clamp(state.display.zoomWheelSpeed, 0.25f, 3.0f));
  setOptionBool(optionsElem, {"display", "invert-zoom-wheel"}, state.display.invertZoomWheel);
  setOptionBool(optionsElem, {"display", "vsync"}, state.display.vsync);

  // <layout>
  setOptionInt(optionsElem, {"layout", "bar1"}, state.layoutThumbWidth);
  setOptionInt(optionsElem, {"layout", "bar2"}, state.layoutControlHeight);
  setOptionInt(optionsElem, {"layout", "control_tab"}, std::clamp(state.controlTab, 0, 3));
  setOptionInt(optionsElem, {"layout", "selected_view"}, std::clamp(state.selectedViewIdx, 0, 4));
  setOptionBool(optionsElem, {"layout", "fullscreen"}, state.fullscreen);
  setOptionInt(optionsElem, {"layout", "mode"}, std::clamp(state.layoutMode, 0, 3));
  setOptionBool(optionsElem, {"layout", "toolbar"}, state.showToolbar);
  if (state.hasWindowGeom && state.windowWidth > 100 && state.windowHeight > 100) {
    setOptionInt(optionsElem, {"layout", "height"}, state.windowHeight);
    setOptionInt(optionsElem, {"layout", "width"}, state.windowWidth);
    setOptionInt(optionsElem, {"layout", "x"}, state.windowX);
    setOptionInt(optionsElem, {"layout", "y"}, state.windowY);
  }

  // <loop>
  setOptionInt(optionsElem, {"loop", "millisec-per-frame"}, std::clamp(state.loop.millisecPerFrame, 50, 3000));
  setOptionInt(optionsElem, {"loop", "min-per-frame"}, std::clamp(state.loop.minPerFrame, 1, 100));
  setOptionInt(optionsElem, {"loop", "number-of-end-dwell"}, std::clamp(state.loop.endDwellSec, 0, 25));
  setOptionInt(optionsElem, {"loop", "number-of-first-dwell"}, std::clamp(state.loop.firstDwellSec, 0, 25));
  setOptionInt(optionsElem, {"loop", "number-of-frames"}, std::clamp(state.loop.numberOfFrames, 2, 100));
  setOptionInt(optionsElem, {"loop", "time-minutes"}, std::max(1, state.loop.timeMinutes));
  setOptionInt(optionsElem, {"loop", "type"}, (state.loop.type != 0) ? 1 : 0);

  // <path>
  setOptionString(optionsElem, {"path", "cache-directory"}, state.cache.cacheDirectory);
  setOptionString(optionsElem, {"path", "remote-sourcelist-url"}, state.paths.remoteSourceListUrl);
  setOptionString(optionsElem, {"path", "snapshot-directory"}, state.snapshot.directory);

  // <readout>
  setOptionBool(optionsElem, {"readout", "az_ran"}, state.readout.showAzRan);
  setOptionBool(optionsElem, {"readout", "ht_radar"}, state.readout.showHtRadar);
  setOptionBool(optionsElem, {"readout", "ht_surf"}, state.readout.showHtSurface);
  setOptionBool(optionsElem, {"readout", "is_english_units"}, state.readout.englishUnits);
  setOptionBool(optionsElem, {"readout", "lat_lon"}, state.readout.showLatLon);
  setOptionInt(optionsElem, {"readout", "mode"}, std::clamp(state.readout.displayMode, 0, 2));
  setOptionBool(optionsElem, {"readout", "rawData"}, state.readout.showRaw);
  setOptionBool(optionsElem, {"readout", "show-crosshair"}, state.readout.showCrosshair);
  setOptionInt(optionsElem, {"readout", "crosshair-size"}, std::clamp(state.readout.crosshairSizePx, 3, 16));
  setOptionColor(optionsElem, {"readout", "crosshair-color"},
                 state.readout.crosshairR, state.readout.crosshairG, state.readout.crosshairB, 255);
  setOptionFloat(optionsElem, {"readout", "box-bg-opacity"}, std::clamp(state.readout.boxBgOpacity, 0.20f, 1.0f));
  setOptionInt(optionsElem, {"readout", "placement"}, std::clamp(state.readout.placement, 0, 4));

  // <snapshot>
  setOptionBool(optionsElem, {"snapshot", "autoopen"}, state.snapshot.autoOpen);
  setOptionBool(optionsElem, {"snapshot", "customsize"}, state.snapshot.customSize);
  setOptionString(optionsElem, {"snapshot", "filename"}, state.snapshot.filenamePattern);
  setOptionInt(optionsElem, {"snapshot", "height"}, std::clamp(state.snapshot.height, 100, 8192));
  setOptionBool(optionsElem, {"snapshot", "offscreen"}, state.snapshot.offscreen);
  setOptionString(optionsElem, {"snapshot", "program"}, state.snapshot.viewerProgram);
  setOptionInt(optionsElem, {"snapshot", "width"}, std::clamp(state.snapshot.width, 100, 8192));

  // <syncgroup>
  for (int g = 0; g < 10; ++g) {
    char grpTag[16];
    std::snprintf(grpTag, sizeof(grpTag), "group%02d", g);
    const auto& sg = state.syncGroups[g];
    setOptionInt(optionsElem, {"syncgroup", grpTag, "howToSyncCamera"}, std::clamp(sg.howToSyncCamera, 0, 4));
    setOptionBool(optionsElem, {"syncgroup", grpTag, "sources"}, sg.syncSources);
    setOptionBool(optionsElem, {"syncgroup", grpTag, "subtype"}, sg.syncSubtype);
    setOptionBool(optionsElem, {"syncgroup", grpTag, "time"}, sg.syncTime);
    setOptionBool(optionsElem, {"syncgroup", grpTag, "cursor"}, sg.syncCursor);
  }

  // <ui> (Dear ImGui preferences)
  setOptionInt(optionsElem, {"ui", "font-size"}, std::clamp(state.gui.fontSize, 10, 24));
  setOptionFloat(optionsElem, {"ui", "scale"}, std::clamp(state.gui.displayScale, 0.75f, 2.0f));
  setOptionInt(optionsElem, {"ui", "font-family"}, std::max(0, state.gui.fontFamily));
  setOptionInt(optionsElem, {"ui", "theme"}, clampGuiThemeIndex(state.gui.theme));
  setOptionFloat(optionsElem, {"ui", "frame-rounding"}, std::clamp(state.gui.frameRounding, 0.0f, 8.0f));
  setOptionBool(optionsElem, {"ui", "compact"}, state.gui.compactLayout);
  setOptionBool(optionsElem, {"ui", "confirm-on-exit"}, state.gui.confirmOnExit);
  setOptionBool(optionsElem, {"ui", "show-fps-overlay"}, state.gui.showFpsOverlay);
  setOptionFloat(optionsElem, {"ui", "source-poll-interval-sec"}, std::clamp(state.gui.sourcePollIntervalSec, 0.5f, 300.0f));

  top.add_child("options", optionsElem);

  ptree rootDoc;
  rootDoc.add_child("w2pref", top);

  std::ostringstream xmlOut;
  try {
    boost::property_tree::write_xml(
      xmlOut, rootDoc,
      boost::property_tree::xml_writer_make_settings<std::string>(' ', 2));
  } catch (...) {
    return false;
  }
  const std::string xmlStr = xmlOut.str();

  // Atomic write via temp file in same directory + rename
  const std::string tmpPath = path + ".tmp." + std::to_string(static_cast<long>(::getpid()));
  {
    std::ofstream ofs(tmpPath, std::ios::out | std::ios::trunc);
    if (ofs.good()) {
      ofs << xmlStr;
      ofs.flush();
      const bool ok = ofs.good();
      ofs.close();
      if (ok && std::rename(tmpPath.c_str(), path.c_str()) == 0) {
        return true;
      }
      std::remove(tmpPath.c_str());
    }
  }

  // Fallback direct write (e.g. if rename across special FS fails)
  std::ofstream ofs(path, std::ios::out | std::ios::trunc);
  if (!ofs.good()) return false;
  ofs << xmlStr;
  ofs.flush();
  const bool ok = ofs.good();
  ofs.close();
  return ok;
}

std::vector<MapCatalogEntry> wg_Prefs::loadMapsCatalog()
{
  std::vector<MapCatalogEntry> out;
  rapio::URL mapsUrl = rapio::Config::getConfigFile("maps/maps.xml");
  const std::string mapsPath = mapsUrl.getPath();
  if (mapsPath.empty()) return out;

  std::ifstream ifs(mapsPath);
  if (!ifs.good()) return out;
  std::ostringstream ss;
  ss << ifs.rdbuf();

  ptree docTree;
  if (!parseXmlString(ss.str(), docTree)) return out;
  if (docTree.empty()) return out;

  const ptree& root = docTree.begin()->second;
  const char* tags[] = {"earth", "shp", "point", "dem"};
  for (const char* tag : tags) {
    for (const auto& kv : root) {
      if (kv.first != tag) continue;
      const ptree& el = kv.second;
      MapCatalogEntry entry;
      entry.type = tag;
      readAttrString(el, "name", entry.name);
      readAttrString(el, "location", entry.location);
      std::string colStr;
      if (readAttrString(el, "color", colStr) && !colStr.empty()) {
        rapio::Color c = rapio::Color::fromString(colStr, rapio::Color(255, 255, 255, 255));
        entry.r = c.r;
        entry.g = c.g;
        entry.b = c.b;
      }
      if (!entry.location.empty()) {
        rapio::URL resolved = rapio::Config::getConfigFile(entry.location);
        if (resolved.empty() && entry.location.find('/') == std::string::npos) {
          resolved = rapio::Config::getConfigFile("maps/" + entry.location);
        }
        entry.resolvedPath = resolved.getPath().empty() ? entry.location : resolved.getPath();
      }
      if (!entry.name.empty()) {
        out.push_back(std::move(entry));
      }
    }
  }
  return out;
}

} // namespace w2sdl
