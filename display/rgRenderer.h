#pragma once

#include "sokol_gfx.h"
#include "imgui.h"
#include "rgBackend.h"
#include "rgCamera.h"
#include "rgDataManager.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace w2sdl
{

struct PaneFBO
{
  int width = 0;
  int height = 0;
  sg_image colorImg = {0};
  sg_image depthImg = {0};
  sg_view colorAttView = {0};
  sg_view depthAttView = {0};
  sg_view texView = {0};
  sg_buffer overlayVbuf = {0};

  bool ensureSize(int w, int h);
  void destroy();
  ImTextureID imguiTexId() const;
};

struct RenderProductLayer
{
  const LoadedProduct* product = nullptr;
  bool visible = true;
  bool legend = false;
  float opacity = 1.0f;
  int heightLayerIdx = 0;
};

struct RenderMapLayer
{
  std::string url;
  bool isEarth = false;
  bool visible = true;
  float r = 1.0f;
  float g = 1.0f;
  float b = 1.0f;
  float opacity = 1.0f;
  int lineWidth = 1;
};

enum class RenderOverlayKind : int
{
  Shapefile = 0,
  Products = 1,
  PolarLegend = 2,
  GridLegend = 3
};

struct RenderOverlayStep
{
  RenderOverlayKind kind = RenderOverlayKind::Shapefile;
  size_t mapIndex = 0;
};

struct SliceMeshData
{
  std::vector<float> posUvVerts;           // 5 floats per vertex: x, y, z, u, v
  std::vector<uint32_t> indices;
  std::vector<float> borderLineVerts;      // 3 floats per vertex (pairs of lines)
  std::vector<float> groundBorderLineVerts; // 3 floats per vertex (pairs of lines)
  std::vector<float> highlightLineVerts;   // 3 floats per vertex (pairs of lines)
};

struct SliceGPU
{
  sg_image img = {0};
  sg_view texView = {0};
  sg_buffer vbuf = {0};
  sg_buffer ibuf = {0};
  int indexCount = 0;
  sg_buffer borderVbuf = {0};
  int borderVertCount = 0;
  sg_buffer groundBorderVbuf = {0};
  int groundBorderVertCount = 0;
  sg_buffer highlightVbuf = {0};
  int highlightVertCount = 0;
  int texW = 0;
  int texH = 0;
  uint64_t uploadedTexGen = 0;
  uint64_t uploadedMeshGen = 0;
  bool valid = false;
};

struct RenderSliceLayer
{
  const SliceGPU* gpu = nullptr;
  float opacity = 1.0f;
  float borderColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
  float highlightColor[4] = { 0.25f, 0.92f, 1.0f, 0.95f };
  bool drawGroundBorder = false;
};

static constexpr int kMaxIsoSurfaces = 3;

struct IsoMeshData
{
  std::vector<float> posNormVerts; // 6 floats per vertex: x, y, z, nx, ny, nz
  std::vector<uint32_t> indices;
};

struct IsoSlotGPU
{
  sg_buffer vbuf = {0};
  sg_buffer ibuf = {0};
  int indexCount = 0;
  uint64_t uploadedMeshGen = 0;
  bool valid = false;
};

struct IsoGPU
{
  IsoSlotGPU slots[kMaxIsoSurfaces];
  IsoSlotGPU chartSlots[kMaxIsoSurfaces];
  sg_buffer boxVbuf = {0};
  int boxVertCount = 0;
  uint64_t uploadedBoxGen = 0;
  sg_image floorImg = {0};
  sg_view floorTexView = {0};
  int floorW = 0;
  int floorH = 0;
  uint64_t uploadedFloorGen = 0;
};

struct TimeHeightGPU
{
  sg_image img = {0};
  sg_view texView = {0};
  int texW = 0;
  int texH = 0;
  uint64_t uploadedGen = 0;
};

struct RenderIsoSurface
{
  const IsoSlotGPU* gpu = nullptr;
  float isoValue = 0.0f;
  float color[4] = { 0.2f, 0.85f, 0.2f, 0.5f };
};

struct RenderIsoBox
{
  const IsoGPU* gpu = nullptr;
  float color[4] = { 0.65f, 0.90f, 1.0f, 0.55f };
};

struct RenderIsoChartParams
{
  int width = 1;
  int height = 1;
  Mat4d vpMat;
  Vec3d eyePos;
  float hx = 1.0f;
  float hy = 1.0f;
  float hz = 0.8f;
  bool lightTheme = false;
  bool showGrid = true;
  bool showFloorMap = true;
  std::vector<RenderIsoSurface> surfaces;
  const IsoGPU* floorGpu = nullptr;
};

struct RenderPaneParams
{
  int width = 1;
  int height = 1;
  const wg_Camera* camera = nullptr;
  bool flatProjection = false;
  bool showSpaceBackdrop = true;
  bool showSpaceSatellites = false;
  bool showCompass = false;
  float compassScale = 1.0f;
  bool depthIntersect3D = true;
  int heightScale = 1;
  float earthBrightness = 1.0f;
  float bgColor[3] = { 0.0f, 0.0f, 0.0f };
  std::vector<RenderProductLayer> products;
  std::vector<RenderSliceLayer> cappiSlices;
  std::vector<RenderSliceLayer> vsliceSlices;
  std::vector<RenderIsoSurface> isoSurfaces;
  RenderIsoBox isoBox;
  std::vector<RenderMapLayer> maps;
  std::vector<RenderOverlayStep> overlaySteps; // back-to-front draw order; empty = default order
  std::vector<Vec3d> tableOutline;
  float stipplePhasePx = 0.0f;
  float tableOutlineOpacity = 1.0f;
  float legendGridGapKm = 50.0f;
  int legendLineSize = 1;
  float legendColor[4] = { 1.0f, 1.0f, 1.0f, 0.85f };
  int llgGridMode = 0;
  int llgGridDivisions = 10;
  float llgGridStepDeg = 1.0f;
  int llgGridLineSize = 1;
  float llgGridColor[4] = { 1.0f, 1.0f, 1.0f, 0.85f };
};

struct ShapefileBounds
{
  bool valid = false;
  RgMapShapeType shapeType = RgMapShapeType::Unknown;
  float minLat = 0.0f;
  float maxLat = 0.0f;
  float minLon = 0.0f;
  float maxLon = 0.0f;
  float centerLat = 0.0f;
  float centerLon = 0.0f;
  float spanLonDeg = 0.0f;
  size_t totalSegments = 0;
  size_t totalPoints = 0;
};

class wg_Renderer
{
public:
  wg_Renderer() = default;
  ~wg_Renderer();

  bool init(IDataBackend* backend = nullptr);
  void setBackend(IDataBackend* backend) { myBackend = backend; }
  void shutdown();

  void advanceTime(double dtSec) { myElapsedSec += dtSec; }
  void onEarthTextureLoaded(RequestId reqId, const std::string& mapId,
                            bool ok, RgEarthImage&& img);
  void onShapefileLoaded(RequestId reqId, const std::string& mapId,
                         bool ok, RgPolylineSet&& polylines);
  void prefetchShapefile(const std::string& shpPath);
  const std::vector<std::string>* getShapefileFields(const std::string& shpPath) const;
  RgMapShapeType getShapefileType(const std::string& shpPath) const;
  const ShapefileBounds* getShapefileBounds(const std::string& shpPath) const;
  bool isShapefileLoading(const std::string& shpPath) const;

  void renderPane(PaneFBO& fbo, const RenderPaneParams& params);

  void syncSliceGPU(SliceGPU& gpu, int texW, int texH,
                    const std::vector<uint8_t>& rgba, uint64_t texGen,
                    const SliceMeshData& mesh, uint64_t meshGen);
  void retireSliceGPU(SliceGPU& gpu);
  void syncIsoSlotGPU(IsoSlotGPU& gpu, const IsoMeshData& mesh, uint64_t meshGen);
  void syncIsoBoxGPU(IsoGPU& gpu, const std::vector<float>& boxLineVerts, uint64_t boxGen);
  void syncIsoFloorGPU(IsoGPU& gpu, int w, int h, const std::vector<uint8_t>& rgba, uint64_t floorGen);
  void retireIsoGPU(IsoGPU& gpu);
  void syncTimeHeightGPU(TimeHeightGPU& gpu, int w, int h,
                         const std::vector<uint8_t>& rgba, uint64_t gen);
  void retireTimeHeightGPU(TimeHeightGPU& gpu);
  void renderIsoChart(PaneFBO& fbo, const RenderIsoChartParams& params);
  void retireAllProducts();
  void flushRetiredResources();
  sg_sampler nearestClampSampler() const { return myNearestClampSampler; }

private:
  struct VertexPosUV
  {
    float x, y, z;
    float u, v;
  };

  struct VertexPos
  {
    float x, y, z;
  };

  struct VertexPosDist
  {
    float x, y, z;
    float dist;
  };

  struct VertexThickLine
  {
    float x0, y0, z0;
    float x1, y1, z1;
    float side;
    float endT;
  };

  struct VertexStarBillboard
  {
    float x, y, z;
    float cx, cy, sizePx;
    float r, g, b;
    float phase, speed;
  };

  struct VertexPosNorm
  {
    float x, y, z;
    float nx, ny, nz;
  };

  struct VertexPosNormCol
  {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b;
  };

  struct EarthGPU
  {
    std::string path;
    sg_buffer vbuf = {0};
    sg_buffer ibuf = {0};
    sg_image img = {0};
    sg_view texView = {0};
    int indexCount = 0;
    bool valid = false;
  };

  struct ProductGPU
  {
    uint64_t generationId = 0;
    uint64_t lastUsedTick = 0;
    bool flatMode = false;
    sg_buffer vbuf = {0};
    sg_buffer ibuf = {0};
    sg_image img = {0};
    sg_view texView = {0};
    int indexCount = 0;

    // Optional polar range rings / lat-lon grid legend
    sg_buffer legendVbuf = {0};
    int legendVertCount = 0;
    float legendGapKm = 50.0f;
    int llgGridMode = -1;
    int llgGridDivisions = 10;
    float llgGridStepDeg = 1.0f;
    sg_buffer heightFrameVbuf = {0};
    int heightFrameVertCount = 0;
    bool valid = false;
  };

  struct ShapefileGPU
  {
    std::string path;
    RgMapShapeType shapeType = RgMapShapeType::Unknown;
    std::vector<std::string> dbfFields;
    ShapefileBounds bounds;
    sg_buffer vbuf = {0};
    int vertCount = 0;
    sg_buffer pointVbuf = {0};
    int pointCount = 0;
    bool valid = false;
  };

  const EarthGPU* getOrCreateEarth(const std::string& ppmPath);
  const EarthGPU* getOrCreateFallbackEarth();
  bool buildEarthGPU(const RgEarthImage& earthImg, EarthGPU& out);
  const ProductGPU* getOrCreateProduct(const LoadedProduct& prod, int heightLayerIdx, bool flatMode,
                                       bool needLegend, const RenderPaneParams& params);
  const ShapefileGPU* getOrCreateShapefile(const std::string& shpPath);
  void buildRadialLegendBuffer(ProductGPU& gpu, const RgRadialData& rs,
                               bool flatMode, float legendGapKm, double heightScale);
  void buildLatLonGridLegendBuffer(ProductGPU& gpu, const RgGridData& llg,
                                   bool flatMode, int mode, int divisions, float stepDeg,
                                   double heightScale);

  void destroyEarth(EarthGPU& e);
  void destroyProduct(ProductGPU& p);
  void retireProduct(ProductGPU& p);
  void destroyShapefile(ShapefileGPU& s);

  void initSpaceAssets();
  void destroySpaceAssets();
  void renderSpaceStars(const RenderPaneParams& params, double aspect);
  void renderSpaceAtmosphere(const RenderPaneParams& params, const Mat4f& mvp);
  void renderSpaceSatellites(const RenderPaneParams& params, const Mat4d& vpMat);
  void initCompassAssets();
  void destroyCompassAssets();
  void renderCompass(const RenderPaneParams& params, const Mat4d& vpMat);

  IDataBackend* myBackend = nullptr;
  bool myInitialized = false;
  sg_shader myTexShader = {0};
  sg_pipeline myEarthPip = {0};
  sg_pipeline myProdPip = {0};
  sg_pipeline myProdDepthPip = {0};

  sg_shader myLineShader = {0};
  sg_pipeline myLinePip = {0};
  sg_shader myThickLineShader = {0};
  sg_pipeline myThickLinePip = {0};
  sg_pipeline myInstThickLinePip = {0};
  sg_buffer myLineQuadVbuf = {0};

  sg_shader myMapPointShader = {0};
  sg_pipeline myMapPointPip = {0};
  sg_buffer myPointQuadVbuf = {0};

  sg_shader myStippleShader = {0};
  sg_pipeline myStipplePip = {0};

  // 3D Isosurface lit shader & pipelines (opaque + two-pass translucent)
  sg_shader myIsoShader = {0};
  sg_pipeline myIsoOpaquePip = {0};
  sg_pipeline myIsoTransBackPip = {0};
  sg_pipeline myIsoTransFrontPip = {0};
  sg_pipeline myIsoChartFillPip = {0};
  sg_buffer myIsoChartLineVbuf = {0};
  sg_buffer myIsoChartFloorVbuf = {0};
  sg_buffer myIsoChartFloorIbuf = {0};
  sg_buffer myIsoChartFloorBgVbuf = {0};
  static constexpr size_t kMaxIsoChartLineVerts = 1024;

  // Optional 3D Space Backdrop (twinkling stars, limb glow, orbiting satellites + tracks/beacons)
  sg_shader myStarShader = {0};
  sg_pipeline myStarPip = {0};
  sg_pipeline myBeaconPip = {0};
  sg_shader myAtmoShader = {0};
  sg_pipeline myAtmoPip = {0};
  sg_shader mySatShader = {0};
  sg_pipeline mySatPip = {0};
  sg_shader myOrbitShader = {0};
  sg_pipeline myOrbitPip = {0};

  sg_buffer myStarVbuf = {0};
  int myStarVertCount = 0;
  sg_buffer myBeaconVbuf = {0};
  sg_buffer myAtmoVbuf = {0};
  sg_buffer myAtmoIbuf = {0};
  int myAtmoIndexCount = 0;
  sg_buffer mySatVbuf = {0};
  int mySatVertCount = 0;
  sg_buffer myOrbitVbuf = {0};
  int myOrbitVertCount = 0;

  // Earth-tangent North Compass overlay
  sg_pipeline myCompassFillPip = {0};
  sg_pipeline myCompassOutlinePip = {0};
  sg_buffer myCompassFillVbuf = {0};
  int myCompassFillVertCount = 0;
  sg_buffer myCompassOutlineVbuf = {0};
  int myCompassOutlineVertCount = 0;

  static constexpr size_t kMaxOverlayVerts = 8192;
  static constexpr size_t kMaxProductCacheEntries = 64;
  static constexpr double kFailedAssetRetrySec = 5.0;

  sg_sampler myLinearSampler = {0};
  sg_sampler myNearestWrapUSampler = {0};
  sg_sampler myNearestClampSampler = {0};

  double myElapsedSec = 0.0;
  uint64_t myUseTick = 0;
  EarthGPU myFallbackEarth;
  std::unordered_map<std::string, EarthGPU> myEarthCache;
  std::unordered_map<std::string, ProductGPU> myProductCache;
  std::unordered_map<std::string, ShapefileGPU> myShapefileCache;

  std::unordered_map<std::string, RequestId> myPendingEarthReqs;
  std::unordered_map<std::string, double> myFailedEarthUntilSec;
  std::unordered_map<std::string, RequestId> myPendingShapefileReqs;
  std::unordered_map<std::string, double> myFailedShapefileUntilSec;

  std::vector<sg_view> myRetiredViews;
  std::vector<sg_image> myRetiredImages;
  std::vector<sg_buffer> myRetiredBuffers;
};

} // namespace w2sdl
