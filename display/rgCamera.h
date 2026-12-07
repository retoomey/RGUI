#pragma once

#include "rgMath.h"

namespace w2sdl
{

class wg_Camera
{
public:
  wg_Camera();

  void goToLocation(double lonDeg, double latDeg, double heightKm,
                    double rotateRad, double tiltRad);

  void getCamera(double& lonDeg, double& latDeg, double& heightKm,
                 double& rotateRad, double& tiltRad) const;

  void setLatLon(double latDeg, double lonDeg);
  void setHeightKm(double heightKm);
  void setRotateTilt(double rotateRad, double tiltRad);

  void planView();
  void zoomWheel(double wheelY);
  void zoomDrag(double dyPx);
  void dragOrbit(double dxPx, double dyPx);
  bool dragPan(double prevNx, double prevNy, double curNx, double curNy, double aspect);

  bool screenRay(double nx, double ny, double aspect,
                 Vec3d& outOrigin, Vec3d& outDir) const;

  bool screenToLatLon(double nx, double ny, double aspect,
                      double& outLatDeg, double& outLonDeg) const;

  Mat4d viewMatrix() const;
  Mat4d projMatrix(double aspect) const;
  Mat4d viewProjMatrix(double aspect) const;

  void setFlatProjection(bool flat) { myFlatProjection = flat; }
  bool isFlatProjection() const { return myFlatProjection; }

  Vec3d eyePos() const { return myEye; }
  Vec3d refPos() const { return myRef; }
  Vec3d upVec() const { return myUp; }
  double heightKm() const { return myHeightKm; }
  double latDeg() const { return myLatDeg; }
  double lonDeg() const { return myLonDeg; }
  double rotateRad() const { return myRotateRad; }
  double tiltRad() const { return myTiltRad; }
  double fovDeg() const { return myFovDeg; }

private:
  void updateCameraState();

  double myLatDeg = 35.33;
  double myLonDeg = -97.28;
  double myHeightKm = 700.0;
  double myRotateRad = 0.0;
  double myTiltRad = 0.0;
  double myFovDeg = 45.0;
  bool myFlatProjection = false;

  double myMinDistanceKm = 1.0;
  double myMaxDistanceKm = 6371.0 * 3.0;

  Vec3d myRef;
  Vec3d myEye;
  Vec3d myUp;
  double myNear = 1.0;
  double myFar = 10000.0;
};

} // namespace w2sdl
