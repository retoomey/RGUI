#include "rgSnapshot.h"

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#else
#include <GL/gl.h>
#endif

#include <algorithm>

namespace w2sdl
{

bool captureFramebufferRect(int x0, int yTop, int x1, int yBot,
                            int fbW, int fbH,
                            int targetW, int targetH,
                            int& outW, int& outH,
                            std::vector<uint8_t>& outTopDownRGBA)
{
  outW = 0;
  outH = 0;
  outTopDownRGBA.clear();
  if (fbW <= 0 || fbH <= 0) return false;

  const int cx0 = std::clamp(x0, 0, fbW - 1);
  const int cx1 = std::clamp(x1, cx0 + 1, fbW);
  const int cyTop = std::clamp(yTop, 0, fbH - 1);
  const int cyBot = std::clamp(yBot, cyTop + 1, fbH);

  const int w = cx1 - cx0;
  const int h = cyBot - cyTop;
  if (w <= 0 || h <= 0) return false;

  const int glY = fbH - cyBot;
  std::vector<uint8_t> bottomUp(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(cx0, glY, w, h, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());

  std::vector<uint8_t> topDown(bottomUp.size());
  const size_t rowBytes = static_cast<size_t>(w) * 4;
  for (int row = 0; row < h; ++row) {
    const size_t srcOff = static_cast<size_t>(h - 1 - row) * rowBytes;
    const size_t dstOff = static_cast<size_t>(row) * rowBytes;
    std::copy_n(&bottomUp[srcOff], rowBytes, &topDown[dstOff]);
  }

  if (targetW > 0 && targetH > 0 && (targetW != w || targetH != h)) {
    outW = std::clamp(targetW, 1, 8192);
    outH = std::clamp(targetH, 1, 8192);
    outTopDownRGBA.resize(static_cast<size_t>(outW) * static_cast<size_t>(outH) * 4);
    const double scaleX = static_cast<double>(w) / static_cast<double>(outW);
    const double scaleY = static_cast<double>(h) / static_cast<double>(outH);
    for (int y = 0; y < outH; ++y) {
      const double sy = std::clamp((y + 0.5) * scaleY - 0.5, 0.0, static_cast<double>(h - 1));
      const int y0 = static_cast<int>(sy);
      const int y1 = std::min(y0 + 1, h - 1);
      const double fy = sy - y0;
      for (int x = 0; x < outW; ++x) {
        const double sx = std::clamp((x + 0.5) * scaleX - 0.5, 0.0, static_cast<double>(w - 1));
        const int x0i = static_cast<int>(sx);
        const int x1i = std::min(x0i + 1, w - 1);
        const double fx = sx - x0i;
        const uint8_t* p00 = &topDown[(static_cast<size_t>(y0) * w + x0i) * 4];
        const uint8_t* p10 = &topDown[(static_cast<size_t>(y0) * w + x1i) * 4];
        const uint8_t* p01 = &topDown[(static_cast<size_t>(y1) * w + x0i) * 4];
        const uint8_t* p11 = &topDown[(static_cast<size_t>(y1) * w + x1i) * 4];
        uint8_t* dst = &outTopDownRGBA[(static_cast<size_t>(y) * outW + x) * 4];
        for (int c = 0; c < 4; ++c) {
          const double v0 = p00[c] * (1.0 - fx) + p10[c] * fx;
          const double v1 = p01[c] * (1.0 - fx) + p11[c] * fx;
          dst[c] = static_cast<uint8_t>(std::clamp(v0 * (1.0 - fy) + v1 * fy + 0.5, 0.0, 255.0));
        }
      }
    }
  } else {
    outW = w;
    outH = h;
    outTopDownRGBA = std::move(topDown);
  }

  return true;
}

} // namespace w2sdl
