#include "rgWebPlatform.h"
#include "rgJson.h"
#include "rgThemes.h"
#include "rgWireCodec.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace w2sdl
{

namespace
{

constexpr const char* kStorageKey = "rgui_prefs_v1";

std::string replaceAll(std::string s, const std::string& from, const std::string& to)
{
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
  return s;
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

RgJsonValue prefsToJson(const PrefState& state)
{
  RgJsonValue root = RgJsonValue::object();
  root.set("version", RgJsonValue::integer(1));
  root.set("layoutMode", RgJsonValue::integer(state.layoutMode));
  root.set("layoutThumbWidth", RgJsonValue::integer(state.layoutThumbWidth));
  root.set("layoutControlHeight", RgJsonValue::integer(state.layoutControlHeight));
  root.set("showToolbar", RgJsonValue::boolean(state.showToolbar));
  root.set("controlTab", RgJsonValue::integer(std::clamp(state.controlTab, 0, 3)));
  root.set("selectedViewIdx", RgJsonValue::integer(std::clamp(state.selectedViewIdx, 0, 4)));

  // SyncGroups
  {
    RgJsonValue arr = RgJsonValue::array();
    for (const auto& sg : state.syncGroups) {
      RgJsonValue j = RgJsonValue::object();
      j.set("howToSyncCamera", RgJsonValue::integer(sg.howToSyncCamera));
      j.set("syncTime", RgJsonValue::boolean(sg.syncTime));
      j.set("syncSubtype", RgJsonValue::boolean(sg.syncSubtype));
      j.set("syncSources", RgJsonValue::boolean(sg.syncSources));
      j.set("syncCursor", RgJsonValue::boolean(sg.syncCursor));
      arr.pushBack(std::move(j));
    }
    root.set("syncGroups", std::move(arr));
  }

  // DisplayPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("fontSize", RgJsonValue::integer(state.display.fontSize));
    j.set("heightScale", RgJsonValue::integer(state.display.heightScale));
    j.set("showTitleViews", RgJsonValue::boolean(state.display.showTitleViews));
    j.set("useLodForIcons", RgJsonValue::boolean(state.display.useLodForIcons));
    j.set("openglUseShaders", RgJsonValue::boolean(state.display.openglUseShaders));
    j.set("openglUseCompression", RgJsonValue::boolean(state.display.openglUseCompression));
    j.set("openglUseTriangles", RgJsonValue::boolean(state.display.openglUseTriangles));
    j.set("earthBrightness", RgJsonValue::number(std::clamp(state.display.earthBrightness, 0.15f, 1.0f)));
    j.set("bgColorR", RgJsonValue::integer(state.display.bgColorR));
    j.set("bgColorG", RgJsonValue::integer(state.display.bgColorG));
    j.set("bgColorB", RgJsonValue::integer(state.display.bgColorB));
    j.set("showActivePaneBorder", RgJsonValue::boolean(state.display.showActivePaneBorder));
    j.set("activePaneBorderWidth", RgJsonValue::number(std::clamp(state.display.activePaneBorderWidth, 1.0f, 4.0f)));
    j.set("activeBorderR", RgJsonValue::integer(state.display.activeBorderR));
    j.set("activeBorderG", RgJsonValue::integer(state.display.activeBorderG));
    j.set("activeBorderB", RgJsonValue::integer(state.display.activeBorderB));
    j.set("colorKeyPosition", RgJsonValue::integer(std::clamp(state.display.colorKeyPosition, 0, 3)));
    j.set("colorKeyHeight", RgJsonValue::integer(std::clamp(state.display.colorKeyHeight, 18, 40)));
    j.set("defaultFlatProjection", RgJsonValue::boolean(state.display.defaultFlatProjection));
    j.set("defaultShowEarth", RgJsonValue::boolean(state.display.defaultShowEarth));
    j.set("defaultShowColorKey", RgJsonValue::boolean(state.display.defaultShowColorKey));
    j.set("defaultShowReadout", RgJsonValue::boolean(state.display.defaultShowReadout));
    j.set("defaultAutoUpdate", RgJsonValue::boolean(state.display.defaultAutoUpdate));
    j.set("defaultHomeLat", RgJsonValue::number(std::clamp(state.display.defaultHomeLat, -89.0, 89.0)));
    j.set("defaultHomeLon", RgJsonValue::number(std::clamp(state.display.defaultHomeLon, -180.0, 180.0)));
    j.set("defaultHomeHeightKm", RgJsonValue::number(std::clamp(state.display.defaultHomeHeightKm, 10.0, 25000.0)));
    j.set("defaultProductOpacity", RgJsonValue::number(std::clamp(state.display.defaultProductOpacity, 0.1f, 1.0f)));
    j.set("zoomWheelSpeed", RgJsonValue::number(std::clamp(state.display.zoomWheelSpeed, 0.25f, 3.0f)));
    j.set("invertZoomWheel", RgJsonValue::boolean(state.display.invertZoomWheel));
    j.set("vsync", RgJsonValue::boolean(state.display.vsync));
    j.set("showSpaceBackdrop", RgJsonValue::boolean(state.display.showSpaceBackdrop));
    j.set("showSpaceSatellites", RgJsonValue::boolean(state.display.showSpaceSatellites));
    j.set("compassMode", RgJsonValue::integer(std::clamp(state.display.compassMode, 0, 1)));
    j.set("compassScale", RgJsonValue::number(std::clamp(state.display.compassScale, 0.5f, 2.5f)));
    root.set("display", std::move(j));
  }

  // LegendPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("gridGapKm", RgJsonValue::number(state.legend.gridGapKm));
    j.set("lineSize", RgJsonValue::integer(state.legend.lineSize));
    j.set("colorR", RgJsonValue::integer(state.legend.colorR));
    j.set("colorG", RgJsonValue::integer(state.legend.colorG));
    j.set("colorB", RgJsonValue::integer(state.legend.colorB));
    j.set("colorA", RgJsonValue::integer(state.legend.colorA));
    j.set("showLabels", RgJsonValue::boolean(state.legend.showLabels));
    root.set("legend", std::move(j));
  }

  // LatLonGridPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("spacingMode", RgJsonValue::integer(std::clamp(state.llgGrid.spacingMode, 0, 1)));
    j.set("divisions", RgJsonValue::integer(std::clamp(state.llgGrid.divisions, 1, 40)));
    j.set("stepDeg", RgJsonValue::number(std::clamp(state.llgGrid.stepDeg, 0.05f, 30.0f)));
    j.set("lineSize", RgJsonValue::integer(std::clamp(state.llgGrid.lineSize, 1, 5)));
    j.set("colorR", RgJsonValue::integer(state.llgGrid.colorR));
    j.set("colorG", RgJsonValue::integer(state.llgGrid.colorG));
    j.set("colorB", RgJsonValue::integer(state.llgGrid.colorB));
    j.set("colorA", RgJsonValue::integer(state.llgGrid.colorA));
    j.set("showLabels", RgJsonValue::boolean(state.llgGrid.showLabels));
    root.set("llgGrid", std::move(j));
  }

  // StatusTextPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("type", RgJsonValue::integer(state.statusText.type));
    j.set("windowPattern", RgJsonValue::string(state.statusText.windowPattern));
    j.set("overrideSnapshot", RgJsonValue::boolean(state.statusText.overrideSnapshot));
    j.set("snapshotPattern", RgJsonValue::string(state.statusText.snapshotPattern));
    j.set("toolbarPattern", RgJsonValue::string(state.statusText.toolbarPattern));
    root.set("statusText", std::move(j));
  }

  // LoopPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("millisecPerFrame", RgJsonValue::integer(state.loop.millisecPerFrame));
    j.set("minPerFrame", RgJsonValue::integer(state.loop.minPerFrame));
    j.set("numberOfFrames", RgJsonValue::integer(state.loop.numberOfFrames));
    j.set("firstDwellSec", RgJsonValue::integer(state.loop.firstDwellSec));
    j.set("endDwellSec", RgJsonValue::integer(state.loop.endDwellSec));
    j.set("timeMinutes", RgJsonValue::integer(state.loop.timeMinutes));
    j.set("type", RgJsonValue::integer(state.loop.type));
    root.set("loop", std::move(j));
  }

  // DataResPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("sliceMinResolution", RgJsonValue::integer(state.dataRes.sliceMinResolution));
    j.set("vsliceLastHeightKm", RgJsonValue::number(state.dataRes.vsliceLastHeightKm));
    j.set("cappiLastHeightKm", RgJsonValue::number(state.dataRes.cappiLastHeightKm));
    j.set("volumeSampleGridRes", RgJsonValue::integer(state.dataRes.volumeSampleGridRes));
    j.set("volumeDragRes", RgJsonValue::integer(state.dataRes.volumeDragRes));
    j.set("radialSetRadialsPerDeg", RgJsonValue::integer(state.dataRes.radialSetRadialsPerDeg));
    root.set("dataRes", std::move(j));
  }

  // SliceProbePrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("hasLine", RgJsonValue::boolean(state.sliceProbe.hasLine));
    j.set("startLat", RgJsonValue::number(state.sliceProbe.startLat));
    j.set("startLon", RgJsonValue::number(state.sliceProbe.startLon));
    j.set("endLat", RgJsonValue::number(state.sliceProbe.endLat));
    j.set("endLon", RgJsonValue::number(state.sliceProbe.endLon));
    j.set("interpolate", RgJsonValue::boolean(state.sliceProbe.interpolate));
    j.set("transparent", RgJsonValue::boolean(state.sliceProbe.transparent));
    j.set("useVirtualVolume", RgJsonValue::boolean(state.sliceProbe.useVirtualVolume));
    j.set("applySrm", RgJsonValue::boolean(state.sliceProbe.applySrm));
    j.set("srmDirectionDeg", RgJsonValue::number(state.sliceProbe.srmDirectionDeg));
    j.set("srmSpeedMs", RgJsonValue::number(state.sliceProbe.srmSpeedMs));
    root.set("sliceProbe", std::move(j));
  }

  // SnapshotPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("filenamePattern", RgJsonValue::string(state.snapshot.filenamePattern));
    j.set("customSize", RgJsonValue::boolean(state.snapshot.customSize));
    j.set("width", RgJsonValue::integer(state.snapshot.width));
    j.set("height", RgJsonValue::integer(state.snapshot.height));
    root.set("snapshot", std::move(j));
  }

  // CachePrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("productCacheSize", RgJsonValue::integer(state.cache.productCacheSize));
    j.set("vsliceCacheSize", RgJsonValue::integer(state.cache.vsliceCacheSize));
    root.set("cache", std::move(j));
  }

  // GuiPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("fontSize", RgJsonValue::integer(state.gui.fontSize));
    j.set("displayScale", RgJsonValue::number(state.gui.displayScale));
    j.set("fontFamily", RgJsonValue::integer(state.gui.fontFamily));
    j.set("theme", RgJsonValue::integer(clampGuiThemeIndex(state.gui.theme)));
    j.set("frameRounding", RgJsonValue::number(state.gui.frameRounding));
    j.set("compactLayout", RgJsonValue::boolean(state.gui.compactLayout));
    j.set("confirmOnExit", RgJsonValue::boolean(state.gui.confirmOnExit));
    j.set("showFpsOverlay", RgJsonValue::boolean(state.gui.showFpsOverlay));
    j.set("sourcePollIntervalSec", RgJsonValue::number(std::clamp(state.gui.sourcePollIntervalSec, 0.5f, 300.0f)));
    root.set("gui", std::move(j));
  }

  // ReadoutPrefs
  {
    RgJsonValue j = RgJsonValue::object();
    j.set("showRaw", RgJsonValue::boolean(state.readout.showRaw));
    j.set("showLatLon", RgJsonValue::boolean(state.readout.showLatLon));
    j.set("showAzRan", RgJsonValue::boolean(state.readout.showAzRan));
    j.set("showHtSurface", RgJsonValue::boolean(state.readout.showHtSurface));
    j.set("showHtRadar", RgJsonValue::boolean(state.readout.showHtRadar));
    j.set("englishUnits", RgJsonValue::boolean(state.readout.englishUnits));
    j.set("displayMode", RgJsonValue::integer(state.readout.displayMode));
    j.set("showCrosshair", RgJsonValue::boolean(state.readout.showCrosshair));
    j.set("crosshairSizePx", RgJsonValue::integer(std::clamp(state.readout.crosshairSizePx, 3, 16)));
    j.set("crosshairR", RgJsonValue::integer(state.readout.crosshairR));
    j.set("crosshairG", RgJsonValue::integer(state.readout.crosshairG));
    j.set("crosshairB", RgJsonValue::integer(state.readout.crosshairB));
    j.set("boxBgOpacity", RgJsonValue::number(std::clamp(state.readout.boxBgOpacity, 0.20f, 1.0f)));
    j.set("placement", RgJsonValue::integer(std::clamp(state.readout.placement, 0, 4)));
    root.set("readout", std::move(j));
  }

  // Windows
  {
    RgJsonValue wins = RgJsonValue::array();
    for (const auto& w : state.windows) {
      RgJsonValue jw = RgJsonValue::object();
      jw.set("name", RgJsonValue::string(w.name));
      jw.set("latitude", RgJsonValue::number(w.latitude));
      jw.set("longitude", RgJsonValue::number(w.longitude));
      jw.set("viewHeightKm", RgJsonValue::number(w.viewHeightKm));
      jw.set("rotateRad", RgJsonValue::number(w.rotateRad));
      jw.set("tiltRad", RgJsonValue::number(w.tiltRad));
      jw.set("colorKey", RgJsonValue::boolean(w.colorKey));
      jw.set("autoUpdate", RgJsonValue::boolean(w.autoUpdate));
      jw.set("syncGroup", RgJsonValue::integer(w.syncGroup));
      jw.set("showEarth", RgJsonValue::boolean(w.showEarth));
      jw.set("flatProjection", RgJsonValue::boolean(w.flatProjection));
      jw.set("show2DTable", RgJsonValue::boolean(w.show2DTable));
      jw.set("tableSplitFrac", RgJsonValue::number(w.tableSplitFrac));
      jw.set("showTableTracker", RgJsonValue::boolean(w.showTableTracker));
      jw.set("tableTrackerOpacity", RgJsonValue::number(std::clamp(w.tableTrackerOpacity, 0.1f, 1.0f)));
      jw.set("tableTrackMode", RgJsonValue::integer(std::clamp(w.tableTrackMode, 0, 2)));
      jw.set("tablePinLat", RgJsonValue::number(w.tablePinLat));
      jw.set("tablePinLon", RgJsonValue::number(w.tablePinLon));
      jw.set("showTitleBar", RgJsonValue::boolean(w.showTitleBar));
      jw.set("showLoopBar", RgJsonValue::boolean(w.showLoopBar));
      jw.set("showReadout", RgJsonValue::boolean(w.showReadout));
      jw.set("showStatusText", RgJsonValue::boolean(w.showStatusText));
      jw.set("showCompass", RgJsonValue::boolean(w.showCompass));
      jw.set("showLegend", RgJsonValue::boolean(w.showLegend));
      jw.set("showLatLonGrid", RgJsonValue::boolean(w.showLatLonGrid));
      jw.set("selectedOverlayIdx", RgJsonValue::integer(std::max(0, w.selectedOverlayIdx)));
      if (!w.overlayOrder.empty()) {
        RgJsonValue ord = RgJsonValue::array();
        for (const auto& tok : w.overlayOrder) {
          ord.pushBack(RgJsonValue::string(tok));
        }
        jw.set("overlayOrder", std::move(ord));
      }
      jw.set("showVerticalSlice", RgJsonValue::boolean(w.showVerticalSlice));
      jw.set("showCappiView", RgJsonValue::boolean(w.showCappiView));
      jw.set("showPpiView", RgJsonValue::boolean(w.showPpiView));
      jw.set("showVolumeDebug", RgJsonValue::boolean(w.showVolumeDebug));
      jw.set("showSliceLine", RgJsonValue::boolean(w.showSliceLine));
      jw.set("showWorldVSlice", RgJsonValue::boolean(w.showWorldVSlice));
      jw.set("showWorldCappi", RgJsonValue::boolean(w.showWorldCappi));
      jw.set("vsliceDepthIntersect", RgJsonValue::boolean(w.vsliceDepthIntersect));
      jw.set("showVSliceLayerOverlay", RgJsonValue::boolean(w.showVSliceLayerOverlay));
      jw.set("worldVSliceOpacity", RgJsonValue::number(std::clamp(w.worldVSliceOpacity, 0.1f, 1.0f)));
      jw.set("worldCappiOpacity", RgJsonValue::number(std::clamp(w.worldCappiOpacity, 0.1f, 1.0f)));
      jw.set("slicePinProduct", RgJsonValue::boolean(w.slicePinProduct));
      jw.set("slicePinnedSource", RgJsonValue::string(w.slicePinnedSource));
      jw.set("slicePinnedProduct", RgJsonValue::string(w.slicePinnedProduct));
      jw.set("selectedProductIdx", RgJsonValue::integer(w.selectedProductIdx));

      RgJsonValue maps = RgJsonValue::array();
      for (const auto& m : w.maps) {
        RgJsonValue jm = RgJsonValue::object();
        jm.set("name", RgJsonValue::string(m.name));
        jm.set("url", RgJsonValue::string(m.url));
        jm.set("visible", RgJsonValue::boolean(m.visible));
        jm.set("only", RgJsonValue::boolean(m.only));
        jm.set("lineWidth", RgJsonValue::integer(std::clamp(m.lineWidth, 1, 5)));
        jm.set("labelField", RgJsonValue::string(m.labelField));
        jm.set("showLabels", RgJsonValue::boolean(m.showLabels));
        jm.set("r", RgJsonValue::integer(m.r));
        jm.set("g", RgJsonValue::integer(m.g));
        jm.set("b", RgJsonValue::integer(m.b));
        jm.set("opacity", RgJsonValue::number(std::clamp(m.opacity, 0.1f, 1.0f)));
        maps.pushBack(std::move(jm));
      }
      jw.set("maps", std::move(maps));

      RgJsonValue prods = RgJsonValue::array();
      for (const auto& p : w.products) {
        RgJsonValue jp = RgJsonValue::object();
        jp.set("sourceName", RgJsonValue::string(p.sourceName));
        jp.set("productName", RgJsonValue::string(p.productName));
        jp.set("subtype", RgJsonValue::string(p.subtype));
        jp.set("visible", RgJsonValue::boolean(p.visible));
        jp.set("only", RgJsonValue::boolean(p.only));
        jp.set("legend", RgJsonValue::boolean(p.legend));
        jp.set("opacity", RgJsonValue::number(p.opacity));
        jp.set("heightLayerIdx", RgJsonValue::integer(p.heightLayerIdx));
        jp.set("heightLayerStride", RgJsonValue::integer(std::clamp(p.heightLayerStride, 1, 20)));
        prods.pushBack(std::move(jp));
      }
      jw.set("products", std::move(prods));

      wins.pushBack(std::move(jw));
    }
    root.set("windows", std::move(wins));
  }

  // Camera bookmarks
  {
    RgJsonValue bms = RgJsonValue::array();
    for (const auto& rawBm : state.cameraBookmarks) {
      if (rawBm.name.empty()) continue;
      PrefCameraBookmark bm = rawBm;
      normalizeCameraBookmark(bm);
      RgJsonValue jb = RgJsonValue::object();
      jb.set("name", RgJsonValue::string(bm.name));
      jb.set("latitude", RgJsonValue::number(bm.latitude));
      jb.set("longitude", RgJsonValue::number(bm.longitude));
      jb.set("viewHeightKm", RgJsonValue::number(bm.viewHeightKm));
      jb.set("rotateRad", RgJsonValue::number(bm.rotateRad));
      jb.set("tiltRad", RgJsonValue::number(bm.tiltRad));
      jb.set("flatProjection", RgJsonValue::boolean(bm.flatProjection));
      bms.pushBack(std::move(jb));
    }
    root.set("cameraBookmarks", std::move(bms));
  }

  return root;
}

bool prefsFromJson(const RgJsonValue& root, PrefState& out)
{
  if (!root.isObject()) return false;

  out.layoutMode = root.get("layoutMode").asInt(out.layoutMode);
  out.layoutThumbWidth = root.get("layoutThumbWidth").asInt(out.layoutThumbWidth);
  out.layoutControlHeight = root.get("layoutControlHeight").asInt(out.layoutControlHeight);
  out.showToolbar = root.get("showToolbar").asBool(out.showToolbar);
  out.controlTab = std::clamp(root.get("controlTab").asInt(out.controlTab), 0, 3);
  out.selectedViewIdx = std::clamp(root.get("selectedViewIdx").asInt(out.selectedViewIdx), 0, 4);

  if (root.get("syncGroups").isArray()) {
    const auto& arr = root.get("syncGroups").asArray();
    for (size_t i = 0; i < std::min(arr.size(), out.syncGroups.size()); ++i) {
      const auto& j = arr[i];
      if (!j.isObject()) continue;
      out.syncGroups[i].howToSyncCamera = j.get("howToSyncCamera").asInt(out.syncGroups[i].howToSyncCamera);
      out.syncGroups[i].syncTime = j.get("syncTime").asBool(out.syncGroups[i].syncTime);
      out.syncGroups[i].syncSubtype = j.get("syncSubtype").asBool(out.syncGroups[i].syncSubtype);
      out.syncGroups[i].syncSources = j.get("syncSources").asBool(out.syncGroups[i].syncSources);
      out.syncGroups[i].syncCursor = j.get("syncCursor").asBool(out.syncGroups[i].syncCursor);
    }
  }

  if (root.get("display").isObject()) {
    const auto& j = root.get("display");
    out.display.fontSize = j.get("fontSize").asInt(out.display.fontSize);
    out.display.heightScale = j.get("heightScale").asInt(out.display.heightScale);
    out.display.showTitleViews = j.get("showTitleViews").asBool(out.display.showTitleViews);
    out.display.useLodForIcons = j.get("useLodForIcons").asBool(out.display.useLodForIcons);
    out.display.openglUseShaders = j.get("openglUseShaders").asBool(out.display.openglUseShaders);
    out.display.openglUseCompression = j.get("openglUseCompression").asBool(out.display.openglUseCompression);
    out.display.openglUseTriangles = j.get("openglUseTriangles").asBool(out.display.openglUseTriangles);
    out.display.earthBrightness = std::clamp(
      static_cast<float>(j.get("earthBrightness").asDouble(out.display.earthBrightness)), 0.15f, 1.0f);
    out.display.bgColorR = static_cast<unsigned char>(std::clamp(j.get("bgColorR").asInt(out.display.bgColorR), 0, 255));
    out.display.bgColorG = static_cast<unsigned char>(std::clamp(j.get("bgColorG").asInt(out.display.bgColorG), 0, 255));
    out.display.bgColorB = static_cast<unsigned char>(std::clamp(j.get("bgColorB").asInt(out.display.bgColorB), 0, 255));
    out.display.showSpaceBackdrop = j.get("showSpaceBackdrop").asBool(out.display.showSpaceBackdrop);
    out.display.showSpaceSatellites = j.get("showSpaceSatellites").asBool(out.display.showSpaceSatellites);
    out.display.compassMode = std::clamp(j.get("compassMode").asInt(out.display.compassMode), 0, 1);
    out.display.compassScale = std::clamp(
      static_cast<float>(j.get("compassScale").asDouble(out.display.compassScale)), 0.5f, 2.5f);
    out.display.showActivePaneBorder = j.get("showActivePaneBorder").asBool(out.display.showActivePaneBorder);
    out.display.activePaneBorderWidth = std::clamp(
      static_cast<float>(j.get("activePaneBorderWidth").asDouble(out.display.activePaneBorderWidth)), 1.0f, 4.0f);
    out.display.activeBorderR = static_cast<unsigned char>(std::clamp(j.get("activeBorderR").asInt(out.display.activeBorderR), 0, 255));
    out.display.activeBorderG = static_cast<unsigned char>(std::clamp(j.get("activeBorderG").asInt(out.display.activeBorderG), 0, 255));
    out.display.activeBorderB = static_cast<unsigned char>(std::clamp(j.get("activeBorderB").asInt(out.display.activeBorderB), 0, 255));
    out.display.colorKeyPosition = std::clamp(j.get("colorKeyPosition").asInt(out.display.colorKeyPosition), 0, 3);
    out.display.colorKeyHeight = std::clamp(j.get("colorKeyHeight").asInt(out.display.colorKeyHeight), 18, 40);
    out.display.defaultFlatProjection = j.get("defaultFlatProjection").asBool(out.display.defaultFlatProjection);
    out.display.defaultShowEarth = j.get("defaultShowEarth").asBool(out.display.defaultShowEarth);
    out.display.defaultShowColorKey = j.get("defaultShowColorKey").asBool(out.display.defaultShowColorKey);
    out.display.defaultShowReadout = j.get("defaultShowReadout").asBool(out.display.defaultShowReadout);
    out.display.defaultAutoUpdate = j.get("defaultAutoUpdate").asBool(out.display.defaultAutoUpdate);
    out.display.defaultHomeLat = std::clamp(j.get("defaultHomeLat").asDouble(out.display.defaultHomeLat), -89.0, 89.0);
    out.display.defaultHomeLon = std::clamp(j.get("defaultHomeLon").asDouble(out.display.defaultHomeLon), -180.0, 180.0);
    out.display.defaultHomeHeightKm = std::clamp(j.get("defaultHomeHeightKm").asDouble(out.display.defaultHomeHeightKm), 10.0, 25000.0);
    out.display.defaultProductOpacity = std::clamp(
      static_cast<float>(j.get("defaultProductOpacity").asDouble(out.display.defaultProductOpacity)), 0.1f, 1.0f);
    out.display.zoomWheelSpeed = std::clamp(
      static_cast<float>(j.get("zoomWheelSpeed").asDouble(out.display.zoomWheelSpeed)), 0.25f, 3.0f);
    out.display.invertZoomWheel = j.get("invertZoomWheel").asBool(out.display.invertZoomWheel);
    out.display.vsync = j.get("vsync").asBool(out.display.vsync);
  }

  if (root.get("legend").isObject()) {
    const auto& j = root.get("legend");
    out.legend.gridGapKm = static_cast<float>(std::clamp(j.get("gridGapKm").asDouble(out.legend.gridGapKm), 2.0, 1000.0));
    out.legend.lineSize = j.get("lineSize").asInt(out.legend.lineSize);
    out.legend.colorR = static_cast<unsigned char>(std::clamp(j.get("colorR").asInt(out.legend.colorR), 0, 255));
    out.legend.colorG = static_cast<unsigned char>(std::clamp(j.get("colorG").asInt(out.legend.colorG), 0, 255));
    out.legend.colorB = static_cast<unsigned char>(std::clamp(j.get("colorB").asInt(out.legend.colorB), 0, 255));
    out.legend.colorA = static_cast<unsigned char>(std::clamp(j.get("colorA").asInt(out.legend.colorA), 0, 255));
    out.legend.showLabels = j.get("showLabels").asBool(out.legend.showLabels);
  }

  if (root.get("llgGrid").isObject()) {
    const auto& j = root.get("llgGrid");
    out.llgGrid.spacingMode = std::clamp(j.get("spacingMode").asInt(out.llgGrid.spacingMode), 0, 1);
    out.llgGrid.divisions = std::clamp(j.get("divisions").asInt(out.llgGrid.divisions), 1, 40);
    out.llgGrid.stepDeg = static_cast<float>(std::clamp(j.get("stepDeg").asDouble(out.llgGrid.stepDeg), 0.05, 30.0));
    out.llgGrid.lineSize = std::clamp(j.get("lineSize").asInt(out.llgGrid.lineSize), 1, 5);
    out.llgGrid.colorR = static_cast<unsigned char>(std::clamp(j.get("colorR").asInt(out.llgGrid.colorR), 0, 255));
    out.llgGrid.colorG = static_cast<unsigned char>(std::clamp(j.get("colorG").asInt(out.llgGrid.colorG), 0, 255));
    out.llgGrid.colorB = static_cast<unsigned char>(std::clamp(j.get("colorB").asInt(out.llgGrid.colorB), 0, 255));
    out.llgGrid.colorA = static_cast<unsigned char>(std::clamp(j.get("colorA").asInt(out.llgGrid.colorA), 0, 255));
    out.llgGrid.showLabels = j.get("showLabels").asBool(out.llgGrid.showLabels);
  }

  if (root.get("statusText").isObject()) {
    const auto& j = root.get("statusText");
    out.statusText.type = j.get("type").asInt(out.statusText.type);
    out.statusText.windowPattern = j.get("windowPattern").asString(out.statusText.windowPattern);
    out.statusText.overrideSnapshot = j.get("overrideSnapshot").asBool(out.statusText.overrideSnapshot);
    out.statusText.snapshotPattern = j.get("snapshotPattern").asString(out.statusText.snapshotPattern);
    out.statusText.toolbarPattern = j.get("toolbarPattern").asString(out.statusText.toolbarPattern);
  }

  if (root.get("loop").isObject()) {
    const auto& j = root.get("loop");
    out.loop.millisecPerFrame = j.get("millisecPerFrame").asInt(out.loop.millisecPerFrame);
    out.loop.minPerFrame = j.get("minPerFrame").asInt(out.loop.minPerFrame);
    out.loop.numberOfFrames = j.get("numberOfFrames").asInt(out.loop.numberOfFrames);
    out.loop.firstDwellSec = j.get("firstDwellSec").asInt(out.loop.firstDwellSec);
    out.loop.endDwellSec = j.get("endDwellSec").asInt(out.loop.endDwellSec);
    out.loop.timeMinutes = j.get("timeMinutes").asInt(out.loop.timeMinutes);
    out.loop.type = j.get("type").asInt(out.loop.type);
  }

  if (root.get("dataRes").isObject()) {
    const auto& j = root.get("dataRes");
    out.dataRes.sliceMinResolution = j.get("sliceMinResolution").asInt(out.dataRes.sliceMinResolution);
    out.dataRes.vsliceLastHeightKm = static_cast<float>(j.get("vsliceLastHeightKm").asDouble(out.dataRes.vsliceLastHeightKm));
    out.dataRes.cappiLastHeightKm = static_cast<float>(j.get("cappiLastHeightKm").asDouble(out.dataRes.cappiLastHeightKm));
    out.dataRes.volumeSampleGridRes = j.get("volumeSampleGridRes").asInt(out.dataRes.volumeSampleGridRes);
    out.dataRes.volumeDragRes = j.get("volumeDragRes").asInt(out.dataRes.volumeDragRes);
    out.dataRes.radialSetRadialsPerDeg = j.get("radialSetRadialsPerDeg").asInt(out.dataRes.radialSetRadialsPerDeg);
  }

  if (root.get("sliceProbe").isObject()) {
    const auto& j = root.get("sliceProbe");
    out.sliceProbe.hasLine = j.get("hasLine").asBool(out.sliceProbe.hasLine);
    out.sliceProbe.startLat = std::clamp(j.get("startLat").asDouble(out.sliceProbe.startLat), -89.5, 89.5);
    out.sliceProbe.startLon = j.get("startLon").asDouble(out.sliceProbe.startLon);
    out.sliceProbe.endLat = std::clamp(j.get("endLat").asDouble(out.sliceProbe.endLat), -89.5, 89.5);
    out.sliceProbe.endLon = j.get("endLon").asDouble(out.sliceProbe.endLon);
    out.sliceProbe.interpolate = j.get("interpolate").asBool(out.sliceProbe.interpolate);
    out.sliceProbe.transparent = j.get("transparent").asBool(out.sliceProbe.transparent);
    out.sliceProbe.useVirtualVolume = j.get("useVirtualVolume").asBool(out.sliceProbe.useVirtualVolume);
    out.sliceProbe.applySrm = j.get("applySrm").asBool(out.sliceProbe.applySrm);
    out.sliceProbe.srmDirectionDeg = static_cast<float>(j.get("srmDirectionDeg").asDouble(out.sliceProbe.srmDirectionDeg));
    out.sliceProbe.srmSpeedMs = std::max(0.0f, static_cast<float>(j.get("srmSpeedMs").asDouble(out.sliceProbe.srmSpeedMs)));
  }

  if (root.get("snapshot").isObject()) {
    const auto& j = root.get("snapshot");
    out.snapshot.filenamePattern = j.get("filenamePattern").asString(out.snapshot.filenamePattern);
    out.snapshot.customSize = j.get("customSize").asBool(out.snapshot.customSize);
    out.snapshot.width = j.get("width").asInt(out.snapshot.width);
    out.snapshot.height = j.get("height").asInt(out.snapshot.height);
  }

  if (root.get("cache").isObject()) {
    const auto& j = root.get("cache");
    out.cache.productCacheSize = j.get("productCacheSize").asInt(out.cache.productCacheSize);
    out.cache.vsliceCacheSize = j.get("vsliceCacheSize").asInt(out.cache.vsliceCacheSize);
  }

  if (root.get("gui").isObject()) {
    const auto& j = root.get("gui");
    out.gui.fontSize = j.get("fontSize").asInt(out.gui.fontSize);
    out.gui.displayScale = static_cast<float>(j.get("displayScale").asDouble(out.gui.displayScale));
    out.gui.fontFamily = j.get("fontFamily").asInt(out.gui.fontFamily);
    out.gui.theme = clampGuiThemeIndex(j.get("theme").asInt(out.gui.theme));
    out.gui.frameRounding = static_cast<float>(j.get("frameRounding").asDouble(out.gui.frameRounding));
    out.gui.compactLayout = j.get("compactLayout").asBool(out.gui.compactLayout);
    out.gui.confirmOnExit = j.get("confirmOnExit").asBool(out.gui.confirmOnExit);
    out.gui.showFpsOverlay = j.get("showFpsOverlay").asBool(out.gui.showFpsOverlay);
    out.gui.sourcePollIntervalSec = std::clamp(
      static_cast<float>(j.get("sourcePollIntervalSec").asDouble(out.gui.sourcePollIntervalSec)), 0.5f, 300.0f);
  }

  if (root.get("readout").isObject()) {
    const auto& j = root.get("readout");
    out.readout.showRaw = j.get("showRaw").asBool(out.readout.showRaw);
    out.readout.showLatLon = j.get("showLatLon").asBool(out.readout.showLatLon);
    out.readout.showAzRan = j.get("showAzRan").asBool(out.readout.showAzRan);
    out.readout.showHtSurface = j.get("showHtSurface").asBool(out.readout.showHtSurface);
    out.readout.showHtRadar = j.get("showHtRadar").asBool(out.readout.showHtRadar);
    out.readout.englishUnits = j.get("englishUnits").asBool(out.readout.englishUnits);
    out.readout.displayMode = j.get("displayMode").asInt(out.readout.displayMode);
    out.readout.showCrosshair = j.get("showCrosshair").asBool(out.readout.showCrosshair);
    out.readout.crosshairSizePx = std::clamp(j.get("crosshairSizePx").asInt(out.readout.crosshairSizePx), 3, 16);
    out.readout.crosshairR = static_cast<unsigned char>(std::clamp(j.get("crosshairR").asInt(out.readout.crosshairR), 0, 255));
    out.readout.crosshairG = static_cast<unsigned char>(std::clamp(j.get("crosshairG").asInt(out.readout.crosshairG), 0, 255));
    out.readout.crosshairB = static_cast<unsigned char>(std::clamp(j.get("crosshairB").asInt(out.readout.crosshairB), 0, 255));
    out.readout.boxBgOpacity = std::clamp(
      static_cast<float>(j.get("boxBgOpacity").asDouble(out.readout.boxBgOpacity)), 0.20f, 1.0f);
    out.readout.placement = std::clamp(j.get("placement").asInt(out.readout.placement), 0, 4);
  }

  if (root.get("windows").isArray()) {
    out.windows.clear();
    for (const auto& jw : root.get("windows").asArray()) {
      if (!jw.isObject()) continue;
      PrefWindow w;
      w.name = jw.get("name").asString("#1");
      w.latitude = jw.get("latitude").asDouble(w.latitude);
      w.longitude = jw.get("longitude").asDouble(w.longitude);
      w.viewHeightKm = jw.get("viewHeightKm").asDouble(w.viewHeightKm);
      w.rotateRad = jw.get("rotateRad").asDouble(w.rotateRad);
      w.tiltRad = jw.get("tiltRad").asDouble(w.tiltRad);
      w.colorKey = jw.get("colorKey").asBool(w.colorKey);
      w.autoUpdate = jw.get("autoUpdate").asBool(w.autoUpdate);
      w.syncGroup = jw.get("syncGroup").asInt(w.syncGroup);
      w.showEarth = jw.get("showEarth").asBool(w.showEarth);
      w.flatProjection = jw.get("flatProjection").asBool(w.flatProjection);
      w.show2DTable = jw.get("show2DTable").asBool(w.show2DTable);
      w.tableSplitFrac = static_cast<float>(jw.get("tableSplitFrac").asDouble(w.tableSplitFrac));
      w.showTableTracker = jw.get("showTableTracker").asBool(w.showTableTracker);
      w.tableTrackerOpacity = std::clamp(
        static_cast<float>(jw.get("tableTrackerOpacity").asDouble(w.tableTrackerOpacity)), 0.1f, 1.0f);
      if (jw.get("tableTrackMode").isNumber()) {
        w.tableTrackMode = std::clamp(jw.get("tableTrackMode").asInt(0), 0, 2);
      } else {
        w.tableTrackMode = jw.get("tablePinLocation").asBool(false) ? 1 : 0;
      }
      w.tablePinLat = std::clamp(jw.get("tablePinLat").asDouble(w.tablePinLat), -90.0, 90.0);
      w.tablePinLon = std::clamp(jw.get("tablePinLon").asDouble(w.tablePinLon), -180.0, 180.0);
      w.showTitleBar = jw.get("showTitleBar").asBool(w.showTitleBar);
      w.showLoopBar = jw.get("showLoopBar").asBool(w.showLoopBar);
      w.showReadout = jw.get("showReadout").asBool(w.showReadout);
      w.showStatusText = jw.get("showStatusText").asBool(w.showStatusText);
      w.showCompass = jw.get("showCompass").asBool(w.showCompass);
      w.showLegend = jw.get("showLegend").asBool(w.showLegend);
      w.showLatLonGrid = jw.get("showLatLonGrid").asBool(w.showLatLonGrid);
      w.selectedOverlayIdx = std::max(0, jw.get("selectedOverlayIdx").asInt(w.selectedOverlayIdx));
      if (jw.get("overlayOrder").isArray()) {
        for (const auto& jt : jw.get("overlayOrder").asArray()) {
          std::string tok = jt.asString("");
          if (!tok.empty()) w.overlayOrder.push_back(std::move(tok));
        }
      }
      w.showVerticalSlice = jw.get("showVerticalSlice").asBool(w.showVerticalSlice);
      w.showCappiView = jw.get("showCappiView").asBool(w.showCappiView);
      w.showPpiView = jw.get("showPpiView").asBool(w.showPpiView);
      w.showVolumeDebug = jw.get("showVolumeDebug").asBool(w.showVolumeDebug);
      w.showSliceLine = jw.get("showSliceLine").asBool(w.showSliceLine);
      w.showWorldVSlice = jw.get("showWorldVSlice").asBool(w.showWorldVSlice);
      w.showWorldCappi = jw.get("showWorldCappi").asBool(w.showWorldCappi);
      w.vsliceDepthIntersect = jw.get("vsliceDepthIntersect").asBool(w.vsliceDepthIntersect);
      w.showVSliceLayerOverlay = jw.get("showVSliceLayerOverlay").asBool(w.showVSliceLayerOverlay);
      w.worldVSliceOpacity = std::clamp(
        static_cast<float>(jw.get("worldVSliceOpacity").asDouble(w.worldVSliceOpacity)), 0.1f, 1.0f);
      w.worldCappiOpacity = std::clamp(
        static_cast<float>(jw.get("worldCappiOpacity").asDouble(w.worldCappiOpacity)), 0.1f, 1.0f);
      w.slicePinProduct = jw.get("slicePinProduct").asBool(w.slicePinProduct);
      w.slicePinnedSource = jw.get("slicePinnedSource").asString(w.slicePinnedSource);
      w.slicePinnedProduct = jw.get("slicePinnedProduct").asString(w.slicePinnedProduct);
      w.selectedProductIdx = jw.get("selectedProductIdx").asInt(w.selectedProductIdx);

      if (jw.get("maps").isArray()) {
        for (const auto& jm : jw.get("maps").asArray()) {
          if (!jm.isObject()) continue;
          PrefMapObject m;
          m.name = jm.get("name").asString("");
          m.url = jm.get("url").asString("");
          m.visible = jm.get("visible").asBool(true);
          m.only = jm.get("only").asBool(false);
          m.lineWidth = std::clamp(jm.get("lineWidth").asInt(1), 1, 5);
          m.labelField = jm.get("labelField").asString("");
          m.showLabels = jm.get("showLabels").asBool(!m.labelField.empty());
          m.r = static_cast<unsigned char>(std::clamp(jm.get("r").asInt(255), 0, 255));
          m.g = static_cast<unsigned char>(std::clamp(jm.get("g").asInt(255), 0, 255));
          m.b = static_cast<unsigned char>(std::clamp(jm.get("b").asInt(255), 0, 255));
          m.opacity = std::clamp(static_cast<float>(jm.get("opacity").asDouble(1.0)), 0.1f, 1.0f);
          if (!m.url.empty()) w.maps.push_back(std::move(m));
        }
      }

      if (jw.get("products").isArray()) {
        for (const auto& jp : jw.get("products").asArray()) {
          if (!jp.isObject()) continue;
          PrefProductObject p;
          p.sourceName = jp.get("sourceName").asString("");
          p.productName = jp.get("productName").asString("");
          p.subtype = jp.get("subtype").asString("");
          p.visible = jp.get("visible").asBool(true);
          p.only = jp.get("only").asBool(false);
          p.legend = jp.get("legend").asBool(false);
          p.opacity = static_cast<float>(jp.get("opacity").asDouble(1.0));
          p.heightLayerIdx = std::max(0, static_cast<int>(jp.get("heightLayerIdx").asInt(0)));
          p.heightLayerStride = std::clamp(static_cast<int>(jp.get("heightLayerStride").asInt(1)), 1, 20);
          if (!p.sourceName.empty() && !p.productName.empty()) {
            w.products.push_back(std::move(p));
          }
        }
      }
      out.windows.push_back(std::move(w));
    }
  }

  if (root.get("cameraBookmarks").isArray()) {
    out.cameraBookmarks.clear();
    for (const auto& jb : root.get("cameraBookmarks").asArray()) {
      if (!jb.isObject()) continue;
      PrefCameraBookmark bm;
      bm.name = jb.get("name").asString("");
      if (bm.name.empty()) continue;
      bm.latitude = jb.get("latitude").asDouble(bm.latitude);
      bm.longitude = jb.get("longitude").asDouble(bm.longitude);
      bm.viewHeightKm = jb.get("viewHeightKm").asDouble(bm.viewHeightKm);
      bm.rotateRad = jb.get("rotateRad").asDouble(bm.rotateRad);
      bm.tiltRad = jb.get("tiltRad").asDouble(bm.tiltRad);
      if (jb.get("flatProjection").isBool()) {
        bm.flatProjection = jb.get("flatProjection").asBool(bm.flatProjection);
      } else {
        bm.flatProjection = (bm.tiltRad < 0.02);
      }
      normalizeCameraBookmark(bm);
      out.cameraBookmarks.push_back(std::move(bm));
    }
  }

  return !out.windows.empty();
}

} // namespace

std::string RgWebPlatform::defaultPrefPath() const
{
  return std::string("localStorage://") + kStorageKey;
}

bool RgWebPlatform::loadPrefs(const std::string& /*customPath*/, PrefState& outState)
{
  outState = PrefState{};
  outState.configFilePath = defaultPrefPath();

  char* rawPtr = reinterpret_cast<char*>(EM_ASM_PTR({
    try {
      var k = UTF8ToString($0);
      var s = window.localStorage ? window.localStorage.getItem(k) : null;
      if (!s) return 0;
      return stringToNewUTF8(s);
    } catch (e) {
      return 0;
    }
  }, kStorageKey));

  if (rawPtr) {
    const std::string jsonStr(rawPtr);
    std::free(rawPtr);
    RgJsonValue parsed;
    if (RgJsonValue::parse(jsonStr, parsed) && prefsFromJson(parsed, outState)) {
      return true;
    }
  }

  // Fresh browser session defaults; wg_App populates Earth & auto-product from rgui_server
  outState = PrefState{};
  outState.configFilePath = defaultPrefPath();
  outState.layoutMode = 0; // RightC
  outState.layoutThumbWidth = 210;
  outState.layoutControlHeight = 250;
  outState.showToolbar = true;
  outState.controlTab = 0;

  PrefWindow win;
  win.name = "#1";
  win.latitude = 38.0;
  win.longitude = -97.0;
  win.viewHeightKm = 2500.0;
  win.colorKey = true;
  win.autoUpdate = true;
  win.showEarth = true;
  win.flatProjection = true;
  win.showTitleBar = true;
  win.showLoopBar = false;
  win.showReadout = true;
  outState.windows.push_back(std::move(win));
  return false;
}

bool RgWebPlatform::savePrefs(const PrefState& state)
{
  const std::string jsonStr = prefsToJson(state).dump();
  const int ok = EM_ASM_INT({
    try {
      if (!window.localStorage) return 0;
      window.localStorage.setItem(UTF8ToString($0), UTF8ToString($1));
      return 1;
    } catch (e) {
      return 0;
    }
  }, kStorageKey, jsonStr.c_str());
  return ok != 0;
}

bool RgWebPlatform::saveSnapshotRGBA(const std::string& path, int w, int h,
                                     const std::vector<uint8_t>& topDownRGBA)
{
  if (w <= 0 || h <= 0 || topDownRGBA.size() != static_cast<size_t>(w) * static_cast<size_t>(h) * 4) {
    return false;
  }

  std::vector<uint8_t> png;
  if (!rgEncodePngRGBA(w, h, topDownRGBA.data(), png) || png.empty()) {
    return false;
  }

  std::string filename = path;
  const size_t slash = filename.find_last_of("/\\");
  if (slash != std::string::npos) {
    filename = filename.substr(slash + 1);
  }
  if (filename.empty()) {
    filename = "rgui-snapshot.png";
  }

  EM_ASM({
    try {
      var ptr = $0;
      var len = $1;
      var fname = UTF8ToString($2);
      var bytes = new Uint8Array(HEAPU8.buffer, ptr, len).slice();
      var blob = new Blob([bytes], { type: "image/png" });
      var url = URL.createObjectURL(blob);
      var a = document.createElement("a");
      a.href = url;
      a.download = fname;
      document.body.appendChild(a);
      a.click();
      document.body.removeChild(a);
      setTimeout(function() { URL.revokeObjectURL(url); }, 1000);
    } catch (e) {
      console.error("Snapshot download failed:", e);
    }
  }, png.data(), static_cast<int>(png.size()), filename.c_str());

  return true;
}

bool RgWebPlatform::saveTextFile(const std::string& path,
                                 const std::string& content,
                                 const std::string& mimeType)
{
  std::string filename = path;
  const size_t slash = filename.find_last_of("/\\");
  if (slash != std::string::npos) {
    filename = filename.substr(slash + 1);
  }
  if (filename.empty()) {
    filename = "rgui-export.txt";
  }

  const std::string mime = mimeType.empty() ? "text/plain;charset=utf-8" : mimeType;

  EM_ASM({
    try {
      var ptr = $0;
      var len = $1;
      var fname = UTF8ToString($2);
      var mime = UTF8ToString($3);
      var bytes = new Uint8Array(HEAPU8.buffer, ptr, len).slice();
      var blob = new Blob([bytes], { type: mime });
      var url = URL.createObjectURL(blob);
      var a = document.createElement("a");
      a.href = url;
      a.download = fname;
      document.body.appendChild(a);
      a.click();
      document.body.removeChild(a);
      setTimeout(function() { URL.revokeObjectURL(url); }, 1000);
    } catch (e) {
      console.error("Text file download failed:", e);
    }
  }, content.data(), static_cast<int>(content.size()), filename.c_str(), mime.c_str());

  return true;
}

std::string RgWebPlatform::resolveNextSnapshotPath(const std::string& /*directory*/,
                                                   const std::string& filenamePattern,
                                                   const std::string& winToken,
                                                   const std::string& timeToken,
                                                   const std::string& prodToken,
                                                   const std::string& subToken) const
{
  std::string name = filenamePattern.empty() ? "w2image-%p-%t-%c.png" : filenamePattern;
  char cBuf[16];
  std::snprintf(cBuf, sizeof(cBuf), "%d", mySnapCounter++);
  name = replaceAll(name, "%w", winToken.empty() ? "1" : winToken);
  name = replaceAll(name, "%n", winToken.empty() ? "1" : winToken);
  name = replaceAll(name, "%t", timeToken.empty() ? "latest" : timeToken);
  name = replaceAll(name, "%p", prodToken.empty() ? "product" : prodToken);
  name = replaceAll(name, "%s", subToken.empty() ? "00.00" : subToken);
  name = replaceAll(name, "%c", cBuf);
  if (name.find('.') == std::string::npos) {
    name += ".png";
  }
  return name;
}

std::string RgWebPlatform::currentWorkingDirectory() const
{
  return "/";
}

std::string RgWebPlatform::defaultTempDirectory() const
{
  return "/tmp";
}

std::string RgWebPlatform::configLocationDisplay() const
{
  char* originPtr = reinterpret_cast<char*>(EM_ASM_PTR({
    try {
      return stringToNewUTF8(window.location.origin || "http://localhost");
    } catch (e) {
      return 0;
    }
  }));
  std::string origin = "same-origin";
  if (originPtr) {
    origin = originPtr;
    std::free(originPtr);
  }
  return "rgui_server (" + origin + ")";
}

} // namespace w2sdl
