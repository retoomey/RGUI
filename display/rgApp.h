#pragma once

#include "rgAboutDialog.h"
#include "rgBackend.h"
#include "rgCamera.h"
#include "rgDataManager.h"
#include "rgIcons.h"
#include "rgPicking.h"
#include "rgPrefs.h"
#include "rgPrefsDialog.h"
#include "rgRenderer.h"
#include "rgSnapshot.h"
#include "rgTypes.h"
#include "rgIsosurface.h"
#include "rgDataTable.h"
#include "rgTimeHeight.h"
#include "rgVSlice.h"
#include "rgVSliceExport.h"

#include <SDL.h>
#include "imgui.h"
#include <array>
#include <cctype>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace w2sdl
{

enum class NavKind
{
  Time,
  SubUp,
  SubUpLatest,
  SubDown,
  SubDownLatest,
  SubBase,
  SubBaseLatest,
  SubMatch
};

enum class LayoutMode : int
{
  RightC = 0,
  Right = 1,
  Tile = 2,
  TileC = 3
};

enum class SubTimeSnapMode : uint8_t
{
  Nearest = 0,
  FirstAfterOrStart,
  LastBeforeOrEnd,
  End
};

struct TimeHeightStepInfo
{
  bool active = false;
  int curIdx = 0;
  int count = 0;
  int stride = 1;
  RgTime curSubTime;
  bool canPrev = false;
  bool prevIsFileRollover = false;
  RgTime prevDisplayTime;
  bool canNext = false;
  bool nextIsFileRollover = false;
  RgTime nextDisplayTime;
  bool canLatest = false;
  bool latestIsFileJump = false;
  RgTime latestDisplayTime;
};

struct ProductLayer
{
  std::string sourceName;
  std::string productName;
  std::string subtype;
  RgTime currentTime;
  RecordEntry currentRecord;
  bool hasRecord = false;
  bool visible = true;
  bool only = false;
  float opacity = 1.0f;
  RgTimeDuration expiryInterval = RgTimeDuration::Minutes(15);
  bool wantsGeoX = true;
  bool amLatestGeoX = false;
  bool anotherIsExclusive = false;
  bool sourceSelected = false;
  bool productSelected = false;
  uint64_t selectSeq = 0;
  bool pendingCenterCamera = false;
  int heightLayerIdx = 0;
  int heightLayerStride = 1;
  bool hasTargetHeightKm = false;
  double targetHeightKm = 0.0;
  int subTimeIdx = 0;
  int subTimeStride = 1;
  bool hasTargetSubTime = false;
  RgTime targetSubTime;
  uint64_t lastSubTimeProductGen = 0;
  SubTimeSnapMode subTimeSnapMode = SubTimeSnapMode::Nearest;
  bool pendingSyncSubTimeOnLoad = false;
};

struct BaseMapState
{
  std::string name = "Earth";
  std::string url;
  bool visible = true;
};

struct ShapefileOverlay
{
  std::string name;
  std::string url;
  bool visible = true;
  bool only = false;
  int lineWidth = 1;
  float r = 1.0f;
  float g = 1.0f;
  float b = 1.0f;
  float opacity = 1.0f;
  std::string labelField;
  bool showLabels = false;
};

enum class MapLayerKind : int
{
  PolarLegend = 0,
  GridLegend = 1,
  Products = 2,
  Shapefile = 3,
  BaseMap = 4
};

struct WorldOverlayLayer
{
  MapLayerKind kind = MapLayerKind::Shapefile;
  ShapefileOverlay shapefile;
};

enum class TableTrackMode : int
{
  Mouse = 0,
  Location = 1,
  Camera = 2
};

struct Table2DState
{
  double scrollX = 0.0;
  double scrollY = 0.0;
  bool hasTrackedCell = false;
  size_t trackedRow = 0;
  size_t trackedCol = 0;
  double trackedRowF = 0.5;
  double trackedColF = 0.5;
  bool dragging = false;
  bool hasVisibleRange = false;
  size_t firstRow = 0;
  size_t lastRowPlus1 = 0;
  size_t firstCol = 0;
  size_t lastColPlus1 = 0;
  uint64_t lastProductGen = 0;
  bool initializedView = false;
  TableTrackMode trackMode = TableTrackMode::Mouse;
  bool hasPinLocation = false;
  double pinLat = 0.0;
  double pinLon = 0.0;
  bool hasSyncedTarget = false;
  TableTrackMode lastSyncedMode = TableTrackMode::Mouse;
  uint64_t lastSyncedGen = 0;
  double lastSyncedLat = 0.0;
  double lastSyncedLon = 0.0;
  double lastSyncedDataW = 0.0;
  double lastSyncedDataH = 0.0;
  float lastSyncedCellW = 0.0f;
  float lastSyncedCellH = 0.0f;
  float fontScale = 1.0f;
  bool lightTheme = false;
  SliceRect2f lastViewRect;
  SliceRect2f lastTableRect;
};

struct Table2DCsvExportOptions
{
  int regionMode = 0;               // 0 = Visible Window, 1 = Centered on Tracked Cell, 2 = Full Grid
  int centerRows = 15;
  int centerCols = 11;
  bool includeMetadataHeader = false;
  int missingMode = 0;              // 0 = Empty, 1 = NaN, 2 = -99900
  bool useDisplayUnits = true;
};

struct Table2DPngExportOptions
{
  int regionMode = 0;               // 0 = Visible Window, 1 = Centered on Tracked Cell
  int centerRows = 15;
  int centerCols = 11;
  float fontScale = 1.0f;
  int cellPadX = 6;
  int cellPadY = 4;
  bool lightTheme = false;
  bool includeTitle = true;
  bool includeHeaders = true;
  bool includeGridLines = true;
  bool highlightTrackedCell = true;
  bool previewScroll1to1 = false;
  std::string customTitle;
};

struct Table2DMetrics
{
  float cellW = 64.0f;
  float cellH = 18.0f;
  float leftHeaderW = 68.0f;
  float topHeaderH = 18.0f;
};

float table2DToolbarHeight();
Table2DMetrics computeTable2DMetrics(float fontScale = 1.0f);
void resolveTable2DWindow(const Table2DState& tbl, size_t numRows, size_t numCols,
                          int regionMode, int centerRows, int centerCols,
                          size_t& outR0, size_t& outR1, size_t& outC0, size_t& outC1);
void centerTableOnCell(Table2DState& tbl, size_t row, size_t col,
                       size_t numRows, size_t numCols,
                       const Table2DMetrics& m, double dataW, double dataH);
void centerTableOnFracCell(Table2DState& tbl, double rowF, double colF,
                           size_t numRows, size_t numCols,
                           const Table2DMetrics& m, double dataW, double dataH);

inline bool isEarthUrl(const std::string& url)
{
  const std::string suffix = ".ppm";
  if (url.size() < suffix.size()) return false;
  const size_t off = url.size() - suffix.size();
  for (size_t i = 0; i < suffix.size(); ++i) {
    char a = static_cast<char>(std::tolower(static_cast<unsigned char>(url[off + i])));
    if (a != suffix[i]) return false;
  }
  return true;
}

inline ImVec4 colorToImVec4(const RgColor& c)
{
  float r = c.r / 255.0f;
  float g = c.g / 255.0f;
  float b = c.b / 255.0f;
  // Blend toward white so dark GTK-era product colors (like pure blue 0,0,255) stay crisp on dark theme
  const float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
  if (lum < 0.45f) {
    r = 0.65f * r + 0.35f;
    g = 0.65f * g + 0.35f;
    b = 0.65f * b + 0.35f;
  }
  return ImVec4(r, g, b, c.a / 255.0f);
}

struct DisplayPane
{
  int id = 0;
  std::string title;
  bool open = true;
  wg_Camera camera;
  PaneFBO fbo;

  std::vector<ProductLayer> products;
  int selectedProductIdx = -1;

  BaseMapState baseMap;
  std::vector<WorldOverlayLayer> overlays;
  int selectedOverlayIdx = 0;
  PaneSliceState slice;
  IsoBoxState iso;
  IsoGPU isoGpu;
  PaneFBO isoChartFbo;
  TimeHeightState timeHeight;
  TimeHeightGPU timeHeightGpu;
  DataTableState dataTable;

  bool showColorKey = true;
  bool show2DTable = false;
  float tableSplitFrac = 0.5f;
  bool showTableTracker = true;
  float tableTrackerOpacity = 1.0f;
  Table2DState table2D;
  bool showTitleBar = true;
  bool showLoopBar = false;
  bool showReadout = true;
  bool showStatusText = true;
  bool showCompass = true;
  bool compassMoving = false;
  float compassHoldSec = 0.0f;
  bool showLegend = false;
  bool showLatLonGrid = false;
  bool flatProjection = false;
  bool autoUpdate = true;
  bool hasSimTime = false;
  RgTime simTime;
  int syncGroup = -1;
  uint64_t nextSelectSeq = 0;

  // Marker state
  bool hasMarker = false;
  double markerLat = 0.0;
  double markerLon = 0.0;
  RgTime markerTime;
  bool hasMarkerVector = false;
  std::string markerVectorLabel;
  double markerVecEndLat = 0.0;
  double markerVecEndLon = 0.0;

  // Last rendered content rect (ImGui screen coords, used for Take Snapshot...)
  ImVec2 lastContentMin = ImVec2(0.0f, 0.0f);
  ImVec2 lastContentMax = ImVec2(0.0f, 0.0f);

  // Loop playback state
  bool looping = false;
  double loopAccumSec = 0.0;
  double loopIntervalSec = 0.35;
  int loopDirection = 1;
  int loopFrameIndex = -1;
};

struct SourceTabState
{
  std::string selectedProduct;
  std::string selectedCategory;
  std::string selectedTimeStr;
  float col1Frac = 0.25f;
  float col2Frac = 0.48f;
  uint64_t appliedLayoutGen = 0;
};

struct UiLayoutMetrics
{
  uint64_t generation = 0;
  float fontSize = 14.0f;
  float textScale = 1.0f;
  float frameH = 20.0f;
  float frameHWithSp = 24.0f;
  float lineH = 14.0f;

  // Control Panel outer & tab rail
  float tabRailW = 88.0f;
  float tabBtnH = 26.0f;
  float statusBarH = 26.0f;
  float statusBarPadX = 6.0f;
  float statusBarPadY = 4.0f;

  // Products / Views SRM inputs
  float prodActionsW = 100.0f;
  float prodListW = 175.0f;
  float navBtnH = 32.0f;
  float vsliceInputW = 54.0f;

  // World tab
  float camInputW = 160.0f;

  // Overlays & Views tabs
  float overlayListW = 210.0f;

  // Sources tab
  float srcActionsW = 105.0f;
  float srcHistBtnW = 76.0f;
  float srcTopBarH = 24.0f;
  float srcSplitterW = 6.0f;
  float srcMinTableW = 90.0f;
  float srcCatColW = 90.0f;

  // Control Panel sizing
  float controlPanelMinH = 220.0f;
  float controlPanelRecH = 250.0f;
  float controlPanelMinW = 520.0f;
};

class wg_App
{
public:
  wg_App(SDL_Window* window,
         IDataBackend& backend,
         IPlatform& platform,
         const std::string& customPrefPath,
         double pollIntervalSec);
  ~wg_App();

  void setAvailableFonts(std::vector<GuiFontChoice> fonts) { myGuiFonts = std::move(fonts); }
  bool init();
  void shutdown();

  static bool shouldSuppressImGuiEvent(const SDL_Event& ev);
  void handleSDLEvent(const SDL_Event& ev);
  void update(double dtSec, double rawDtSec = -1.0);
  void renderUI();
  void renderOffscreenPanes();
  void processPendingSnapshot(int fbW, int fbH, float dpiScale);
  void requestClosePrompt();

  bool shouldQuit() const { return myShouldQuit; }

private:
  static constexpr int kNumSyncGroups = 10;
  static constexpr double kFlatTiltThresholdRad = 0.005;

  void loadFromPrefs();
  void applyWindowGeometryFromPrefs(const PrefState& prefs);
  void captureNonFullscreenWindowGeom();
  PrefState buildPrefState() const;
  bool savePrefs();

  void applyGuiStyleIfDirty();
  void recomputeUiLayoutMetrics();
  void relayoutForFontChange(ImGuiID dockspaceId, const ImVec2& dockSize);
  float toolbarHeightPx() const;
  void clearProductCacheSafe();
  void clearColorMapsSafe();

  static bool layoutShowsControls(LayoutMode mode);
  static std::string paneWindowId(const DisplayPane& pane);
  static std::string paneWindowTitle(const DisplayPane& pane);

  void addNewPane(bool copyFromPrimary = true);
  void setLayoutMode(LayoutMode mode);
  void setControlPanelVisible(bool visible);
  void setMainWindow(size_t paneIdx);
  void closePane(size_t paneIdx);
  void rebuildDockLayout(ImGuiID dockspaceId, const ImVec2& dockSize);
  DisplayPane* activePane();
  const DisplayPane* activePane() const;

  void addProductToPane(DisplayPane& pane, const std::string& sourceName,
                        const std::string& productName, const std::string& preferredSubtype);
  void showProductInPane(DisplayPane& pane, const std::string& sourceName,
                         const std::string& productName, const std::string& category,
                         const std::string& timeStr);
  void removeSourceProductsFromPanes(const std::string& sourceName);
  void releaseSourceRecordsInPanes(const std::string& sourceName);
  void rebindSourceProductsInPanes(const std::string& sourceName);
  void validateSourceTabSelections(const std::string& sourceName);
  bool reconnectSourceSafe(const std::string& sourceName);
  bool setSourceHistorySafe(const std::string& sourceName, int historyMinutes);
  void setLayerRecord(ProductLayer& layer, const RecordEntry& target);
  void selectProductInPane(DisplayPane& pane, int idx);
  void setProductOnly(DisplayPane& pane, int idx, bool exclusive);
  bool shouldProductShow(const DisplayPane& pane, size_t idx) const;
  void gotoRecord(DisplayPane& pane, int layerIdx, const RecordEntry& target, NavKind kind = NavKind::Time);
  void stepSelectedLayerTime(DisplayPane& pane, int dir);     // -1 prev, +1 next, 999 latest
  void stepSelectedLayerSubtype(DisplayPane& pane, int dir);  // -1 down, +1 up, -999 base
  RgTime effectivePaneSimTime(const DisplayPane& pane) const;
  void syncPaneToSelectedLayer(DisplayPane& pane);
  void centerCameraOnProduct(DisplayPane& pane, ProductLayer& layer);
  void jumpToProductCenter(DisplayPane& pane, int layerIdx);
  SliceProbe& sliceProbeForPane(const DisplayPane& pane);
  const SliceProbe& sliceProbeForPane(const DisplayPane& pane) const;
  void retirePaneSliceResources(DisplayPane& pane);
  void setPaneShowVerticalSlice(DisplayPane& pane, bool show);
  void setPaneShowCappiView(DisplayPane& pane, bool show);
  void setPaneShowIsosurface(DisplayPane& pane, bool show);
  void fitIsoBoxToView(DisplayPane& pane);
  void fitIsoBoxToVSlice(DisplayPane& pane);
  void fitIsoBoxToVolume(DisplayPane& pane);
  void pinPaneToolsProduct(DisplayPane& pane, const std::string& sourceName,
                           const std::string& productName);
  void unpinPaneToolsProduct(DisplayPane& pane);
  bool isPaneToolsPinnedTo(const DisplayPane& pane, const ProductLayer& layer) const;
  const ProductLayer* resolvePaneSliceTarget(const DisplayPane& pane) const;
  const LoadedProduct* resolvePaneLegendProduct(const DisplayPane& pane);
  const LoadedProduct* resolvePaneLatLonGridProduct(const DisplayPane& pane, int* outHeightLayerIdx = nullptr);
  void setLayerHeightIndex(DisplayPane& pane, int layerIdx, int newHeightIdx, bool propagateToGroup);
  void syncGroupHeightLayer(const DisplayPane& sourcePane, double heightKm, const std::string& sourceName);
  void syncLayerSubTimeToLoaded(ProductLayer& layer, const LoadedProduct* lp) const;
  TimeHeightStepInfo computeTimeHeightStepInfo(const ProductLayer& layer, const NavInfo& nav) const;
  void gotoTimeHeightFile(DisplayPane& pane, int layerIdx, const RecordEntry& targetRec,
                          SubTimeSnapMode snapMode, const RgTime& refTime);
  void setLayerSubTimeIndex(DisplayPane& pane, int layerIdx, int newSubIdx,
                            bool syncOtherProducts, bool propagateToGroup);
  SliceSupportStatus evaluateProductSliceSupport(const ProductLayer& layer, std::string& outDetail) const;
  void updatePaneSliceVolumeAndBuffers(DisplayPane& pane, double dtSec);
  void syncOtherCameras(const DisplayPane& sourcePane);
  void notifyPaneCompassMoving(DisplayPane& pane, bool isDrag, float holdSec = 0.35f);
  void setPaneFlatProjection(DisplayPane& pane, bool flat);
  void checkAutoExitFlatOnTilt(DisplayPane& pane);
  void selectCameraBookmark(int idx);
  bool saveCameraBookmark(const DisplayPane& pane, const std::string& rawName);
  bool removeCameraBookmark(int idx);
  bool moveCameraBookmark(int idx, int delta);
  void applyCameraBookmark(DisplayPane& pane, const PrefCameraBookmark& bm);
  void setPaneSyncGroup(DisplayPane& pane, int groupId);
  void setPaneShowReadout(DisplayPane& pane, bool enabled);
  void setPaneSimTime(DisplayPane& pane, const RgTime& targetTime, bool propagateToGroup);
  void syncGroupTime(const DisplayPane& sourcePane);
  void syncGroupSubtype(const DisplayPane& sourcePane, const std::string& subtype, const std::string& sourceName);
  std::string formatStatusPattern(const std::string& pattern, const DisplayPane& pane,
                                  const ProductLayer* layer, const LoadedProduct* loaded) const;
  std::string calcDefaultSnapshotPath(const DisplayPane& pane) const;
  std::string calcDefaultVSliceExportPath(const DisplayPane& pane, const char* ext) const;
  std::string calcDefaultToolExportPath(const DisplayPane& pane, const char* prefix, const char* ext) const;
  VSliceHighlight computePaneVSliceHighlight(const DisplayPane& pane,
                                             std::string* outLabel = nullptr) const;
  void openVSlicePngExportModal(const DisplayPane& pane);
  void openVSlicePythonExportModal(const DisplayPane& pane);
  bool executeVSlicePythonExport(const DisplayPane& pane, const std::string& path,
                                 std::string& outError);
  void openIsoPngExportModal(const DisplayPane& pane);
  void openIsoPythonExportModal(const DisplayPane& pane);
  bool executeIsoPythonExport(const DisplayPane& pane, const std::string& path,
                              std::string& outError);
  std::string calcDefaultTimeHeightExportPath(const DisplayPane& pane, const char* ext) const;
  void openTimeHeightPngExportModal(const DisplayPane& pane);
  void openTimeHeightPythonExportModal(const DisplayPane& pane);
  bool executeTimeHeightPythonExport(const DisplayPane& pane, const std::string& path,
                                     std::string& outError);
  void drawPaneContextMenu(DisplayPane& pane, size_t paneIdx, int& pendingSwapIdx);

  void drawMainMenuBar();
  void drawToolbar();
  void drawStatusToast();
  void drawFpsOverlay();
  void drawDockSpaceAndPanes();
  void drawPaneColorKey(ImDrawList* dl, const ImVec2& minPt, const ImVec2& maxPt,
                        const RgColorMap& cm);
  float calcPaneColorKeyVerticalWidth(const RgColorMap& cm, float stripW) const;
  void drawPaneColorKeyVertical(ImDrawList* dl, const ImVec2& minPt, const ImVec2& maxPt,
                                const RgColorMap& cm, float stripW);
  void drawOutlinedText(ImDrawList* dl, const ImVec2& pos, ImU32 color, const char* text);
  void drawPaneTable2D(DisplayPane& pane, const LoadedProduct* loaded, int heightLayerIdx,
                       const ImVec2& minPt, const ImVec2& maxPt, bool& wantActivatePane);
  void openTable2DCsvExportModal(const DisplayPane& pane);
  void openTable2DPngExportModal(const DisplayPane& pane);
  void openTable2DPythonExportModal(const DisplayPane& pane);
  bool executeTable2DCsvExport(const DisplayPane& pane, const std::string& path,
                               std::string& outError);
  bool executeTable2DPngExport(const DisplayPane& pane, const std::string& path,
                               std::string& outError);
  bool executeTable2DPythonExport(const DisplayPane& pane, const std::string& path,
                                  std::string& outError);
  void drawTable2DPngPreview(const DisplayPane& pane, const LoadedProduct& loaded,
                             int heightLayerIdx, const ProductLayer* layer,
                             const ImVec2& previewSize,
                             int& outFullW, int& outFullH,
                             size_t& outRows, size_t& outCols);
  const LoadedProduct* findPaneTableProduct(const DisplayPane& pane,
                                            const ProductLayer** outLayer = nullptr);
  const LoadedProduct* findPaneTimeHeightProduct(const DisplayPane& pane,
                                                 const ProductLayer** outLayer = nullptr,
                                                 int* outLayerIdx = nullptr);
  void drawTimeHeightSubView(DisplayPane& pane,
                             const LoadedProduct& loaded,
                             ProductLayer& layer,
                             int layerIdx,
                             const ImVec2& vMin, const ImVec2& vMax,
                             bool& wantActivatePane);
  const LoadedProduct* findPaneDataTableProduct(const DisplayPane& pane,
                                                const ProductLayer** outLayer = nullptr);
  void drawDataTableSubView(DisplayPane& pane,
                            const LoadedProduct& loaded,
                            const ProductLayer& layer,
                            const ImVec2& vMin, const ImVec2& vMax,
                            bool& wantActivatePane);
  void drawDataTableMapOverlay(DisplayPane& pane, ImDrawList* dl,
                               const ImVec2& imgPos, const ImVec2& imgSize,
                               double aspect, bool mapHovered, bool anyCameraDrag);
  bool exportDataTableCsv(const DisplayPane& pane,
                          const LoadedProduct& loaded,
                          const ProductLayer& layer);
  bool buildDataTableCellTrend(const DisplayPane& pane,
                               const LoadedProduct& loaded,
                               const ProductLayer& layer,
                               DataTableTrendSeries& outSeries);
  std::string calcDefaultTrendExportPath(const DisplayPane& pane, const char* ext) const;
  void openDataTableTrendPngExportModal(const DisplayPane& pane);
  void openDataTableTrendPythonExportModal(const DisplayPane& pane);
  bool executeDataTableTrendPythonExport(const DisplayPane& pane, const std::string& path,
                                         std::string& outError);
  void seedTablePinLocation(DisplayPane& pane);

  void drawPaneFloatingReadout(const DisplayPane& pane, ImDrawList* dl,
                               const ImVec2& imgPos, const ImVec2& imgSize,
                               double aspect, const ReadoutPoint3D& targetPt,
                               float bottomRightInsetY = 0.0f);
  void drawSingleSampleFloatingReadout(ImDrawList* dl, const ImVec2& clipMin, const ImVec2& clipMax,
                                       const ImVec2& screenPt, const char* prefix,
                                       const ReadoutPoint3D& pt, const ProductReadoutSample& sample);

  void drawLeftSubViewColumn(DisplayPane& pane,
                             const LoadedProduct* tableLoaded,
                             int tableHeightLayerIdx,
                             const ImVec2& minPt, const ImVec2& maxPt,
                             bool& wantActivatePane,
                             ReadoutPoint3D& outHoverWorldPt,
                             bool& outHasLocalReadout,
                             ImVec2& outLocalScreenPt,
                             ImVec2& outLocalClipMin,
                             ImVec2& outLocalClipMax,
                             std::string& outLocalPrefix,
                             ReadoutPoint3D& outLocalPt,
                             ProductReadoutSample& outLocalSample);
  bool handleVSlice3DWorldInteraction(DisplayPane& pane,
                                      const wg_Camera& cam, bool flatMode,
                                      const ImVec2& imgPos, const ImVec2& imgSize,
                                      double aspect, bool hovered);
  void drawVSlice3DWorldOverlay(const DisplayPane& pane,
                                const wg_Camera& cam, bool flatMode,
                                ImDrawList* dl, const ImVec2& imgPos,
                                const ImVec2& imgSize, double aspect);
  bool handleIsoBox3DWorldInteraction(DisplayPane& pane,
                                      const wg_Camera& cam, bool flatMode,
                                      const ImVec2& imgPos, const ImVec2& imgSize,
                                      double aspect, bool hovered);
  void drawIsoBox3DWorldOverlay(const DisplayPane& pane,
                                const wg_Camera& cam, bool flatMode,
                                ImDrawList* dl, const ImVec2& imgPos,
                                const ImVec2& imgSize, double aspect);

  void drawControlPanel();
  void drawProductsTab(DisplayPane* pane);
  void drawFeaturesTab(DisplayPane* pane);
  void drawFeaturesToolsSubTab(DisplayPane& pane);
  void drawFeaturesHudSubTab(DisplayPane& pane);
  void drawFeaturesMapsSubTab(DisplayPane& pane);
  void drawPolarLegendControls(float propAvail, float ctrlW);
  void drawGridLegendControls(float propAvail, float ctrlW);
  static void normalizeOverlayStack(DisplayPane& pane);
  static int insertNewShapefileOverlay(DisplayPane& pane, ShapefileOverlay ov);
  static bool moveOverlayRow(DisplayPane& pane, int fromIdx, int toIdx);
  void drawShapefileOverlayControls(ShapefileOverlay& ov, float ctrlW,
                                    const char* idPrefix, bool showSourceLine,
                                    bool allowPrefetch = true);
  void drawMapLabelsOverlay(ImDrawList* dl, const std::vector<ShapefileOverlay>& shapefiles,
                            const wg_Camera& cam, ImVec2 imgPos, ImVec2 imgSize,
                            size_t maxLabelsPerMap = 250);
  void drawShapefilePreview2D(const ShapefileOverlay& ov, const ImVec2& size);
  void drawSourcesTab(DisplayPane* pane);
  void drawCameraTab(DisplayPane* pane);

  void drawModals();

  void handleSourcesUpdated(std::vector<RgSourceSnapshot>&& updated);
  void handleCatalogMetadataUpdated();
  void handleProductLoaded(RequestId reqId, const std::string& sourceName,
                           const RecordEntry& entry, bool ok, RgProductData&& data);
  void handleVolumeLoaded(RequestId reqId, bool ok, bool unchanged,
                          RgVolumeLoadResult&& vol);
  void handleEarthTextureLoaded(RequestId reqId, const std::string& mapId,
                                bool ok, RgEarthImage&& img);
  void handleShapefileLoaded(RequestId reqId, const std::string& mapId,
                             bool ok, RgPolylineSet&& polylines);
  void handleShapefileLabelsLoaded(RequestId reqId, const std::string& mapId,
                                   const std::string& fieldName, bool ok,
                                   RgMapLabelSet&& labels);

  struct CachedMapLabelItem
  {
    float lat = 0.0f;
    float lon = 0.0f;
    Vec3d ecef;
    Vec3d unitDir;
    std::string text;
  };
  struct CachedMapLabelSet
  {
    std::vector<CachedMapLabelItem> items;
  };
  const CachedMapLabelSet* getOrRequestMapLabels(const std::string& mapId,
                                                   const std::string& fieldName);
  bool isMapLabelsLoading(const std::string& mapId, const std::string& fieldName) const;

  SDL_Window* myWindow = nullptr;
  IDataBackend& myBackend;
  IPlatform& myPlatform;
  std::string myCustomPrefPath;
  double myPollIntervalSec = 5.0;
  double myPollAccumSec = 0.0;
  float myStipplePhasePx = 0.0f;
  bool myShouldQuit = false;
  bool myFullscreen = false;
  bool myWebNeedsAutoProduct = false;

  wg_DataManager myData;
  wg_VolumeCache myVolumeCache;
  SliceProbe myGlobalSliceProbe;
  wg_Renderer myRenderer;
  wg_IconAtlas myIcons;
  wg_AboutDialog myAboutDialog;
  wg_PrefsDialog myPrefsDialog;
  std::vector<GuiFontChoice> myGuiFonts;
  bool myGuiStyleDirty = true;
  UiLayoutMetrics myUiMetrics;
  uint64_t myUiLayoutGen = 1;
  bool myUiLayoutDirty = true;
  float myLastControlRecH = 0.0f;
  int mySuppressControlHeightCaptureFrames = 0;
  bool myHasAppliedUiLayoutSig = false;
  int myAppliedFontSize = 14;
  float myAppliedDisplayScale = 1.0f;
  int myAppliedFontFamily = 0;
  int myAppliedTheme = -1;
  bool myAppliedCompactLayout = false;
  std::vector<MapCatalogEntry> myMapCatalog;

  std::vector<DisplayPane> myPanes;
  std::vector<PaneFBO> myRetiredFBOs;
  int myActivePaneIdx = 0;
  int myNextPaneNum = 1;

  bool myShowToolbar = true;
  bool myShowControlPanel = true;
  std::array<SyncGroupPrefs, kNumSyncGroups> mySyncGroups;
  DisplayPrefs myDisplayPrefs;
  LegendPrefs myLegendPrefs;
  LatLonGridPrefs myLatLonGridPrefs;
  StatusTextPrefs myStatusTextPrefs;
  LoopPrefs myLoopPrefs;
  DataResPrefs myDataResPrefs;
  SnapshotPrefs mySnapshotPrefs;
  CachePrefs myCachePrefs;
  PathPrefs myPathPrefs;
  DebugPrefs myDebugPrefs;
  GuiPrefs myGuiPrefs;
  ReadoutPrefs myReadoutPrefs;

  LayoutMode myLayoutMode = LayoutMode::RightC;
  int myThumbWidthPx = 210;
  int myControlHeightPx = 250;
  bool myNeedLayout = true;
  int myFocusPaneId = -1;
  int myLastFocusedPaneId = -1;

  int myControlTab = 0; // 0=Products, 1=Features, 2=Sources, 3=Camera
  int myFeaturesSubTab = 0; // 0=Tools, 1=HUD, 2=Maps/Overlays
  int mySelectedViewIdx = 0;
  int mySelectedOverlayItemIdx = 0;
  int myProdTableFocusedPaneId = -1;
  int myProdTableFocusedRow = -1;
  int myOverlayTableFocusedPaneId = -1;
  int myOverlayTableFocusedRow = -1;
  int myOverlayItemTableFocusedRow = -1;
  int myViewTableFocusedRow = -1;
  int myCameraViewTableFocusedRow = -1;
  int mySelectedCameraViewIdx = -1;
  char myCameraViewNameBuf[128] = {};
  std::vector<PrefCameraBookmark> myCameraBookmarks;
  std::string myActiveSourceName;
  std::map<std::string, SourceTabState> mySourceTabStates;

  // Modals & right-click context menu state
  int myRClickPressPaneId = -1;
  bool myRClickDragged = false;
  bool myRClickHasLatLon = false;
  double myRClickLat = 0.0;
  double myRClickLon = 0.0;
  RgTime myRClickSimTime;

  int myContextPaneId = -1;
  bool myContextHasLatLon = false;
  double myContextLat = 0.0;
  double myContextLon = 0.0;
  RgTime myContextSimTime;

  bool myShowAddSourceModal = false;
  bool myShowAddMapModal = false;
  bool myShowHistoryModal = false;
  bool myShowDisconnectConfirm = false;
  bool myShowRemoveConfirm = false;
  bool myShowRemoveAllConfirm = false;
  bool myShowRenameModal = false;
  int myRenamePaneId = -1;
  char myRenameBuf[128] = {};
  bool myShowSnapshotModal = false;
  int mySnapshotPaneId = -1;
  char mySnapshotPathBuf[512] = {};
  std::string mySnapshotError;
  enum class SnapshotRegion : int
  {
    FullPane = 0,
    VSlicePanelFull,
    VSlicePanelNoSlider,
    VSliceDataOnly,
    IsoChartCanvasOnly,
    IsoChartPanelFull,
    TimeHeightChartNoToolbar,
    TimeHeightPanelFull,
    TimeHeightDataOnly,
    DataTableTrendNoToolbar,
    DataTableTrendFull,
    DataTableTrendPlotOnly
  };
  struct PendingSnapshot
  {
    bool active = false;
    int paneId = -1;
    SnapshotRegion region = SnapshotRegion::FullPane;
    bool useCustomSize = false;
    int customW = 0;
    int customH = 0;
    std::string path;
    int framesDelay = 0;
  } myPendingSnapshot;
  enum class ToolPngTarget : int
  {
    VSlice = 0,
    Isosurface = 1,
    TimeHeight = 2,
    DataTableTrend = 3
  };
  ToolPngTarget myToolPngTarget = ToolPngTarget::VSlice;
  bool myShowVSlicePngModal = false;
  int myVSlicePngPaneId = -1;
  char myVSlicePngPathBuf[512] = {};
  int myVSlicePngRegion = 0;
  int myIsoPngRegion = 0;
  int myTimeHeightPngRegion = 0;
  int myTrendPngRegion = 0;
  bool myVSlicePngHideHeightBar = true;
  bool myVSlicePngCustomSize = false;
  int myVSlicePngWidth = 1000;
  int myVSlicePngHeight = 600;
  std::string myVSlicePngError;
  bool myShowVSlicePyModal = false;
  int myVSlicePyPaneId = -1;
  char myVSlicePyPathBuf[512] = {};
  char myVSlicePyTitleBuf[256] = {};
  VSlicePythonExportOptions myVSlicePyOpts;
  std::string myVSlicePyError;
  bool myShowIsoPyModal = false;
  int myIsoPyPaneId = -1;
  char myIsoPyPathBuf[512] = {};
  char myIsoPyTitleBuf[256] = {};
  IsoPythonExportOptions myIsoPyOpts;
  std::string myIsoPyError;
  bool myShowTimeHeightPyModal = false;
  int myTimeHeightPyPaneId = -1;
  char myTimeHeightPyPathBuf[512] = {};
  char myTimeHeightPyTitleBuf[256] = {};
  TimeHeightPythonExportOptions myTimeHeightPyOpts;
  std::string myTimeHeightPyError;
  bool myShowTrendPyModal = false;
  int myTrendPyPaneId = -1;
  char myTrendPyPathBuf[512] = {};
  char myTrendPyTitleBuf[256] = {};
  DataTableTrendPythonExportOptions myTrendPyOpts;
  std::string myTrendPyError;
  bool myShowTable2DCsvModal = false;
  int myTable2DCsvPaneId = -1;
  char myTable2DCsvPathBuf[512] = {};
  Table2DCsvExportOptions myTable2DCsvOpts;
  std::string myTable2DCsvError;
  bool myShowTable2DPngModal = false;
  int myTable2DPngPaneId = -1;
  char myTable2DPngPathBuf[512] = {};
  char myTable2DPngTitleBuf[256] = {};
  Table2DPngExportOptions myTable2DPngOpts;
  std::string myTable2DPngError;
  bool myShowTable2DPyModal = false;
  int myTable2DPyPaneId = -1;
  char myTable2DPyPathBuf[512] = {};
  char myTable2DPyTitleBuf[256] = {};
  Table2DPythonExportOptions myTable2DPyOpts;
  std::string myTable2DPyError;
  bool myShowDeletePaneConfirm = false;
  int myDeletePaneId = -1;
  bool myShowCloseConfirmModal = false;
  std::string myCloseConfirmError;
  std::string myPendingSourceActionName;

  std::string myPreservedOptionsXml;
  int myNonFsWindowX = 0;
  int myNonFsWindowY = 0;
  int myNonFsWindowW = 1400;
  int myNonFsWindowH = 950;
  bool myHasNonFsGeom = false;

  std::string myStatusMessage;
  float myStatusMessageTimer = 0.0f;
  bool myStatusIsError = false;

  char myAddSourceName[128] = {};
  char myAddSourceUrl[512] = {};
  int myAddSourceHistoryMins = 0;
  std::string myAddSourceError;

  int myHistoryEditMinutes = 0;
  char myHistoryCustomBuf[32] = {};

  ShapefileOverlay myAddMapDraft;
  char myCustomMapName[128] = {};
  char myCustomMapPath[512] = {};
  char myMapCatalogFilter[128] = {};
  std::string mySelectedMapFolder; // empty = "All"
  int mySelectedCatalogIdx = -1;
  bool myShowAddMapPreview = true;
  bool myShowAddMapPreviewEarth = false;
  bool myMapPreviewActiveThisFrame = false;
  PaneFBO myMapPreviewFbo;
  wg_Camera myMapPreviewCamera;

  std::unordered_map<std::string, CachedMapLabelSet> myMapLabelCache;
  std::unordered_map<std::string, RequestId> myPendingMapLabelReqs;
  std::unordered_map<std::string, double> myFailedMapLabelUntilSec;
};

} // namespace w2sdl
