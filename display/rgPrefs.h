#pragma once

#include <array>
#include <string>
#include <vector>

namespace w2sdl
{

struct PrefSource
{
  std::string name;
  std::string url;
  int historyMinutes = 0;
};

struct PrefMapObject
{
  std::string name;
  std::string url;
  bool visible = true;
  bool only = false;
  int lineWidth = 1;
  unsigned char r = 255;
  unsigned char g = 255;
  unsigned char b = 255;
  float opacity = 1.0f;
  std::string labelField;
  bool showLabels = false;
};

struct PrefProductObject
{
  std::string sourceName;
  std::string productName;
  std::string subtype;
  bool visible = true;
  bool only = false;
  bool legend = false;
  float opacity = 1.0f;
  int heightLayerIdx = 0;
  int heightLayerStride = 1;
};

struct PrefWindow
{
  std::string name = "#1";
  double latitude = 38.0;
  double longitude = -97.0;
  double viewHeightKm = 2500.0;
  double rotateRad = 0.0;
  double tiltRad = 0.0;
  bool colorKey = true;
  bool autoUpdate = true;
  int syncGroup = -1;
  bool showEarth = true;
  bool flatProjection = true;
  bool show2DTable = false;
  float tableSplitFrac = 0.5f;
  bool showTableTracker = true;
  float tableTrackerOpacity = 1.0f;
  int tableTrackMode = 0; // 0=Mouse, 1=Location, 2=Camera
  double tablePinLat = 0.0;
  double tablePinLon = 0.0;
  bool showTitleBar = true;
  bool showLoopBar = false;
  bool showReadout = true;
  bool showStatusText = true;
  bool showCompass = true;
  bool showLegend = false;
  bool showLatLonGrid = false;
  int selectedOverlayIdx = 0;
  bool showVerticalSlice = false;
  bool showCappiView = false;
  bool showPpiView = false;
  bool showVolumeDebug = false;
  bool showSliceLine = false;
  bool showWorldVSlice = false;
  bool showWorldCappi = false;
  bool vsliceDepthIntersect = true;
  bool showVSliceLayerOverlay = true;
  float worldVSliceOpacity = 1.0f;
  float worldCappiOpacity = 1.0f;
  bool slicePinProduct = false;
  std::string slicePinnedSource;
  std::string slicePinnedProduct;
  int selectedProductIdx = -1;
  std::vector<PrefMapObject> maps;
  std::vector<std::string> overlayOrder;
  std::vector<PrefProductObject> products;
};

struct MapCatalogEntry
{
  std::string type;     // "earth", "shp", "point", "dem"
  std::string name;
  std::string location; // original location from maps.xml
  std::string resolvedPath;
  unsigned char r = 255;
  unsigned char g = 255;
  unsigned char b = 255;
};

enum class ReadoutMode : int
{
  SelectedSourceProduct = 0,
  SelectedSourceAll = 1,
  AllSourceProduct = 2
};

enum class CameraSyncMode : int
{
  None = 0,
  FullCamera = 1,
  LatLonOnly = 2,
  HeightOnly = 3,
  LatLonHeight = 4
};

struct SyncGroupPrefs
{
  int howToSyncCamera = 1; // syncgroup/groupNN/howToSyncCamera (0=None, 1=Full, 2=LatLon, 3=Height, 4=LatLonHeight)
  bool syncTime = true;    // syncgroup/groupNN/time
  bool syncSubtype = true; // syncgroup/groupNN/subtype (same source)
  bool syncSources = false;// syncgroup/groupNN/sources (all sources)
  bool syncCursor = true;  // syncgroup/groupNN/cursor (hover readout & 2D table mouse tracking)
};

struct DisplayPrefs
{
  int fontSize = 16;                // display/font-size (10..24; overlay text size)
  int heightScale = 1;              // display/height-scale (1..20)
  bool showTitleViews = true;       // display/show-title-views
  bool useLodForIcons = true;       // display/use-lod-for-icons
  bool openglUseShaders = true;     // display/opengl/use-shaders
  bool openglUseCompression = false;// display/opengl/use-compression
  bool openglUseTriangles = false;  // display/opengl/use-triangles

  // Modern RGUI display & navigation defaults
  float earthBrightness = 1.0f;       // display/earth-brightness (0.15..1.0)
  unsigned char bgColorR = 0;         // display/bg-color
  unsigned char bgColorG = 0;
  unsigned char bgColorB = 0;
  bool showActivePaneBorder = true;   // display/show-active-pane-border
  float activePaneBorderWidth = 2.0f; // display/active-pane-border-width (1..4)
  unsigned char activeBorderR = 210;  // display/active-pane-border-color
  unsigned char activeBorderG = 35;
  unsigned char activeBorderB = 35;
  int colorKeyPosition = 0;           // display/colorkey-position (0=Top, 1=Bottom, 2=Left, 3=Right)
  int colorKeyHeight = 24;            // display/colorkey-height (18..40)
  bool defaultFlatProjection = true;  // display/default-flat-projection
  bool defaultShowEarth = true;       // display/default-show-earth
  bool defaultShowColorKey = true;    // display/default-show-colorkey
  bool defaultShowReadout = true;     // display/default-show-readout
  bool defaultAutoUpdate = true;      // display/default-auto-update
  double defaultHomeLat = 38.0;       // display/default-home-lat (-89..89)
  double defaultHomeLon = -97.0;      // display/default-home-lon (-180..180)
  double defaultHomeHeightKm = 2500.0;// display/default-home-height-km (10..25000)
  float defaultProductOpacity = 1.0f; // display/default-product-opacity (0.1..1.0)
  float zoomWheelSpeed = 1.0f;        // display/zoom-wheel-speed (0.25..3.0)
  bool invertZoomWheel = false;       // display/invert-zoom-wheel
  bool vsync = true;                  // display/vsync
  bool showSpaceBackdrop = true;      // display/show-space-backdrop
  bool showSpaceSatellites = false;   // display/show-space-satellites
  int compassMode = 0;                // display/compass-mode (0=While Moving, 1=Always Visible)
  float compassScale = 1.0f;          // display/compass-scale (0.5..2.5)
};

struct LegendPrefs
{
  float gridGapKm = 50.0f;          // display/legends/grid-gap (2..1000)
  int lineSize = 1;                 // display/legends/line-size (1..5)
  unsigned char colorR = 255;       // display/legends/line-color
  unsigned char colorG = 255;
  unsigned char colorB = 255;
  unsigned char colorA = 255;
  bool showLabels = true;
};

struct LatLonGridPrefs
{
  int spacingMode = 0;        // display/llggrid/spacing-mode (0=Equal Divisions, 1=Degree Step)
  int divisions = 10;         // display/llggrid/divisions (1..40)
  float stepDeg = 1.0f;       // display/llggrid/step-deg (0.05..30.0)
  int lineSize = 1;           // display/llggrid/line-size (1..5)
  unsigned char colorR = 255; // display/llggrid/line-color
  unsigned char colorG = 255;
  unsigned char colorB = 255;
  unsigned char colorA = 255;
  bool showLabels = true;     // display/llggrid/show-labels
};

struct StatusTextPrefs
{
  int type = 1;                                         // display/statustext/type (1=single, 2=per visible product)
  std::string windowPattern = "%s %t %p %e %dt";        // display/statustext/window-pattern
  bool overrideSnapshot = true;                         // display/statustext/override-snapshot
  std::string snapshotPattern = "%s %p %e %ut";         // display/statustext/snapshot-pattern
  std::string toolbarPattern = "Simtime: %nt";          // display/statustext/toolbar-pattern
};

struct LoopPrefs
{
  int millisecPerFrame = 500; // loop/millisec-per-frame (50..3000)
  int minPerFrame = 3;        // loop/min-per-frame (1..100)
  int numberOfFrames = 10;    // loop/number-of-frames (2..100)
  int firstDwellSec = 0;      // loop/number-of-first-dwell (0..25)
  int endDwellSec = 1;        // loop/number-of-end-dwell (0..25)
  int timeMinutes = 30;       // loop/time-minutes
  int type = 0;               // loop/type (0=Default forward, 1=Rock)
};

struct DataResPrefs
{
  int sliceMinResolution = 40;      // data/slice/min-resolution (1..200)
  float vsliceLastHeightKm = 20.0f; // data/slice/vertical/last-set-height-km
  float cappiLastHeightKm = 2.0f;   // data/slice/cappi/last-set-height-km
  int volumeSampleGridRes = 60;     // data/volume/sample-grid-resolution (1..100)
  int volumeDragRes = 10;           // data/volume/drag-resolution (1..20)
  int radialSetRadialsPerDeg = 10;  // data/radialset/radials-per-degree (1..15)
};

struct SliceProbePrefs
{
  bool hasLine = false;
  double startLat = 0.0;
  double startLon = 0.0;
  double endLat = 0.0;
  double endLon = 0.0;
  bool interpolate = true;
  bool transparent = false;
  bool useVirtualVolume = true;
  bool applySrm = false;
  float srmDirectionDeg = 0.0f;
  float srmSpeedMs = 0.0f;
};

struct SnapshotPrefs
{
  std::string directory;                                // path/snapshot-directory
  std::string filenamePattern = "w2image-%p-%t-%c.png"; // snapshot/filename
  bool customSize = false;                              // snapshot/customsize
  int width = 500;                                      // snapshot/width (100..8192)
  int height = 500;                                     // snapshot/height (100..8192)
  bool autoOpen = false;                                // snapshot/autoopen
  std::string viewerProgram = "eog";                    // snapshot/program
  bool offscreen = false;                               // snapshot/offscreen
};

struct CachePrefs
{
  int productCacheSize = 50;  // cache/size (0..1000)
  int vsliceCacheSize = 20;   // cache/vslice-size (0..1000)
  int maxDiskMegs = 50;       // cache/max-disk-megs (1..10000)
  std::string cacheDirectory; // path/cache-directory
};

struct PathPrefs
{
  std::string remoteSourceListUrl = "http://vmrms-ark/status.xml"; // path/remote-sourcelist-url
};

struct DebugPrefs
{
  bool whineOnLag = false;          // debug/notifications/whine-on-lag
  int whineAfterSeconds = 1;        // debug/notifications/whine-after-seconds (0..100)
  bool experimentalFeatures = false;// debug/experimental-features
};

struct GuiPrefs
{
  int fontSize = 14;         // ui/font-size (10..24 px -> ImGuiStyle::FontSizeBase)
  float displayScale = 1.0f; // ui/scale (0.75..2.00 -> ImGuiStyle::FontScaleMain + ScaleAllSizes)
  int fontFamily = 0;        // ui/font-family (0=ProggyVector, 1=ProggyClean, 2+=system TTF)
  int theme = 0;             // ui/theme (0=Dark, 1=Classic, 2=Light, 3=OU Slate Dark; see rgThemes.h)
  float frameRounding = 3.0f;// ui/frame-rounding (0..8)
  bool compactLayout = false;// ui/compact
  bool confirmOnExit = true; // ui/confirm-on-exit
  bool showFpsOverlay = false;// ui/show-fps-overlay
  float sourcePollIntervalSec = 5.0f; // ui/source-poll-interval-sec (0.5..300.0)
};

struct ReadoutPrefs
{
  bool showRaw = true;           // readout/rawData
  bool showLatLon = false;       // readout/lat_lon
  bool showAzRan = true;         // readout/az_ran
  bool showHtSurface = false;    // readout/ht_surf (MSL)
  bool showHtRadar = true;       // readout/ht_radar (ARL)
  bool englishUnits = true;      // readout/is_english_units (true: Kft/nmi, false: km)
  int displayMode = 0;           // readout/mode (0=single, 1=selected source all, 2=all)
  bool showCrosshair = true;     // readout/show-crosshair
  int crosshairSizePx = 6;       // readout/crosshair-size (3..16)
  unsigned char crosshairR = 255;// readout/crosshair-color
  unsigned char crosshairG = 255;
  unsigned char crosshairB = 255;
  float boxBgOpacity = 0.20f;    // readout/box-bg-opacity (0.20..1.0; shared with Status Text)
  int placement = 0;             // readout/placement (0=Follow Cursor, 1=Top-Left, 2=Top-Right, 3=Bottom-Left, 4=Bottom-Right)
};

struct PrefCameraBookmark
{
  std::string name;
  double latitude = 38.0;
  double longitude = -97.0;
  double viewHeightKm = 2500.0;
  double rotateRad = 0.0;
  double tiltRad = 0.0;
  bool flatProjection = true;
};

struct PrefState
{
  std::string configFilePath;
  std::vector<PrefSource> sources;
  std::vector<PrefWindow> windows;
  std::vector<PrefCameraBookmark> cameraBookmarks;
  int layoutMode = 0;            // 0=RightC, 1=Right, 2=Tile, 3=TileC (matches wg_LayoutManager::LayoutType)
  int layoutThumbWidth = 210;    // bar1 (left thumbnail width px)
  int layoutControlHeight = 250; // bar2 (control panel height px)
  bool hasWindowGeom = false;
  int windowX = 0;
  int windowY = 0;
  int windowWidth = 1400;
  int windowHeight = 950;
  bool fullscreen = false;
  bool showToolbar = true;
  int controlTab = 0;
  int selectedViewIdx = 0;

  std::array<SyncGroupPrefs, 10> syncGroups;
  DisplayPrefs display;
  LegendPrefs legend;
  LatLonGridPrefs llgGrid;
  StatusTextPrefs statusText;
  LoopPrefs loop;
  DataResPrefs dataRes;
  SliceProbePrefs sliceProbe;
  SnapshotPrefs snapshot;
  CachePrefs cache;
  PathPrefs paths;
  DebugPrefs debug;
  GuiPrefs gui;
  ReadoutPrefs readout;

  std::string preservedOptionsXml;
};

} // namespace w2sdl
