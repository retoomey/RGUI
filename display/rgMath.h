#pragma once

#include "rgTypes.h"
#include <algorithm>
#include <cmath>

namespace w2sdl
{

inline double degToRad(double deg) { return deg * (M_PI / 180.0); }
inline double radToDeg(double rad) { return rad * (180.0 / M_PI); }

inline double earthRadiusKm()
{
  return RgConstants::EarthRadiusKM;
}

struct Vec3d
{
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;

  Vec3d() = default;
  Vec3d(double ix, double iy, double iz) : x(ix), y(iy), z(iz) {}

  Vec3d operator+(const Vec3d& o) const { return {x + o.x, y + o.y, z + o.z}; }
  Vec3d operator-(const Vec3d& o) const { return {x - o.x, y - o.y, z - o.z}; }
  Vec3d operator-() const { return {-x, -y, -z}; }
  Vec3d operator*(double s) const { return {x * s, y * s, z * s}; }
  friend Vec3d operator*(double s, const Vec3d& v) { return {v.x * s, v.y * s, v.z * s}; }

  double dot(const Vec3d& o) const { return x * o.x + y * o.y + z * o.z; }
  Vec3d cross(const Vec3d& o) const
  {
    return {
      y * o.z - z * o.y,
      z * o.x - x * o.z,
      x * o.y - y * o.x
    };
  }
  double norm2() const { return dot(*this); }
  double norm() const { return std::sqrt(norm2()); }
  Vec3d unit() const
  {
    double n = norm();
    if (n <= 1e-12) return {0.0, 0.0, 1.0};
    return {x / n, y / n, z / n};
  }
};

struct Mat4f
{
  float m[16] = {
    1,0,0,0,
    0,1,0,0,
    0,0,1,0,
    0,0,0,1
  };
};

struct Mat4d
{
  // Column-major 4x4 matrix matching OpenGL / GLSL conventions: m[col*4 + row]
  double m[16] = {
    1,0,0,0,
    0,1,0,0,
    0,0,1,0,
    0,0,0,1
  };

  static Mat4d identity() { return Mat4d{}; }

  static Mat4d perspective(double fovYDeg, double aspect, double zNear, double zFar)
  {
    Mat4d r;
    for (int i = 0; i < 16; ++i) r.m[i] = 0.0;
    double f = 1.0 / std::tan(degToRad(fovYDeg) * 0.5);
    r.m[0]  = f / std::max(aspect, 1e-6);
    r.m[5]  = f;
    r.m[10] = (zFar + zNear) / (zNear - zFar);
    r.m[11] = -1.0;
    r.m[14] = (2.0 * zFar * zNear) / (zNear - zFar);
    return r;
  }

  static Mat4d ortho(double left, double right, double bottom, double top, double zNear, double zFar)
  {
    Mat4d r;
    for (int i = 0; i < 16; ++i) r.m[i] = 0.0;
    r.m[0]  = 2.0 / (right - left);
    r.m[5]  = 2.0 / (top - bottom);
    r.m[10] = -2.0 / (zFar - zNear);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = -(zFar + zNear) / (zFar - zNear);
    r.m[15] = 1.0;
    return r;
  }

  static Mat4d lookAt(const Vec3d& eye, const Vec3d& ref, const Vec3d& upIn)
  {
    Vec3d f = (ref - eye).unit();
    Vec3d s = f.cross(upIn).unit();
    Vec3d u = s.cross(f);

    Mat4d r = identity();
    r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;  r.m[12] = -s.dot(eye);
    r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;  r.m[13] = -u.dot(eye);
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] = f.dot(eye);
    r.m[3] = 0.0;  r.m[7] = 0.0;  r.m[11] = 0.0;  r.m[15] = 1.0;
    return r;
  }

  Mat4d multiply(const Mat4d& b) const
  {
    Mat4d r;
    for (int col = 0; col < 4; ++col) {
      for (int row = 0; row < 4; ++row) {
        double sum = 0.0;
        for (int k = 0; k < 4; ++k) {
          sum += m[k * 4 + row] * b.m[col * 4 + k];
        }
        r.m[col * 4 + row] = sum;
      }
    }
    return r;
  }

  void transformPoint(double x, double y, double z, double w,
                      double& ox, double& oy, double& oz, double& ow) const
  {
    ox = m[0] * x + m[4] * y + m[8]  * z + m[12] * w;
    oy = m[1] * x + m[5] * y + m[9]  * z + m[13] * w;
    oz = m[2] * x + m[6] * y + m[10] * z + m[14] * w;
    ow = m[3] * x + m[7] * y + m[11] * z + m[15] * w;
  }

  bool inverse(Mat4d& out) const
  {
    double inv[16];
    const double* a = m;

    inv[0] = a[5]  * a[10] * a[15] - a[5]  * a[11] * a[14] - a[9]  * a[6]  * a[15] +
             a[9]  * a[7]  * a[14] + a[13] * a[6]  * a[11] - a[13] * a[7]  * a[10];
    inv[4] = -a[4]  * a[10] * a[15] + a[4]  * a[11] * a[14] + a[8]  * a[6]  * a[15] -
              a[8]  * a[7]  * a[14] - a[12] * a[6]  * a[11] + a[12] * a[7]  * a[10];
    inv[8] = a[4]  * a[9] * a[15] - a[4]  * a[11] * a[13] - a[8]  * a[5] * a[15] +
             a[8]  * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inv[12] = -a[4]  * a[9] * a[14] + a[4]  * a[10] * a[13] + a[8]  * a[5] * a[14] -
               a[8]  * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];

    inv[1] = -a[1]  * a[10] * a[15] + a[1]  * a[11] * a[14] + a[9]  * a[2] * a[15] -
              a[9]  * a[3]  * a[14] - a[13] * a[2]  * a[11] + a[13] * a[3] * a[10];
    inv[5] = a[0]  * a[10] * a[15] - a[0]  * a[11] * a[14] - a[8]  * a[2] * a[15] +
             a[8]  * a[3]  * a[14] + a[12] * a[2]  * a[11] - a[12] * a[3] * a[10];
    inv[9] = -a[0]  * a[9] * a[15] + a[0]  * a[11] * a[13] + a[8]  * a[1] * a[15] -
              a[8]  * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inv[13] = a[0]  * a[9] * a[14] - a[0]  * a[10] * a[13] - a[8]  * a[1] * a[14] +
              a[8]  * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];

    inv[2] = a[1]  * a[6] * a[15] - a[1]  * a[7] * a[14] - a[5]  * a[2] * a[15] +
             a[5]  * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inv[6] = -a[0]  * a[6] * a[15] + a[0]  * a[7] * a[14] + a[4]  * a[2] * a[15] -
              a[4]  * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inv[10] = a[0]  * a[5] * a[15] - a[0]  * a[7] * a[13] - a[4]  * a[1] * a[15] +
              a[4]  * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inv[14] = -a[0]  * a[5] * a[14] + a[0]  * a[6] * a[13] + a[4]  * a[1] * a[14] -
               a[4]  * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];

    inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] -
              a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] +
             a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] -
               a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] +
              a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];

    double det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    if (std::abs(det) < 1e-18) return false;
    double invDet = 1.0 / det;
    for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * invDet;
    return true;
  }

  Mat4f toFloat() const
  {
    Mat4f f;
    for (int i = 0; i < 16; ++i) f.m[i] = static_cast<float>(m[i]);
    return f;
  }
};

// Exact WDSS-II Earth ECEF conversion (from code_LocationCPoint.cc)
inline Vec3d latLonHeightToECEF(double latDeg, double lonDeg, double heightKm = 0.0)
{
  const double r = earthRadiusKm() + heightKm;
  const double phi = degToRad(lonDeg);
  const double beta = degToRad(latDeg);
  const double cb = std::cos(beta);
  return {
    r * std::cos(phi) * cb,
    r * std::sin(phi) * cb,
    r * std::sin(beta)
  };
}

inline void ecefToLatLon(const Vec3d& p, double& latDeg, double& lonDeg)
{
  const double r = p.norm();
  if (r <= 1e-9) {
    latDeg = 0.0;
    lonDeg = 0.0;
    return;
  }
  double sinLat = std::clamp(p.z / r, -1.0, 1.0);
  latDeg = radToDeg(std::asin(sinLat));
  lonDeg = radToDeg(std::atan2(p.y, p.x));
}

inline bool raySphereIntersect(const Vec3d& origin, const Vec3d& dir, double radius, double& tHit)
{
  const double b = origin.dot(dir);
  const double c = origin.norm2() - radius * radius;
  const double disc = b * b - c;
  if (disc < 0.0) return false;
  const double sq = std::sqrt(disc);
  double t0 = -b - sq;
  double t1 = -b + sq;
  if (t0 > 0.0) {
    tHit = t0;
    return true;
  }
  if (t1 > 0.0) {
    tHit = t1;
    return true;
  }
  return false;
}

} // namespace w2sdl
