#include "rgPicking.h"

#include <algorithm>
#include <cmath>

namespace w2sdl
{

namespace
{

double normalizeAz360(double deg)
{
  double r = std::fmod(deg, 360.0);
  if (r < 0.0) r += 360.0;
  return r;
}

bool radialRangeAzToFracCell(const RgRadialData& rs, const RadialFrame& rf,
                             double azDeg, double rangeKm,
                             double& outRowF, double& outColF)
{
  if (rangeKm < rf.minR) return false;
  const double gateF = (rangeKm - rf.minR) / rf.gateW;
  if (gateF < 0.0 || gateF >= static_cast<double>(rf.maxGates)) return false;
  if (rs.azimuths.empty()) return false;

  const double azNorm = normalizeAz360(azDeg);
  int bestRad = -1;
  double bestDiff = 3.0;
  double bestSp = 1.0;
  const size_t nRad = std::min(rs.numRadials, rs.azimuths.size());
  for (size_t i = 0; i < nRad; ++i) {
    double sp = (i < rs.azimuthSpacings.size()) ? static_cast<double>(rs.azimuthSpacings[i]) : 1.0;
    if (sp <= 0.0 || sp > 10.0) sp = 1.0;
    const double centerAz = normalizeAz360(static_cast<double>(rs.azimuths[i]) + 0.5 * sp);
    double diff = std::abs(centerAz - azNorm);
    if (diff > 180.0) diff = 360.0 - diff;
    if (diff < bestDiff) {
      bestDiff = diff;
      bestRad = static_cast<int>(i);
      bestSp = sp;
    }
  }
  if (bestRad < 0) return false;

  const double startAz = normalizeAz360(static_cast<double>(rs.azimuths[bestRad]));
  double delta = azNorm - startAz;
  while (delta > 180.0) delta -= 360.0;
  while (delta <= -180.0) delta += 360.0;
  const double colFrac = std::clamp(delta / bestSp, 0.0, 0.999999);

  outColF = static_cast<double>(bestRad) + colFrac;
  outRowF = static_cast<double>(rf.maxGates) - gateF;
  return true;
}

} // namespace

void productGridDimensions(const RgProductData& dt, size_t& numRows, size_t& numCols)
{
  numRows = 0;
  numCols = 0;
  if (dt.kind == RgProductData::Kind::Radial && dt.radial) {
    numCols = dt.radial->numRadials;
    numRows = dt.radial->numGates;
  } else if (dt.kind == RgProductData::Kind::TimeHeightGrid && dt.timeHeight) {
    numRows = dt.timeHeight->numHeights;
    numCols = dt.timeHeight->numTimes;
  } else if (const RgGridData* llg = dt.activeGrid(0)) {
    numRows = llg->numLats;
    numCols = llg->numLons;
  }
}

bool buildRadialFrame(const RgRadialData& rs, RadialFrame& out)
{
  const size_t nRad = rs.numRadials;
  const size_t maxGates = rs.numGates;
  if (nRad == 0 || maxGates == 0) return false;
  const double gateW = rs.gateWidthKm;
  if (gateW <= 1e-6) return false;

  const RgLLH& rloc = rs.radarLocation;
  out.center = latLonHeightToECEF(rloc.latDeg, rloc.lonDeg, rloc.heightKm);
  out.uz = out.center.unit();
  out.ux = Vec3d(0.0, 0.0, 1.0).cross(out.uz).unit();
  out.uy = out.uz.cross(out.ux);
  out.minR = rs.distToFirstGateM * 0.001;
  out.gateW = gateW;
  out.elevRad = degToRad(rs.elevationDeg);
  out.cosE = std::cos(out.elevRad);
  out.sinE = std::sin(out.elevRad);
  out.maxGates = maxGates;
  return true;
}

Vec3d radialConePoint(const RadialFrame& rf, double azDeg, double rangeKm,
                      bool flatProjection, double minLiftKm, int heightScale)
{
  const double er = earthRadiusKm();
  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));
  const double azRad = degToRad(azDeg);
  Vec3d dirH = rf.uy * std::cos(azRad) + rf.ux * std::sin(azRad);
  Vec3d surfDir = dirH * rf.cosE + rf.uz * rf.sinE;
  Vec3d p = rf.center + surfDir * rangeKm;
  const double len = p.norm();
  if (flatProjection) {
    p = p.unit() * (er + minLiftKm);
  } else {
    const double hKm = std::max(minLiftKm, (len - er) * hs) + 0.15;
    p = p.unit() * (er + hKm);
  }
  return p;
}

bool intersectRadialConeRay(const RadialFrame& rf, const Vec3d& rayOrigin, const Vec3d& rayDir,
                            Vec3d& outHitPt, double& outRangeKm, double& outAzDeg)
{
  const double er = earthRadiusKm();
  const double maxRangeKm = rf.minR + static_cast<double>(rf.maxGates) * rf.gateW;

  const Vec3d q = rayOrigin - rf.center;
  const double qz = q.dot(rf.uz);
  const double dz = rayDir.dot(rf.uz);
  const double s2 = rf.sinE * rf.sinE;
  const double dd = rayDir.dot(rayDir);
  const double qd = q.dot(rayDir);
  const double qq = q.dot(q);

  const double a = dz * dz - s2 * dd;
  const double b = 2.0 * (qz * dz - s2 * qd);
  const double c = qz * qz - s2 * qq;

  double bestT = -1.0;
  auto considerT = [&](double t) {
    if (t <= 0.0) return;
    const double relZ = qz + t * dz;
    if (rf.sinE > 1e-6 && relZ < 0.0) return;
    if (rf.sinE < -1e-6 && relZ > 0.0) return;
    if (bestT < 0.0 || t < bestT) bestT = t;
  };

  if (std::abs(a) > 1e-12) {
    const double disc = b * b - 4.0 * a * c;
    if (disc >= 0.0) {
      const double sq = std::sqrt(disc);
      considerT((-b - sq) / (2.0 * a));
      considerT((-b + sq) / (2.0 * a));
    }
  } else if (std::abs(b) > 1e-12) {
    considerT(-c / b);
  }

  if (bestT > 0.0) {
    const Vec3d cand = rayOrigin + rayDir * bestT;
    const Vec3d rel = cand - rf.center;
    if (cand.norm() >= er + 0.25 && rel.norm() <= maxRangeKm + 50.0) {
      outHitPt = cand;
      outRangeKm = rel.norm();
      const Vec3d horiz = rel - rf.uz * rel.dot(rf.uz);
      outAzDeg = radToDeg(std::atan2(horiz.dot(rf.ux), horiz.dot(rf.uy)));
      return true;
    }
  }
  return false;
}

bool radialRangeAzToCell(const RgRadialData& rs, const RadialFrame& rf,
                         double azDeg, double rangeKm,
                         size_t& outRow, size_t& outCol)
{
  if (rangeKm < rf.minR) return false;
  const long gateIdx = static_cast<long>(std::floor((rangeKm - rf.minR) / rf.gateW));
  if (gateIdx < 0 || static_cast<size_t>(gateIdx) >= rf.maxGates) return false;

  if (rs.azimuths.empty()) return false;

  while (azDeg < 0.0) azDeg += 360.0;
  while (azDeg >= 360.0) azDeg -= 360.0;

  int bestRad = -1;
  double bestDiff = 3.0;
  const size_t nRad = std::min(rs.numRadials, rs.azimuths.size());
  for (size_t i = 0; i < nRad; ++i) {
    double rAz = rs.azimuths[i];
    while (rAz < 0.0) rAz += 360.0;
    while (rAz >= 360.0) rAz -= 360.0;
    double diff = std::abs(rAz - azDeg);
    if (diff > 180.0) diff = 360.0 - diff;
    if (diff < bestDiff) {
      bestDiff = diff;
      bestRad = static_cast<int>(i);
    }
  }
  if (bestRad < 0) return false;

  outCol = static_cast<size_t>(bestRad);
  outRow = rf.maxGates - 1 - static_cast<size_t>(gateIdx);
  return true;
}

bool projectECEFToScreen(const wg_Camera& cam, double aspect,
                         const ImVec2& imgPos, const ImVec2& imgSize,
                         const Vec3d& ecef, ImVec2& outPos)
{
  if (cam.isFlatProjection()) {
    const Vec3d viewFrom = (cam.eyePos() - cam.refPos()).unit();
    if (viewFrom.dot(ecef.unit()) <= 0.0) return false;
  } else {
    if ((cam.eyePos() - ecef).dot(ecef.unit()) <= 0.0) return false;
  }

  double ox = 0.0, oy = 0.0, oz = 0.0, ow = 0.0;
  cam.viewProjMatrix(aspect).transformPoint(ecef.x, ecef.y, ecef.z, 1.0, ox, oy, oz, ow);
  if (ow <= 1e-6) return false;
  const double ndcX = ox / ow;
  const double ndcY = oy / ow;
  const double ndcZ = oz / ow;
  if (ndcZ < -1.0 || ndcZ > 1.0) return false;

  outPos.x = imgPos.x + static_cast<float>((ndcX * 0.5 + 0.5) * imgSize.x);
  outPos.y = imgPos.y + static_cast<float>((0.5 - ndcY * 0.5) * imgSize.y);
  return true;
}

void computeSphericalDistAz(double lat1Deg, double lon1Deg,
                            double lat2Deg, double lon2Deg,
                            double& outDistMeters, double& outAzDeg)
{
  const double lat1 = degToRad(lat1Deg);
  const double lon1 = degToRad(lon1Deg);
  const double lat2 = degToRad(lat2Deg);
  const double lon2 = degToRad(lon2Deg);
  const double dLat = lat2 - lat1;
  const double dLon = lon2 - lon1;

  const double sinHalfLat = std::sin(dLat * 0.5);
  const double sinHalfLon = std::sin(dLon * 0.5);
  const double a = sinHalfLat * sinHalfLat +
                   std::cos(lat1) * std::cos(lat2) * sinHalfLon * sinHalfLon;
  const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
  outDistMeters = earthRadiusKm() * 1000.0 * c;

  const double y = std::sin(dLon) * std::cos(lat2);
  const double x = std::cos(lat1) * std::sin(lat2) -
                   std::sin(lat1) * std::cos(lat2) * std::cos(dLon);
  double az = radToDeg(std::atan2(y, x));
  while (az < 0.0) az += 360.0;
  while (az >= 360.0) az -= 360.0;
  outAzDeg = az;
}

bool pickProductCell(const wg_Camera& cam, double nx, double ny, double aspect,
                     const LoadedProduct& prod, bool flatProjection,
                     size_t& outRow, size_t& outCol,
                     double& outLatDeg, double& outLonDeg,
                     int heightLayerIdx, int heightScale)
{
  if (!prod.data.isValid()) return false;
  Vec3d rayOrigin, rayDir;
  if (!cam.screenRay(nx, ny, aspect, rayOrigin, rayDir)) return false;
  const double er = earthRadiusKm();
  const int clampedHs = std::clamp(heightScale, 1, 20);
  const double hs = static_cast<double>(clampedHs);

  if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
    const auto& rs = *prod.data.radial;
    RadialFrame rf;
    if (!buildRadialFrame(rs, rf)) return false;

    double azDeg = 0.0;
    double rangeKm = 0.0;
    Vec3d hitPt;
    bool gotHit = false;

    if (!flatProjection && clampedHs == 1) {
      gotHit = intersectRadialConeRay(rf, rayOrigin, rayDir, hitPt, rangeKm, azDeg);
    }

    if (!gotHit) {
      double tSphere = 0.0;
      if (!raySphereIntersect(rayOrigin, rayDir, er + 0.25, tSphere)) return false;
      hitPt = rayOrigin + rayDir * tSphere;
      const double gamma = std::acos(std::clamp(hitPt.unit().dot(rf.uz), -1.0, 1.0));
      const double denom = std::cos(gamma + rf.elevRad);
      if (denom <= 1e-6) return false;
      rangeKm = rf.center.norm() * std::sin(gamma) / denom;
      Vec3d rel = hitPt - rf.center;
      Vec3d horiz = rel - rf.uz * rel.dot(rf.uz);
      azDeg = radToDeg(std::atan2(horiz.dot(rf.ux), horiz.dot(rf.uy)));
    }

    if (!radialRangeAzToCell(rs, rf, azDeg, rangeKm, outRow, outCol)) return false;
    ecefToLatLon(hitPt, outLatDeg, outLonDeg);
    return true;
  }

  if (const RgGridData* llgPtr = prod.data.activeGrid(heightLayerIdx)) {
    const auto& llg = *llgPtr;
    const size_t rows = llg.numLats;
    const size_t cols = llg.numLons;
    if (rows == 0 || cols == 0) return false;

    const double htKm = flatProjection ? 0.25 : std::max(0.25, llg.origin.heightKm * hs);
    double tHit = 0.0;
    if (!raySphereIntersect(rayOrigin, rayDir, er + htKm, tHit)) return false;
    Vec3d hit = rayOrigin + rayDir * tHit;
    ecefToLatLon(hit, outLatDeg, outLonDeg);

    const double latNW = llg.origin.latDeg;
    const double lonNW = llg.origin.lonDeg;
    const double dLat = llg.latSpacingDeg;
    const double dLon = llg.lonSpacingDeg;
    if (std::abs(dLat) < 1e-9 || std::abs(dLon) < 1e-9) return false;

    const long sRow = static_cast<long>(std::floor((latNW - outLatDeg) / dLat));
    const long sCol = static_cast<long>(std::floor((outLonDeg - lonNW) / dLon));
    if (sRow < 0 || sCol < 0 || static_cast<size_t>(sRow) >= rows || static_cast<size_t>(sCol) >= cols) {
      return false;
    }
    outRow = static_cast<size_t>(sRow);
    outCol = static_cast<size_t>(sCol);
    return true;
  }

  return false;
}

bool computePaneCursor3D(const wg_Camera& cam, double nx, double ny, double aspect,
                         const LoadedProduct* topProd, bool flatProjection,
                         ReadoutPoint3D& outPt,
                         int heightLayerIdx, int heightScale)
{
  outPt = ReadoutPoint3D{};
  Vec3d rayOrigin, rayDir;
  if (!cam.screenRay(nx, ny, aspect, rayOrigin, rayDir)) return false;
  const double er = earthRadiusKm();
  const int clampedHs = std::clamp(heightScale, 1, 20);
  const double hs = static_cast<double>(clampedHs);

  if (topProd && topProd->data.isValid()) {
    if (topProd->data.kind == RgProductData::Kind::Radial && topProd->data.radial) {
      const auto& rs = *topProd->data.radial;
      RadialFrame rf;
      if (buildRadialFrame(rs, rf)) {
        if (!flatProjection && clampedHs == 1) {
          Vec3d hitPt;
          double rangeKm = 0.0, azDeg = 0.0;
          if (intersectRadialConeRay(rf, rayOrigin, rayDir, hitPt, rangeKm, azDeg)) {
            outPt.ecef = hitPt;
            ecefToLatLon(hitPt, outPt.latDeg, outPt.lonDeg);
            outPt.heightKm = hitPt.norm() - er;
            outPt.valid = true;
            return true;
          }
        }
        double tSphere = 0.0;
        if (raySphereIntersect(rayOrigin, rayDir, er + 0.25, tSphere)) {
          const Vec3d hit = rayOrigin + rayDir * tSphere;
          ecefToLatLon(hit, outPt.latDeg, outPt.lonDeg);
          outPt.heightKm = wg_DataManager::standardRefractionHeightKm(
            rs.radarLocation, outPt.latDeg, outPt.lonDeg, rs.elevationDeg);
          const double ecefHt = flatProjection ? 0.25 : std::max(0.25, outPt.heightKm * hs);
          outPt.ecef = latLonHeightToECEF(outPt.latDeg, outPt.lonDeg, ecefHt);
          outPt.valid = true;
          return true;
        }
      }
    } else if (const RgGridData* llgPtr = topProd->data.activeGrid(heightLayerIdx)) {
      const auto& llg = *llgPtr;
      const double gridHtKm = llg.origin.heightKm;
      const double dispHtKm = flatProjection ? 0.25 : std::max(0.25, gridHtKm * hs);
      const double hitR = er + dispHtKm;
      double tHit = 0.0;
      if (raySphereIntersect(rayOrigin, rayDir, hitR, tHit)) {
        const Vec3d hit = rayOrigin + rayDir * tHit;
        ecefToLatLon(hit, outPt.latDeg, outPt.lonDeg);
        outPt.heightKm = gridHtKm;
        outPt.ecef = latLonHeightToECEF(outPt.latDeg, outPt.lonDeg, dispHtKm);
        outPt.valid = true;
        return true;
      }
    }
  }

  double tHit = 0.0;
  if (!raySphereIntersect(rayOrigin, rayDir, er, tHit)) return false;
  outPt.ecef = rayOrigin + rayDir * tHit;
  ecefToLatLon(outPt.ecef, outPt.latDeg, outPt.lonDeg);
  outPt.heightKm = 0.0;
  outPt.valid = true;
  return true;
}

bool latLonToProductCell(double latDeg, double lonDeg, const LoadedProduct& prod,
                         size_t& outRow, size_t& outCol,
                         int heightLayerIdx)
{
  if (!prod.data.isValid()) return false;

  if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
    const auto& rs = *prod.data.radial;
    RadialFrame rf;
    if (!buildRadialFrame(rs, rf)) return false;
    const Vec3d pt = latLonHeightToECEF(latDeg, lonDeg, 0.25);
    const double gamma = std::acos(std::clamp(pt.unit().dot(rf.uz), -1.0, 1.0));
    const double denom = std::cos(gamma + rf.elevRad);
    if (denom <= 1e-6) return false;
    const double rangeKm = rf.center.norm() * std::sin(gamma) / denom;
    Vec3d rel = pt - rf.center;
    Vec3d horiz = rel - rf.uz * rel.dot(rf.uz);
    const double azDeg = radToDeg(std::atan2(horiz.dot(rf.ux), horiz.dot(rf.uy)));
    return radialRangeAzToCell(rs, rf, azDeg, rangeKm, outRow, outCol);
  }

  if (const RgGridData* llgPtr = prod.data.activeGrid(heightLayerIdx)) {
    const auto& llg = *llgPtr;
    const size_t rows = llg.numLats;
    const size_t cols = llg.numLons;
    if (rows == 0 || cols == 0) return false;
    const double latNW = llg.origin.latDeg;
    const double lonNW = llg.origin.lonDeg;
    const double dLat = llg.latSpacingDeg;
    const double dLon = llg.lonSpacingDeg;
    if (std::abs(dLat) < 1e-9 || std::abs(dLon) < 1e-9) return false;
    const long sRow = static_cast<long>(std::floor((latNW - latDeg) / dLat));
    const long sCol = static_cast<long>(std::floor((lonDeg - lonNW) / dLon));
    if (sRow < 0 || sCol < 0 || static_cast<size_t>(sRow) >= rows || static_cast<size_t>(sCol) >= cols) {
      return false;
    }
    outRow = static_cast<size_t>(sRow);
    outCol = static_cast<size_t>(sCol);
    return true;
  }

  return false;
}

bool latLonToProductFracCell(double latDeg, double lonDeg, const LoadedProduct& prod,
                             double& outRowF, double& outColF,
                             int heightLayerIdx)
{
  if (!prod.data.isValid()) return false;

  if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
    const auto& rs = *prod.data.radial;
    RadialFrame rf;
    if (!buildRadialFrame(rs, rf)) return false;
    const Vec3d pt = latLonHeightToECEF(latDeg, lonDeg, 0.25);
    const double gamma = std::acos(std::clamp(pt.unit().dot(rf.uz), -1.0, 1.0));
    const double denom = std::cos(gamma + rf.elevRad);
    if (denom <= 1e-6) return false;
    const double rangeKm = rf.center.norm() * std::sin(gamma) / denom;
    Vec3d rel = pt - rf.center;
    Vec3d horiz = rel - rf.uz * rel.dot(rf.uz);
    const double azDeg = radToDeg(std::atan2(horiz.dot(rf.ux), horiz.dot(rf.uy)));
    return radialRangeAzToFracCell(rs, rf, azDeg, rangeKm, outRowF, outColF);
  }

  if (const RgGridData* llgPtr = prod.data.activeGrid(heightLayerIdx)) {
    const auto& llg = *llgPtr;
    const size_t rows = llg.numLats;
    const size_t cols = llg.numLons;
    if (rows == 0 || cols == 0) return false;
    const double latNW = llg.origin.latDeg;
    const double lonNW = llg.origin.lonDeg;
    const double dLat = llg.latSpacingDeg;
    const double dLon = llg.lonSpacingDeg;
    if (std::abs(dLat) < 1e-9 || std::abs(dLon) < 1e-9) return false;
    const double rowF = (latNW - latDeg) / dLat;
    const double colF = (lonDeg - lonNW) / dLon;
    if (rowF < 0.0 || colF < 0.0 ||
        rowF >= static_cast<double>(rows) || colF >= static_cast<double>(cols)) {
      return false;
    }
    outRowF = rowF;
    outColF = colF;
    return true;
  }

  return false;
}

bool productCellToLatLon(const LoadedProduct& prod, size_t row, size_t col,
                         bool flatProjection, double& outLatDeg, double& outLonDeg,
                         Vec3d* outEcef,
                         int heightLayerIdx, int heightScale)
{
  size_t numRows = 0, numCols = 0;
  productGridDimensions(prod.data, numRows, numCols);
  if (row >= numRows || col >= numCols) return false;
  return productFracCellToLatLon(prod, static_cast<double>(row) + 0.5,
                                 static_cast<double>(col) + 0.5,
                                 flatProjection, outLatDeg, outLonDeg, outEcef,
                                 heightLayerIdx, heightScale);
}

bool productFracCellToLatLon(const LoadedProduct& prod, double rowF, double colF,
                             bool flatProjection, double& outLatDeg, double& outLonDeg,
                             Vec3d* outEcef,
                             int heightLayerIdx, int heightScale)
{
  if (!prod.data.isValid()) return false;
  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));

  if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
    const auto& rs = *prod.data.radial;
    RadialFrame rf;
    if (!buildRadialFrame(rs, rf)) return false;
    const size_t nCols = std::min(rs.numRadials, rs.azimuths.size());
    if (nCols == 0) return false;

    const double clampedRowF = std::clamp(rowF, 0.0, static_cast<double>(rf.maxGates));
    const double gateF = static_cast<double>(rf.maxGates) - clampedRowF;
    const double rangeKm = rf.minR + gateF * rf.gateW;

    const double clampedColF = std::clamp(colF, 0.0, static_cast<double>(nCols));
    const size_t col = std::min(static_cast<size_t>(std::floor(clampedColF)), nCols - 1);
    const double colFrac = std::clamp(clampedColF - static_cast<double>(col), 0.0, 1.0);

    double azSpacing = (col < rs.azimuthSpacings.size()) ? static_cast<double>(rs.azimuthSpacings[col]) : 1.0;
    if (azSpacing <= 0.0 || azSpacing > 10.0) azSpacing = 1.0;
    const double azDeg = static_cast<double>(rs.azimuths[col]) + colFrac * azSpacing;
    const Vec3d p = radialConePoint(rf, azDeg, rangeKm, flatProjection, 0.55, heightScale);
    ecefToLatLon(p, outLatDeg, outLonDeg);
    if (outEcef) *outEcef = p;
    return true;
  }

  if (const RgGridData* llgPtr = prod.data.activeGrid(heightLayerIdx)) {
    const auto& llg = *llgPtr;
    if (llg.numLats == 0 || llg.numLons == 0) return false;
    const double clampedRowF = std::clamp(rowF, 0.0, static_cast<double>(llg.numLats));
    const double clampedColF = std::clamp(colF, 0.0, static_cast<double>(llg.numLons));
    outLatDeg = llg.origin.latDeg - clampedRowF * llg.latSpacingDeg;
    outLonDeg = llg.origin.lonDeg + clampedColF * llg.lonSpacingDeg;
    if (outEcef) {
      const double htKm = flatProjection ? 0.55 : (std::max(0.25, llg.origin.heightKm * hs) + 0.15);
      *outEcef = latLonHeightToECEF(outLatDeg, outLonDeg, htKm);
    }
    return true;
  }

  return false;
}

Vec3d productSurfaceECEFAtLatLon(const LoadedProduct* prod, double latDeg, double lonDeg,
                                 bool flatProjection,
                                 int heightLayerIdx, int heightScale)
{
  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));
  if (prod && prod->data.isValid()) {
    if (prod->data.kind == RgProductData::Kind::Radial && prod->data.radial) {
      const auto& rs = *prod->data.radial;
      RadialFrame rf;
      if (buildRadialFrame(rs, rf)) {
        const Vec3d pt = latLonHeightToECEF(latDeg, lonDeg, 0.25);
        const double gamma = std::acos(std::clamp(pt.unit().dot(rf.uz), -1.0, 1.0));
        const double denom = std::cos(gamma + rf.elevRad);
        if (denom > 1e-6) {
          const double rangeKm = rf.center.norm() * std::sin(gamma) / denom;
          const double maxRangeKm = rf.minR + static_cast<double>(rf.maxGates) * rf.gateW + 50.0;
          if (rangeKm >= 0.0 && rangeKm <= maxRangeKm) {
            Vec3d rel = pt - rf.center;
            Vec3d horiz = rel - rf.uz * rel.dot(rf.uz);
            const double azDeg = radToDeg(std::atan2(horiz.dot(rf.ux), horiz.dot(rf.uy)));
            return radialConePoint(rf, azDeg, rangeKm, flatProjection, 0.55, heightScale);
          }
        }
      }
    } else if (const RgGridData* llgPtr = prod->data.activeGrid(heightLayerIdx)) {
      const double htKm = flatProjection ? 0.55 : (std::max(0.25, llgPtr->origin.heightKm * hs) + 0.15);
      return latLonHeightToECEF(latDeg, lonDeg, htKm);
    }
  }
  return latLonHeightToECEF(latDeg, lonDeg, 0.55);
}

void buildTableBoundingBox3D(const LoadedProduct& prod, bool flatProjection,
                             size_t firstRow, size_t lastRowPlus1,
                             size_t firstCol, size_t lastColPlus1,
                             std::vector<Vec3d>& outLoop,
                             int heightLayerIdx, int heightScale)
{
  outLoop.clear();
  if (!prod.data.isValid()) return;
  if (lastRowPlus1 <= firstRow || lastColPlus1 <= firstCol) return;
  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));

  if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
    const auto& rs = *prod.data.radial;
    RadialFrame rf;
    if (!buildRadialFrame(rs, rf)) return;
    if (rs.azimuths.empty()) return;

    const size_t numCols = std::min(rs.numRadials, rs.azimuths.size());
    const size_t r0 = std::min(firstRow, rf.maxGates - 1);
    const size_t r1 = std::min(lastRowPlus1, rf.maxGates);
    const size_t c0 = std::min(firstCol, numCols - 1);
    const size_t c1 = std::min(lastColPlus1, numCols);
    if (r1 <= r0 || c1 <= c0) return;

    const double farRangeKm = rf.minR + static_cast<double>(rf.maxGates - r0) * rf.gateW;
    const double nearRangeKm = rf.minR + static_cast<double>(rf.maxGates - r1) * rf.gateW;

    double azSpacing = ((c1 - 1) < rs.azimuthSpacings.size())
                         ? static_cast<double>(rs.azimuthSpacings[c1 - 1])
                         : 1.0;
    if (azSpacing <= 0.0 || azSpacing > 10.0) azSpacing = 1.0;
    const double azLeft = rs.azimuths[c0];
    const double azRight = rs.azimuths[c1 - 1] + azSpacing;

    constexpr double kLiftKm = 0.55;
    const size_t radialSteps = std::clamp<size_t>(r1 - r0, 2, 16);

    for (size_t c = c0; c < c1; ++c) {
      outLoop.push_back(radialConePoint(rf, rs.azimuths[c], farRangeKm, flatProjection, kLiftKm, heightScale));
    }
    outLoop.push_back(radialConePoint(rf, azRight, farRangeKm, flatProjection, kLiftKm, heightScale));

    for (size_t s = 1; s < radialSteps; ++s) {
      double t = static_cast<double>(s) / static_cast<double>(radialSteps);
      double rng = farRangeKm + (nearRangeKm - farRangeKm) * t;
      outLoop.push_back(radialConePoint(rf, azRight, rng, flatProjection, kLiftKm, heightScale));
    }

    outLoop.push_back(radialConePoint(rf, azRight, nearRangeKm, flatProjection, kLiftKm, heightScale));
    for (size_t c = c1; c > c0; --c) {
      outLoop.push_back(radialConePoint(rf, rs.azimuths[c - 1], nearRangeKm, flatProjection, kLiftKm, heightScale));
    }

    for (size_t s = 1; s < radialSteps; ++s) {
      double t = static_cast<double>(s) / static_cast<double>(radialSteps);
      double rng = nearRangeKm + (farRangeKm - nearRangeKm) * t;
      outLoop.push_back(radialConePoint(rf, azLeft, rng, flatProjection, kLiftKm, heightScale));
    }
    return;
  }

  if (const RgGridData* llgPtr = prod.data.activeGrid(heightLayerIdx)) {
    const auto& llg = *llgPtr;
    const size_t rows = llg.numLats;
    const size_t cols = llg.numLons;
    if (rows == 0 || cols == 0) return;
    const size_t r0 = std::min(firstRow, rows - 1);
    const size_t r1 = std::min(lastRowPlus1, rows);
    const size_t c0 = std::min(firstCol, cols - 1);
    const size_t c1 = std::min(lastColPlus1, cols);
    if (r1 <= r0 || c1 <= c0) return;

    const double latNW = llg.origin.latDeg;
    const double lonNW = llg.origin.lonDeg;
    const double dLat = llg.latSpacingDeg;
    const double dLon = llg.lonSpacingDeg;
    const double htKm = flatProjection ? 0.55 : (std::max(0.25, llg.origin.heightKm * hs) + 0.15);

    const double latTop = latNW - static_cast<double>(r0) * dLat;
    const double latBot = latNW - static_cast<double>(r1) * dLat;
    const double lonLeft = lonNW + static_cast<double>(c0) * dLon;
    const double lonRight = lonNW + static_cast<double>(c1) * dLon;

    constexpr int kEdgeSteps = 16;
    for (int s = 0; s < kEdgeSteps; ++s) {
      double t = static_cast<double>(s) / kEdgeSteps;
      outLoop.push_back(latLonHeightToECEF(latTop, lonLeft + (lonRight - lonLeft) * t, htKm));
    }
    for (int s = 0; s < kEdgeSteps; ++s) {
      double t = static_cast<double>(s) / kEdgeSteps;
      outLoop.push_back(latLonHeightToECEF(latTop + (latBot - latTop) * t, lonRight, htKm));
    }
    for (int s = 0; s < kEdgeSteps; ++s) {
      double t = static_cast<double>(s) / kEdgeSteps;
      outLoop.push_back(latLonHeightToECEF(latBot, lonRight + (lonLeft - lonRight) * t, htKm));
    }
    for (int s = 0; s < kEdgeSteps; ++s) {
      double t = static_cast<double>(s) / kEdgeSteps;
      outLoop.push_back(latLonHeightToECEF(latBot + (latTop - latBot) * t, lonLeft, htKm));
    }
  }
}

} // namespace w2sdl
