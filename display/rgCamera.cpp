#include "rgCamera.h"
#include <algorithm>
#include <cmath>

namespace w2sdl
{

wg_Camera::wg_Camera()
{
  myMaxDistanceKm = earthRadiusKm() * 3.0;
  updateCameraState();
}

void wg_Camera::goToLocation(double lonDeg, double latDeg, double heightKm,
                             double rotateRad, double tiltRad)
{
  if (heightKm >= 0.0) myHeightKm = heightKm;
  if (latDeg >= -90.0 && latDeg <= 90.0) myLatDeg = latDeg;
  if (lonDeg >= -360.0 && lonDeg <= 360.0) myLonDeg = lonDeg;
  if (rotateRad >= 0.0) myRotateRad = rotateRad;
  if (tiltRad >= 0.0) myTiltRad = tiltRad;
  updateCameraState();
}

void wg_Camera::getCamera(double& lonDeg, double& latDeg, double& heightKm,
                          double& rotateRad, double& tiltRad) const
{
  lonDeg = myLonDeg;
  latDeg = myLatDeg;
  heightKm = myHeightKm;
  rotateRad = myRotateRad;
  tiltRad = myTiltRad;
}

void wg_Camera::setLatLon(double latDeg, double lonDeg)
{
  myLatDeg = latDeg;
  myLonDeg = lonDeg;
  updateCameraState();
}

void wg_Camera::setHeightKm(double heightKm)
{
  myHeightKm = heightKm;
  updateCameraState();
}

void wg_Camera::setRotateTilt(double rotateRad, double tiltRad)
{
  myRotateRad = rotateRad;
  myTiltRad = tiltRad;
  updateCameraState();
}

void wg_Camera::planView()
{
  myRotateRad = 0.0;
  myTiltRad = 0.0;
  updateCameraState();
}

void wg_Camera::zoomWheel(double wheelY)
{
  if (std::abs(wheelY) < 1e-6) return;
  double step = std::clamp(wheelY * 0.14, -0.5, 0.5);
  myHeightKm *= std::exp(-step);
  updateCameraState();
}

void wg_Camera::zoomDrag(double dyPx)
{
  double step = std::clamp(-dyPx * 0.008, -0.4, 0.4);
  myHeightKm *= std::exp(-step);
  updateCameraState();
}

void wg_Camera::dragOrbit(double dxPx, double dyPx)
{
  const double speed = 0.0075;
  myRotateRad -= dxPx * speed;
  myTiltRad += dyPx * speed;
  updateCameraState();
}

bool wg_Camera::dragPan(double prevNx, double prevNy, double curNx, double curNy, double aspect)
{
  double lat1 = 0, lon1 = 0, lat2 = 0, lon2 = 0;
  if (screenToLatLon(prevNx, prevNy, aspect, lat1, lon1) &&
      screenToLatLon(curNx, curNy, aspect, lat2, lon2))
  {
    double dLat = lat1 - lat2;
    double dLon = lon1 - lon2;
    // Wrap longitude delta around +-180
    while (dLon > 180.0) dLon -= 360.0;
    while (dLon < -180.0) dLon += 360.0;
    // Guard against horizon grazing jumps
    if (std::abs(dLat) < 30.0 && std::abs(dLon) < 30.0) {
      myLatDeg += dLat;
      myLonDeg += dLon;
      updateCameraState();
      return true;
    }
  }

  // Fallback angular pan proportional to camera height
  const double er = earthRadiusKm();
  const double scaleDeg = 20.0 * (myHeightKm / (myHeightKm + er));
  const double dx = curNx - prevNx;
  const double dy = curNy - prevNy;
  const double dLonDeg = (-dx * std::cos(myRotateRad) + dy * std::sin(myRotateRad)) * scaleDeg;
  const double dLatDeg = (-dy * std::cos(myRotateRad) - dx * std::sin(myRotateRad)) * scaleDeg;
  myLatDeg += dLatDeg;
  myLonDeg += dLonDeg;
  updateCameraState();
  return true;
}

bool wg_Camera::screenRay(double nx, double ny, double aspect,
                          Vec3d& outOrigin, Vec3d& outDir) const
{
  Mat4d invVP;
  if (!viewProjMatrix(aspect).inverse(invVP)) return false;

  double x0, y0, z0, w0;
  double x1, y1, z1, w1;
  invVP.transformPoint(nx, ny, -1.0, 1.0, x0, y0, z0, w0);
  invVP.transformPoint(nx, ny,  1.0, 1.0, x1, y1, z1, w1);
  if (std::abs(w0) < 1e-12 || std::abs(w1) < 1e-12) return false;

  Vec3d pNear(x0 / w0, y0 / w0, z0 / w0);
  Vec3d pFar(x1 / w1, y1 / w1, z1 / w1);
  outOrigin = pNear;
  outDir = (pFar - pNear).unit();
  return true;
}

bool wg_Camera::screenToLatLon(double nx, double ny, double aspect,
                               double& outLatDeg, double& outLonDeg) const
{
  Vec3d pNear, dir;
  if (!screenRay(nx, ny, aspect, pNear, dir)) return false;

  double tHit = 0.0;
  if (!raySphereIntersect(pNear, dir, earthRadiusKm(), tHit)) return false;
  Vec3d hit = pNear + dir * tHit;
  ecefToLatLon(hit, outLatDeg, outLonDeg);
  return true;
}

Mat4d wg_Camera::viewMatrix() const
{
  return Mat4d::lookAt(myEye, myRef, myUp);
}

Mat4d wg_Camera::projMatrix(double aspect) const
{
  if (myFlatProjection) {
    const double safeAspect = std::max(aspect, 1e-6);
    const double halfH = myHeightKm * std::tan(degToRad(myFovDeg) * 0.5);
    const double halfW = halfH * safeAspect;
    const double er = earthRadiusKm();
    const double rMax = std::hypot(halfW, halfH);
    const double sagitta = (rMax < er)
      ? (er - std::sqrt(std::max(0.0, er * er - rMax * rMax)))
      : er;
    const double orthoNear = std::max(0.05, myHeightKm - std::max(5.0, myHeightKm * 0.5));
    const double orthoFar = myHeightKm + sagitta + std::max(50.0, myHeightKm * 0.5);
    return Mat4d::ortho(-halfW, halfW, -halfH, halfH, orthoNear, orthoFar);
  }
  return Mat4d::perspective(myFovDeg, aspect, myNear, myFar);
}

Mat4d wg_Camera::viewProjMatrix(double aspect) const
{
  return projMatrix(aspect).multiply(viewMatrix());
}

void wg_Camera::updateCameraState()
{
  myHeightKm = std::clamp(myHeightKm, myMinDistanceKm, myMaxDistanceKm);
  myLatDeg = std::clamp(myLatDeg, -89.4, 89.4);
  while (myLonDeg <= -180.0) myLonDeg += 360.0;
  while (myLonDeg > 180.0) myLonDeg -= 360.0;

  while (myRotateRad < 0.0) myRotateRad += 2.0 * M_PI;
  while (myRotateRad >= 2.0 * M_PI) myRotateRad -= 2.0 * M_PI;
  myTiltRad = std::clamp(myTiltRad, 0.0, M_PI * 0.5 - 0.05);

  const double er = earthRadiusKm();
  const double theta = degToRad(90.0 - myLatDeg);
  const double phi = degToRad(myLonDeg);

  const Vec3d ruv(
    std::sin(theta) * std::cos(phi),
    std::sin(theta) * std::sin(phi),
    std::cos(theta)
  );

  myRef = ruv * er;

  const Vec3d uz = ruv;
  const Vec3d ux = Vec3d(0.0, 0.0, 1.0).cross(uz).unit();
  const Vec3d uy = uz.cross(ux);

  const Vec3d ut = (uy * std::cos(myRotateRad) + ux * std::sin(myRotateRad)).unit();
  myUp = ut * std::cos(myTiltRad) + uz * std::sin(myTiltRad);
  const Vec3d uv2 = uz * std::cos(myTiltRad) - ut * std::sin(myTiltRad);

  myEye = myRef + uv2 * myHeightKm;

  const double dvr = (myEye - myRef).norm();
  myNear = std::max(0.1, dvr / 32.0);
  myFar = dvr * 4.0;
}

} // namespace w2sdl
