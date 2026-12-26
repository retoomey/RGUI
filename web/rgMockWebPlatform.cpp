#include "rgMockWebPlatform.h"

#include <iostream>

namespace w2sdl
{

std::string RgMockWebPlatform::defaultPrefPath() const
{
  return "browser://localStorage/rgui";
}

bool RgMockWebPlatform::loadPrefs(const std::string& /*customPath*/, PrefState& outState)
{
  outState = PrefState{};
  outState.configFilePath = defaultPrefPath();
  outState.layoutMode = 0; // RightC (main pane + control panel)
  outState.layoutThumbWidth = 210;
  outState.layoutControlHeight = 250;
  outState.showToolbar = true;
  outState.controlTab = 0;

  PrefSource demoSrc;
  demoSrc.name = "Demo_KTLX";
  demoSrc.url = "mock://ktlx-demo";
  demoSrc.historyMinutes = 60;
  outState.sources.push_back(demoSrc);

  PrefWindow win;
  win.name = "#1";
  win.latitude = 35.3331;
  win.longitude = -97.2778;
  win.viewHeightKm = 340.0;
  win.rotateRad = 0.0;
  win.tiltRad = 0.0;
  win.colorKey = true;
  win.autoUpdate = true;
  win.showEarth = true;
  win.flatProjection = true;
  win.showTitleBar = true;
  win.showLoopBar = false;
  win.showReadout = true;
  win.selectedProductIdx = 0;

  PrefMapObject earthMap;
  earthMap.name = "Earth (Procedural)";
  earthMap.url = "mock://earth.ppm";
  earthMap.visible = true;
  win.maps.push_back(earthMap);

  PrefMapObject statesMap;
  statesMap.name = "US Plains States & Range Rings";
  statesMap.url = "mock://us_states.shp";
  statesMap.visible = true;
  statesMap.lineWidth = 1;
  statesMap.r = 230;
  statesMap.g = 230;
  statesMap.b = 180;
  win.maps.push_back(statesMap);

  PrefProductObject reflProd;
  reflProd.sourceName = "Demo_KTLX";
  reflProd.productName = "Reflectivity";
  reflProd.subtype = "00.50";
  reflProd.visible = true;
  reflProd.legend = false;
  reflProd.opacity = 1.0f;
  win.products.push_back(reflProd);

  outState.windows.push_back(std::move(win));
  return true;
}

bool RgMockWebPlatform::savePrefs(const PrefState& /*state*/)
{
  std::cout << "[rgui-web] savePrefs stub (Phase 4 adds localStorage persistence)\n";
  return true;
}

bool RgMockWebPlatform::saveSnapshotRGBA(const std::string& path, int w, int h,
                                         const std::vector<uint8_t>& /*topDownRGBA*/)
{
  std::cout << "[rgui-web] saveSnapshotRGBA stub (" << w << "x" << h
            << " -> " << path << "; Phase 4 adds PNG download)\n";
  return true;
}

bool RgMockWebPlatform::saveTextFile(const std::string& path,
                                     const std::string& content,
                                     const std::string& /*mimeType*/)
{
  std::cout << "[rgui-web] saveTextFile stub (" << content.size()
            << " bytes -> " << path << ")\n";
  return true;
}

std::string RgMockWebPlatform::resolveNextSnapshotPath(const std::string& /*directory*/,
                                                       const std::string& /*filenamePattern*/,
                                                       const std::string& /*winToken*/,
                                                       const std::string& timeToken,
                                                       const std::string& prodToken,
                                                       const std::string& subToken) const
{
  std::string name = "w2image";
  if (!prodToken.empty()) name += "-" + prodToken;
  if (!timeToken.empty()) name += "-" + timeToken;
  if (!subToken.empty()) name += "-" + subToken;
  name += ".png";
  return name;
}

std::string RgMockWebPlatform::currentWorkingDirectory() const
{
  return "/";
}

std::string RgMockWebPlatform::defaultTempDirectory() const
{
  return "/tmp";
}

std::string RgMockWebPlatform::configLocationDisplay() const
{
  return "Browser WebGL2 (Phase 3 Mock Dataset)";
}

} // namespace w2sdl
