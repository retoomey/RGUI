#include "rgIsosurface.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace w2sdl
{

namespace
{

constexpr float kIsoMissingVal = -1e9f;
constexpr float kIsoMissingCheck = -1e8f;
constexpr double kMinBoxSpanDeg = 0.04;
constexpr double kMaxLatDeg = 89.0;

double wrapLon(double lon)
{
  while (lon > 180.0) lon -= 360.0;
  while (lon <= -180.0) lon += 360.0;
  return lon;
}

double wrapDeltaLon(double dLon)
{
  while (dLon > 180.0) dLon -= 360.0;
  while (dLon < -180.0) dLon += 360.0;
  return dLon;
}

void gridDimsForPreset(IsoResPreset preset, bool coarseDrag, int& outNx, int& outNy, int& outNz)
{
  if (coarseDrag) {
    outNx = 24; outNy = 24; outNz = 14;
    return;
  }
  switch (preset) {
    case IsoResPreset::Coarse: outNx = 32; outNy = 32; outNz = 18; break;
    case IsoResPreset::Medium: outNx = 48; outNy = 48; outNz = 24; break;
    case IsoResPreset::Fine:   outNx = 64; outNy = 64; outNz = 32; break;
    case IsoResPreset::Ultra:  outNx = 80; outNy = 80; outNz = 40; break;
  }
}

// Paul Bourke Marching Cubes edge-flag and triangle tables
// (same verified tables as MRMS-WDSSII/w2tools/wxDisplay/wg_ISO.cpp)
constexpr int kCubeEdgeFlags[256] =
{
  0x000, 0x109, 0x203, 0x30a, 0x406, 0x50f, 0x605, 0x70c,
  0x80c, 0x905, 0xa0f, 0xb06, 0xc0a, 0xd03, 0xe09, 0xf00,
  0x190, 0x099, 0x393, 0x29a, 0x596, 0x49f, 0x795, 0x69c,
  0x99c, 0x895, 0xb9f, 0xa96, 0xd9a, 0xc93, 0xf99, 0xe90,
  0x230, 0x339, 0x033, 0x13a, 0x636, 0x73f, 0x435, 0x53c,
  0xa3c, 0xb35, 0x83f, 0x936, 0xe3a, 0xf33, 0xc39, 0xd30,
  0x3a0, 0x2a9, 0x1a3, 0x0aa, 0x7a6, 0x6af, 0x5a5, 0x4ac,
  0xbac, 0xaa5, 0x9af, 0x8a6, 0xfaa, 0xea3, 0xda9, 0xca0,
  0x460, 0x569, 0x663, 0x76a, 0x066, 0x16f, 0x265, 0x36c,
  0xc6c, 0xd65, 0xe6f, 0xf66, 0x86a, 0x963, 0xa69, 0xb60,
  0x5f0, 0x4f9, 0x7f3, 0x6fa, 0x1f6, 0x0ff, 0x3f5, 0x2fc,
  0xdfc, 0xcf5, 0xfff, 0xef6, 0x9fa, 0x8f3, 0xbf9, 0xaf0,
  0x650, 0x759, 0x453, 0x55a, 0x256, 0x35f, 0x055, 0x15c,
  0xe5c, 0xf55, 0xc5f, 0xd56, 0xa5a, 0xb53, 0x859, 0x950,
  0x7c0, 0x6c9, 0x5c3, 0x4ca, 0x3c6, 0x2cf, 0x1c5, 0x0cc,
  0xfcc, 0xec5, 0xdcf, 0xcc6, 0xbca, 0xac3, 0x9c9, 0x8c0,
  0x8c0, 0x9c9, 0xac3, 0xbca, 0xcc6, 0xdcf, 0xec5, 0xfcc,
  0x0cc, 0x1c5, 0x2cf, 0x3c6, 0x4ca, 0x5c3, 0x6c9, 0x7c0,
  0x950, 0x859, 0xb53, 0xa5a, 0xd56, 0xc5f, 0xf55, 0xe5c,
  0x15c, 0x055, 0x35f, 0x256, 0x55a, 0x453, 0x759, 0x650,
  0xaf0, 0xbf9, 0x8f3, 0x9fa, 0xef6, 0xfff, 0xcf5, 0xdfc,
  0x2fc, 0x3f5, 0x0ff, 0x1f6, 0x6fa, 0x7f3, 0x4f9, 0x5f0,
  0xb60, 0xa69, 0x963, 0x86a, 0xf66, 0xe6f, 0xd65, 0xc6c,
  0x36c, 0x265, 0x16f, 0x066, 0x76a, 0x663, 0x569, 0x460,
  0xca0, 0xda9, 0xea3, 0xfaa, 0x8a6, 0x9af, 0xaa5, 0xbac,
  0x4ac, 0x5a5, 0x6af, 0x7a6, 0x0aa, 0x1a3, 0x2a9, 0x3a0,
  0xd30, 0xc39, 0xf33, 0xe3a, 0x936, 0x83f, 0xb35, 0xa3c,
  0x53c, 0x435, 0x73f, 0x636, 0x13a, 0x033, 0x339, 0x230,
  0xe90, 0xf99, 0xc93, 0xd9a, 0xa96, 0xb9f, 0x895, 0x99c,
  0x69c, 0x795, 0x49f, 0x596, 0x29a, 0x393, 0x099, 0x190,
  0xf00, 0xe09, 0xd03, 0xc0a, 0xb06, 0xa0f, 0x905, 0x80c,
  0x70c, 0x605, 0x50f, 0x406, 0x30a, 0x203, 0x109, 0x000
};

constexpr int8_t kTriTable[256][16] =
{
  {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 1, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 8, 3, 9, 8, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 3, 1, 2, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {9, 2, 10, 0, 2, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {2, 8, 3, 2, 10, 8, 10, 9, 8, -1, -1, -1, -1, -1, -1, -1},
  {3, 11, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 11, 2, 8, 11, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 9, 0, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 11, 2, 1, 9, 11, 9, 8, 11, -1, -1, -1, -1, -1, -1, -1},
  {3, 10, 1, 11, 10, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 10, 1, 0, 8, 10, 8, 11, 10, -1, -1, -1, -1, -1, -1, -1},
  {3, 9, 0, 3, 11, 9, 11, 10, 9, -1, -1, -1, -1, -1, -1, -1},
  {9, 8, 10, 10, 8, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 7, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 3, 0, 7, 3, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 1, 9, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 1, 9, 4, 7, 1, 7, 3, 1, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 10, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {3, 4, 7, 3, 0, 4, 1, 2, 10, -1, -1, -1, -1, -1, -1, -1},
  {9, 2, 10, 9, 0, 2, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1},
  {2, 10, 9, 2, 9, 7, 2, 7, 3, 7, 9, 4, -1, -1, -1, -1},
  {8, 4, 7, 3, 11, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {11, 4, 7, 11, 2, 4, 2, 0, 4, -1, -1, -1, -1, -1, -1, -1},
  {9, 0, 1, 8, 4, 7, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1},
  {4, 7, 11, 9, 4, 11, 9, 11, 2, 9, 2, 1, -1, -1, -1, -1},
  {3, 10, 1, 3, 11, 10, 7, 8, 4, -1, -1, -1, -1, -1, -1, -1},
  {1, 11, 10, 1, 4, 11, 1, 0, 4, 7, 11, 4, -1, -1, -1, -1},
  {4, 7, 8, 9, 0, 11, 9, 11, 10, 11, 0, 3, -1, -1, -1, -1},
  {4, 7, 11, 4, 11, 9, 9, 11, 10, -1, -1, -1, -1, -1, -1, -1},
  {9, 5, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {9, 5, 4, 0, 8, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 5, 4, 1, 5, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {8, 5, 4, 8, 3, 5, 3, 1, 5, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 10, 9, 5, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {3, 0, 8, 1, 2, 10, 4, 9, 5, -1, -1, -1, -1, -1, -1, -1},
  {5, 2, 10, 5, 4, 2, 4, 0, 2, -1, -1, -1, -1, -1, -1, -1},
  {2, 10, 5, 3, 2, 5, 3, 5, 4, 3, 4, 8, -1, -1, -1, -1},
  {9, 5, 4, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 11, 2, 0, 8, 11, 4, 9, 5, -1, -1, -1, -1, -1, -1, -1},
  {0, 5, 4, 0, 1, 5, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1},
  {2, 1, 5, 2, 5, 8, 2, 8, 11, 4, 8, 5, -1, -1, -1, -1},
  {10, 3, 11, 10, 1, 3, 9, 5, 4, -1, -1, -1, -1, -1, -1, -1},
  {4, 9, 5, 0, 8, 1, 8, 10, 1, 8, 11, 10, -1, -1, -1, -1},
  {5, 4, 0, 5, 0, 11, 5, 11, 10, 11, 0, 3, -1, -1, -1, -1},
  {5, 4, 8, 5, 8, 10, 10, 8, 11, -1, -1, -1, -1, -1, -1, -1},
  {9, 7, 8, 5, 7, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {9, 3, 0, 9, 5, 3, 5, 7, 3, -1, -1, -1, -1, -1, -1, -1},
  {0, 7, 8, 0, 1, 7, 1, 5, 7, -1, -1, -1, -1, -1, -1, -1},
  {1, 5, 3, 3, 5, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {9, 7, 8, 9, 5, 7, 10, 1, 2, -1, -1, -1, -1, -1, -1, -1},
  {10, 1, 2, 9, 5, 0, 5, 3, 0, 5, 7, 3, -1, -1, -1, -1},
  {8, 0, 2, 8, 2, 5, 8, 5, 7, 10, 5, 2, -1, -1, -1, -1},
  {2, 10, 5, 2, 5, 3, 3, 5, 7, -1, -1, -1, -1, -1, -1, -1},
  {7, 9, 5, 7, 8, 9, 3, 11, 2, -1, -1, -1, -1, -1, -1, -1},
  {9, 5, 7, 9, 7, 2, 9, 2, 0, 2, 7, 11, -1, -1, -1, -1},
  {2, 3, 11, 0, 1, 8, 1, 7, 8, 1, 5, 7, -1, -1, -1, -1},
  {11, 2, 1, 11, 1, 7, 7, 1, 5, -1, -1, -1, -1, -1, -1, -1},
  {9, 5, 8, 8, 5, 7, 10, 1, 3, 10, 3, 11, -1, -1, -1, -1},
  {5, 7, 0, 5, 0, 9, 7, 11, 0, 1, 0, 10, 11, 10, 0, -1},
  {11, 10, 0, 11, 0, 3, 10, 5, 0, 8, 0, 7, 5, 7, 0, -1},
  {11, 10, 5, 7, 11, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {10, 6, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 3, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {9, 0, 1, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 8, 3, 1, 9, 8, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1},
  {1, 6, 5, 2, 6, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 6, 5, 1, 2, 6, 3, 0, 8, -1, -1, -1, -1, -1, -1, -1},
  {9, 6, 5, 9, 0, 6, 0, 2, 6, -1, -1, -1, -1, -1, -1, -1},
  {5, 9, 8, 5, 8, 2, 5, 2, 6, 3, 2, 8, -1, -1, -1, -1},
  {2, 3, 11, 10, 6, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {11, 0, 8, 11, 2, 0, 10, 6, 5, -1, -1, -1, -1, -1, -1, -1},
  {0, 1, 9, 2, 3, 11, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1},
  {5, 10, 6, 1, 9, 2, 9, 11, 2, 9, 8, 11, -1, -1, -1, -1},
  {6, 3, 11, 6, 5, 3, 5, 1, 3, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 11, 0, 11, 5, 0, 5, 1, 5, 11, 6, -1, -1, -1, -1},
  {3, 11, 6, 0, 3, 6, 0, 6, 5, 0, 5, 9, -1, -1, -1, -1},
  {6, 5, 9, 6, 9, 11, 11, 9, 8, -1, -1, -1, -1, -1, -1, -1},
  {5, 10, 6, 4, 7, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 3, 0, 4, 7, 3, 6, 5, 10, -1, -1, -1, -1, -1, -1, -1},
  {1, 9, 0, 5, 10, 6, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1},
  {10, 6, 5, 1, 9, 7, 1, 7, 3, 7, 9, 4, -1, -1, -1, -1},
  {6, 1, 2, 6, 5, 1, 4, 7, 8, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 5, 5, 2, 6, 3, 0, 4, 3, 4, 7, -1, -1, -1, -1},
  {8, 4, 7, 9, 0, 5, 0, 6, 5, 0, 2, 6, -1, -1, -1, -1},
  {7, 3, 9, 7, 9, 4, 3, 2, 9, 5, 9, 6, 2, 6, 9, -1},
  {3, 11, 2, 7, 8, 4, 10, 6, 5, -1, -1, -1, -1, -1, -1, -1},
  {5, 10, 6, 4, 7, 2, 4, 2, 0, 2, 7, 11, -1, -1, -1, -1},
  {0, 1, 9, 4, 7, 8, 2, 3, 11, 5, 10, 6, -1, -1, -1, -1},
  {9, 2, 1, 9, 11, 2, 9, 4, 11, 7, 11, 4, 5, 10, 6, -1},
  {8, 4, 7, 3, 11, 5, 3, 5, 1, 5, 11, 6, -1, -1, -1, -1},
  {5, 1, 11, 5, 11, 6, 1, 0, 11, 7, 11, 4, 0, 4, 11, -1},
  {0, 5, 9, 0, 6, 5, 0, 3, 6, 11, 6, 3, 8, 4, 7, -1},
  {6, 5, 9, 6, 9, 11, 4, 7, 9, 7, 11, 9, -1, -1, -1, -1},
  {10, 4, 9, 6, 4, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 10, 6, 4, 9, 10, 0, 8, 3, -1, -1, -1, -1, -1, -1, -1},
  {10, 0, 1, 10, 6, 0, 6, 4, 0, -1, -1, -1, -1, -1, -1, -1},
  {8, 3, 1, 8, 1, 6, 8, 6, 4, 6, 1, 10, -1, -1, -1, -1},
  {1, 4, 9, 1, 2, 4, 2, 6, 4, -1, -1, -1, -1, -1, -1, -1},
  {3, 0, 8, 1, 2, 9, 2, 4, 9, 2, 6, 4, -1, -1, -1, -1},
  {0, 2, 4, 4, 2, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {8, 3, 2, 8, 2, 4, 4, 2, 6, -1, -1, -1, -1, -1, -1, -1},
  {10, 4, 9, 10, 6, 4, 11, 2, 3, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 2, 2, 8, 11, 4, 9, 10, 4, 10, 6, -1, -1, -1, -1},
  {3, 11, 2, 0, 1, 6, 0, 6, 4, 6, 1, 10, -1, -1, -1, -1},
  {6, 4, 1, 6, 1, 10, 4, 8, 1, 2, 1, 11, 8, 11, 1, -1},
  {9, 6, 4, 9, 3, 6, 9, 1, 3, 11, 6, 3, -1, -1, -1, -1},
  {8, 11, 1, 8, 1, 0, 11, 6, 1, 9, 1, 4, 6, 4, 1, -1},
  {3, 11, 6, 3, 6, 0, 0, 6, 4, -1, -1, -1, -1, -1, -1, -1},
  {6, 4, 8, 11, 6, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {7, 10, 6, 7, 8, 10, 8, 9, 10, -1, -1, -1, -1, -1, -1, -1},
  {0, 7, 3, 0, 10, 7, 0, 9, 10, 6, 7, 10, -1, -1, -1, -1},
  {10, 6, 7, 1, 10, 7, 1, 7, 8, 1, 8, 0, -1, -1, -1, -1},
  {10, 6, 7, 10, 7, 1, 1, 7, 3, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 6, 1, 6, 8, 1, 8, 9, 8, 6, 7, -1, -1, -1, -1},
  {2, 6, 9, 2, 9, 1, 6, 7, 9, 0, 9, 3, 7, 3, 9, -1},
  {7, 8, 0, 7, 0, 6, 6, 0, 2, -1, -1, -1, -1, -1, -1, -1},
  {7, 3, 2, 6, 7, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {2, 3, 11, 10, 6, 8, 10, 8, 9, 8, 6, 7, -1, -1, -1, -1},
  {2, 0, 7, 2, 7, 11, 0, 9, 7, 6, 7, 10, 9, 10, 7, -1},
  {1, 8, 0, 1, 7, 8, 1, 10, 7, 6, 7, 10, 2, 3, 11, -1},
  {11, 2, 1, 11, 1, 7, 10, 6, 1, 6, 7, 1, -1, -1, -1, -1},
  {8, 9, 6, 8, 6, 7, 9, 1, 6, 11, 6, 3, 1, 3, 6, -1},
  {0, 9, 1, 11, 6, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {7, 8, 0, 7, 0, 6, 3, 11, 0, 11, 6, 0, -1, -1, -1, -1},
  {7, 11, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {7, 6, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {3, 0, 8, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 1, 9, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {8, 1, 9, 8, 3, 1, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1},
  {10, 1, 2, 6, 11, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 10, 3, 0, 8, 6, 11, 7, -1, -1, -1, -1, -1, -1, -1},
  {2, 9, 0, 2, 10, 9, 6, 11, 7, -1, -1, -1, -1, -1, -1, -1},
  {6, 11, 7, 2, 10, 3, 10, 8, 3, 10, 9, 8, -1, -1, -1, -1},
  {7, 2, 3, 6, 2, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {7, 0, 8, 7, 6, 0, 6, 2, 0, -1, -1, -1, -1, -1, -1, -1},
  {2, 7, 6, 2, 3, 7, 0, 1, 9, -1, -1, -1, -1, -1, -1, -1},
  {1, 6, 2, 1, 8, 6, 1, 9, 8, 8, 7, 6, -1, -1, -1, -1},
  {10, 7, 6, 10, 1, 7, 1, 3, 7, -1, -1, -1, -1, -1, -1, -1},
  {10, 7, 6, 1, 7, 10, 1, 8, 7, 1, 0, 8, -1, -1, -1, -1},
  {0, 3, 7, 0, 7, 10, 0, 10, 9, 6, 10, 7, -1, -1, -1, -1},
  {7, 6, 10, 7, 10, 8, 8, 10, 9, -1, -1, -1, -1, -1, -1, -1},
  {6, 8, 4, 11, 8, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {3, 6, 11, 3, 0, 6, 0, 4, 6, -1, -1, -1, -1, -1, -1, -1},
  {8, 6, 11, 8, 4, 6, 9, 0, 1, -1, -1, -1, -1, -1, -1, -1},
  {9, 4, 6, 9, 6, 3, 9, 3, 1, 11, 3, 6, -1, -1, -1, -1},
  {6, 8, 4, 6, 11, 8, 2, 10, 1, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 10, 3, 0, 11, 0, 6, 11, 0, 4, 6, -1, -1, -1, -1},
  {4, 11, 8, 4, 6, 11, 0, 2, 9, 2, 10, 9, -1, -1, -1, -1},
  {10, 9, 3, 10, 3, 2, 9, 4, 3, 11, 3, 6, 4, 6, 3, -1},
  {8, 2, 3, 8, 4, 2, 4, 6, 2, -1, -1, -1, -1, -1, -1, -1},
  {0, 4, 2, 4, 6, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 9, 0, 2, 3, 4, 2, 4, 6, 4, 3, 8, -1, -1, -1, -1},
  {1, 9, 4, 1, 4, 2, 2, 4, 6, -1, -1, -1, -1, -1, -1, -1},
  {8, 1, 3, 8, 6, 1, 8, 4, 6, 6, 10, 1, -1, -1, -1, -1},
  {10, 1, 0, 10, 0, 6, 6, 0, 4, -1, -1, -1, -1, -1, -1, -1},
  {4, 6, 3, 4, 3, 8, 6, 10, 3, 0, 3, 9, 10, 9, 3, -1},
  {10, 9, 4, 6, 10, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 9, 5, 7, 6, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 3, 4, 9, 5, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1},
  {5, 0, 1, 5, 4, 0, 7, 6, 11, -1, -1, -1, -1, -1, -1, -1},
  {11, 7, 6, 8, 3, 4, 3, 5, 4, 3, 1, 5, -1, -1, -1, -1},
  {9, 5, 4, 10, 1, 2, 7, 6, 11, -1, -1, -1, -1, -1, -1, -1},
  {6, 11, 7, 1, 2, 10, 0, 8, 3, 4, 9, 5, -1, -1, -1, -1},
  {7, 6, 11, 5, 4, 10, 4, 2, 10, 4, 0, 2, -1, -1, -1, -1},
  {3, 4, 8, 3, 5, 4, 3, 2, 5, 10, 5, 2, 11, 7, 6, -1},
  {7, 2, 3, 7, 6, 2, 5, 4, 9, -1, -1, -1, -1, -1, -1, -1},
  {9, 5, 4, 0, 8, 6, 0, 6, 2, 6, 8, 7, -1, -1, -1, -1},
  {3, 6, 2, 3, 7, 6, 1, 5, 0, 5, 4, 0, -1, -1, -1, -1},
  {6, 2, 8, 6, 8, 7, 2, 1, 8, 4, 8, 5, 1, 5, 8, -1},
  {9, 5, 4, 10, 1, 6, 1, 7, 6, 1, 3, 7, -1, -1, -1, -1},
  {1, 6, 10, 1, 7, 6, 1, 0, 7, 8, 7, 0, 9, 5, 4, -1},
  {4, 0, 10, 4, 10, 5, 0, 3, 10, 6, 10, 7, 3, 7, 10, -1},
  {7, 6, 10, 7, 10, 8, 5, 4, 10, 4, 8, 10, -1, -1, -1, -1},
  {6, 9, 5, 6, 11, 9, 11, 8, 9, -1, -1, -1, -1, -1, -1, -1},
  {3, 6, 11, 0, 6, 3, 0, 5, 6, 0, 9, 5, -1, -1, -1, -1},
  {0, 11, 8, 0, 5, 11, 0, 1, 5, 5, 6, 11, -1, -1, -1, -1},
  {6, 11, 3, 6, 3, 5, 5, 3, 1, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 10, 9, 5, 11, 9, 11, 8, 11, 5, 6, -1, -1, -1, -1},
  {0, 11, 3, 0, 6, 11, 0, 9, 6, 5, 6, 9, 1, 2, 10, -1},
  {11, 8, 5, 11, 5, 6, 8, 0, 5, 10, 5, 2, 0, 2, 5, -1},
  {6, 11, 3, 6, 3, 5, 2, 10, 3, 10, 5, 3, -1, -1, -1, -1},
  {5, 8, 9, 5, 2, 8, 5, 6, 2, 3, 8, 2, -1, -1, -1, -1},
  {9, 5, 6, 9, 6, 0, 0, 6, 2, -1, -1, -1, -1, -1, -1, -1},
  {1, 5, 8, 1, 8, 0, 5, 6, 8, 3, 8, 2, 6, 2, 8, -1},
  {1, 5, 6, 2, 1, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 3, 6, 1, 6, 10, 3, 8, 6, 5, 6, 9, 8, 9, 6, -1},
  {10, 1, 0, 10, 0, 6, 9, 5, 0, 5, 6, 0, -1, -1, -1, -1},
  {0, 3, 8, 5, 6, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {10, 5, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {11, 5, 10, 7, 5, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {11, 5, 10, 11, 7, 5, 8, 3, 0, -1, -1, -1, -1, -1, -1, -1},
  {5, 11, 7, 5, 10, 11, 1, 9, 0, -1, -1, -1, -1, -1, -1, -1},
  {10, 7, 5, 10, 11, 7, 9, 8, 1, 8, 3, 1, -1, -1, -1, -1},
  {11, 1, 2, 11, 7, 1, 7, 5, 1, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 3, 1, 2, 7, 1, 7, 5, 7, 2, 11, -1, -1, -1, -1},
  {9, 7, 5, 9, 2, 7, 9, 0, 2, 2, 11, 7, -1, -1, -1, -1},
  {7, 5, 2, 7, 2, 11, 5, 9, 2, 3, 2, 8, 9, 8, 2, -1},
  {2, 5, 10, 2, 3, 5, 3, 7, 5, -1, -1, -1, -1, -1, -1, -1},
  {8, 2, 0, 8, 5, 2, 8, 7, 5, 10, 2, 5, -1, -1, -1, -1},
  {9, 0, 1, 5, 10, 3, 5, 3, 7, 3, 10, 2, -1, -1, -1, -1},
  {9, 8, 2, 9, 2, 1, 8, 7, 2, 10, 2, 5, 7, 5, 2, -1},
  {1, 3, 5, 3, 7, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 7, 0, 7, 1, 1, 7, 5, -1, -1, -1, -1, -1, -1, -1},
  {9, 0, 3, 9, 3, 5, 5, 3, 7, -1, -1, -1, -1, -1, -1, -1},
  {9, 8, 7, 5, 9, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {5, 8, 4, 5, 10, 8, 10, 11, 8, -1, -1, -1, -1, -1, -1, -1},
  {5, 0, 4, 5, 11, 0, 5, 10, 11, 11, 3, 0, -1, -1, -1, -1},
  {0, 1, 9, 8, 4, 10, 8, 10, 11, 10, 4, 5, -1, -1, -1, -1},
  {10, 11, 4, 10, 4, 5, 11, 3, 4, 9, 4, 1, 3, 1, 4, -1},
  {2, 5, 1, 2, 8, 5, 2, 11, 8, 4, 5, 8, -1, -1, -1, -1},
  {0, 4, 11, 0, 11, 3, 4, 5, 11, 2, 11, 1, 5, 1, 11, -1},
  {0, 2, 5, 0, 5, 9, 2, 11, 5, 4, 5, 8, 11, 8, 5, -1},
  {9, 4, 5, 2, 11, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {2, 5, 10, 3, 5, 2, 3, 4, 5, 3, 8, 4, -1, -1, -1, -1},
  {5, 10, 2, 5, 2, 4, 4, 2, 0, -1, -1, -1, -1, -1, -1, -1},
  {3, 10, 2, 3, 5, 10, 3, 8, 5, 4, 5, 8, 0, 1, 9, -1},
  {5, 10, 2, 5, 2, 4, 1, 9, 2, 9, 4, 2, -1, -1, -1, -1},
  {8, 4, 5, 8, 5, 3, 3, 5, 1, -1, -1, -1, -1, -1, -1, -1},
  {0, 4, 5, 1, 0, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {8, 4, 5, 8, 5, 3, 9, 0, 5, 0, 3, 5, -1, -1, -1, -1},
  {9, 4, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 11, 7, 4, 9, 11, 9, 10, 11, -1, -1, -1, -1, -1, -1, -1},
  {0, 8, 3, 4, 9, 7, 9, 11, 7, 9, 10, 11, -1, -1, -1, -1},
  {1, 10, 11, 1, 11, 4, 1, 4, 0, 7, 4, 11, -1, -1, -1, -1},
  {3, 1, 4, 3, 4, 8, 1, 10, 4, 7, 4, 11, 10, 11, 4, -1},
  {4, 11, 7, 9, 11, 4, 9, 2, 11, 9, 1, 2, -1, -1, -1, -1},
  {9, 7, 4, 9, 11, 7, 9, 1, 11, 2, 11, 1, 0, 8, 3, -1},
  {11, 7, 4, 11, 4, 2, 2, 4, 0, -1, -1, -1, -1, -1, -1, -1},
  {11, 7, 4, 11, 4, 2, 8, 3, 4, 3, 2, 4, -1, -1, -1, -1},
  {2, 9, 10, 2, 7, 9, 2, 3, 7, 7, 4, 9, -1, -1, -1, -1},
  {9, 10, 7, 9, 7, 4, 10, 2, 7, 8, 7, 0, 2, 0, 7, -1},
  {3, 7, 10, 3, 10, 2, 7, 4, 10, 1, 10, 0, 4, 0, 10, -1},
  {1, 10, 2, 8, 7, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 9, 1, 4, 1, 7, 7, 1, 3, -1, -1, -1, -1, -1, -1, -1},
  {4, 9, 1, 4, 1, 7, 0, 8, 1, 8, 7, 1, -1, -1, -1, -1},
  {4, 0, 3, 7, 4, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {4, 8, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {9, 10, 8, 10, 11, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {3, 0, 9, 3, 9, 11, 11, 9, 10, -1, -1, -1, -1, -1, -1, -1},
  {0, 1, 10, 0, 10, 8, 8, 10, 11, -1, -1, -1, -1, -1, -1, -1},
  {3, 1, 10, 11, 3, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 2, 11, 1, 11, 9, 9, 11, 8, -1, -1, -1, -1, -1, -1, -1},
  {3, 0, 9, 3, 9, 11, 1, 2, 9, 2, 11, 9, -1, -1, -1, -1},
  {0, 2, 11, 8, 0, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {3, 2, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {2, 3, 8, 2, 8, 10, 10, 8, 9, -1, -1, -1, -1, -1, -1, -1},
  {9, 10, 2, 0, 9, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {2, 3, 8, 2, 8, 10, 0, 1, 8, 1, 10, 8, -1, -1, -1, -1},
  {1, 10, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {1, 3, 8, 9, 1, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 9, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {0, 3, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
  {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}
};

// Canonical edge endpoints (vertex index pairs) matching Paul Bourke numbering
constexpr int kEdgeConn[12][2] =
{
  {0, 1}, {1, 2}, {3, 2}, {0, 3},
  {4, 5}, {5, 6}, {7, 6}, {4, 7},
  {0, 4}, {1, 5}, {2, 6}, {3, 7}
};

// Offsets of the 8 cube corners relative to (x, y, z)
constexpr int kCornerOffset[8][3] =
{
  {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
  {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}
};

// Canonical owner node offset (dx, dy, dz) and axis (0=+X, 1=+Y, 2=+Z) for each edge
constexpr int kEdgeOwner[12][4] =
{
  {0, 0, 0, 0}, {1, 0, 0, 1}, {0, 1, 0, 0}, {0, 0, 0, 1},
  {0, 0, 1, 0}, {1, 0, 1, 1}, {0, 1, 1, 0}, {0, 0, 1, 1},
  {0, 0, 0, 2}, {1, 0, 0, 2}, {1, 1, 0, 2}, {0, 1, 0, 2}
};

} // namespace

bool IsoChartCameraFrame::projectPoint(const Vec3d& p, float viewX, float viewY,
                                       float viewW, float viewH, float& outX, float& outY) const
{
  double cx = 0.0, cy = 0.0, cz = 0.0, cw = 0.0;
  vpMat.transformPoint(p.x, p.y, p.z, 1.0, cx, cy, cz, cw);
  if (cw <= 1e-4) return false;
  const double ndcX = cx / cw;
  const double ndcY = cy / cw;
  if (!std::isfinite(ndcX) || !std::isfinite(ndcY)) return false;
  outX = viewX + static_cast<float>((ndcX * 0.5 + 0.5) * static_cast<double>(viewW));
  outY = viewY + static_cast<float>((1.0 - (ndcY * 0.5 + 0.5)) * static_cast<double>(viewH));
  return true;
}

IsoBoxState::IsoBoxState()
{
  slots[0].enabled = true;
  slots[0].isoValue = 33.0f;
  slots[0].opacity = 0.18f;
  slots[0].color[0] = 0.15f;
  slots[0].color[1] = 0.85f;
  slots[0].color[2] = 0.15f;

  slots[1].enabled = true;
  slots[1].isoValue = 43.0f;
  slots[1].opacity = 0.45f;
  slots[1].color[0] = 0.95f;
  slots[1].color[1] = 0.85f;
  slots[1].color[2] = 0.10f;

  slots[2].enabled = true;
  slots[2].isoValue = 53.0f;
  slots[2].opacity = 1.00f;
  slots[2].color[0] = 0.95f;
  slots[2].color[1] = 0.15f;
  slots[2].color[2] = 0.15f;
}

void IsoBoxState::getControlPoints(Vec3d outEcef[5], bool flatMode) const
{
  (void)flatMode;
  constexpr double kLiftKm = 0.35;
  const double dLon = wrapDeltaLon(maxLon - minLon);
  const double midLat = 0.5 * (minLat + maxLat);
  const double midLon = wrapLon(minLon + 0.5 * dLon);
  outEcef[0] = latLonHeightToECEF(minLat, minLon, kLiftKm); // SW
  outEcef[1] = latLonHeightToECEF(minLat, maxLon, kLiftKm); // SE
  outEcef[2] = latLonHeightToECEF(maxLat, maxLon, kLiftKm); // NE
  outEcef[3] = latLonHeightToECEF(maxLat, minLon, kLiftKm); // NW
  outEcef[4] = latLonHeightToECEF(midLat, midLon, kLiftKm); // Center
}

void IsoBoxState::beginHandleDrag(IsoBoxHandle handle, double startLat, double startLon)
{
  activeHandle = handle;
  dragging = true;
  dragStartLat = startLat;
  dragStartLon = startLon;
  dragOrigMinLat = minLat;
  dragOrigMaxLat = maxLat;
  dragOrigMinLon = minLon;
  dragOrigMaxLon = maxLon;
}

void IsoBoxState::moveHandle(IsoBoxHandle handle, double targetLat, double targetLon)
{
  targetLat = std::clamp(targetLat, -kMaxLatDeg, kMaxLatDeg);
  targetLon = wrapLon(targetLon);

  switch (handle) {
    case IsoBoxHandle::SW:
      minLat = std::min(targetLat, maxLat - kMinBoxSpanDeg);
      minLon = wrapLon(std::min(targetLon, maxLon - kMinBoxSpanDeg));
      break;
    case IsoBoxHandle::SE:
      minLat = std::min(targetLat, maxLat - kMinBoxSpanDeg);
      maxLon = wrapLon(std::max(targetLon, minLon + kMinBoxSpanDeg));
      break;
    case IsoBoxHandle::NE:
      maxLat = std::max(targetLat, minLat + kMinBoxSpanDeg);
      maxLon = wrapLon(std::max(targetLon, minLon + kMinBoxSpanDeg));
      break;
    case IsoBoxHandle::NW:
      maxLat = std::max(targetLat, minLat + kMinBoxSpanDeg);
      minLon = wrapLon(std::min(targetLon, maxLon - kMinBoxSpanDeg));
      break;
    case IsoBoxHandle::Center: {
      const double dLat = targetLat - dragStartLat;
      const double dLon = wrapDeltaLon(targetLon - dragStartLon);
      const double hLat = 0.5 * (dragOrigMaxLat - dragOrigMinLat);
      const double midLat = std::clamp(0.5 * (dragOrigMinLat + dragOrigMaxLat) + dLat,
                                       -kMaxLatDeg + hLat, kMaxLatDeg - hLat);
      minLat = midLat - hLat;
      maxLat = midLat + hLat;
      minLon = wrapLon(dragOrigMinLon + dLon);
      maxLon = wrapLon(dragOrigMaxLon + dLon);
      break;
    }
    default:
      return;
  }

  if (maxLat - minLat < kMinBoxSpanDeg) {
    const double mid = 0.5 * (minLat + maxLat);
    minLat = std::clamp(mid - 0.5 * kMinBoxSpanDeg, -kMaxLatDeg, kMaxLatDeg - kMinBoxSpanDeg);
    maxLat = minLat + kMinBoxSpanDeg;
  }
  const double dLon = wrapDeltaLon(maxLon - minLon);
  if (dLon < kMinBoxSpanDeg) {
    maxLon = wrapLon(minLon + kMinBoxSpanDeg);
  }

  markGridDirty();
  boxMeshDirty = true;
}

void IsoBoxState::markGridDirty()
{
  gridDirty = true;
  floorDirty = true;
  markAllExtractDirty();
  boxMeshDirty = true;
}

void IsoBoxState::markAllExtractDirty()
{
  for (auto& s : slots) {
    s.extractDirty = true;
    s.projectDirty = true;
    s.chartProjectDirty = true;
  }
}

void IsoBoxState::markAllProjectDirty()
{
  for (auto& s : slots) {
    s.projectDirty = true;
  }
  boxMeshDirty = true;
}

void IsoBoxState::markAllChartProjectDirty()
{
  for (auto& s : slots) {
    s.chartProjectDirty = true;
  }
}

void IsoBoxState::syncUnlockedSlotColors(const LoadedVolume& vol)
{
  if (!vol.colorMap) return;
  for (auto& s : slots) {
    if (s.lockColor) continue;
    const RgColor c = vol.colorMap->getColor(s.isoValue);
    if (c.a > 0) {
      s.color[0] = c.r / 255.0f;
      s.color[1] = c.g / 255.0f;
      s.color[2] = c.b / 255.0f;
    }
  }
}

bool IsoBoxState::isZeroCenteredDiverging(const LoadedVolume& vol, float rMin, float rMax)
{
  if (!vol.colorMap) return false;
  if (!(rMin < 0.0f && rMax > 0.0f)) return false;

  const float absMin = std::abs(rMin);
  const float absMax = std::abs(rMax);
  if (std::min(absMin, absMax) < 0.70f * std::max(absMin, absMax)) {
    return false;
  }

  // Require neutral or transparent pivot at zero
  const RgColor zc = vol.colorMap->getColor(0.0);
  if (zc.a > 0) {
    const int zMx = std::max({ static_cast<int>(zc.r), static_cast<int>(zc.g), static_cast<int>(zc.b) });
    const int zMn = std::min({ static_cast<int>(zc.r), static_cast<int>(zc.g), static_cast<int>(zc.b) });
    if ((zMx - zMn) >= 40) return false;
  }

  // Require vivid colors on both negative and positive sides of zero
  bool hasVividNeg = false;
  bool hasVividPos = false;
  for (const auto& b : vol.colorMap->bins) {
    if (b.u < -90000.0 || b.l < -90000.0) continue;
    if (!std::isfinite(b.l) || !std::isfinite(b.u) || b.u <= b.l) continue;
    if (b.a == 0 && (!b.isLinear || b.a2 == 0)) continue;

    const int mx1 = std::max({ static_cast<int>(b.r), static_cast<int>(b.g), static_cast<int>(b.b) });
    const int mn1 = std::min({ static_cast<int>(b.r), static_cast<int>(b.g), static_cast<int>(b.b) });
    float chroma = static_cast<float>(mx1 - mn1);
    if (b.isLinear) {
      const int mx2 = std::max({ static_cast<int>(b.r2), static_cast<int>(b.g2), static_cast<int>(b.b2) });
      const int mn2 = std::min({ static_cast<int>(b.r2), static_cast<int>(b.g2), static_cast<int>(b.b2) });
      chroma = 0.5f * (chroma + static_cast<float>(mx2 - mn2));
    }
    if (chroma < 40.0f) continue;

    if (b.u <= 1e-4) hasVividNeg = true;
    if (b.l >= -1e-4) hasVividPos = true;
    if (hasVividNeg && hasVividPos) return true;
  }
  return false;
}

IsoFloorMode IsoBoxState::effectiveFloorMode() const
{
  if (floorMode != IsoFloorMode::Auto) return floorMode;
  return isDivergingProduct ? IsoFloorMode::MaxAbs : IsoFloorMode::Max;
}

const char* IsoBoxState::floorModeLabel(IsoFloorMode mode)
{
  switch (mode) {
    case IsoFloorMode::Auto:   return "Auto";
    case IsoFloorMode::Max:    return "Max";
    case IsoFloorMode::Min:    return "Min";
    case IsoFloorMode::MaxAbs: return "Max |v|";
    case IsoFloorMode::Base:   return "Base";
  }
  return "Auto";
}

void IsoBoxState::syncColorMapAndDefaults(const LoadedVolume& vol)
{
  if (vol.colorMapName == lastColorMapName) return;
  lastColorMapName = vol.colorMapName;

  float vmin = std::numeric_limits<float>::infinity();
  float vmax = -std::numeric_limits<float>::infinity();
  if (vol.colorMap) {
    for (const auto& b : vol.colorMap->bins) {
      if (b.u < -90000.0) continue;
      if (b.a == 0 && (!b.isLinear || b.a2 == 0)) continue;
      if (b.l < -90000.0) {
        if (std::isfinite(b.u)) {
          vmin = std::min(vmin, static_cast<float>(b.u));
          vmax = std::max(vmax, static_cast<float>(b.u));
        }
        continue;
      }
      if (!std::isfinite(b.l) || !std::isfinite(b.u) || b.u <= b.l) continue;
      vmin = std::min(vmin, static_cast<float>(b.l));
      vmax = std::max(vmax, static_cast<float>(b.u));
    }
  }

  if (std::isfinite(vmin) && std::isfinite(vmax) && vmax > vmin) {
    rangeMin = vmin;
    rangeMax = vmax;
  } else {
    rangeMin = -20.0f;
    rangeMax = 75.0f;
  }

  isDivergingProduct = isZeroCenteredDiverging(vol, rangeMin, rangeMax);
  for (auto& s : slots) {
    s.polarityLocked = false;
  }
  autoShellPending = true;
  floorDirty = true;
  syncUnlockedSlotColors(vol);
}

void IsoBoxState::applyAutoShellPreset(const LoadedVolume& vol, IsoAutoPolarity polarity)
{
  struct BinInfo
  {
    float l = 0.0f;
    float u = 0.0f;
    float chroma = 0.0f;
  };
  std::vector<BinInfo> visBins;
  if (vol.colorMap) {
    for (const auto& b : vol.colorMap->bins) {
      if (b.u < -90000.0 || b.l < -90000.0) continue;
      if (!std::isfinite(b.l) || !std::isfinite(b.u) || b.u <= b.l) continue;
      if (b.a == 0 && (!b.isLinear || b.a2 == 0)) continue;

      const int mx1 = std::max({ static_cast<int>(b.r), static_cast<int>(b.g), static_cast<int>(b.b) });
      const int mn1 = std::min({ static_cast<int>(b.r), static_cast<int>(b.g), static_cast<int>(b.b) });
      float chroma = static_cast<float>(mx1 - mn1);
      if (b.isLinear) {
        const int mx2 = std::max({ static_cast<int>(b.r2), static_cast<int>(b.g2), static_cast<int>(b.b2) });
        const int mn2 = std::min({ static_cast<int>(b.r2), static_cast<int>(b.g2), static_cast<int>(b.b2) });
        chroma = 0.5f * (chroma + static_cast<float>(mx2 - mn2));
      }
      visBins.push_back({ static_cast<float>(b.l), static_cast<float>(b.u), chroma });
    }
  }

  auto buildUniqueSnaps = [&](float lo, float hi) -> std::vector<float> {
    std::vector<float> snaps;
    for (const auto& bi : visBins) {
      if (bi.l >= lo - 1e-4f && bi.l <= hi + 1e-4f) snaps.push_back(bi.l);
      if (bi.u >= lo - 1e-4f && bi.u <= hi + 1e-4f) snaps.push_back(bi.u);
    }
    std::sort(snaps.begin(), snaps.end());
    snaps.erase(std::unique(snaps.begin(), snaps.end(), [](float a, float b) {
      return std::abs(a - b) < 1e-3f;
    }), snaps.end());
    return snaps;
  };

  auto snapVal = [](float raw, float lo, float hi, const std::vector<float>& snaps, float tol) -> float {
    float best = raw;
    float bestDist = tol;
    for (float s : snaps) {
      if (s < lo - 1e-4f || s > hi + 1e-4f) continue;
      const float d = std::abs(s - raw);
      if (d < bestDist) {
        bestDist = d;
        best = s;
      }
    }
    return std::clamp(best, lo, hi);
  };

  // Sequential products with Auto polarity preserve the exact classic algorithm (e.g. 33 / 43 / 53 dBZ)
  if (!isDivergingProduct && polarity == IsoAutoPolarity::Auto) {
    float activeMin = rangeMin;
    float activeMax = rangeMax;
    if (!visBins.empty()) {
      size_t firstVivid = 0;
      while (firstVivid < visBins.size() && visBins[firstVivid].chroma < 35.0f) {
        ++firstVivid;
      }
      size_t lastVivid = visBins.size();
      while (lastVivid > firstVivid && visBins[lastVivid - 1].chroma < 35.0f) {
        --lastVivid;
      }
      if (firstVivid < lastVivid) {
        activeMin = visBins[firstVivid].l;
        activeMax = visBins[lastVivid - 1].u;
      }
    }

    const std::vector<float> snaps = buildUniqueSnaps(activeMin, activeMax);
    float effMin = activeMin;
    float effMax = activeMax;
    if (fieldValid && fieldMax > activeMin + 1e-3f) {
      effMax = std::min(activeMax, fieldMax);
    } else if (fieldValid && fieldMax > fieldMin + 1e-3f) {
      effMin = fieldMin;
      effMax = fieldMax;
    }
    if (effMax <= effMin + 1e-3f) {
      effMin = rangeMin;
      effMax = rangeMax;
    }

    const float span = std::max(effMax - effMin, 1e-3f);
    const float minGap = std::max(0.05f * span, 1e-3f);
    const float snapTol = 0.12f * span;

    auto pickTarget = [&](float frac, float lowerBound) -> float {
      const float raw = effMin + frac * span;
      float best = raw;
      float bestDist = snapTol;
      for (float s : snaps) {
        if (s <= lowerBound) continue;
        if (s > effMax + 1e-4f) continue;
        const float d = std::abs(s - raw);
        if (d < bestDist) {
          bestDist = d;
          best = s;
        }
      }
      return std::clamp(best, std::min(lowerBound + minGap, rangeMax), rangeMax);
    };

    float v0 = pickTarget(0.32f, effMin - minGap);
    float v1 = pickTarget(0.58f, v0 + minGap * 0.5f);
    float v2 = pickTarget(0.82f, v1 + minGap * 0.5f);

    v0 = std::clamp(v0, rangeMin, rangeMax);
    if (v1 <= v0 + minGap * 0.5f) v1 = std::min(rangeMax, v0 + minGap);
    if (v2 <= v1 + minGap * 0.5f) v2 = std::min(rangeMax, v1 + minGap);

    const float vals[kMaxIsoSurfaces] = { v0, v1, v2 };
    const float ops[kMaxIsoSurfaces] = { 0.18f, 0.45f, 1.00f };
    for (int i = 0; i < kMaxIsoSurfaces; ++i) {
      slots[i].enabled = true;
      slots[i].belowThreshold = false;
      slots[i].polarityLocked = false;
      slots[i].isoValue = vals[i];
      slots[i].opacity = ops[i];
      slots[i].lockColor = false;
    }

    autoShellPending = false;
    syncUnlockedSlotColors(vol);
    markAllExtractDirty();
    return;
  }

  // Zero-centered diverging product or explicit polarity override
  float activeNegMin = std::min(rangeMin, 0.0f);
  float activePosMax = std::max(rangeMax, 0.0f);
  for (const auto& bi : visBins) {
    if (bi.chroma < 35.0f) continue;
    activeNegMin = std::min(activeNegMin, bi.l);
    activePosMax = std::max(activePosMax, bi.u);
  }
  if (activeNegMin >= -1e-4f) activeNegMin = std::min(rangeMin, -1.0f);
  if (activePosMax <= 1e-4f) activePosMax = std::max(rangeMax, 1.0f);

  const float posPeak = fieldValid ? std::max(0.0f, fieldMax) : activePosMax;
  const float negPeak = fieldValid ? std::max(0.0f, -fieldMin) : -activeNegMin;

  IsoAutoPolarity resolved = polarity;
  if (resolved == IsoAutoPolarity::Auto) {
    if (fieldValid && posPeak > 1e-3f && negPeak > 1e-3f &&
        std::min(posPeak, negPeak) >= 0.45f * std::max(posPeak, negPeak)) {
      resolved = IsoAutoPolarity::Bipolar;
    } else if (fieldValid && negPeak > posPeak) {
      resolved = IsoAutoPolarity::Negative;
    } else {
      resolved = IsoAutoPolarity::Positive;
    }
  }

  const float effPosMax = (fieldValid && posPeak > 1e-3f) ? std::min(activePosMax, posPeak) : activePosMax;
  const float effNegMin = (fieldValid && negPeak > 1e-3f) ? std::max(activeNegMin, -negPeak) : activeNegMin;
  const std::vector<float> posSnaps = buildUniqueSnaps(0.0f, activePosMax);
  const std::vector<float> negSnaps = buildUniqueSnaps(activeNegMin, 0.0f);

  float vals[kMaxIsoSurfaces] = { 0.0f, 0.0f, 0.0f };
  bool belowFlags[kMaxIsoSurfaces] = { false, false, false };
  float ops[kMaxIsoSurfaces] = { 0.18f, 0.45f, 1.00f };

  if (resolved == IsoAutoPolarity::Positive) {
    const float span = std::max(effPosMax, 1e-3f);
    const float minGap = std::max(0.05f * span, 1e-3f);
    const float tol = 0.12f * span;
    float v0 = snapVal(0.32f * span, minGap * 0.5f, effPosMax, posSnaps, tol);
    float v1 = snapVal(0.58f * span, std::min(v0 + minGap, effPosMax), effPosMax, posSnaps, tol);
    float v2 = snapVal(0.82f * span, std::min(v1 + minGap, effPosMax), effPosMax, posSnaps, tol);
    if (v1 <= v0 + minGap * 0.5f) v1 = std::min(rangeMax, v0 + minGap);
    if (v2 <= v1 + minGap * 0.5f) v2 = std::min(rangeMax, v1 + minGap);
    vals[0] = v0; vals[1] = v1; vals[2] = v2;
    belowFlags[0] = belowFlags[1] = belowFlags[2] = false;
  } else if (resolved == IsoAutoPolarity::Negative) {
    const float span = std::max(-effNegMin, 1e-3f);
    const float minGap = std::max(0.05f * span, 1e-3f);
    const float tol = 0.12f * span;
    float v0 = snapVal(-0.32f * span, effNegMin, -minGap * 0.5f, negSnaps, tol);
    float v1 = snapVal(-0.58f * span, effNegMin, std::max(v0 - minGap, effNegMin), negSnaps, tol);
    float v2 = snapVal(-0.82f * span, effNegMin, std::max(v1 - minGap, effNegMin), negSnaps, tol);
    if (v1 >= v0 - minGap * 0.5f) v1 = std::max(rangeMin, v0 - minGap);
    if (v2 >= v1 - minGap * 0.5f) v2 = std::max(rangeMin, v1 - minGap);
    vals[0] = v0; vals[1] = v1; vals[2] = v2;
    belowFlags[0] = belowFlags[1] = belowFlags[2] = true;
  } else {
    // Bipolar / couplet: outer shell on dominant pole, secondary pole core, primary pole core
    const bool negDom = (negPeak >= posPeak);
    const float domSpan = std::max(negDom ? -effNegMin : effPosMax, 1e-3f);
    const float secSpan = std::max(negDom ? effPosMax : -effNegMin, 1e-3f);
    const std::vector<float>& domSnaps = negDom ? negSnaps : posSnaps;
    const std::vector<float>& secSnaps = negDom ? posSnaps : negSnaps;

    const float domSign = negDom ? -1.0f : 1.0f;
    const float secSign = negDom ? 1.0f : -1.0f;
    const float domLo = negDom ? effNegMin : (0.05f * domSpan);
    const float domHi = negDom ? (-0.05f * domSpan) : effPosMax;
    const float secLo = negDom ? (0.05f * secSpan) : effNegMin;
    const float secHi = negDom ? effPosMax : (-0.05f * secSpan);

    vals[0] = snapVal(domSign * 0.40f * domSpan, domLo, domHi, domSnaps, 0.12f * domSpan);
    vals[1] = snapVal(secSign * 0.62f * secSpan, secLo, secHi, secSnaps, 0.12f * secSpan);
    vals[2] = snapVal(domSign * 0.76f * domSpan, domLo, domHi, domSnaps, 0.12f * domSpan);
    if (negDom && vals[2] >= vals[0] - 0.05f * domSpan) {
      vals[2] = std::max(rangeMin, vals[0] - 0.15f * domSpan);
    } else if (!negDom && vals[2] <= vals[0] + 0.05f * domSpan) {
      vals[2] = std::min(rangeMax, vals[0] + 0.15f * domSpan);
    }
    belowFlags[0] = negDom;
    belowFlags[1] = !negDom;
    belowFlags[2] = negDom;
    ops[0] = 0.22f;
    ops[1] = 0.72f;
    ops[2] = 1.00f;
  }

  for (int i = 0; i < kMaxIsoSurfaces; ++i) {
    slots[i].enabled = true;
    slots[i].belowThreshold = belowFlags[i];
    slots[i].polarityLocked = false;
    slots[i].isoValue = std::clamp(vals[i], rangeMin, rangeMax);
    slots[i].opacity = ops[i];
    slots[i].lockColor = false;
  }

  autoShellPending = false;
  syncUnlockedSlotColors(vol);
  markAllExtractDirty();
}

void IsoBoxState::setSlotIsoValue(int slotIdx, float newVal, const LoadedVolume* vol)
{
  if (slotIdx < 0 || slotIdx >= kMaxIsoSurfaces) return;
  newVal = std::clamp(newVal, rangeMin, rangeMax);

  if (linkShells) {
    float delta = newVal - slots[slotIdx].isoValue;
    for (int i = 0; i < kMaxIsoSurfaces; ++i) {
      delta = std::max(delta, rangeMin - slots[i].isoValue);
      delta = std::min(delta, rangeMax - slots[i].isoValue);
    }
    for (int i = 0; i < kMaxIsoSurfaces; ++i) {
      slots[i].isoValue = std::clamp(slots[i].isoValue + delta, rangeMin, rangeMax);
      if (isDivergingProduct && !slots[i].polarityLocked) {
        slots[i].belowThreshold = (slots[i].isoValue < 0.0f);
      }
      slots[i].extractDirty = true;
      slots[i].projectDirty = true;
      slots[i].chartProjectDirty = true;
    }
  } else {
    slots[slotIdx].isoValue = newVal;
    if (isDivergingProduct && !slots[slotIdx].polarityLocked) {
      slots[slotIdx].belowThreshold = (slots[slotIdx].isoValue < 0.0f);
    }
    slots[slotIdx].extractDirty = true;
    slots[slotIdx].projectDirty = true;
    slots[slotIdx].chartProjectDirty = true;
  }

  if (vol) {
    syncUnlockedSlotColors(*vol);
  }
}

void IsoBoxState::toggleSlotPolarity(int slotIdx)
{
  if (slotIdx < 0 || slotIdx >= kMaxIsoSurfaces) return;
  slots[slotIdx].belowThreshold = !slots[slotIdx].belowThreshold;
  slots[slotIdx].polarityLocked = true;
  slots[slotIdx].extractDirty = true;
  slots[slotIdx].projectDirty = true;
  slots[slotIdx].chartProjectDirty = true;
}

void IsoBoxState::sampleScalarGrid(const LoadedVolume& vol, bool coarseDrag)
{
  if (!vol.volume) return;

  int nx = 0, ny = 0, nz = 0;
  gridDimsForPreset(resPreset, coarseDrag, nx, ny, nz);
  const size_t total = static_cast<size_t>(nx) * static_cast<size_t>(ny) * static_cast<size_t>(nz);

  gridNx = nx;
  gridNy = ny;
  gridNz = nz;
  scalars.assign(total, kIsoMissingVal);
  slabMin.assign(static_cast<size_t>(nz), std::numeric_limits<float>::infinity());
  slabMax.assign(static_cast<size_t>(nz), -std::numeric_limits<float>::infinity());

  const double dLon = std::max(wrapDeltaLon(maxLon - minLon), kMinBoxSpanDeg);
  const double dLat = std::max(maxLat - minLat, kMinBoxSpanDeg);
  const double loH = std::max(0.0, std::min(minHeightKm, maxHeightKm - 0.5));
  const double hiH = std::max(loH + 0.5, maxHeightKm);
  const double dH = hiH - loH;

  float fMin = std::numeric_limits<float>::infinity();
  float fMax = -std::numeric_limits<float>::infinity();

  for (int z = 0; z < nz; ++z) {
    const double fz = (nz > 1) ? (static_cast<double>(z) / static_cast<double>(nz - 1)) : 0.0;
    const double hKm = loH + dH * fz;
    float sMin = std::numeric_limits<float>::infinity();
    float sMax = -std::numeric_limits<float>::infinity();
    const bool zEdge = capBoundaries && (z == 0 || z == nz - 1);

    for (int y = 0; y < ny; ++y) {
      const double fy = (ny > 1) ? (static_cast<double>(y) / static_cast<double>(ny - 1)) : 0.0;
      const double lat = std::clamp(minLat + dLat * fy, -89.4, 89.4);
      const bool yEdge = capBoundaries && (y == 0 || y == ny - 1);

      for (int x = 0; x < nx; ++x) {
        const size_t idx = (static_cast<size_t>(z) * static_cast<size_t>(ny) + static_cast<size_t>(y)) *
                           static_cast<size_t>(nx) + static_cast<size_t>(x);
        if (zEdge || yEdge || (capBoundaries && (x == 0 || x == nx - 1))) {
          scalars[idx] = kIsoMissingVal;
          continue;
        }

        const double fx = (nx > 1) ? (static_cast<double>(x) / static_cast<double>(nx - 1)) : 0.0;
        const double lon = wrapLon(minLon + dLon * fx);

        double val = RgConstants::MissingData;
        try {
          val = vol.volume->sample(lat, lon, hKm, interpolate);
        } catch (...) {
          val = RgConstants::MissingData;
        }

        if (RgConstants::isMissing(val) || RgConstants::isUnavailable(val) ||
            RgConstants::isRangeFolded(val) || !std::isfinite(val)) {
          scalars[idx] = kIsoMissingVal;
        } else {
          const double dispVal = vol.colorMapUnitConv.apply(val);
          if (std::isfinite(dispVal)) {
            const float fv = static_cast<float>(dispVal);
            scalars[idx] = fv;
            if (fv < sMin) sMin = fv;
            if (fv > sMax) sMax = fv;
          } else {
            scalars[idx] = kIsoMissingVal;
          }
        }
      }
    }

    slabMin[static_cast<size_t>(z)] = sMin;
    slabMax[static_cast<size_t>(z)] = sMax;
    if (sMin < fMin) fMin = sMin;
    if (sMax > fMax) fMax = sMax;
  }

  fieldValid = std::isfinite(fMin) && std::isfinite(fMax);
  fieldMin = fieldValid ? fMin : 0.0f;
  fieldMax = fieldValid ? fMax : 0.0f;
  gridDirty = false;
  floorDirty = true;
  sampledCoarse = coarseDrag;
  lastVolumeKey = vol.cacheKey;
  markAllExtractDirty();
}

void IsoBoxState::extractSlotMesh(int slotIdx)
{
  if (slotIdx < 0 || slotIdx >= kMaxIsoSurfaces) return;
  IsoSurfaceSlot& slot = slots[slotIdx];
  slot.llhVerts.clear();
  slot.enuNorms.clear();
  slot.triangleCount = 0;
  slot.extractDirty = false;
  slot.projectDirty = true;
  slot.chartProjectDirty = true;

  if (!slot.enabled || !fieldValid || gridNx < 2 || gridNy < 2 || gridNz < 2) {
    return;
  }

  const int nx = gridNx;
  const int ny = gridNy;
  const int nz = gridNz;
  const float iso = slot.isoValue;
  const bool below = slot.belowThreshold;
  const float missFill = below
    ? std::max(rangeMax + 5.0f, iso + 10.0f)
    : std::min(rangeMin - 5.0f, iso - 10.0f);

  const double dLon = std::max(wrapDeltaLon(maxLon - minLon), kMinBoxSpanDeg);
  const double dLat = std::max(maxLat - minLat, kMinBoxSpanDeg);
  const double loH = std::max(0.0, std::min(minHeightKm, maxHeightKm - 0.5));
  const double hiH = std::max(loH + 0.5, maxHeightKm);
  const double dH = hiH - loH;

  const double stepLon = dLon / static_cast<double>(nx - 1);
  const double stepLat = dLat / static_cast<double>(ny - 1);
  const double stepH = dH / static_cast<double>(nz - 1);

  const double midLatRad = degToRad(0.5 * (minLat + maxLat));
  const double kmPerDegLat = earthRadiusKm() * (M_PI / 180.0);
  const double kmPerDegLon = std::max(1.0, kmPerDegLat * std::cos(midLatRad));
  const float dxKm = static_cast<float>(std::max(0.05, stepLon * kmPerDegLon));
  const float dyKm = static_cast<float>(std::max(0.05, stepLat * kmPerDegLat));
  const float dzKm = static_cast<float>(std::max(0.02, stepH));

  auto nodeIdx = [&](int x, int y, int z) -> size_t {
    return (static_cast<size_t>(z) * static_cast<size_t>(ny) + static_cast<size_t>(y)) *
           static_cast<size_t>(nx) + static_cast<size_t>(x);
  };

  auto valAtClamped = [&](int x, int y, int z) -> float {
    x = std::clamp(x, 0, nx - 1);
    y = std::clamp(y, 0, ny - 1);
    z = std::clamp(z, 0, nz - 1);
    const float v = scalars[nodeIdx(x, y, z)];
    return (v > kIsoMissingCheck) ? v : missFill;
  };

  auto gradAt = [&](int x, int y, int z, float& gx, float& gy, float& gz) {
    const float dxi = (x == 0 || x == nx - 1) ? dxKm : (2.0f * dxKm);
    const float dyi = (y == 0 || y == ny - 1) ? dyKm : (2.0f * dyKm);
    const float dzi = (z == 0 || z == nz - 1) ? dzKm : (2.0f * dzKm);
    gx = (valAtClamped(x + 1, y, z) - valAtClamped(x - 1, y, z)) / dxi;
    gy = (valAtClamped(x, y + 1, z) - valAtClamped(x, y - 1, z)) / dyi;
    gz = (valAtClamped(x, y, z + 1) - valAtClamped(x, y, z - 1)) / dzi;
  };

  const size_t totalNodes = static_cast<size_t>(nx) * static_cast<size_t>(ny) * static_cast<size_t>(nz);
  std::vector<uint32_t> edgeVerts(totalNodes * 3, std::numeric_limits<uint32_t>::max());

  // Re-use index vector stored directly in mesh (projectSlotMesh only overwrites posNormVerts)
  std::vector<uint32_t>& indices = slot.mesh.indices;
  indices.clear();

  for (int z = 0; z < nz - 1; ++z) {
    const float zMin = std::min(slabMin[static_cast<size_t>(z)], slabMin[static_cast<size_t>(z + 1)]);
    const float zMax = std::max(slabMax[static_cast<size_t>(z)], slabMax[static_cast<size_t>(z + 1)]);
    if (!std::isfinite(zMin) || !std::isfinite(zMax)) continue;
    if (below ? (iso < zMin) : (iso > zMax)) continue;
    // Note: if iso < zMin (or iso > zMax for below), valid-to-missing edges can still produce boundary shells.

    for (int y = 0; y < ny - 1; ++y) {
      for (int x = 0; x < nx - 1; ++x) {
        float cv[8];
        int cubeIndex = 0;
        for (int k = 0; k < 8; ++k) {
          const int cx = x + kCornerOffset[k][0];
          const int cy = y + kCornerOffset[k][1];
          const int cz = z + kCornerOffset[k][2];
          const float v = scalars[nodeIdx(cx, cy, cz)];
          cv[k] = v;
          if (v > kIsoMissingCheck && (below ? (v <= iso) : (v >= iso))) {
            cubeIndex |= (1 << k);
          }
        }

        const int edgeFlags = kCubeEdgeFlags[cubeIndex];
        if (edgeFlags == 0) continue;

        uint32_t eIdx[12];
        for (int e = 0; e < 12; ++e) {
          if ((edgeFlags & (1 << e)) == 0) continue;

          const int ox = x + kEdgeOwner[e][0];
          const int oy = y + kEdgeOwner[e][1];
          const int oz = z + kEdgeOwner[e][2];
          const int axis = kEdgeOwner[e][3];
          const size_t slotKey = nodeIdx(ox, oy, oz) * 3 + static_cast<size_t>(axis);

          uint32_t vid = edgeVerts[slotKey];
          if (vid == std::numeric_limits<uint32_t>::max()) {
            const int c0 = kEdgeConn[e][0];
            const int c1 = kEdgeConn[e][1];
            const float v0 = cv[c0];
            const float v1 = cv[c1];
            const bool g0 = (v0 > kIsoMissingCheck);
            const bool g1 = (v1 > kIsoMissingCheck);

            float t = 0.5f;
            if (g0 && g1) {
              const float denom = v1 - v0;
              if (std::abs(denom) > 1e-6f) {
                t = std::clamp((iso - v0) / denom, 0.0f, 1.0f);
              }
            } else {
              t = 0.5f;
            }

            const int x0 = x + kCornerOffset[c0][0];
            const int y0 = y + kCornerOffset[c0][1];
            const int z0 = z + kCornerOffset[c0][2];
            const int x1 = x + kCornerOffset[c1][0];
            const int y1 = y + kCornerOffset[c1][1];
            const int z1 = z + kCornerOffset[c1][2];

            const double lat = minLat + (static_cast<double>(y0) + t * static_cast<double>(y1 - y0)) * stepLat;
            const double lon = wrapLon(minLon + (static_cast<double>(x0) + t * static_cast<double>(x1 - x0)) * stepLon);
            const double hKm = loH + (static_cast<double>(z0) + t * static_cast<double>(z1 - z0)) * stepH;

            float g0x, g0y, g0z, g1x, g1y, g1z;
            gradAt(x0, y0, z0, g0x, g0y, g0z);
            gradAt(x1, y1, z1, g1x, g1y, g1z);

            const float nSign = below ? 1.0f : -1.0f;
            float ne = nSign * (g0x + t * (g1x - g0x));
            float nn = nSign * (g0y + t * (g1y - g0y));
            float nu = nSign * (g0z + t * (g1z - g0z));
            const float nlen = std::sqrt(ne * ne + nn * nn + nu * nu);
            if (nlen > 1e-6f && std::isfinite(nlen)) {
              const float inv = 1.0f / nlen;
              ne *= inv; nn *= inv; nu *= inv;
            } else {
              ne = 0.0f; nn = 0.0f; nu = 1.0f;
            }

            vid = static_cast<uint32_t>(slot.llhVerts.size() / 3);
            slot.llhVerts.push_back(static_cast<float>(lat));
            slot.llhVerts.push_back(static_cast<float>(lon));
            slot.llhVerts.push_back(static_cast<float>(hKm));
            slot.enuNorms.push_back(ne);
            slot.enuNorms.push_back(nn);
            slot.enuNorms.push_back(nu);
            edgeVerts[slotKey] = vid;
          }
          eIdx[e] = vid;
        }

        const int8_t* tris = kTriTable[cubeIndex];
        for (int ti = 0; tris[ti] != -1; ti += 3) {
          // Reverse winding (i0, i2, i1) so CCW front faces point outward
          indices.push_back(eIdx[tris[ti]]);
          indices.push_back(eIdx[tris[ti + 2]]);
          indices.push_back(eIdx[tris[ti + 1]]);
        }
      }
    }
  }

  slot.triangleCount = indices.size() / 3;
}

void IsoBoxState::projectSlotMesh(int slotIdx, bool flatMode, int heightScale)
{
  if (slotIdx < 0 || slotIdx >= kMaxIsoSurfaces) return;
  IsoSurfaceSlot& slot = slots[slotIdx];
  slot.projectDirty = false;

  const size_t vCount = slot.llhVerts.size() / 3;
  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));

  slot.mesh.posNormVerts.clear();
  if (!slot.enabled || vCount == 0 || slot.mesh.indices.empty()) {
    slot.mesh.indices.clear();
    slot.triangleCount = 0;
    ++slot.meshGen;
    return;
  }

  slot.mesh.posNormVerts.resize(vCount * 6);
  const Vec3d zAxis(0.0, 0.0, 1.0);

  for (size_t i = 0; i < vCount; ++i) {
    const double lat = slot.llhVerts[i * 3 + 0];
    const double lon = slot.llhVerts[i * 3 + 1];
    const double hKm = slot.llhVerts[i * 3 + 2];
    const Vec3d pos = latLonHeightToECEF(lat, lon, flatMode ? 0.0 : (hKm * hs));

    const Vec3d uz = pos.unit();
    const Vec3d ux = zAxis.cross(uz).unit();
    const Vec3d uy = uz.cross(ux);

    const double ne = slot.enuNorms[i * 3 + 0];
    const double nn = slot.enuNorms[i * 3 + 1];
    const double nu = slot.enuNorms[i * 3 + 2] / (flatMode ? 1.0 : hs);
    const Vec3d n = (ux * ne + uy * nn + uz * nu).unit();

    slot.mesh.posNormVerts[i * 6 + 0] = static_cast<float>(pos.x);
    slot.mesh.posNormVerts[i * 6 + 1] = static_cast<float>(pos.y);
    slot.mesh.posNormVerts[i * 6 + 2] = static_cast<float>(pos.z);
    slot.mesh.posNormVerts[i * 6 + 3] = static_cast<float>(n.x);
    slot.mesh.posNormVerts[i * 6 + 4] = static_cast<float>(n.y);
    slot.mesh.posNormVerts[i * 6 + 5] = static_cast<float>(n.z);
  }

  ++slot.meshGen;
}

void IsoBoxState::computeChartExtents(float& hx, float& hy, float& hz,
                                      double* outWidthKm, double* outDepthKm) const
{
  const double dLon = std::max(wrapDeltaLon(maxLon - minLon), kMinBoxSpanDeg);
  const double dLat = std::max(maxLat - minLat, kMinBoxSpanDeg);
  const double loH = std::max(0.0, std::min(minHeightKm, maxHeightKm - 0.5));
  const double hiH = std::max(loH + 0.5, maxHeightKm);
  const double heightKm = hiH - loH;

  const double midLatRad = degToRad(0.5 * (minLat + maxLat));
  const double kmPerDegLat = earthRadiusKm() * (M_PI / 180.0);
  const double kmPerDegLon = std::max(1.0, kmPerDegLat * std::cos(midLatRad));
  const double widthKm = std::max(1.0, dLon * kmPerDegLon);
  const double depthKm = std::max(1.0, dLat * kmPerDegLat);
  const double maxHoriz = std::max(widthKm, depthKm);

  hx = static_cast<float>(std::max(0.15, widthKm / maxHoriz));
  hy = static_cast<float>(std::max(0.15, depthKm / maxHoriz));
  const double zScale = std::clamp(static_cast<double>(chartZScale), 0.5, 12.0);
  hz = static_cast<float>(std::clamp(2.0 * (heightKm / maxHoriz) * zScale, 0.35, 2.8));

  if (outWidthKm) *outWidthKm = widthKm;
  if (outDepthKm) *outDepthKm = depthKm;
}

IsoChartCameraFrame IsoBoxState::buildChartCamera(int viewW, int viewH) const
{
  IsoChartCameraFrame frame;
  frame.loHKm = std::max(0.0, std::min(minHeightKm, maxHeightKm - 0.5));
  frame.hiHKm = std::max(frame.loHKm + 0.5, maxHeightKm);
  computeChartExtents(frame.hx, frame.hy, frame.hz, &frame.widthKm, &frame.depthKm);

  const double aspect = static_cast<double>(std::max(viewW, 1)) / static_cast<double>(std::max(viewH, 1));
  const double az = degToRad(static_cast<double>(chartYawDeg));
  const double el = degToRad(std::clamp(static_cast<double>(chartPitchDeg), -88.0, 88.0));
  const double dist = std::clamp(static_cast<double>(chartDist), 1.2, 12.0);

  const Vec3d eyeDir(std::cos(el) * std::sin(az),
                     -std::cos(el) * std::cos(az),
                     std::sin(el));
  const Vec3d worldUp = (std::abs(el) > degToRad(86.0))
    ? Vec3d(-std::sin(az), std::cos(az), 0.0)
    : Vec3d(0.0, 0.0, 1.0);
  const Vec3d right = (-eyeDir).cross(worldUp).unit();
  const Vec3d camUp = right.cross(-eyeDir).unit();

  const Vec3d baseTarget(0.0, 0.0, static_cast<double>(frame.hz) * 0.5);
  frame.target = baseTarget + right * static_cast<double>(chartPanX) + camUp * static_cast<double>(chartPanY);
  frame.eye = frame.target + eyeDir * dist;

  const Mat4d view = Mat4d::lookAt(frame.eye, frame.target, worldUp);
  const Mat4d proj = Mat4d::perspective(36.0, aspect, 0.05, 50.0);
  frame.vpMat = proj.multiply(view);
  return frame;
}

void IsoBoxState::resetChartCamera(float yawDeg, float pitchDeg, float dist)
{
  chartYawDeg = yawDeg;
  chartPitchDeg = pitchDeg;
  chartDist = dist;
  chartPanX = 0.0f;
  chartPanY = 0.0f;
}

void IsoBoxState::projectSlotChartMesh(int slotIdx)
{
  if (slotIdx < 0 || slotIdx >= kMaxIsoSurfaces) return;
  IsoSurfaceSlot& slot = slots[slotIdx];
  slot.chartProjectDirty = false;

  const size_t vCount = slot.llhVerts.size() / 3;
  slot.chartMesh.posNormVerts.clear();
  slot.chartMesh.indices.clear();

  if (!slot.enabled || vCount == 0 || slot.mesh.indices.empty()) {
    ++slot.chartMeshGen;
    return;
  }

  float hx = 1.0f, hy = 1.0f, hz = 0.8f;
  double widthKm = 100.0, depthKm = 100.0;
  computeChartExtents(hx, hy, hz, &widthKm, &depthKm);

  const double dLon = std::max(wrapDeltaLon(maxLon - minLon), kMinBoxSpanDeg);
  const double dLat = std::max(maxLat - minLat, kMinBoxSpanDeg);
  const double loH = std::max(0.0, std::min(minHeightKm, maxHeightKm - 0.5));
  const double hiH = std::max(loH + 0.5, maxHeightKm);
  const double dH = hiH - loH;
  const double maxHoriz = std::max(widthKm, depthKm);
  const double zStretch = std::max(0.25, (static_cast<double>(hz) / dH) * (maxHoriz * 0.5));

  slot.chartMesh.posNormVerts.resize(vCount * 6);
  slot.chartMesh.indices = slot.mesh.indices;

  for (size_t i = 0; i < vCount; ++i) {
    const double lat = slot.llhVerts[i * 3 + 0];
    const double lon = slot.llhVerts[i * 3 + 1];
    const double hKm = slot.llhVerts[i * 3 + 2];

    const double fx = std::clamp(wrapDeltaLon(lon - minLon) / dLon, 0.0, 1.0);
    const double fy = std::clamp((lat - minLat) / dLat, 0.0, 1.0);
    const double fz = std::clamp((hKm - loH) / dH, 0.0, 1.0);

    const float px = static_cast<float>((fx * 2.0 - 1.0) * static_cast<double>(hx));
    const float py = static_cast<float>((fy * 2.0 - 1.0) * static_cast<double>(hy));
    const float pz = static_cast<float>(fz * static_cast<double>(hz));

    const double ne = slot.enuNorms[i * 3 + 0];
    const double nn = slot.enuNorms[i * 3 + 1];
    const double nu = slot.enuNorms[i * 3 + 2] / zStretch;
    const Vec3d n = Vec3d(ne, nn, nu).unit();

    slot.chartMesh.posNormVerts[i * 6 + 0] = px;
    slot.chartMesh.posNormVerts[i * 6 + 1] = py;
    slot.chartMesh.posNormVerts[i * 6 + 2] = pz;
    slot.chartMesh.posNormVerts[i * 6 + 3] = static_cast<float>(n.x);
    slot.chartMesh.posNormVerts[i * 6 + 4] = static_cast<float>(n.y);
    slot.chartMesh.posNormVerts[i * 6 + 5] = static_cast<float>(n.z);
  }

  ++slot.chartMeshGen;
}

void IsoBoxState::rebuildFloorComposite(const LoadedVolume& vol)
{
  floorDirty = false;
  if (gridNx < 2 || gridNy < 2 || gridNz < 1 || scalars.empty() || !vol.colorMap) {
    floorW = 0;
    floorH = 0;
    floorRgba.clear();
    ++floorTexGen;
    return;
  }

  floorW = gridNx;
  floorH = gridNy;
  floorRgba.assign(static_cast<size_t>(gridNx) * static_cast<size_t>(gridNy) * 4, 0);

  const IsoFloorMode mode = effectiveFloorMode();
  for (int y = 0; y < gridNy; ++y) {
    for (int x = 0; x < gridNx; ++x) {
      float bestVal = kIsoMissingVal;
      bool found = false;
      for (int z = 0; z < gridNz; ++z) {
        const size_t idx = (static_cast<size_t>(z) * static_cast<size_t>(gridNy) + static_cast<size_t>(y)) *
                           static_cast<size_t>(gridNx) + static_cast<size_t>(x);
        const float v = scalars[idx];
        if (v > kIsoMissingCheck) {
          if (!found) {
            bestVal = v;
            found = true;
            if (mode == IsoFloorMode::Base) break;
          } else if (mode == IsoFloorMode::Max) {
            if (v > bestVal) bestVal = v;
          } else if (mode == IsoFloorMode::Min) {
            if (v < bestVal) bestVal = v;
          } else if (mode == IsoFloorMode::MaxAbs) {
            if (std::abs(v) > std::abs(bestVal)) bestVal = v;
          }
        }
      }
      if (!found) continue;
      const RgColor c = vol.colorMap->getColor(bestVal);
      const size_t outIdx = (static_cast<size_t>(y) * static_cast<size_t>(gridNx) + static_cast<size_t>(x)) * 4;
      floorRgba[outIdx + 0] = c.r;
      floorRgba[outIdx + 1] = c.g;
      floorRgba[outIdx + 2] = c.b;
      floorRgba[outIdx + 3] = c.a;
    }
  }

  ++floorTexGen;
}

void IsoBoxState::rebuildBoxWireframe(bool flatMode, int heightScale)
{
  boxMeshDirty = false;
  boxLineVerts.clear();

  const double hs = static_cast<double>(std::clamp(heightScale, 1, 20));
  const double dLon = std::max(wrapDeltaLon(maxLon - minLon), kMinBoxSpanDeg);
  const double maxLonEff = minLon + dLon;
  const double loH = std::max(0.0, std::min(minHeightKm, maxHeightKm - 0.5));
  const double hiH = std::max(loH + 0.5, maxHeightKm);

  auto pushSeg = [&](const Vec3d& a, const Vec3d& b) {
    boxLineVerts.push_back(static_cast<float>(a.x));
    boxLineVerts.push_back(static_cast<float>(a.y));
    boxLineVerts.push_back(static_cast<float>(a.z));
    boxLineVerts.push_back(static_cast<float>(b.x));
    boxLineVerts.push_back(static_cast<float>(b.y));
    boxLineVerts.push_back(static_cast<float>(b.z));
  };

  auto pushEdge = [&](double lat0, double lon0, double lat1, double lon1, double hKm) {
    constexpr int kSegs = 12;
    for (int s = 0; s < kSegs; ++s) {
      const double t0 = static_cast<double>(s) / kSegs;
      const double t1 = static_cast<double>(s + 1) / kSegs;
      const Vec3d p0 = latLonHeightToECEF(lat0 + (lat1 - lat0) * t0,
                                          wrapLon(lon0 + (lon1 - lon0) * t0), hKm);
      const Vec3d p1 = latLonHeightToECEF(lat0 + (lat1 - lat0) * t1,
                                          wrapLon(lon0 + (lon1 - lon0) * t1), hKm);
      pushSeg(p0, p1);
    }
  };

  auto pushRim = [&](double hKm) {
    pushEdge(minLat, minLon, minLat, maxLonEff, hKm);
    pushEdge(minLat, maxLonEff, maxLat, maxLonEff, hKm);
    pushEdge(maxLat, maxLonEff, maxLat, minLon, hKm);
    pushEdge(maxLat, minLon, minLat, minLon, hKm);
  };

  // Ground footprint
  pushRim(0.35);

  if (!flatMode) {
    const double botH = loH * hs;
    const double topH = hiH * hs;
    if (loH > 0.5) {
      pushRim(botH);
    }
    pushRim(topH);

    // 4 vertical corner posts from ground to top
    const double corners[4][2] = {
      { minLat, minLon },
      { minLat, maxLonEff },
      { maxLat, maxLonEff },
      { maxLat, minLon }
    };
    for (int c = 0; c < 4; ++c) {
      pushSeg(latLonHeightToECEF(corners[c][0], corners[c][1], 0.35),
              latLonHeightToECEF(corners[c][0], corners[c][1], topH));
    }
  }

  ++boxMeshGen;
}

void IsoBoxState::updateForVolume(const LoadedVolume& vol, bool flatMode, int heightScale)
{
  const int clampedHs = std::clamp(heightScale, 1, 20);
  syncColorMapAndDefaults(vol);

  if (vol.cacheKey != lastVolumeKey) {
    gridDirty = true;
  }
  if (lastHeightScale != clampedHs || lastFlatMode != flatMode) {
    lastHeightScale = clampedHs;
    lastFlatMode = flatMode;
    markAllProjectDirty();
  }

  const bool wantCoarse = dragging;
  if (gridDirty || (sampledCoarse && !wantCoarse)) {
    sampleScalarGrid(vol, wantCoarse);
  }

  if (autoShellPending && !wantCoarse) {
    applyAutoShellPreset(vol);
  }

  for (int i = 0; i < kMaxIsoSurfaces; ++i) {
    if (slots[i].extractDirty) {
      extractSlotMesh(i);
    }
    if (slots[i].projectDirty) {
      projectSlotMesh(i, flatMode, clampedHs);
    }
    if (showChartPanel && slots[i].chartProjectDirty) {
      projectSlotChartMesh(i);
    }
  }

  if (showChartPanel && floorDirty) {
    rebuildFloorComposite(vol);
  }

  if (boxMeshDirty) {
    rebuildBoxWireframe(flatMode, clampedHs);
  }
}

void IsoBoxState::clearMeshes()
{
  for (auto& s : slots) {
    s.llhVerts.clear();
    s.enuNorms.clear();
    s.mesh.posNormVerts.clear();
    s.mesh.indices.clear();
    s.chartMesh.posNormVerts.clear();
    s.chartMesh.indices.clear();
    s.triangleCount = 0;
    s.extractDirty = true;
    s.projectDirty = true;
    s.chartProjectDirty = true;
    ++s.meshGen;
    ++s.chartMeshGen;
  }
  scalars.clear();
  slabMin.clear();
  slabMax.clear();
  floorRgba.clear();
  floorW = floorH = 0;
  floorDirty = true;
  ++floorTexGen;
  gridNx = gridNy = gridNz = 0;
  fieldValid = false;
  gridDirty = true;
  lastVolumeKey.clear();
  boxLineVerts.clear();
  boxMeshDirty = true;
  ++boxMeshGen;
}

} // namespace w2sdl
