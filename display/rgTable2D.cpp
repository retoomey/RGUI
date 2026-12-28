#include "rgApp.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

// Mode badge now lives in the top toolbar; set to 1 to re-enable the legacy top-left table corner badge.
#ifndef RGUI_TABLE2D_CORNER_MODE_BADGE
#define RGUI_TABLE2D_CORNER_MODE_BADGE 0
#endif

namespace w2sdl
{

namespace
{

struct Table2DDataView
{
  size_t numRows = 0;
  size_t numCols = 0;
  const RgRadialData* rs = nullptr;
  const RgTimeHeightData* thg = nullptr;
  const RgGridData* llg = nullptr;
  double rsDistFirst = 0.0;
  double rsGateW = 0.0;
  double llgLatNW = 0.0;
  double llgLonNW = 0.0;
  double llgDLat = 0.0;
  double llgDLon = 0.0;

  static Table2DDataView from(const LoadedProduct& loaded, int heightLayerIdx)
  {
    Table2DDataView v;
    if (!loaded.data.isValid()) return v;
    productGridDimensions(loaded.data, v.numRows, v.numCols);
    if (loaded.data.kind == RgProductData::Kind::Radial) {
      v.rs = loaded.data.radial.get();
      if (v.rs) {
        v.rsDistFirst = v.rs->distToFirstGateM * 0.001;
        v.rsGateW = v.rs->gateWidthKm;
      }
    } else if (loaded.data.kind == RgProductData::Kind::TimeHeightGrid) {
      v.thg = loaded.data.timeHeight.get();
    } else {
      v.llg = loaded.data.activeGrid(heightLayerIdx);
      if (v.llg) {
        v.llgLatNW = v.llg->origin.latDeg;
        v.llgLonNW = v.llg->origin.lonDeg;
        v.llgDLat = v.llg->latSpacingDeg;
        v.llgDLon = v.llg->lonSpacingDeg;
      }
    }
    return v;
  }

  bool cellRawValue(size_t row, size_t col, double& outVal) const
  {
    outVal = RgConstants::MissingData;
    if (rs) {
      const size_t irow = numRows - 1 - row;
      if (col < rs->numRadials && irow < rs->numGates) {
        outVal = rs->valueAt(col, irow);
        return !RgConstants::isMissing(outVal) && !RgConstants::isUnavailable(outVal);
      }
      return false;
    }
    if (thg) {
      const size_t hIdx = numRows - 1 - row;
      if (col < thg->numTimes && hIdx < thg->numHeights) {
        outVal = thg->valueAt(col, hIdx);
        return !RgConstants::isMissing(outVal) && !RgConstants::isUnavailable(outVal);
      }
      return false;
    }
    if (llg) {
      if (row < llg->numLats && col < llg->numLons) {
        outVal = llg->valueAt(row, col);
        return !RgConstants::isMissing(outVal) && !RgConstants::isUnavailable(outVal);
      }
      return false;
    }
    return false;
  }

  void formatColHeader(size_t col, char* buf, size_t bufSz, bool trimmed = false) const
  {
    if (rs && col < rs->azimuths.size()) {
      std::snprintf(buf, bufSz, trimmed ? "%.2f" : "%6.2f", rs->azimuths[col]);
    } else if (thg && col < thg->timeOffsetsSec.size()) {
      const RgTime ct(thg->baseTime.epochSec + static_cast<int64_t>(std::llround(thg->timeOffsetsSec[col])));
      std::snprintf(buf, bufSz, "%s", ct.formatUTC("%H:%M").c_str());
    } else if (llg) {
      std::snprintf(buf, bufSz, trimmed ? "%.2f" : "%6.2f", llgLonNW + static_cast<double>(col) * llgDLon);
    } else {
      buf[0] = '\0';
    }
  }

  void formatRowHeader(size_t row, bool englishUnits, char* buf, size_t bufSz, bool trimmed = false) const
  {
    if (rs) {
      const size_t irow = numRows - 1 - row;
      const double rngKm = rsDistFirst + static_cast<double>(irow) * rsGateW;
      std::snprintf(buf, bufSz, trimmed ? "%.2f" : "%6.2f", rngKm);
    } else if (thg) {
      const size_t hIdx = numRows - 1 - row;
      if (hIdx < thg->heightsKm.size()) {
        const double hVal = englishUnits
          ? (static_cast<double>(thg->heightsKm[hIdx]) * 3.280839895013123)
          : static_cast<double>(thg->heightsKm[hIdx]);
        std::snprintf(buf, bufSz, "%.2f", hVal);
      } else {
        buf[0] = '\0';
      }
    } else if (llg) {
      std::snprintf(buf, bufSz, trimmed ? "%.2f" : "%6.2f", llgLatNW - static_cast<double>(row) * llgDLat);
    } else {
      buf[0] = '\0';
    }
  }
};

void formatDisplayCell(const LoadedProduct& loaded, double rawVal, bool useDisplayUnits,
                       char* buf, size_t bufSz)
{
  if (RgConstants::isRangeFolded(rawVal)) {
    std::snprintf(buf, bufSz, "RF");
  } else if (RgConstants::isUnavailable(rawVal)) {
    std::snprintf(buf, bufSz, "unavail");
  } else {
    const double dispVal = useDisplayUnits ? loaded.toColorMapValue(rawVal) : rawVal;
    if (std::fabs(dispVal) > 1.0) {
      std::snprintf(buf, bufSz, "%0.2f", dispVal);
    } else {
      std::snprintf(buf, bufSz, "%0.5f", dispVal);
    }
  }
}

uint32_t decodeUtf8(const char*& p, const char* end)
{
  if (p >= end) return 0;
  const unsigned char c0 = static_cast<unsigned char>(*p++);
  if (c0 < 0x80u) return c0;
  if ((c0 & 0xE0u) == 0xC0u && p < end) {
    const unsigned char c1 = static_cast<unsigned char>(*p++);
    return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu);
  }
  if ((c0 & 0xF0u) == 0xE0u && p + 1 < end) {
    const unsigned char c1 = static_cast<unsigned char>(*p++);
    const unsigned char c2 = static_cast<unsigned char>(*p++);
    return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
  }
  if ((c0 & 0xF8u) == 0xF0u && p + 2 < end) {
    const unsigned char c1 = static_cast<unsigned char>(*p++);
    const unsigned char c2 = static_cast<unsigned char>(*p++);
    const unsigned char c3 = static_cast<unsigned char>(*p++);
    return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
  }
  return '?';
}

// Software RGBA rasterization primitives for crisp, arbitrarily sized PNG table exports
struct SoftCanvasRGBA
{
  int w = 0;
  int h = 0;
  std::vector<uint8_t> px;

  SoftCanvasRGBA(int width, int height, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
    : w(width), h(height), px(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u)
  {
    for (int i = 0; i < w * h; ++i) {
      px[static_cast<size_t>(i) * 4u + 0u] = r;
      px[static_cast<size_t>(i) * 4u + 1u] = g;
      px[static_cast<size_t>(i) * 4u + 2u] = b;
      px[static_cast<size_t>(i) * 4u + 3u] = a;
    }
  }

  void blendPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, float alpha)
  {
    if (x < 0 || y < 0 || x >= w || y >= h || alpha <= 0.0f) return;
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    const float inv = 1.0f - a;
    uint8_t* dst = &px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4u];
    dst[0] = static_cast<uint8_t>(std::clamp(r * a + dst[0] * inv + 0.5f, 0.0f, 255.0f));
    dst[1] = static_cast<uint8_t>(std::clamp(g * a + dst[1] * inv + 0.5f, 0.0f, 255.0f));
    dst[2] = static_cast<uint8_t>(std::clamp(b * a + dst[2] * inv + 0.5f, 0.0f, 255.0f));
    dst[3] = 255;
  }

  void fillRect(int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
  {
    const int cx0 = std::clamp(x0, 0, w);
    const int cx1 = std::clamp(x1, 0, w);
    const int cy0 = std::clamp(y0, 0, h);
    const int cy1 = std::clamp(y1, 0, h);
    if (cx1 <= cx0 || cy1 <= cy0) return;
    if (a == 255) {
      for (int y = cy0; y < cy1; ++y) {
        uint8_t* row = &px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(cx0)) * 4u];
        for (int x = cx0; x < cx1; ++x) {
          row[0] = r;
          row[1] = g;
          row[2] = b;
          row[3] = 255;
          row += 4;
        }
      }
    } else {
      const float af = a / 255.0f;
      for (int y = cy0; y < cy1; ++y) {
        for (int x = cx0; x < cx1; ++x) {
          blendPixel(x, y, r, g, b, af);
        }
      }
    }
  }

  void strokeRect(int x0, int y0, int x1, int y1, int thick, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
  {
    const int t = std::max(1, thick);
    fillRect(x0, y0, x1, y0 + t, r, g, b, a);
    fillRect(x0, y1 - t, x1, y1, r, g, b, a);
    fillRect(x0, y0 + t, x0 + t, y1 - t, r, g, b, a);
    fillRect(x1 - t, y0 + t, x1, y1 - t, r, g, b, a);
  }

  static float sampleAtlasAlpha(const ImTextureData& tex, float u, float v)
  {
    if (!tex.Pixels || tex.Width <= 0 || tex.Height <= 0) return 0.0f;
    const float fx = std::clamp(u * static_cast<float>(tex.Width) - 0.5f, 0.0f, static_cast<float>(tex.Width - 1));
    const float fy = std::clamp(v * static_cast<float>(tex.Height) - 0.5f, 0.0f, static_cast<float>(tex.Height - 1));
    const int x0 = static_cast<int>(fx);
    const int y0 = static_cast<int>(fy);
    const int x1 = std::min(x0 + 1, tex.Width - 1);
    const int y1 = std::min(y0 + 1, tex.Height - 1);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    const int bpp = tex.BytesPerPixel;
    const int ch = (bpp == 4) ? 3 : 0;
    const auto readA = [&](int x, int y) -> float {
      const unsigned char* p = tex.Pixels + (static_cast<size_t>(y) * static_cast<size_t>(tex.Width) + static_cast<size_t>(x)) * static_cast<size_t>(bpp);
      return p[ch] * (1.0f / 255.0f);
    };
    const float a00 = readA(x0, y0);
    const float a10 = readA(x1, y0);
    const float a01 = readA(x0, y1);
    const float a11 = readA(x1, y1);
    const float top = a00 * (1.0f - tx) + a10 * tx;
    const float bot = a01 * (1.0f - tx) + a11 * tx;
    return top * (1.0f - ty) + bot * ty;
  }

  void drawText(ImFontBaked* baked, const ImTextureData& tex,
                float x, float y,
                int clipX0, int clipY0, int clipX1, int clipY1,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a,
                const char* text)
  {
    if (!baked || !text || !*text || !tex.Pixels) return;
    const float af = a / 255.0f;
    const int cx0 = std::max(0, clipX0);
    const int cy0 = std::max(0, clipY0);
    const int cx1 = std::min(w, clipX1);
    const int cy1 = std::min(h, clipY1);
    if (cx1 <= cx0 || cy1 <= cy0) return;

    float penX = x;
    const char* p = text;
    const char* end = text + std::strlen(text);
    while (p < end) {
      const uint32_t cp = decodeUtf8(p, end);
      const ImFontGlyph* gl = baked->FindGlyph(static_cast<ImWchar>(cp));
      if (!gl) continue;
      if (gl->Visible && (gl->X1 > gl->X0) && (gl->Y1 > gl->Y0)) {
        const float gx0 = penX + gl->X0;
        const float gy0 = y + gl->Y0;
        const float gx1 = penX + gl->X1;
        const float gy1 = y + gl->Y1;
        const float invGW = 1.0f / (gx1 - gx0);
        const float invGH = 1.0f / (gy1 - gy0);
        const int ix0 = std::max(cx0, static_cast<int>(std::floor(gx0)));
        const int iy0 = std::max(cy0, static_cast<int>(std::floor(gy0)));
        const int ix1 = std::min(cx1, static_cast<int>(std::ceil(gx1)));
        const int iy1 = std::min(cy1, static_cast<int>(std::ceil(gy1)));
        for (int py = iy0; py < iy1; ++py) {
          const float ty = (static_cast<float>(py) + 0.5f - gy0) * invGH;
          if (ty < 0.0f || ty > 1.0f) continue;
          const float v = gl->V0 + (gl->V1 - gl->V0) * ty;
          for (int pxPos = ix0; pxPos < ix1; ++pxPos) {
            const float tx = (static_cast<float>(pxPos) + 0.5f - gx0) * invGW;
            if (tx < 0.0f || tx > 1.0f) continue;
            const float u = gl->U0 + (gl->U1 - gl->U0) * tx;
            const float cov = sampleAtlasAlpha(tex, u, v);
            if (cov > 0.005f) {
              blendPixel(pxPos, py, r, g, b, cov * af);
            }
          }
        }
      }
      penX += gl->AdvanceX;
    }
  }
};

void prewarmGlyphs(ImFontBaked* baked, const std::string& extraUtf8)
{
  if (!baked) return;
  for (ImWchar cp = 32; cp <= 126; ++cp) {
    baked->FindGlyph(cp);
  }
  baked->FindGlyph(0x00B0); // degree symbol
  const char* p = extraUtf8.c_str();
  const char* end = p + extraUtf8.size();
  while (p < end) {
    const uint32_t cp = decodeUtf8(p, end);
    if (cp > 0) baked->FindGlyph(static_cast<ImWchar>(cp));
  }
}

std::string buildAutoTableTitle(const wg_DataManager& data,
                                const ProductLayer* layer,
                                const LoadedProduct& loaded,
                                const Table2DDataView& dv,
                                int heightLayerIdx,
                                bool englishUnits)
{
  std::string out;
  if (layer) {
    out = layer->sourceName + "  " + data.getShortName(layer->productName);
    if (!layer->subtype.empty()) {
      out += " (" + layer->subtype + ")";
    }
    if (layer->currentTime.getSecondsSinceEpoch() > 0) {
      out += "  |  " + layer->currentTime.formatUTC("%Y-%m-%d %H:%M:%S UTC");
    }
  } else {
    out = "2D Tracking Table";
  }
  if (dv.llg && loaded.data.kind == RgProductData::Kind::LatLonHeightGrid &&
      loaded.data.heightGrid) {
    out += "  |  " + loaded.data.heightGrid->formatLayerLabel(
                       static_cast<size_t>(std::max(0, heightLayerIdx)), englishUnits);
  }
  return out;
}

struct Table2DPngLayout
{
  size_t r0 = 0, r1 = 0, c0 = 0, c1 = 0;
  size_t visRows = 0, visCols = 0;
  float fontSize = 14.0f;
  float titleFontSize = 16.0f;
  int padX = 6;
  int padY = 4;
  int cellW = 64;
  int cellH = 22;
  int leftW = 64;
  int topH = 22;
  int titleH = 0;
  int totalW = 64;
  int totalH = 22;
  std::string titleText;

  static Table2DPngLayout compute(const Table2DState& tbl,
                                  const LoadedProduct& loaded,
                                  const Table2DDataView& dv,
                                  const Table2DPngExportOptions& opts,
                                  const std::string& autoTitle,
                                  ImFont* font,
                                  float baseFontSize)
  {
    Table2DPngLayout lo;
    resolveTable2DWindow(tbl, dv.numRows, dv.numCols,
                         opts.regionMode, opts.centerRows, opts.centerCols,
                         lo.r0, lo.r1, lo.c0, lo.c1);
    lo.visRows = (lo.r1 > lo.r0) ? (lo.r1 - lo.r0) : 0;
    lo.visCols = (lo.c1 > lo.c0) ? (lo.c1 - lo.c0) : 0;
    lo.fontSize = std::clamp(baseFontSize * std::clamp(opts.fontScale, 0.5f, 3.0f), 7.0f, 72.0f);
    lo.titleFontSize = std::clamp(lo.fontSize * 1.12f, 9.0f, 80.0f);
    lo.padX = std::clamp(opts.cellPadX, 1, 40);
    lo.padY = std::clamp(opts.cellPadY, 1, 30);

    float maxCellTextW = font->CalcTextSizeA(lo.fontSize, FLT_MAX, 0.0f, "-99.99").x;
    char buf[48];
    for (size_t r = lo.r0; r < lo.r1; ++r) {
      for (size_t c = lo.c0; c < lo.c1; ++c) {
        double raw = 0.0;
        if (dv.cellRawValue(r, c, raw)) {
          formatDisplayCell(loaded, raw, true, buf, sizeof(buf));
          maxCellTextW = std::max(maxCellTextW, font->CalcTextSizeA(lo.fontSize, FLT_MAX, 0.0f, buf).x);
        }
      }
    }

    float maxColHdrW = 0.0f;
    float maxRowHdrW = font->CalcTextSizeA(lo.fontSize, FLT_MAX, 0.0f, "100.00").x;
    if (opts.includeHeaders) {
      for (size_t c = lo.c0; c < lo.c1; ++c) {
        dv.formatColHeader(c, buf, sizeof(buf), true);
        maxColHdrW = std::max(maxColHdrW, font->CalcTextSizeA(lo.fontSize, FLT_MAX, 0.0f, buf).x);
      }
      for (size_t r = lo.r0; r < lo.r1; ++r) {
        dv.formatRowHeader(r, false, buf, sizeof(buf), true);
        maxRowHdrW = std::max(maxRowHdrW, font->CalcTextSizeA(lo.fontSize, FLT_MAX, 0.0f, buf).x);
      }
    }

    const float cellInnerW = std::max(maxCellTextW, maxColHdrW);
    lo.cellW = std::max(16, static_cast<int>(std::ceil(cellInnerW)) + lo.padX * 2);
    lo.cellH = std::max(12, static_cast<int>(std::ceil(lo.fontSize)) + lo.padY * 2);
    lo.leftW = opts.includeHeaders ? std::max(24, static_cast<int>(std::ceil(maxRowHdrW)) + lo.padX * 2) : 0;
    lo.topH = opts.includeHeaders ? lo.cellH : 0;

    lo.titleText = opts.customTitle.empty() ? autoTitle : opts.customTitle;
    lo.titleH = opts.includeTitle ? (static_cast<int>(std::ceil(lo.titleFontSize)) + lo.padY * 2 + 4) : 0;

    lo.totalW = std::max(1, lo.leftW + static_cast<int>(lo.visCols) * lo.cellW + 1);
    lo.totalH = std::max(1, lo.titleH + lo.topH + static_cast<int>(lo.visRows) * lo.cellH + 1);
    return lo;
  }
};

struct Table2DPalette
{
  RgColor bg;
  RgColor titleBg;
  RgColor titleFg;
  RgColor headerBg;
  RgColor headerFg;
  RgColor headerBorder;
  RgColor gridLine;
  RgColor cornerBg;
  RgColor cornerFg;
  RgColor cornerBorder;
  RgColor trackOutline;
};

Table2DPalette makeTable2DPalette(bool light, TableTrackMode mode)
{
  Table2DPalette p;
  if (light) {
    p.bg           = RgColor(246, 248, 252, 255);
    p.titleBg      = RgColor(232, 237, 246, 255);
    p.titleFg      = RgColor(20, 26, 36, 255);
    p.headerBg     = RgColor(222, 229, 240, 255);
    p.headerFg     = RgColor(20, 26, 36, 255);
    p.headerBorder = RgColor(130, 142, 160, 255);
    p.gridLine     = RgColor(110, 122, 140, 255);
#if RGUI_TABLE2D_CORNER_MODE_BADGE
    p.cornerBg     = (mode == TableTrackMode::Location)
                       ? RgColor(255, 242, 198, 255)
                       : ((mode == TableTrackMode::Camera) ? RgColor(208, 240, 250, 255) : RgColor(210, 218, 230, 255));
    p.cornerFg     = (mode == TableTrackMode::Location)
                       ? RgColor(140, 92, 0, 255)
                       : ((mode == TableTrackMode::Camera) ? RgColor(0, 98, 130, 255) : RgColor(55, 65, 80, 255));
    p.cornerBorder = (mode == TableTrackMode::Location)
                       ? RgColor(210, 150, 0, 255)
                       : ((mode == TableTrackMode::Camera) ? RgColor(0, 145, 185, 255) : RgColor(130, 142, 160, 255));
#else
    p.cornerBg     = RgColor(210, 218, 230, 255);
    p.cornerFg     = RgColor(55, 65, 80, 255);
    p.cornerBorder = RgColor(130, 142, 160, 255);
#endif
    p.trackOutline = (mode == TableTrackMode::Location)
                       ? RgColor(218, 155, 0, 255)
                       : ((mode == TableTrackMode::Camera) ? RgColor(0, 155, 200, 255) : RgColor(20, 24, 32, 255));
  } else {
    p.bg           = RgColor(0, 0, 0, 255);
    p.titleBg      = RgColor(18, 23, 31, 255);
    p.titleFg      = RgColor(232, 238, 248, 255);
    p.headerBg     = RgColor(255, 192, 192, 255);
    p.headerFg     = RgColor(0, 0, 0, 255);
    p.headerBorder = RgColor(0, 0, 0, 190);
    p.gridLine     = RgColor(0, 0, 0, 255);
#if RGUI_TABLE2D_CORNER_MODE_BADGE
    p.cornerBg     = (mode == TableTrackMode::Location)
                       ? RgColor(55, 42, 10, 255)
                       : ((mode == TableTrackMode::Camera) ? RgColor(14, 46, 58, 255) : RgColor(12, 16, 22, 255));
    p.cornerFg     = (mode == TableTrackMode::Location)
                       ? RgColor(255, 215, 70, 255)
                       : ((mode == TableTrackMode::Camera) ? RgColor(90, 225, 255, 255) : RgColor(165, 172, 184, 255));
    p.cornerBorder = (mode == TableTrackMode::Location)
                       ? RgColor(255, 210, 40, 230)
                       : ((mode == TableTrackMode::Camera) ? RgColor(90, 225, 255, 230) : RgColor(80, 90, 105, 180));
#else
    p.cornerBg     = RgColor(0, 0, 0, 255);
    p.cornerFg     = RgColor(0, 0, 0, 0);
    p.cornerBorder = RgColor(0, 0, 0, 0);
#endif
    p.trackOutline = (mode == TableTrackMode::Location)
                       ? RgColor(255, 210, 40, 245)
                       : ((mode == TableTrackMode::Camera) ? RgColor(90, 225, 255, 245) : RgColor(255, 255, 255, 220));
  }
  return p;
}

} // namespace

float table2DToolbarHeight()
{
  return std::max(24.0f, ImGui::GetFontSize() + 10.0f);
}

Table2DMetrics computeTable2DMetrics(float fontScale)
{
  const float sc = std::clamp(fontScale, 0.65f, 2.5f);
  const float fsz = ImGui::GetFontSize() * sc;
  ImFont* font = ImGui::GetFont();
  const float padFactor = std::max(0.8f, sc);
  Table2DMetrics m;
  m.cellH = std::floor(fsz + 6.0f * padFactor);
  m.topHeaderH = m.cellH;
  m.cellW = std::floor(std::max(font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, "-9999.99").x + 8.0f * padFactor, 54.0f * sc));
  m.leftHeaderW = std::floor(std::max(font->CalcTextSizeA(fsz, FLT_MAX, 0.0f, "-180.00").x + 12.0f * padFactor, 56.0f * sc));
  return m;
}

void resolveTable2DWindow(const Table2DState& tbl, size_t numRows, size_t numCols,
                          int regionMode, int centerRows, int centerCols,
                          size_t& outR0, size_t& outR1, size_t& outC0, size_t& outC1)
{
  outR0 = outR1 = outC0 = outC1 = 0;
  if (numRows == 0 || numCols == 0) return;

  if (regionMode == 2) {
    outR0 = 0;
    outR1 = numRows;
    outC0 = 0;
    outC1 = numCols;
    return;
  }

  if (regionMode == 0 && tbl.hasVisibleRange &&
      tbl.lastRowPlus1 > tbl.firstRow && tbl.lastColPlus1 > tbl.firstCol) {
    outR0 = std::min(tbl.firstRow, numRows - 1);
    outR1 = std::clamp(tbl.lastRowPlus1, outR0 + 1, numRows);
    outC0 = std::min(tbl.firstCol, numCols - 1);
    outC1 = std::clamp(tbl.lastColPlus1, outC0 + 1, numCols);
    return;
  }

  // Centered on tracked cell (also fallback for visible mode when no visible range is cached)
  const size_t wantR = static_cast<size_t>(std::clamp(centerRows, 1, static_cast<int>(numRows)));
  const size_t wantC = static_cast<size_t>(std::clamp(centerCols, 1, static_cast<int>(numCols)));
  const size_t cRow = tbl.hasTrackedCell ? std::min(tbl.trackedRow, numRows - 1) : (numRows / 2);
  const size_t cCol = tbl.hasTrackedCell ? std::min(tbl.trackedCol, numCols - 1) : (numCols / 2);

  size_t r0 = (cRow > wantR / 2) ? (cRow - wantR / 2) : 0;
  if (r0 + wantR > numRows) r0 = numRows - wantR;
  size_t c0 = (cCol > wantC / 2) ? (cCol - wantC / 2) : 0;
  if (c0 + wantC > numCols) c0 = numCols - wantC;

  outR0 = r0;
  outR1 = r0 + wantR;
  outC0 = c0;
  outC1 = c0 + wantC;
}

void centerTableOnFracCell(Table2DState& tbl, double rowF, double colF,
                           size_t numRows, size_t numCols,
                           const Table2DMetrics& m, double dataW, double dataH)
{
  const double maxScrollX = std::max(0.0, static_cast<double>(numCols) * m.cellW - dataW);
  const double maxScrollY = std::max(0.0, static_cast<double>(numRows) * m.cellH - dataH);
  const double targetX = colF * m.cellW - dataW * 0.5;
  const double targetY = rowF * m.cellH - dataH * 0.5;
  tbl.scrollX = std::clamp(targetX, 0.0, maxScrollX);
  tbl.scrollY = std::clamp(targetY, 0.0, maxScrollY);
}

void centerTableOnCell(Table2DState& tbl, size_t row, size_t col,
                       size_t numRows, size_t numCols,
                       const Table2DMetrics& m, double dataW, double dataH)
{
  centerTableOnFracCell(tbl, static_cast<double>(row) + 0.5, static_cast<double>(col) + 0.5,
                        numRows, numCols, m, dataW, dataH);
}

const LoadedProduct* wg_App::findPaneTableProduct(const DisplayPane& pane,
                                                  const ProductLayer** outLayer)
{
  if (outLayer) *outLayer = nullptr;

  if (const ProductLayer* target = resolvePaneSliceTarget(pane)) {
    if (!target->hasRecord) return nullptr;
    const LoadedProduct* lp = myData.requestProduct(target->sourceName, target->currentRecord);
    if (lp && outLayer) *outLayer = target;
    return lp;
  }
  if (pane.slice.pinProduct) {
    return nullptr;
  }

  auto tryLayer = [&](size_t idx) -> const LoadedProduct* {
    if (!shouldProductShow(pane, idx)) return nullptr;
    const auto& pl = pane.products[idx];
    const LoadedProduct* lp = myData.requestProduct(pl.sourceName, pl.currentRecord);
    if (lp && outLayer) *outLayer = &pl;
    return lp;
  };

  std::vector<size_t> showingIdx;
  for (size_t i = 0; i < pane.products.size(); ++i) {
    if (shouldProductShow(pane, i)) showingIdx.push_back(i);
  }
  std::sort(showingIdx.begin(), showingIdx.end(), [&](size_t a, size_t b) {
    return pane.products[a].selectSeq > pane.products[b].selectSeq;
  });
  for (size_t idx : showingIdx) {
    if (const LoadedProduct* lp = tryLayer(idx)) {
      return lp;
    }
  }
  return nullptr;
}

void wg_App::drawPaneTable2D(DisplayPane& pane, const LoadedProduct* loaded, int heightLayerIdx,
                             const ImVec2& minPt, const ImVec2& maxPt, bool& wantActivatePane)
{
  wantActivatePane = false;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float w = std::max(1.0f, maxPt.x - minPt.x);
  const float h = std::max(1.0f, maxPt.y - minPt.y);

  const bool light = pane.table2D.lightTheme;
  pane.table2D.fontScale = std::clamp(pane.table2D.fontScale, 0.65f, 2.0f);
  const float barH = std::min(table2DToolbarHeight(), std::max(18.0f, h * 0.45f));
  const ImVec2 bodyMin(minPt.x, minPt.y + barH);
  const ImVec2 bodyMax(maxPt.x, maxPt.y);
  const float bodyH = std::max(1.0f, bodyMax.y - bodyMin.y);

  pane.table2D.lastViewRect = SliceRect2f{ minPt.x, minPt.y, maxPt.x, maxPt.y };
  pane.table2D.lastTableRect = SliceRect2f{ bodyMin.x, bodyMin.y, bodyMax.x, bodyMax.y };

  size_t numRows = 0;
  size_t numCols = 0;
  if (loaded && loaded->data.isValid() && loaded->colorMap) {
    productGridDimensions(loaded->data, numRows, numCols);
  }
  const bool hasData = (numRows > 0 && numCols > 0);
  const ProductLayer* targetLayer = resolvePaneSliceTarget(pane);
  const Table2DPalette pal = makeTable2DPalette(light, pane.table2D.trackMode);

  dl->PushClipRect(minPt, maxPt, true);

  // -------------------------------------------------------------------------
  // 0. Compact Top Toolbar (consistent with Time-Height / Trend charts)
  // -------------------------------------------------------------------------
  const ImU32 toolbarBg = light ? IM_COL32(236, 240, 246, 255) : IM_COL32(18, 23, 31, 255);
  const ImU32 toolbarBorder = light ? IM_COL32(130, 142, 160, 255) : IM_COL32(72, 84, 102, 220);
  const ImU32 toolbarMuted = light ? IM_COL32(82, 92, 108, 255) : IM_COL32(150, 166, 188, 255);
  dl->AddRectFilled(minPt, ImVec2(maxPt.x, minPt.y + barH), toolbarBg);
  dl->AddLine(ImVec2(minPt.x, minPt.y + barH), ImVec2(maxPt.x, minPt.y + barH), toolbarBorder, 1.0f);

  ImGui::PushID(pane.id);
  ImGui::PushID("t2d_bar");
  ImGui::SetCursorScreenPos(ImVec2(minPt.x + 5.0f, minPt.y + 3.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 2.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f, 2.0f));

  auto chipColors = [&](bool activeChip, ImVec4 activeBg, ImVec4 activeHov, ImVec4 activeTxt) {
    if (activeChip) {
      ImGui::PushStyleColor(ImGuiCol_Button, activeBg);
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, activeHov);
      ImGui::PushStyleColor(ImGuiCol_Text, activeTxt);
    } else {
      ImGui::PushStyleColor(ImGuiCol_Button, light ? ImVec4(0.84f, 0.87f, 0.92f, 1.0f)
                                                   : ImVec4(0.15f, 0.19f, 0.25f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, light ? ImVec4(0.76f, 0.81f, 0.88f, 1.0f)
                                                          : ImVec4(0.22f, 0.27f, 0.34f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_Text, light ? ImVec4(0.12f, 0.16f, 0.22f, 1.0f)
                                                 : ImVec4(0.86f, 0.90f, 0.96f, 1.0f));
    }
  };

  auto actionChip = [&](const char* lbl, const char* tip) -> bool {
    chipColors(false, ImVec4(), ImVec4(), ImVec4());
    const bool clicked = ImGui::SmallButton(lbl);
    if (ImGui::IsItemHovered() && tip && *tip) {
      ImGui::SetTooltip("%s", tip);
    }
    ImGui::PopStyleColor(3);
    if (clicked) wantActivatePane = true;
    return clicked;
  };

  auto toggleChip = [&](const char* lbl, const char* idSuffix, bool& flag, const char* tip) {
    chipColors(flag,
               light ? ImVec4(0.18f, 0.44f, 0.78f, 0.92f) : ImVec4(0.16f, 0.48f, 0.78f, 0.92f),
               light ? ImVec4(0.24f, 0.50f, 0.84f, 0.96f) : ImVec4(0.22f, 0.56f, 0.88f, 0.96f),
               ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    char btnLbl[64];
    std::snprintf(btnLbl, sizeof(btnLbl), "%s##%s", lbl, idSuffix);
    if (ImGui::SmallButton(btnLbl)) {
      flag = !flag;
      wantActivatePane = true;
    }
    if (ImGui::IsItemHovered() && tip && *tip) {
      ImGui::SetTooltip("%s", tip);
    }
    ImGui::PopStyleColor(3);
  };

  auto cycleTrackMode = [&]() {
    if (pane.table2D.trackMode == TableTrackMode::Mouse) {
      if (!pane.table2D.hasPinLocation) seedTablePinLocation(pane);
      pane.table2D.trackMode = TableTrackMode::Location;
    } else if (pane.table2D.trackMode == TableTrackMode::Location) {
      pane.table2D.trackMode = TableTrackMode::Camera;
    } else {
      pane.table2D.trackMode = TableTrackMode::Mouse;
    }
    pane.table2D.hasSyncedTarget = false;
  };

  // Mode chip (MSE / PIN / CAM)
  const TableTrackMode barMode = pane.table2D.trackMode;
  const char* barModeLbl = (barMode == TableTrackMode::Location)
    ? "PIN##t2d_mode"
    : ((barMode == TableTrackMode::Camera) ? "CAM##t2d_mode" : "MSE##t2d_mode");
  if (barMode == TableTrackMode::Location) {
    chipColors(true, ImVec4(0.66f, 0.48f, 0.06f, 0.95f), ImVec4(0.76f, 0.56f, 0.09f, 0.98f),
               ImVec4(1.0f, 0.98f, 0.88f, 1.0f));
  } else if (barMode == TableTrackMode::Camera) {
    chipColors(true, ImVec4(0.08f, 0.48f, 0.62f, 0.95f), ImVec4(0.11f, 0.56f, 0.72f, 0.98f),
               ImVec4(0.92f, 0.99f, 1.0f, 1.0f));
  } else {
    chipColors(false, ImVec4(), ImVec4(), ImVec4());
  }
  if (ImGui::SmallButton(barModeLbl)) {
    cycleTrackMode();
    wantActivatePane = true;
  }
  if (ImGui::IsItemHovered()) {
    const TableTrackMode curMode = pane.table2D.trackMode;
    std::string prodNote;
    if (pane.slice.pinProduct) {
      const std::string src = targetLayer ? targetLayer->sourceName : pane.slice.pinnedSourceName;
      const std::string prod = targetLayer ? targetLayer->productName : pane.slice.pinnedProductName;
      prodNote = "\nProduct: " + src + " " + myData.getShortName(prod) + " (Pinned)";
    } else if (targetLayer) {
      prodNote = "\nProduct: " + targetLayer->sourceName + " " +
                 myData.getShortName(targetLayer->productName) + " (Following Selected)";
    }
    if (curMode == TableTrackMode::Location) {
      ImGui::SetTooltip("Pin Tracking Location: %.4f, %.4f\nDrag/scroll table to move pin; click to cycle%s",
                        pane.table2D.pinLat, pane.table2D.pinLon, prodNote.c_str());
    } else if (curMode == TableTrackMode::Camera) {
      ImGui::SetTooltip("Pin to Camera: %.4f, %.4f\nDrag/scroll table to move 3D view; click to cycle%s",
                        pane.camera.latDeg(), pane.camera.lonDeg(), prodNote.c_str());
    } else {
      ImGui::SetTooltip("Pin to Mouse (click to cycle)%s", prodNote.c_str());
    }
  }
  ImGui::PopStyleColor(3);

  // Live Font Scale controls (A- / 100% / A+)
  ImGui::SameLine();
  if (actionChip("A-##t2d_fm", "Decrease 2D table font size.")) {
    pane.table2D.fontScale = std::clamp(pane.table2D.fontScale - 0.15f, 0.65f, 2.0f);
  }
  ImGui::SameLine();
  char pctBuf[32];
  std::snprintf(pctBuf, sizeof(pctBuf), "%d%%##t2d_fr",
                static_cast<int>(std::lround(pane.table2D.fontScale * 100.0f)));
  if (actionChip(pctBuf, "Current table font scale. Click to reset to 100%.")) {
    pane.table2D.fontScale = 1.0f;
  }
  ImGui::SameLine();
  if (actionChip("A+##t2d_fp", "Increase 2D table font size.")) {
    pane.table2D.fontScale = std::clamp(pane.table2D.fontScale + 0.15f, 0.65f, 2.0f);
  }

  // Theme chip (Light / Dark)
  ImGui::SameLine();
  toggleChip(pane.table2D.lightTheme ? "Light" : "Dark", "t2d_theme", pane.table2D.lightTheme,
             "Switch between Dark and Paper Light table themes.");

  // Map tracker overlay chip
  if (w >= 310.0f) {
    ImGui::SameLine();
    toggleChip("Trk", "t2d_trk", pane.showTableTracker,
               "Toggle the 2D Table cell outline tracker on the map.");
  }

  // Jump to pin chip when pinned
  if (barMode == TableTrackMode::Location && w >= 375.0f) {
    ImGui::SameLine();
    if (actionChip("Jump##t2d_jmp", "Jump the map camera to the pinned table location.")) {
      if (!pane.table2D.hasPinLocation) seedTablePinLocation(pane);
      pane.camera.setLatLon(std::clamp(pane.table2D.pinLat, -89.4, 89.4),
                            std::clamp(pane.table2D.pinLon, -180.0, 180.0));
      syncOtherCameras(pane);
    }
  }

  // Export... dropdown
  ImGui::SameLine();
  if (actionChip("Export...##t2d_exp",
                 "Export the 2D table as CSV, scaled PNG screenshot, or Python/Matplotlib figure.")) {
    ImGui::OpenPopup("##table2d_export_menu");
  }
  if (ImGui::BeginPopup("##table2d_export_menu")) {
    if (ImGui::MenuItem("Export as CSV (.csv)...", nullptr, false, hasData)) {
      openTable2DCsvExportModal(pane);
    }
    if (ImGui::MenuItem("Table Screenshot (PNG)...", nullptr, false, hasData)) {
      openTable2DPngExportModal(pane);
    }
    if (ImGui::MenuItem("Python / Matplotlib Figure (.py)...", nullptr, false, hasData)) {
      openTable2DPythonExportModal(pane);
    }
    ImGui::EndPopup();
  }

  const float barUsedW = ImGui::GetItemRectMax().x - minPt.x;
  ImGui::PopStyleVar(2);
  ImGui::PopID(); // t2d_bar
  ImGui::PopID(); // pane.id

  // Draw right-aligned compact product / visible-grid badge if space permits
  auto drawToolbarTitle = [&]() {
    const float availTitleW = (maxPt.x - 6.0f) - (minPt.x + barUsedW + 10.0f);
    if (availTitleW < 60.0f || !hasData) return;
    const size_t vr = (pane.table2D.hasVisibleRange && pane.table2D.lastRowPlus1 > pane.table2D.firstRow)
                        ? (pane.table2D.lastRowPlus1 - pane.table2D.firstRow) : 0;
    const size_t vc = (pane.table2D.hasVisibleRange && pane.table2D.lastColPlus1 > pane.table2D.firstCol)
                        ? (pane.table2D.lastColPlus1 - pane.table2D.firstCol) : 0;
    const std::string prodShort = targetLayer ? myData.getShortName(targetLayer->productName) : std::string();
    char rBuf[96];
    if (vr > 0 && vc > 0) {
      if (!prodShort.empty()) {
        std::snprintf(rBuf, sizeof(rBuf), "%s  %zux%zu", prodShort.c_str(), vr, vc);
      } else {
        std::snprintf(rBuf, sizeof(rBuf), "%zux%zu", vr, vc);
      }
    } else {
      std::snprintf(rBuf, sizeof(rBuf), "%s", prodShort.c_str());
    }
    if (!rBuf[0]) return;
    const ImVec2 tsz = ImGui::CalcTextSize(rBuf);
    const float tx = std::max(minPt.x + barUsedW + 10.0f, maxPt.x - 6.0f - tsz.x);
    const float ty = minPt.y + (barH - tsz.y) * 0.5f;
    dl->PushClipRect(ImVec2(minPt.x + barUsedW + 8.0f, minPt.y),
                     ImVec2(maxPt.x - 4.0f, minPt.y + barH), true);
    dl->AddText(ImVec2(tx, ty), toolbarMuted, rBuf);
    dl->PopClipRect();
  };

  // Fill table body background
  dl->AddRectFilled(bodyMin, bodyMax, IM_COL32(pal.bg.r, pal.bg.g, pal.bg.b, 255));

  if (!hasData) {
    pane.table2D.hasVisibleRange = false;
    std::string msgStr;
    if (pane.slice.pinProduct && !targetLayer) {
      msgStr = "Pinned product is no longer in pane";
    } else if (targetLayer && targetLayer->hasRecord &&
               myData.isProductLoading(targetLayer->sourceName, targetLayer->currentRecord)) {
      msgStr = "Loading " + myData.getShortName(targetLayer->productName) + "...";
    } else if (targetLayer) {
      msgStr = "No 2D table data for " + myData.getShortName(targetLayer->productName);
    } else {
      msgStr = "No 2D table data available";
    }
    const char* msg = msgStr.c_str();
    ImVec2 tsz = ImGui::CalcTextSize(msg);
    ImVec2 tpos(bodyMin.x + std::max(4.0f, (w - tsz.x) * 0.5f),
                bodyMin.y + std::max(4.0f, (bodyH - tsz.y) * 0.5f));
    dl->AddText(tpos, light ? IM_COL32(95, 106, 122, 255) : IM_COL32(160, 160, 170, 255), msg);

    ImGui::SetCursorScreenPos(bodyMin);
    ImGui::InvisibleButton("##table2d_empty", ImVec2(w, bodyH));
    if (ImGui::IsItemHovered() &&
        (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
         ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
      wantActivatePane = true;
    }
    dl->PopClipRect();
    return;
  }

  ImFont* cellFont = ImGui::GetFont();
  const float cellFontSz = ImGui::GetFontSize() * pane.table2D.fontScale;
  const Table2DMetrics m = computeTable2DMetrics(pane.table2D.fontScale);
  const float leftW = std::min(m.leftHeaderW, w * 0.45f);
  const float topH = std::min(m.topHeaderH, bodyH * 0.45f);
  const ImVec2 dataMin(bodyMin.x + leftW, bodyMin.y + topH);
  const ImVec2 dataMax(bodyMax.x, bodyMax.y);
  const double dataW = std::max(1.0, static_cast<double>(dataMax.x - dataMin.x));
  const double dataH = std::max(1.0, static_cast<double>(dataMax.y - dataMin.y));
  const double totalW = static_cast<double>(numCols) * m.cellW;
  const double totalH = static_cast<double>(numRows) * m.cellH;
  const double maxScrollX = std::max(0.0, totalW - dataW);
  const double maxScrollY = std::max(0.0, totalH - dataH);

  if (!pane.table2D.initializedView) {
    size_t initR = numRows / 2;
    size_t initC = numCols / 2;
    if (loaded->data.kind == RgProductData::Kind::Radial) {
      initR = (numRows * 3) / 4;
      initC = 0;
    }
    size_t camR = 0, camC = 0;
    if (latLonToProductCell(pane.camera.latDeg(), pane.camera.lonDeg(), *loaded, camR, camC, heightLayerIdx)) {
      initR = camR;
      initC = camC;
    }
    pane.table2D.trackedRow = std::min(initR, numRows - 1);
    pane.table2D.trackedCol = std::min(initC, numCols - 1);
    pane.table2D.trackedRowF = static_cast<double>(pane.table2D.trackedRow) + 0.5;
    pane.table2D.trackedColF = static_cast<double>(pane.table2D.trackedCol) + 0.5;
    pane.table2D.hasTrackedCell = true;
    centerTableOnFracCell(pane.table2D, pane.table2D.trackedRowF, pane.table2D.trackedColF,
                          numRows, numCols, m, dataW, dataH);
    pane.table2D.initializedView = true;
    pane.table2D.hasSyncedTarget = false;
  }

  if (pane.table2D.lastProductGen != loaded->generationId) {
    pane.table2D.lastProductGen = loaded->generationId;
    pane.table2D.trackedRow = std::min(pane.table2D.trackedRow, numRows - 1);
    pane.table2D.trackedCol = std::min(pane.table2D.trackedCol, numCols - 1);
    pane.table2D.trackedRowF = std::clamp(pane.table2D.trackedRowF, 0.0, static_cast<double>(numRows));
    pane.table2D.trackedColF = std::clamp(pane.table2D.trackedColF, 0.0, static_cast<double>(numCols));
  }

  const TableTrackMode tMode = pane.table2D.trackMode;
  const bool isLocked = (tMode != TableTrackMode::Mouse);

  auto recordSyncedTarget = [&](TableTrackMode mode, double lat, double lon) {
    pane.table2D.hasSyncedTarget = true;
    pane.table2D.lastSyncedMode = mode;
    pane.table2D.lastSyncedGen = loaded->generationId;
    pane.table2D.lastSyncedLat = lat;
    pane.table2D.lastSyncedLon = lon;
    pane.table2D.lastSyncedDataW = dataW;
    pane.table2D.lastSyncedDataH = dataH;
    pane.table2D.lastSyncedCellW = m.cellW;
    pane.table2D.lastSyncedCellH = m.cellH;
  };

  if (isLocked) {
    const double targetLat = (tMode == TableTrackMode::Camera) ? pane.camera.latDeg() : pane.table2D.pinLat;
    const double targetLon = (tMode == TableTrackMode::Camera) ? pane.camera.lonDeg() : pane.table2D.pinLon;
    const bool needExternalSync =
      !pane.table2D.hasSyncedTarget ||
      pane.table2D.lastSyncedMode != tMode ||
      pane.table2D.lastSyncedGen != loaded->generationId ||
      std::abs(targetLat - pane.table2D.lastSyncedLat) > 1e-7 ||
      std::abs(targetLon - pane.table2D.lastSyncedLon) > 1e-7 ||
      std::abs(dataW - pane.table2D.lastSyncedDataW) > 0.5 ||
      std::abs(dataH - pane.table2D.lastSyncedDataH) > 0.5 ||
      std::abs(m.cellW - pane.table2D.lastSyncedCellW) > 0.1f ||
      std::abs(m.cellH - pane.table2D.lastSyncedCellH) > 0.1f;

    if (needExternalSync) {
      double pinRF = 0.0, pinCF = 0.0;
      if (latLonToProductFracCell(targetLat, targetLon, *loaded, pinRF, pinCF, heightLayerIdx)) {
        pane.table2D.trackedRowF = std::clamp(pinRF, 0.0, static_cast<double>(numRows));
        pane.table2D.trackedColF = std::clamp(pinCF, 0.0, static_cast<double>(numCols));
        pane.table2D.trackedRow = static_cast<size_t>(std::clamp(
          static_cast<long>(std::floor(pane.table2D.trackedRowF)), 0L, static_cast<long>(numRows) - 1L));
        pane.table2D.trackedCol = static_cast<size_t>(std::clamp(
          static_cast<long>(std::floor(pane.table2D.trackedColF)), 0L, static_cast<long>(numCols) - 1L));
        pane.table2D.hasTrackedCell = true;
        pane.table2D.initializedView = true;
        centerTableOnFracCell(pane.table2D, pane.table2D.trackedRowF, pane.table2D.trackedColF,
                              numRows, numCols, m, dataW, dataH);
      } else {
        pane.table2D.hasTrackedCell = false;
        pane.table2D.initializedView = true;
      }
      recordSyncedTarget(tMode, targetLat, targetLon);
    }
  } else {
    pane.table2D.hasSyncedTarget = false;
  }

  ImGui::SetCursorScreenPos(bodyMin);
  std::string btnId = "##table2d_hit_" + std::to_string(pane.id);
  ImGui::InvisibleButton(btnId.c_str(), ImVec2(w, bodyH));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  ImGuiIO& io = ImGui::GetIO();

  // Right-click context menu on the 2D table body
  if (ImGui::BeginPopupContextItem(nullptr, ImGuiPopupFlags_MouseButtonRight)) {
    if (ImGui::MenuItem("Track Mouse", nullptr, pane.table2D.trackMode == TableTrackMode::Mouse)) {
      pane.table2D.trackMode = TableTrackMode::Mouse;
      pane.table2D.hasSyncedTarget = false;
    }
    if (ImGui::MenuItem("Pin Location", nullptr, pane.table2D.trackMode == TableTrackMode::Location)) {
      if (!pane.table2D.hasPinLocation) seedTablePinLocation(pane);
      pane.table2D.trackMode = TableTrackMode::Location;
      pane.table2D.hasSyncedTarget = false;
    }
    if (ImGui::MenuItem("Track Camera", nullptr, pane.table2D.trackMode == TableTrackMode::Camera)) {
      pane.table2D.trackMode = TableTrackMode::Camera;
      pane.table2D.hasSyncedTarget = false;
    }
    ImGui::Separator();
    ImGui::MenuItem("Paper Light Theme", nullptr, &pane.table2D.lightTheme);
    ImGui::MenuItem("Show Table Tracker", nullptr, &pane.showTableTracker);
    if (ImGui::MenuItem("Reset Font Scale (100%)")) {
      pane.table2D.fontScale = 1.0f;
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Export as CSV (.csv)...", nullptr, false, hasData)) {
      openTable2DCsvExportModal(pane);
    }
    if (ImGui::MenuItem("Table Screenshot (PNG)...", nullptr, false, hasData)) {
      openTable2DPngExportModal(pane);
    }
    if (ImGui::MenuItem("Python / Matplotlib Figure (.py)...", nullptr, false, hasData)) {
      openTable2DPythonExportModal(pane);
    }
    ImGui::EndPopup();
  }

  const double prevScrollX = pane.table2D.scrollX;
  const double prevScrollY = pane.table2D.scrollY;
  bool tableScrolledByUser = false;

  if (hovered) {
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
        ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
      wantActivatePane = true;
    }
    if (std::abs(io.MouseWheel) > 1e-5f) {
      if (io.KeyShift) {
        pane.table2D.scrollX -= static_cast<double>(io.MouseWheel) * m.cellW * 2.0;
      } else {
        pane.table2D.scrollY -= static_cast<double>(io.MouseWheel) * m.cellH * 3.0;
      }
      tableScrolledByUser = true;
    }
  }

#if RGUI_TABLE2D_CORNER_MODE_BADGE
  const ImVec2 clickPos = io.MouseClickedPos[ImGuiMouseButton_Left];
  const bool pressInCornerBadge =
    (clickPos.x >= bodyMin.x && clickPos.x < dataMin.x &&
     clickPos.y >= bodyMin.y && clickPos.y < dataMin.y);
#else
  const bool pressInCornerBadge = false;
#endif

  if (!pressInCornerBadge && active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
    pane.table2D.dragging = true;
    pane.table2D.scrollX -= static_cast<double>(io.MouseDelta.x);
    pane.table2D.scrollY -= static_cast<double>(io.MouseDelta.y);
    tableScrolledByUser = true;
  } else if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    const bool wasDragging = pane.table2D.dragging;
    pane.table2D.dragging = false;
    if (!wasDragging && hovered) {
      const ImVec2 mp = io.MousePos;
#if RGUI_TABLE2D_CORNER_MODE_BADGE
      if (mp.x >= bodyMin.x && mp.x < dataMin.x && mp.y >= bodyMin.y && mp.y < dataMin.y) {
        cycleTrackMode();
      } else
#endif
      if (mp.x >= dataMin.x && mp.y >= dataMin.y) {
        const double gx = static_cast<double>(mp.x - dataMin.x) + pane.table2D.scrollX;
        const double gy = static_cast<double>(mp.y - dataMin.y) + pane.table2D.scrollY;
        const long cIdx = static_cast<long>(std::floor(gx / m.cellW));
        const long rIdx = static_cast<long>(std::floor(gy / m.cellH));
        if (rIdx >= 0 && static_cast<size_t>(rIdx) < numRows &&
            cIdx >= 0 && static_cast<size_t>(cIdx) < numCols) {
          pane.table2D.trackedRow = static_cast<size_t>(rIdx);
          pane.table2D.trackedCol = static_cast<size_t>(cIdx);
          pane.table2D.trackedRowF = static_cast<double>(rIdx) + 0.5;
          pane.table2D.trackedColF = static_cast<double>(cIdx) + 0.5;
          pane.table2D.hasTrackedCell = true;
          if (isLocked) {
            double cellLat = 0.0, cellLon = 0.0;
            if (productCellToLatLon(*loaded, static_cast<size_t>(rIdx), static_cast<size_t>(cIdx),
                                    pane.flatProjection, cellLat, cellLon, nullptr, heightLayerIdx)) {
              if (tMode == TableTrackMode::Location) {
                pane.table2D.pinLat = std::clamp(cellLat, -90.0, 90.0);
                pane.table2D.pinLon = std::clamp(cellLon, -180.0, 180.0);
                pane.table2D.hasPinLocation = true;
                centerTableOnFracCell(pane.table2D, pane.table2D.trackedRowF, pane.table2D.trackedColF,
                                      numRows, numCols, m, dataW, dataH);
                recordSyncedTarget(tMode, pane.table2D.pinLat, pane.table2D.pinLon);
              } else {
                pane.camera.setLatLon(cellLat, cellLon);
                syncOtherCameras(pane);
                centerTableOnFracCell(pane.table2D, pane.table2D.trackedRowF, pane.table2D.trackedColF,
                                      numRows, numCols, m, dataW, dataH);
                recordSyncedTarget(tMode, pane.camera.latDeg(), pane.camera.lonDeg());
              }
            }
          }
        }
      } else if (!isLocked) {
        pane.table2D.hasTrackedCell = false;
      }
    }
  } else if (!active && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    pane.table2D.dragging = false;
  }

  pane.table2D.scrollX = std::clamp(pane.table2D.scrollX, 0.0, maxScrollX);
  pane.table2D.scrollY = std::clamp(pane.table2D.scrollY, 0.0, maxScrollY);

  if (tableScrolledByUser && isLocked) {
    const bool movedX = std::abs(pane.table2D.scrollX - prevScrollX) > 1e-9;
    const bool movedY = std::abs(pane.table2D.scrollY - prevScrollY) > 1e-9;
    if (movedX || movedY) {
      if (movedX || !pane.table2D.hasTrackedCell) {
        pane.table2D.trackedColF = std::clamp(
          (pane.table2D.scrollX + dataW * 0.5) / m.cellW, 0.0, static_cast<double>(numCols));
      }
      if (movedY || !pane.table2D.hasTrackedCell) {
        pane.table2D.trackedRowF = std::clamp(
          (pane.table2D.scrollY + dataH * 0.5) / m.cellH, 0.0, static_cast<double>(numRows));
      }
      pane.table2D.trackedRow = static_cast<size_t>(std::clamp(
        static_cast<long>(std::floor(pane.table2D.trackedRowF)), 0L, static_cast<long>(numRows) - 1L));
      pane.table2D.trackedCol = static_cast<size_t>(std::clamp(
        static_cast<long>(std::floor(pane.table2D.trackedColF)), 0L, static_cast<long>(numCols) - 1L));
      pane.table2D.hasTrackedCell = true;

      double newLat = 0.0, newLon = 0.0;
      if (productFracCellToLatLon(*loaded, pane.table2D.trackedRowF, pane.table2D.trackedColF,
                                  pane.flatProjection, newLat, newLon, nullptr, heightLayerIdx,
                                  std::clamp(myDisplayPrefs.heightScale, 1, 20))) {
        if (tMode == TableTrackMode::Camera) {
          pane.camera.setLatLon(newLat, newLon);
          syncOtherCameras(pane);
          recordSyncedTarget(tMode, pane.camera.latDeg(), pane.camera.lonDeg());
        } else {
          pane.table2D.pinLat = std::clamp(newLat, -90.0, 90.0);
          pane.table2D.pinLon = std::clamp(newLon, -180.0, 180.0);
          pane.table2D.hasPinLocation = true;
          recordSyncedTarget(tMode, pane.table2D.pinLat, pane.table2D.pinLon);
        }
      }
    }
  }

  const size_t firstCol = std::min(static_cast<size_t>(std::floor(pane.table2D.scrollX / m.cellW)), numCols - 1);
  const size_t lastColPlus1 = std::min(numCols,
      static_cast<size_t>(std::ceil((pane.table2D.scrollX + dataW) / m.cellW)));
  const size_t firstRow = std::min(static_cast<size_t>(std::floor(pane.table2D.scrollY / m.cellH)), numRows - 1);
  const size_t lastRowPlus1 = std::min(numRows,
      static_cast<size_t>(std::ceil((pane.table2D.scrollY + dataH) / m.cellH)));

  pane.table2D.firstRow = firstRow;
  pane.table2D.lastRowPlus1 = std::max(lastRowPlus1, firstRow + 1);
  pane.table2D.firstCol = firstCol;
  pane.table2D.lastColPlus1 = std::max(lastColPlus1, firstCol + 1);
  pane.table2D.hasVisibleRange = true;

  drawToolbarTitle();

  const Table2DDataView dv = Table2DDataView::from(*loaded, heightLayerIdx);
  const float textPadY = std::max(1.0f, (m.cellH - cellFontSz) * 0.5f);
  const float textPadX = std::max(2.0f, 3.0f * std::max(0.8f, pane.table2D.fontScale));
  const ImU32 gridColU32 = IM_COL32(pal.gridLine.r, pal.gridLine.g, pal.gridLine.b, pal.gridLine.a);
  const ImU32 hdrBgU32 = IM_COL32(pal.headerBg.r, pal.headerBg.g, pal.headerBg.b, pal.headerBg.a);
  const ImU32 hdrFgU32 = IM_COL32(pal.headerFg.r, pal.headerFg.g, pal.headerFg.b, pal.headerFg.a);
  const ImU32 hdrDivU32 = IM_COL32(pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b, pal.headerBorder.a);

  // 1. Data cells
  dl->PushClipRect(dataMin, dataMax, true);
  char valBuf[48];
  for (size_t row = firstRow; row < lastRowPlus1; ++row) {
    const float y0 = dataMin.y + static_cast<float>(static_cast<double>(row) * m.cellH - pane.table2D.scrollY);
    const float y1 = y0 + m.cellH;
    for (size_t col = firstCol; col < lastColPlus1; ++col) {
      const float x0 = dataMin.x + static_cast<float>(static_cast<double>(col) * m.cellW - pane.table2D.scrollX);
      const float x1 = x0 + m.cellW;

      double rawVal = RgConstants::MissingData;
      const bool haveVal = dv.cellRawValue(row, col, rawVal);

      const bool isTracked = pane.table2D.hasTrackedCell &&
                             pane.table2D.trackedRow == row &&
                             pane.table2D.trackedCol == col;

      if (!haveVal) {
        if (light) {
          dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(218, 224, 234, 255));
        }
        if (isTracked) {
          const ImU32 trkCol = IM_COL32(pal.trackOutline.r, pal.trackOutline.g, pal.trackOutline.b, pal.trackOutline.a);
          dl->AddRect(ImVec2(x0 + 1.5f, y0 + 1.5f), ImVec2(x1 - 1.5f, y1 - 1.5f),
                      trkCol, 0.0f, 0, 2.0f);
        }
        continue;
      }

      RgColor c = loaded->colorForRawValue(rawVal);
      c.a = 0xFF;
      RgColor cText = c.getContrastingColor();

      dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(c.r, c.g, c.b, 255));
      formatDisplayCell(*loaded, rawVal, true, valBuf, sizeof(valBuf));

      const ImVec2 cellMin(x0 + 2.0f, y0 + 1.0f);
      const ImVec2 cellMax(x1 - 2.0f, y1 - 1.0f);
      dl->PushClipRect(cellMin, cellMax, true);
      dl->AddText(cellFont, cellFontSz, ImVec2(x0 + textPadX, y0 + textPadY),
                  IM_COL32(cText.r, cText.g, cText.b, 255), valBuf);
      dl->PopClipRect();

      dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), gridColU32);
      if (isTracked) {
        const ImU32 trkCol = (pane.table2D.trackMode == TableTrackMode::Mouse && !light)
          ? IM_COL32(cText.r, cText.g, cText.b, 200)
          : IM_COL32(pal.trackOutline.r, pal.trackOutline.g, pal.trackOutline.b, pal.trackOutline.a);
        dl->AddRect(ImVec2(x0 + 1.5f, y0 + 1.5f), ImVec2(x1 - 1.5f, y1 - 1.5f),
                    trkCol, 0.0f, 0, 2.0f);
      }
    }
  }

  if (maxScrollX > 1.0) {
    const float barFrac = static_cast<float>(std::clamp(dataW / totalW, 0.05, 1.0));
    const float barPosFrac = static_cast<float>(pane.table2D.scrollX / maxScrollX);
    const float barLen = std::max(16.0f, static_cast<float>(dataW) * barFrac);
    const float bx0 = dataMin.x + (static_cast<float>(dataW) - barLen) * barPosFrac;
    dl->AddRectFilled(ImVec2(bx0, dataMax.y - 4.0f), ImVec2(bx0 + barLen, dataMax.y),
                      light ? IM_COL32(90, 105, 128, 150) : IM_COL32(180, 180, 195, 140), 2.0f);
  }
  if (maxScrollY > 1.0) {
    const float barFrac = static_cast<float>(std::clamp(dataH / totalH, 0.05, 1.0));
    const float barPosFrac = static_cast<float>(pane.table2D.scrollY / maxScrollY);
    const float barLen = std::max(16.0f, static_cast<float>(dataH) * barFrac);
    const float by0 = dataMin.y + (static_cast<float>(dataH) - barLen) * barPosFrac;
    dl->AddRectFilled(ImVec2(dataMax.x - 4.0f, by0), ImVec2(dataMax.x, by0 + barLen),
                      light ? IM_COL32(90, 105, 128, 150) : IM_COL32(180, 180, 195, 140), 2.0f);
  }
  dl->PopClipRect();

  // 2. Top header (azimuth deg / UTC / lon deg)
  const ImVec2 topMin(dataMin.x, bodyMin.y);
  const ImVec2 topMax(dataMax.x, dataMin.y);
  dl->PushClipRect(topMin, topMax, true);
  for (size_t col = firstCol; col < lastColPlus1; ++col) {
    const float x0 = dataMin.x + static_cast<float>(static_cast<double>(col) * m.cellW - pane.table2D.scrollX);
    const float x1 = x0 + m.cellW;
    dl->AddRectFilled(ImVec2(x0, topMin.y), ImVec2(x1, topMax.y), hdrBgU32);
    dv.formatColHeader(col, valBuf, sizeof(valBuf), false);
    dl->AddText(cellFont, cellFontSz, ImVec2(x0 + textPadX, topMin.y + textPadY), hdrFgU32, valBuf);
    dl->AddLine(ImVec2(x1, topMin.y), ImVec2(x1, topMax.y), hdrDivU32);
  }
  if (light) {
    dl->AddLine(ImVec2(topMin.x, topMax.y - 1.0f), ImVec2(topMax.x, topMax.y - 1.0f), hdrDivU32);
  }
  dl->PopClipRect();

  // 3. Left header (range km / height / lat deg)
  const ImVec2 leftMin(bodyMin.x, dataMin.y);
  const ImVec2 leftMax(dataMin.x, dataMax.y);
  dl->PushClipRect(leftMin, leftMax, true);
  for (size_t row = firstRow; row < lastRowPlus1; ++row) {
    const float y0 = dataMin.y + static_cast<float>(static_cast<double>(row) * m.cellH - pane.table2D.scrollY);
    const float y1 = y0 + m.cellH;
    dl->AddRectFilled(ImVec2(leftMin.x, y0), ImVec2(leftMax.x, y1), hdrBgU32);
    dv.formatRowHeader(row, myReadoutPrefs.englishUnits, valBuf, sizeof(valBuf), false);
    dl->AddText(cellFont, cellFontSz, ImVec2(leftMin.x + textPadX, y0 + textPadY), hdrFgU32, valBuf);
    if (light) {
      dl->AddLine(ImVec2(leftMin.x, y1), ImVec2(leftMax.x, y1), IM_COL32(180, 190, 206, 200));
    }
  }
  if (light) {
    dl->AddLine(ImVec2(leftMax.x - 1.0f, leftMin.y), ImVec2(leftMax.x - 1.0f, leftMax.y), hdrDivU32);
  }
  dl->PopClipRect();

  // 4. Top-left header intersection
  dl->AddRectFilled(bodyMin, dataMin, IM_COL32(pal.cornerBg.r, pal.cornerBg.g, pal.cornerBg.b, pal.cornerBg.a));
  if (light || RGUI_TABLE2D_CORNER_MODE_BADGE) {
    dl->AddRect(ImVec2(bodyMin.x + 0.5f, bodyMin.y + 0.5f),
                ImVec2(dataMin.x - 0.5f, dataMin.y - 0.5f),
                IM_COL32(pal.cornerBorder.r, pal.cornerBorder.g, pal.cornerBorder.b, pal.cornerBorder.a));
  }
#if RGUI_TABLE2D_CORNER_MODE_BADGE
  const TableTrackMode dispMode = pane.table2D.trackMode;
  const char* modeLbl = (dispMode == TableTrackMode::Location)
    ? "PIN"
    : ((dispMode == TableTrackMode::Camera) ? "CAM" : "MSE");
  const ImVec2 lblSz = ImGui::CalcTextSize(modeLbl);
  const float cw = dataMin.x - bodyMin.x;
  const float ch = dataMin.y - bodyMin.y;
  if (cw >= lblSz.x + 2.0f && ch >= lblSz.y) {
    dl->AddText(ImVec2(bodyMin.x + (cw - lblSz.x) * 0.5f, bodyMin.y + (ch - lblSz.y) * 0.5f),
                IM_COL32(pal.cornerFg.r, pal.cornerFg.g, pal.cornerFg.b, pal.cornerFg.a), modeLbl);
  }
  if (hovered && io.MousePos.x >= bodyMin.x && io.MousePos.x < dataMin.x &&
      io.MousePos.y >= bodyMin.y && io.MousePos.y < dataMin.y) {
    std::string prodNote;
    if (pane.slice.pinProduct) {
      const std::string src = targetLayer ? targetLayer->sourceName : pane.slice.pinnedSourceName;
      const std::string prod = targetLayer ? targetLayer->productName : pane.slice.pinnedProductName;
      prodNote = "\nProduct: " + src + " " + myData.getShortName(prod) + " (Pinned)";
    } else if (targetLayer) {
      prodNote = "\nProduct: " + targetLayer->sourceName + " " +
                 myData.getShortName(targetLayer->productName) + " (Following Selected)";
    }
    if (dispMode == TableTrackMode::Location) {
      ImGui::SetTooltip("Pin Tracking Location: %.4f, %.4f\nDrag/scroll table to move pin; click badge to cycle%s",
                        pane.table2D.pinLat, pane.table2D.pinLon, prodNote.c_str());
    } else if (dispMode == TableTrackMode::Camera) {
      ImGui::SetTooltip("Pin to Camera: %.4f, %.4f\nDrag/scroll table to move 3D view; click badge to cycle%s",
                        pane.camera.latDeg(), pane.camera.lonDeg(), prodNote.c_str());
    } else {
      ImGui::SetTooltip("Pin to Mouse (click badge to cycle)%s", prodNote.c_str());
    }
  }
#endif
  dl->PopClipRect();
}

bool wg_App::executeTable2DCsvExport(const DisplayPane& pane, const std::string& path,
                                     std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }

  const ProductLayer* layer = nullptr;
  const LoadedProduct* loaded = findPaneTableProduct(pane, &layer);
  if (!loaded || !loaded->data.isValid()) {
    outError = "No valid 2D table product is loaded.";
    return false;
  }

  const int heightLayerIdx = layer ? layer->heightLayerIdx : 0;
  const Table2DDataView dv = Table2DDataView::from(*loaded, heightLayerIdx);
  if (dv.numRows == 0 || dv.numCols == 0) {
    outError = "Active product has no 2D grid data.";
    return false;
  }

  size_t r0 = 0, r1 = 0, c0 = 0, c1 = 0;
  resolveTable2DWindow(pane.table2D, dv.numRows, dv.numCols,
                       myTable2DCsvOpts.regionMode,
                       myTable2DCsvOpts.centerRows,
                       myTable2DCsvOpts.centerCols,
                       r0, r1, c0, c1);
  if (r1 <= r0 || c1 <= c0) {
    outError = "Export region is empty.";
    return false;
  }

  std::ostringstream csv;
  if (myTable2DCsvOpts.includeMetadataHeader) {
    const std::string prodDisp = layer ? myData.getShortName(layer->productName) : std::string("unknown");
    csv << "# Product: " << prodDisp;
    if (layer && !layer->subtype.empty()) csv << " (" << layer->subtype << ")";
    csv << "\n";
    if (layer) {
      csv << "# Source: " << layer->sourceName << "\n";
      if (layer->currentTime.getSecondsSinceEpoch() > 0) {
        csv << "# Time: " << layer->currentTime.formatUTC("%Y-%m-%d %H:%M:%S UTC") << "\n";
      }
    }
    if (dv.rs) {
      csv << "# Elevation_deg: " << dv.rs->elevationDeg << "\n";
      csv << "# Axes: rows=Range_km, cols=Azimuth_deg\n";
    } else if (dv.thg) {
      csv << "# Axes: rows=" << (myReadoutPrefs.englishUnits ? "Height_kft" : "Height_km")
          << ", cols=Time_UTC\n";
    } else if (dv.llg) {
      csv << "# Axes: rows=Latitude_deg, cols=Longitude_deg\n";
      if (loaded->data.kind == RgProductData::Kind::LatLonHeightGrid && loaded->data.heightGrid) {
        csv << "# Layer: " << loaded->data.heightGrid->formatLayerLabel(
                                static_cast<size_t>(std::max(0, heightLayerIdx)),
                                myReadoutPrefs.englishUnits)
            << "\n";
      }
    }
    const std::string units = loaded->units;
    if (!units.empty()) csv << "# Units: " << units << "\n";
    csv << "# Window: rows " << r0 << ".." << (r1 - 1) << " (" << (r1 - r0)
        << "), cols " << c0 << ".." << (c1 - 1) << " (" << (c1 - c0) << ")\n";
  }

  // Column header row (WG2-style leading comma)
  char buf[64];
  csv << ",";
  for (size_t c = c0; c < c1; ++c) {
    dv.formatColHeader(c, buf, sizeof(buf), true);
    csv << buf;
    if (c + 1 < c1) csv << ",";
  }
  csv << "\n";

  const char* missingTok = "";
  if (myTable2DCsvOpts.missingMode == 1) missingTok = "NaN";
  else if (myTable2DCsvOpts.missingMode == 2) missingTok = "-99900";

  for (size_t r = r0; r < r1; ++r) {
    dv.formatRowHeader(r, myReadoutPrefs.englishUnits, buf, sizeof(buf), true);
    csv << buf << ",";
    for (size_t c = c0; c < c1; ++c) {
      double rawVal = RgConstants::MissingData;
      if (!dv.cellRawValue(r, c, rawVal)) {
        csv << missingTok;
      } else {
        formatDisplayCell(*loaded, rawVal, myTable2DCsvOpts.useDisplayUnits, buf, sizeof(buf));
        csv << buf;
      }
      if (c + 1 < c1) csv << ",";
    }
    csv << "\n";
  }

  const std::string csvStr = csv.str();
  if (!myPlatform.saveTextFile(path, csvStr, "text/csv;charset=utf-8")) {
    outError = "Failed to write CSV file: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported 2D Table CSV (" + std::to_string(r1 - r0) + "x" +
                    std::to_string(c1 - c0) + ") to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

void wg_App::drawTable2DPngPreview(const DisplayPane& pane,
                                   const LoadedProduct& loaded,
                                   int heightLayerIdx,
                                   const ProductLayer* layer,
                                   const ImVec2& previewSize,
                                   int& outFullW,
                                   int& outFullH,
                                   size_t& outRows,
                                   size_t& outCols)
{
  outFullW = 0;
  outFullH = 0;
  outRows = 0;
  outCols = 0;

  const Table2DDataView dv = Table2DDataView::from(loaded, heightLayerIdx);
  if (dv.numRows == 0 || dv.numCols == 0) {
    ImGui::TextDisabled("No 2D table data available for preview.");
    return;
  }

  ImFont* font = ImGui::GetFont();
  const float baseFontSize = ImGui::GetFontSize();
  Table2DPngExportOptions opts = myTable2DPngOpts;
  opts.customTitle = myTable2DPngTitleBuf;
  const std::string autoTitle = buildAutoTableTitle(myData, layer, loaded, dv,
                                                    heightLayerIdx, myReadoutPrefs.englishUnits);
  const Table2DPngLayout lo = Table2DPngLayout::compute(pane.table2D, loaded, dv, opts,
                                                        autoTitle, font, baseFontSize);
  outFullW = lo.totalW;
  outFullH = lo.totalH;
  outRows = lo.visRows;
  outCols = lo.visCols;

  const Table2DPalette pal = makeTable2DPalette(opts.lightTheme, pane.table2D.trackMode);
  const float availW = std::max(80.0f, previewSize.x);
  const float availH = std::max(80.0f, previewSize.y);

  ImGuiWindowFlags childFlags = ImGuiWindowFlags_None;
  float sc = 1.0f;
  if (opts.previewScroll1to1) {
    childFlags |= ImGuiWindowFlags_HorizontalScrollbar;
    sc = 1.0f;
  } else {
    sc = std::min(1.0f, std::min((availW - 8.0f) / static_cast<float>(lo.totalW),
                                 (availH - 8.0f) / static_cast<float>(lo.totalH)));
    sc = std::max(0.05f, sc);
  }

  const ImVec4 childBg = opts.lightTheme
    ? ImVec4(0.90f, 0.92f, 0.95f, 1.0f)
    : ImVec4(0.06f, 0.08f, 0.11f, 1.0f);
  ImGui::PushStyleColor(ImGuiCol_ChildBg, childBg);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  if (ImGui::BeginChild("##t2d_png_preview", ImVec2(availW, availH), true, childFlags)) {
    const float drawW = static_cast<float>(lo.totalW) * sc;
    const float drawH = static_cast<float>(lo.totalH) * sc;
    const float offX = opts.previewScroll1to1 ? 4.0f : std::max(0.0f, (availW - drawW) * 0.5f);
    const float offY = opts.previewScroll1to1 ? 4.0f : std::max(0.0f, (availH - drawH) * 0.5f);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 p0(origin.x + offX, origin.y + offY);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, ImVec2(p0.x + drawW, p0.y + drawH),
                      IM_COL32(pal.bg.r, pal.bg.g, pal.bg.b, 255));

    const float cellW = lo.cellW * sc;
    const float cellH = lo.cellH * sc;
    const float leftW = lo.leftW * sc;
    const float topH = lo.topH * sc;
    const float titleH = lo.titleH * sc;
    const float fsz = lo.fontSize * sc;
    const float tfsz = lo.titleFontSize * sc;
    const float padX = lo.padX * sc;
    const bool drawText = (fsz >= 5.0f);

    // Title strip
    if (opts.includeTitle && titleH > 1.0f) {
      dl->AddRectFilled(p0, ImVec2(p0.x + drawW, p0.y + titleH),
                        IM_COL32(pal.titleBg.r, pal.titleBg.g, pal.titleBg.b, 255));
      if (tfsz >= 5.5f) {
        dl->PushClipRect(ImVec2(p0.x + 2.0f, p0.y), ImVec2(p0.x + drawW - 2.0f, p0.y + titleH), true);
        dl->AddText(font, tfsz, ImVec2(p0.x + std::max(3.0f, padX), p0.y + (titleH - tfsz) * 0.5f),
                    IM_COL32(pal.titleFg.r, pal.titleFg.g, pal.titleFg.b, 255),
                    lo.titleText.c_str());
        dl->PopClipRect();
      }
      dl->AddLine(ImVec2(p0.x, p0.y + titleH), ImVec2(p0.x + drawW, p0.y + titleH),
                  IM_COL32(pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b, 255));
    }

    const float tblY0 = p0.y + titleH;
    const float dataX0 = p0.x + leftW;
    const float dataY0 = tblY0 + topH;
    char buf[48];

    // Headers
    if (opts.includeHeaders) {
      const ImU32 hBg = IM_COL32(pal.headerBg.r, pal.headerBg.g, pal.headerBg.b, 255);
      const ImU32 hFg = IM_COL32(pal.headerFg.r, pal.headerFg.g, pal.headerFg.b, 255);
      const ImU32 hBd = IM_COL32(pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b, 255);
      dl->AddRectFilled(ImVec2(p0.x, tblY0), ImVec2(dataX0, dataY0),
                        IM_COL32(pal.cornerBg.r, pal.cornerBg.g, pal.cornerBg.b, 255));
      for (size_t c = lo.c0; c < lo.c1; ++c) {
        const float x0 = dataX0 + static_cast<float>(c - lo.c0) * cellW;
        dl->AddRectFilled(ImVec2(x0, tblY0), ImVec2(x0 + cellW, dataY0), hBg);
        if (drawText) {
          dv.formatColHeader(c, buf, sizeof(buf), true);
          dl->PushClipRect(ImVec2(x0 + 1.0f, tblY0), ImVec2(x0 + cellW - 1.0f, dataY0), true);
          dl->AddText(font, fsz, ImVec2(x0 + padX, tblY0 + (topH - fsz) * 0.5f), hFg, buf);
          dl->PopClipRect();
        }
        if (opts.includeGridLines) {
          dl->AddLine(ImVec2(x0, tblY0), ImVec2(x0, dataY0), hBd);
        }
      }
      for (size_t r = lo.r0; r < lo.r1; ++r) {
        const float y0 = dataY0 + static_cast<float>(r - lo.r0) * cellH;
        dl->AddRectFilled(ImVec2(p0.x, y0), ImVec2(dataX0, y0 + cellH), hBg);
        if (drawText) {
          dv.formatRowHeader(r, myReadoutPrefs.englishUnits, buf, sizeof(buf), true);
          dl->PushClipRect(ImVec2(p0.x + 1.0f, y0), ImVec2(dataX0 - 1.0f, y0 + cellH), true);
          dl->AddText(font, fsz, ImVec2(p0.x + padX, y0 + (cellH - fsz) * 0.5f), hFg, buf);
          dl->PopClipRect();
        }
        if (opts.includeGridLines) {
          dl->AddLine(ImVec2(p0.x, y0), ImVec2(dataX0, y0), hBd);
        }
      }
      if (opts.includeGridLines) {
        dl->AddRect(ImVec2(p0.x, tblY0), ImVec2(dataX0, dataY0), hBd);
      }
    }

    // Cells
    const ImU32 gCol = IM_COL32(pal.gridLine.r, pal.gridLine.g, pal.gridLine.b, 255);
    for (size_t r = lo.r0; r < lo.r1; ++r) {
      const float y0 = dataY0 + static_cast<float>(r - lo.r0) * cellH;
      for (size_t c = lo.c0; c < lo.c1; ++c) {
        const float x0 = dataX0 + static_cast<float>(c - lo.c0) * cellW;
        double raw = RgConstants::MissingData;
        const bool haveVal = dv.cellRawValue(r, c, raw);
        if (haveVal) {
          RgColor bg = loaded.colorForRawValue(raw);
          bg.a = 255;
          RgColor fg = bg.getContrastingColor();
          dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + cellW, y0 + cellH),
                            IM_COL32(bg.r, bg.g, bg.b, 255));
          if (drawText) {
            formatDisplayCell(loaded, raw, true, buf, sizeof(buf));
            dl->PushClipRect(ImVec2(x0 + 1.0f, y0), ImVec2(x0 + cellW - 1.0f, y0 + cellH), true);
            dl->AddText(font, fsz, ImVec2(x0 + padX, y0 + (cellH - fsz) * 0.5f),
                        IM_COL32(fg.r, fg.g, fg.b, 255), buf);
            dl->PopClipRect();
          }
        }
        if (opts.includeGridLines) {
          dl->AddRect(ImVec2(x0, y0), ImVec2(x0 + cellW, y0 + cellH),
                      haveVal ? gCol : (opts.lightTheme ? IM_COL32(210, 218, 228, 255) : IM_COL32(28, 32, 40, 255)));
        }
        if (opts.highlightTrackedCell && pane.table2D.hasTrackedCell &&
            pane.table2D.trackedRow == r && pane.table2D.trackedCol == c) {
          dl->AddRect(ImVec2(x0 + 1.0f, y0 + 1.0f), ImVec2(x0 + cellW - 1.0f, y0 + cellH - 1.0f),
                      IM_COL32(pal.trackOutline.r, pal.trackOutline.g, pal.trackOutline.b, 255),
                      0.0f, 0, std::max(1.5f, 2.5f * sc));
        }
      }
    }

    ImGui::Dummy(ImVec2(opts.previewScroll1to1 ? (drawW + 8.0f) : availW,
                        opts.previewScroll1to1 ? (drawH + 8.0f) : availH));
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}

bool wg_App::executeTable2DPngExport(const DisplayPane& pane, const std::string& path,
                                     std::string& outError)
{
  outError.clear();
  if (path.empty()) {
    outError = "Filename cannot be empty.";
    return false;
  }

  const ProductLayer* layer = nullptr;
  const LoadedProduct* loaded = findPaneTableProduct(pane, &layer);
  if (!loaded || !loaded->data.isValid() || !loaded->colorMap) {
    outError = "No valid 2D table product is loaded.";
    return false;
  }

  const int heightLayerIdx = layer ? layer->heightLayerIdx : 0;
  const Table2DDataView dv = Table2DDataView::from(*loaded, heightLayerIdx);
  if (dv.numRows == 0 || dv.numCols == 0) {
    outError = "Active product has no 2D grid data.";
    return false;
  }

  ImFont* font = ImGui::GetFont();
  if (!font || !font->OwnerAtlas) {
    outError = "ImGui font atlas is unavailable for PNG rendering.";
    return false;
  }

  Table2DPngExportOptions opts = myTable2DPngOpts;
  opts.customTitle = myTable2DPngTitleBuf;
  const std::string autoTitle = buildAutoTableTitle(myData, layer, *loaded, dv,
                                                    heightLayerIdx, myReadoutPrefs.englishUnits);
  const Table2DPngLayout lo = Table2DPngLayout::compute(pane.table2D, *loaded, dv, opts,
                                                        autoTitle, font, ImGui::GetFontSize());

  if (lo.totalW > 8192 || lo.totalH > 8192) {
    outError = "Output image (" + std::to_string(lo.totalW) + "x" + std::to_string(lo.totalH) +
               ") exceeds 8192 px limit. Reduce rows/cols or font scale.";
    return false;
  }

  // Pre-warm all needed glyphs BEFORE grabbing TexData pointer (FindGlyph may resize atlas)
  ImFontBaked* cellBaked = font->GetFontBaked(lo.fontSize);
  ImFontBaked* titleBaked = opts.includeTitle ? font->GetFontBaked(lo.titleFontSize) : nullptr;
  if (!cellBaked) {
    outError = "Failed to bake cell font at requested scale.";
    return false;
  }
  prewarmGlyphs(cellBaked, lo.titleText);
  if (titleBaked) prewarmGlyphs(titleBaked, lo.titleText);

  ImTextureData* tex = font->OwnerAtlas->TexData;
  if (!tex || !tex->Pixels || tex->Width <= 0 || tex->Height <= 0) {
    outError = "Font atlas texture pixels are unavailable on this backend.";
    return false;
  }

  const Table2DPalette pal = makeTable2DPalette(opts.lightTheme, pane.table2D.trackMode);
  SoftCanvasRGBA cv(lo.totalW, lo.totalH, pal.bg.r, pal.bg.g, pal.bg.b, 255);

  const float cellTextOffsetY = (static_cast<float>(lo.cellH) - lo.fontSize) * 0.5f;
  // Approximate ImFont top-of-em baseline positioning matching ImDrawList::AddText
  const float cellBaselineY = cellTextOffsetY;

  // Title strip
  if (opts.includeTitle && lo.titleH > 0 && titleBaked) {
    cv.fillRect(0, 0, lo.totalW, lo.titleH, pal.titleBg.r, pal.titleBg.g, pal.titleBg.b);
    const float ty = (static_cast<float>(lo.titleH) - lo.titleFontSize) * 0.5f;
    cv.drawText(titleBaked, *tex, static_cast<float>(lo.padX), ty,
                2, 0, lo.totalW - 2, lo.titleH,
                pal.titleFg.r, pal.titleFg.g, pal.titleFg.b, 255,
                lo.titleText.c_str());
    cv.fillRect(0, lo.titleH - 1, lo.totalW, lo.titleH,
                pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b);
  }

  const int tblY0 = lo.titleH;
  const int dataX0 = lo.leftW;
  const int dataY0 = tblY0 + lo.topH;
  char buf[48];

  // Headers
  if (opts.includeHeaders) {
    cv.fillRect(0, tblY0, dataX0, dataY0, pal.cornerBg.r, pal.cornerBg.g, pal.cornerBg.b);
#if RGUI_TABLE2D_CORNER_MODE_BADGE
    const char* modeLbl = (pane.table2D.trackMode == TableTrackMode::Location)
      ? "PIN"
      : ((pane.table2D.trackMode == TableTrackMode::Camera) ? "CAM" : "MSE");
    const float mW = font->CalcTextSizeA(lo.fontSize, FLT_MAX, 0.0f, modeLbl).x;
    cv.drawText(cellBaked, *tex,
                std::max(2.0f, (static_cast<float>(dataX0) - mW) * 0.5f),
                static_cast<float>(tblY0) + (static_cast<float>(lo.topH) - lo.fontSize) * 0.5f,
                1, tblY0, dataX0 - 1, dataY0,
                pal.cornerFg.r, pal.cornerFg.g, pal.cornerFg.b, 255, modeLbl);
#endif

    for (size_t c = lo.c0; c < lo.c1; ++c) {
      const int x0 = dataX0 + static_cast<int>(c - lo.c0) * lo.cellW;
      const int x1 = x0 + lo.cellW;
      cv.fillRect(x0, tblY0, x1, dataY0, pal.headerBg.r, pal.headerBg.g, pal.headerBg.b);
      dv.formatColHeader(c, buf, sizeof(buf), true);
      cv.drawText(cellBaked, *tex, static_cast<float>(x0 + lo.padX), static_cast<float>(tblY0) + cellBaselineY,
                  x0 + 1, tblY0, x1 - 1, dataY0,
                  pal.headerFg.r, pal.headerFg.g, pal.headerFg.b, 255, buf);
      if (opts.includeGridLines) {
        cv.fillRect(x0, tblY0, x0 + 1, dataY0, pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b);
      }
    }
    for (size_t r = lo.r0; r < lo.r1; ++r) {
      const int y0 = dataY0 + static_cast<int>(r - lo.r0) * lo.cellH;
      const int y1 = y0 + lo.cellH;
      cv.fillRect(0, y0, dataX0, y1, pal.headerBg.r, pal.headerBg.g, pal.headerBg.b);
      dv.formatRowHeader(r, myReadoutPrefs.englishUnits, buf, sizeof(buf), true);
      cv.drawText(cellBaked, *tex, static_cast<float>(lo.padX), static_cast<float>(y0) + cellBaselineY,
                  1, y0, dataX0 - 1, y1,
                  pal.headerFg.r, pal.headerFg.g, pal.headerFg.b, 255, buf);
      if (opts.includeGridLines) {
        cv.fillRect(0, y0, dataX0, y0 + 1, pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b);
      }
    }
    if (opts.includeGridLines) {
      cv.strokeRect(0, tblY0, dataX0 + 1, dataY0 + 1, 1,
                    pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b);
      cv.fillRect(dataX0, tblY0, lo.totalW, tblY0 + 1,
                  pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b);
      cv.fillRect(0, dataY0, lo.totalW, dataY0 + 1,
                  pal.headerBorder.r, pal.headerBorder.g, pal.headerBorder.b);
    }
  }

  // Data cells
  for (size_t r = lo.r0; r < lo.r1; ++r) {
    const int y0 = dataY0 + static_cast<int>(r - lo.r0) * lo.cellH;
    const int y1 = y0 + lo.cellH;
    for (size_t c = lo.c0; c < lo.c1; ++c) {
      const int x0 = dataX0 + static_cast<int>(c - lo.c0) * lo.cellW;
      const int x1 = x0 + lo.cellW;
      double raw = RgConstants::MissingData;
      const bool haveVal = dv.cellRawValue(r, c, raw);
      if (haveVal) {
        RgColor bg = loaded->colorForRawValue(raw);
        bg.a = 255;
        RgColor fg = bg.getContrastingColor();
        cv.fillRect(x0, y0, x1, y1, bg.r, bg.g, bg.b);
        formatDisplayCell(*loaded, raw, true, buf, sizeof(buf));
        cv.drawText(cellBaked, *tex, static_cast<float>(x0 + lo.padX), static_cast<float>(y0) + cellBaselineY,
                    x0 + 1, y0, x1 - 1, y1,
                    fg.r, fg.g, fg.b, 255, buf);
      }
      if (opts.includeGridLines) {
        const RgColor gc = haveVal
          ? pal.gridLine
          : (opts.lightTheme ? RgColor(210, 218, 228, 255) : RgColor(28, 32, 40, 255));
        cv.strokeRect(x0, y0, x1 + 1, y1 + 1, 1, gc.r, gc.g, gc.b);
      }
      if (opts.highlightTrackedCell && pane.table2D.hasTrackedCell &&
          pane.table2D.trackedRow == r && pane.table2D.trackedCol == c) {
        const int thk = std::clamp(static_cast<int>(std::lround(2.0f * opts.fontScale)), 2, 6);
        cv.strokeRect(x0 + 1, y0 + 1, x1, y1, thk,
                      pal.trackOutline.r, pal.trackOutline.g, pal.trackOutline.b);
      }
    }
  }

  if (!myPlatform.saveSnapshotRGBA(path, lo.totalW, lo.totalH, cv.px)) {
    outError = "Failed to save PNG screenshot: " + path;
    myStatusMessage = outError;
    myStatusIsError = true;
    myStatusMessageTimer = 3.5f;
    return false;
  }

  myStatusMessage = "Exported 2D Table PNG (" + std::to_string(lo.totalW) + "x" +
                    std::to_string(lo.totalH) + ") to " + path;
  myStatusIsError = false;
  myStatusMessageTimer = 3.5f;
  return true;
}

} // namespace w2sdl
