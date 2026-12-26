#pragma once

#include "rgCamera.h"
#include "rgDataManager.h"
#include "rgMath.h"
#include "rgTypes.h"
#include "imgui.h"

#include <cstddef>
#include <vector>

namespace w2sdl
{

struct ReadoutPoint3D
{
  bool valid = false;
  double latDeg = 0.0;
  double lonDeg = 0.0;
  double heightKm = 0.0;
  Vec3d ecef;
};

struct RadialFrame
{
  Vec3d center;
  Vec3d ux;
  Vec3d uy;
  Vec3d uz;
  double minR = 0.0;
  double gateW = 0.0;
  double elevRad = 0.0;
  double cosE = 1.0;
  double sinE = 0.0;
  size_t maxGates = 0;
};

void productGridDimensions(const RgProductData& dt, size_t& numRows, size_t& numCols);

bool buildRadialFrame(const RgRadialData& rs, RadialFrame& out);

Vec3d radialConePoint(const RadialFrame& rf, double azDeg, double rangeKm,
                      bool flatProjection, double minLiftKm, int heightScale = 1);

bool intersectRadialConeRay(const RadialFrame& rf, const Vec3d& rayOrigin, const Vec3d& rayDir,
                            Vec3d& outHitPt, double& outRangeKm, double& outAzDeg);

bool radialRangeAzToCell(const RgRadialData& rs, const RadialFrame& rf,
                         double azDeg, double rangeKm,
                         size_t& outRow, size_t& outCol);

bool projectECEFToScreen(const wg_Camera& cam, double aspect,
                         const ImVec2& imgPos, const ImVec2& imgSize,
                         const Vec3d& ecef, ImVec2& outPos);

void computeSphericalDistAz(double lat1Deg, double lon1Deg,
                            double lat2Deg, double lon2Deg,
                            double& outDistMeters, double& outAzDeg);

bool pickProductCell(const wg_Camera& cam, double nx, double ny, double aspect,
                     const LoadedProduct& prod, bool flatProjection,
                     size_t& outRow, size_t& outCol,
                     double& outLatDeg, double& outLonDeg,
                     int heightLayerIdx = 0,
                     int heightScale = 1);

bool computePaneCursor3D(const wg_Camera& cam, double nx, double ny, double aspect,
                         const LoadedProduct* topProd, bool flatProjection,
                         ReadoutPoint3D& outPt,
                         int heightLayerIdx = 0,
                         int heightScale = 1);

bool latLonToProductCell(double latDeg, double lonDeg, const LoadedProduct& prod,
                         size_t& outRow, size_t& outCol,
                         int heightLayerIdx = 0);

bool latLonToProductFracCell(double latDeg, double lonDeg, const LoadedProduct& prod,
                             double& outRowF, double& outColF,
                             int heightLayerIdx = 0);

bool productCellToLatLon(const LoadedProduct& prod, size_t row, size_t col,
                         bool flatProjection, double& outLatDeg, double& outLonDeg,
                         Vec3d* outEcef = nullptr,
                         int heightLayerIdx = 0,
                         int heightScale = 1);

bool productFracCellToLatLon(const LoadedProduct& prod, double rowF, double colF,
                             bool flatProjection, double& outLatDeg, double& outLonDeg,
                             Vec3d* outEcef = nullptr,
                             int heightLayerIdx = 0,
                             int heightScale = 1);

Vec3d productSurfaceECEFAtLatLon(const LoadedProduct* prod, double latDeg, double lonDeg,
                                 bool flatProjection,
                                 int heightLayerIdx = 0,
                                 int heightScale = 1);

void buildTableBoundingBox3D(const LoadedProduct& prod, bool flatProjection,
                             size_t firstRow, size_t lastRowPlus1,
                             size_t firstCol, size_t lastColPlus1,
                             std::vector<Vec3d>& outLoop,
                             int heightLayerIdx = 0,
                             int heightScale = 1);

} // namespace w2sdl
