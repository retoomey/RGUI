#pragma once

#include "rgCamera.h"
#include "rgDataManager.h"
#include "rgMath.h"
#include "rgRenderer.h"
#include "rgTypes.h"

#include <cmath>
#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace w2sdl
{

class VSliceVolume
{
public:
  virtual ~VSliceVolume() = default;
  virtual double sample(double latDeg, double lonDeg, double heightKm, bool interpolate) const = 0;
  virtual double maxVolumeKmHeight() const = 0;
};

enum class VSliceMode
{
  StartLine,
  LineFinished
};

enum class VSliceControlHandle
{
  None = -1,
  Start = 0,
  Rotate1 = 1,
  Middle = 2,
  Rotate2 = 3,
  End = 4
};

enum class SliceSupportStatus
{
  NoProduct = 0,
  Loading,
  Unsupported,
  Supported
};

bool isVelocityProductName(const std::string& productName);

struct VSliceHighlight
{
  enum class Kind : int { None = 0, ConstantHeight, RadialTilt };
  Kind kind = Kind::None;
  double heightKm = -1.0;      // ConstantHeight
  RgLLH radarLoc;              // RadialTilt
  double elevationDeg = 0.0;   // RadialTilt
  double minRangeKm = 0.0;     // RadialTilt
  double maxRangeKm = 0.0;     // RadialTilt

  bool approxEqual(const VSliceHighlight& o) const
  {
    if (kind != o.kind) return false;
    if (kind == Kind::None) return true;
    if (kind == Kind::ConstantHeight) {
      return std::abs(heightKm - o.heightKm) <= 1e-4;
    }
    return std::abs(elevationDeg - o.elevationDeg) <= 1e-4 &&
           std::abs(minRangeKm - o.minRangeKm) <= 1e-4 &&
           std::abs(maxRangeKm - o.maxRangeKm) <= 1e-4 &&
           std::abs(radarLoc.latDeg - o.radarLoc.latDeg) <= 1e-6 &&
           std::abs(radarLoc.lonDeg - o.radarLoc.lonDeg) <= 1e-6 &&
           std::abs(radarLoc.heightKm - o.radarLoc.heightKm) <= 1e-4;
  }
};

bool evaluateRadialTiltHeightKm(const RgLLH& radarLoc, double elevationDeg,
                                double minRangeKm, double maxRangeKm,
                                double latDeg, double lonDeg,
                                double& outHeightKm);

struct SliceBuffer
{
  int texW = 0;
  int texH = 0;
  std::vector<uint8_t> rgba;
  uint64_t texGen = 0;

  SliceMeshData mesh;
  uint64_t meshGen = 0;
  bool meshDirty = true;
  bool flatMeshMode = false;
  int meshHeightScale = 1;
  VSliceHighlight meshHighlight;

  bool sampling = false;
  bool refining = false;
  bool needSample = false;
  bool needRefine = false;

  int nextRefineRow = 0;
  int targetW = 0;
  int targetH = 0;
  std::vector<uint8_t> refineRgba;
};

struct LoadedVolume
{
  std::string cacheKey;
  std::string volumeKey;
  std::string sourceName;
  std::string productName;

  std::shared_ptr<VSliceVolume> volume;
  std::shared_ptr<RgColorMap> colorMap;
  RgUnitTransform colorMapUnitConv;
  std::string colorMapName;
  std::string rawUnit;
  std::string units;

  double radarLat = 0.0;
  double radarLon = 0.0;
  double radarHeightKm = 0.0;
  bool hasRadarLoc = false;
  double maxHeightKm = 20.0;
  std::vector<std::string> debugRecordLines;

  RgColor colorForRawValue(double rawVal) const
  {
    if (!colorMap) return RgColor(0, 0, 0, 0);
    return colorMap->getColor(colorMapUnitConv.apply(rawVal));
  }

  bool sampleReadout(double latDeg, double lonDeg, double heightKm, bool interpolate,
                     const std::string& displayProductName, const wg_DataManager& dm,
                     ProductReadoutSample& out) const;
};

class wg_VolumeCache
{
public:
  void setCapacity(size_t cap);
  size_t capacity() const { return myCapacity; }
  size_t size() const { return myLru.size(); }

  std::shared_ptr<const LoadedVolume> requestVolume(IDataBackend& backend,
                                                    const RgVolumeRequest& req,
                                                    const std::string& reqSig,
                                                    bool& outLoading,
                                                    bool& outFailed);
  std::shared_ptr<const LoadedVolume> getOrCreateFromHeightGrid(const LoadedProduct& prod,
                                                                const std::string& reqSig);

  void onVolumeLoaded(RequestId reqId, bool ok, bool unchanged, RgVolumeLoadResult&& res);
  void clearForSource(IDataBackend& backend, const std::string& sourceName);
  void clearAll(IDataBackend& backend);

private:
  struct InFlightVolume
  {
    std::string reqSig;
    std::string sourceName;
    std::string productName;
  };

  size_t myCapacity = 20;
  std::list<std::shared_ptr<const LoadedVolume>> myLru;
  std::unordered_map<std::string, std::list<std::shared_ptr<const LoadedVolume>>::iterator> myMap;
  std::unordered_map<RequestId, InFlightVolume> myInFlightById;
  std::unordered_map<std::string, RequestId> myInFlightBySig;
  std::unordered_map<std::string, std::string> myFailedSigs; // reqSig -> sourceName
};

struct SliceProbe
{
  VSliceMode mode = VSliceMode::StartLine;
  double startLat = 0.0;
  double startLon = 0.0;
  double endLat = 0.0;
  double endLon = 0.0;
  double vsliceHeightKm = 20.0;
  double cappiHeightKm = 2.0;
  double minHeightKm = 0.1;
  double maxHeightKm = 20.0;

  bool interpolate = true;
  bool transparent = false;
  bool useVirtualVolume = true; // "Latest Volume"
  int sampleRes = 40;

  bool applySrm = false;
  float srmDirectionDeg = 0.0f;
  float srmSpeedMs = 0.0f;
  char srmDirBuf[32] = "0.0";
  char srmSpeedBuf[32] = "0.0";

  // Interactive drag state across panes sharing this probe
  VSliceControlHandle activeHandle = VSliceControlHandle::None;
  VSliceControlHandle hoveredHandle = VSliceControlHandle::None;
  int dragOwnerPaneId = -1;
  int hoveredPaneId = -1;
  bool draggingNewLine = false;
  bool draggingVSliceHeight = false;
  bool draggingCAPPIHeight = false;
  bool draggingOrthoPan = false;
  bool draggingOrthoZoom = false;

  uint64_t vsliceGeomGen = 1;
  uint64_t cappiGeomGen = 1;
  uint64_t optionsGen = 1;

  void touchVSliceGeom() { ++vsliceGeomGen; }
  void touchCappiGeom() { ++cappiGeomGen; }
  void touchOptions() { ++optionsGen; }

  void resetLine();
  void beginNewLine(double lat, double lon, int ownerPaneId);
  void orientVSlicePoints();
  void getVSliceControlPoints(Vec3d outEcef[5], bool flatMode) const;
  void moveVSliceHandle(VSliceControlHandle handle, double targetLat, double targetLon);
  void panVSliceOrtho(double dxPx, double dyPx, int viewW, int viewH, bool shiftDown);
  void zoomVSliceOrtho(double dyPx, bool shiftDown);

  double vsliceWidthKm() const;
  bool percentToVSliceLocation(double px, double py,
                               double& outLat, double& outLon, double& outHeightKm) const;
  bool vsliceLocationToPercent(double lat, double lon, double heightKm,
                               double& outPx, double& outPy) const;
  bool intersectRayWithVSlicePlane(const Vec3d& rayOrigin, const Vec3d& rayDir,
                                   double& outLat, double& outLon, double& outHeightKm,
                                   Vec3d& outEcef, int heightScale = 1) const;

  void setStormMotion(float dirDeg, float speedMs, bool enableSrm, bool englishUnits);
  void syncStormMotionBuffers(bool englishUnits);
};

struct SliceRect2f
{
  float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
  bool valid() const { return (x1 - x0) > 1.0f && (y1 - y0) > 1.0f; }
};

struct PaneSliceState
{
  // Sub-views (controlled from Views tab)
  bool showVerticalSlice = false;
  bool showCappiView = false;
  bool showPpiView = false;
  bool showVolumeDebug = false;

  // Built-in world overlays (controlled from Views tab)
  bool showSliceLine = false;
  bool showWorldVSlice = false;
  bool showWorldCappi = false;
  bool vsliceDepthIntersect = true;
  bool showLayerOverlay = true;
  float worldVSliceOpacity = 1.0f;
  float worldCappiOpacity = 1.0f;

  // Product binding (Follow Selected by default, optional Pin)
  bool pinProduct = false;
  std::string pinnedSourceName;
  std::string pinnedProductName;

  // Resolved volume binding for this frame
  SliceSupportStatus supportStatus = SliceSupportStatus::NoProduct;
  std::string statusDetail;
  std::string boundSourceName;
  std::string boundProductName;
  RecordEntry boundRecord;
  bool boundApplySrm = false;
  bool volumeLoading = false;
  std::shared_ptr<const LoadedVolume> volume;
  std::string lastSampledVolumeKey;

  // Sync tracking against assigned SliceProbe
  uint64_t lastVSliceGeomGen = 0;
  uint64_t lastCappiGeomGen = 0;
  uint64_t lastOptionsGen = 0;

  // CAPPI geographic bounds
  double cappiMinLat = 0.0;
  double cappiMaxLat = 0.0;
  double cappiMinLon = 0.0;
  double cappiMaxLon = 0.0;
  bool cappiBoxValid = false;
  double cappiCameraIdleSec = 0.0;
  bool cappiPendingRefine = false;

  // Per-pane cameras, slice textures, and GPU resources
  wg_Camera cappiCamera;
  wg_Camera ppiCamera;
  SliceBuffer vsliceBuf;
  SliceBuffer cappiBuf;
  PaneFBO cappiFbo;
  PaneFBO ppiFbo;
  SliceGPU vsliceGpu;
  SliceGPU cappiGpu;
  SliceRect2f lastVSliceViewRect;
  SliceRect2f lastVSliceDataRect;

  bool hasAnySliceSubView() const
  {
    return showVerticalSlice || showCappiView || showVolumeDebug;
  }

  bool hasAnyLeftSubView() const
  {
    return showVerticalSlice || showCappiView || showPpiView || showVolumeDebug;
  }

  bool isVSliceActive() const
  {
    return showVerticalSlice || showSliceLine || showWorldVSlice;
  }

  bool isCappiActive() const
  {
    return showCappiView || showWorldCappi;
  }

  bool needsVolume() const
  {
    return showVerticalSlice || showCappiView || showVolumeDebug || showWorldVSlice || showWorldCappi;
  }

  std::string activeDisplayProductName(const SliceProbe& probe, bool englishUnits) const;

  void updateCAPPIBoundsFromCamera(const SliceProbe& probe, const wg_Camera& cam,
                                   double aspect, int viewW, int viewH);
  void requestSampleAndRefine(const SliceProbe& probe, bool isCAPPI);
  void generateSampleNow(const SliceProbe& probe, bool isCAPPI);
  void startRefinement(const SliceProbe& probe, bool isCAPPI, int maxViewW, int maxViewH);
  void stepRefinement(const SliceProbe& probe, double dtSec, double budgetMs = 12.0);
  void rebuildMeshIfNeeded(const SliceProbe& probe, bool isCAPPI, bool flatMode,
                           int heightScale = 1,
                           const VSliceHighlight& highlight = VSliceHighlight{});

  double cappiWidthKm() const;
  double cappiLatDistKm() const;
  void getBorderColor(bool isCAPPI, float outRgba[4]) const;
  void clearBuffers();

private:
  void computeSliceRow(const SliceProbe& probe, bool isCAPPI, int row, int nx, int ny,
                       uint8_t* outRowRgba) const;
};

} // namespace w2sdl
