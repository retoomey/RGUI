#pragma once

#include "rgMath.h"
#include "rgRenderer.h"
#include "rgVSlice.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace w2sdl
{

enum class IsoResPreset : int
{
  Coarse = 0,
  Medium = 1,
  Fine = 2,
  Ultra = 3
};

enum class IsoFloorMode : int
{
  Auto = 0,
  Max = 1,
  Min = 2,
  MaxAbs = 3,
  Base = 4
};

enum class IsoAutoPolarity : int
{
  Auto = 0,
  Positive = 1,
  Negative = 2,
  Bipolar = 3
};

enum class IsoBoxHandle : int
{
  None = -1,
  SW = 0,
  SE = 1,
  NE = 2,
  NW = 3,
  Center = 4
};

struct IsoChartCameraFrame
{
  Mat4d vpMat;
  Vec3d eye;
  Vec3d target;
  float hx = 1.0f;
  float hy = 1.0f;
  float hz = 0.8f;
  double widthKm = 100.0;
  double depthKm = 100.0;
  double loHKm = 0.5;
  double hiHKm = 16.0;

  bool projectPoint(const Vec3d& p, float viewX, float viewY,
                    float viewW, float viewH, float& outX, float& outY) const;
};

struct IsoSurfaceSlot
{
  bool enabled = false;
  bool belowThreshold = false; // false: v >= isoValue, true: v <= isoValue
  bool polarityLocked = false; // true after manual >=/<= toggle; prevents auto-flip across 0
  float isoValue = 35.0f;
  float opacity = 0.50f;
  bool lockColor = false;
  float color[3] = { 0.2f, 0.85f, 0.2f };

  // Geographic cached geometry (re-projected cheaply on heightScale / flatMode change)
  std::vector<float> llhVerts; // 3 floats per vertex: latDeg, lonDeg, heightKm
  std::vector<float> enuNorms; // 3 floats per vertex: east, north, up
  IsoMeshData mesh;
  uint64_t meshGen = 0;
  IsoMeshData chartMesh;
  uint64_t chartMeshGen = 0;
  bool extractDirty = true;
  bool projectDirty = true;
  bool chartProjectDirty = true;
  size_t triangleCount = 0;
};

struct IsoBoxState
{
  IsoBoxState();

  // Tool & sampling controls
  bool enabled = false;
  bool showChartPanel = true;
  bool fullPaneMode = false;
  bool showWorldIso = true;
  bool showBox = true;
  bool interpolate = true;
  bool capBoundaries = false;
  bool autoShellPending = true;
  bool linkShells = false;
  IsoResPreset resPreset = IsoResPreset::Medium;

  // Dedicated 3D Chart Panel state
  float chartYawDeg = -35.0f;
  float chartPitchDeg = 28.0f;
  float chartDist = 2.9f;
  float chartPanX = 0.0f;
  float chartPanY = 0.0f;
  float chartZScale = 3.5f;
  bool chartLightTheme = false;
  bool chartShowFloorMap = true;
  bool chartShowGrid = true;
  IsoFloorMode floorMode = IsoFloorMode::Auto;
  bool isDivergingProduct = false;

  // Floor composite RGBA texture (column-max projection of scalars[])
  int floorW = 0;
  int floorH = 0;
  std::vector<uint8_t> floorRgba;
  uint64_t floorTexGen = 0;
  bool floorDirty = true;

  // Geographic bounding box
  bool boxInitialized = false;
  double minLat = 34.8;
  double maxLat = 35.8;
  double minLon = -97.8;
  double maxLon = -96.8;
  double minHeightKm = 0.5;
  double maxHeightKm = 16.0;

  // Interactive drag state
  IsoBoxHandle activeHandle = IsoBoxHandle::None;
  IsoBoxHandle hoveredHandle = IsoBoxHandle::None;
  bool dragging = false;
  double dragStartLat = 0.0;
  double dragStartLon = 0.0;
  double dragOrigMinLat = 0.0;
  double dragOrigMaxLat = 0.0;
  double dragOrigMinLon = 0.0;
  double dragOrigMaxLon = 0.0;

  // Cached 3D scalar grid (display units)
  int gridNx = 0;
  int gridNy = 0;
  int gridNz = 0;
  std::vector<float> scalars;
  std::vector<float> slabMin;
  std::vector<float> slabMax;
  float fieldMin = 0.0f;
  float fieldMax = 0.0f;
  bool fieldValid = false;
  bool gridDirty = true;
  bool sampledCoarse = false;
  std::string lastVolumeKey;
  std::string lastColorMapName;
  float rangeMin = -20.0f;
  float rangeMax = 75.0f;
  int lastHeightScale = 1;
  bool lastFlatMode = false;

  std::array<IsoSurfaceSlot, kMaxIsoSurfaces> slots;

  // Box wireframe (ECEF line pairs)
  std::vector<float> boxLineVerts;
  uint64_t boxMeshGen = 0;
  bool boxMeshDirty = true;

  // Last rendered Chart Panel bounds (ImGui screen coords, used for PNG screenshot export)
  SliceRect2f lastIsoViewRect;
  SliceRect2f lastIsoCanvasRect;

  void getControlPoints(Vec3d outEcef[5], bool flatMode) const;
  void beginHandleDrag(IsoBoxHandle handle, double startLat, double startLon);
  void moveHandle(IsoBoxHandle handle, double targetLat, double targetLon);
  void markGridDirty();
  void markAllProjectDirty();
  void markAllChartProjectDirty();
  void markAllExtractDirty();
  static bool isZeroCenteredDiverging(const LoadedVolume& vol, float rMin, float rMax);
  IsoFloorMode effectiveFloorMode() const;
  static const char* floorModeLabel(IsoFloorMode mode);
  void syncColorMapAndDefaults(const LoadedVolume& vol);
  void syncUnlockedSlotColors(const LoadedVolume& vol);
  void applyAutoShellPreset(const LoadedVolume& vol, IsoAutoPolarity polarity = IsoAutoPolarity::Auto);
  void setSlotIsoValue(int slotIdx, float newVal, const LoadedVolume* vol);
  void toggleSlotPolarity(int slotIdx);
  void sampleScalarGrid(const LoadedVolume& vol, bool coarseDrag);
  void extractSlotMesh(int slotIdx);
  void projectSlotMesh(int slotIdx, bool flatMode, int heightScale);
  void computeChartExtents(float& hx, float& hy, float& hz,
                           double* outWidthKm = nullptr, double* outDepthKm = nullptr) const;
  IsoChartCameraFrame buildChartCamera(int viewW, int viewH) const;
  void resetChartCamera(float yawDeg = -35.0f, float pitchDeg = 28.0f, float dist = 2.9f);
  void projectSlotChartMesh(int slotIdx);
  void rebuildFloorComposite(const LoadedVolume& vol);
  void rebuildBoxWireframe(bool flatMode, int heightScale);
  void updateForVolume(const LoadedVolume& vol, bool flatMode, int heightScale);
  void clearMeshes();
};

} // namespace w2sdl
