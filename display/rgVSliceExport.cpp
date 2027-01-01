#include "rgVSliceExport.h"
#include "rgPicking.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <vector>

namespace w2sdl
{

namespace
{

std::string encodeBase64(const std::vector<uint8_t>& bytes, size_t lineWidth = 100)
{
  static constexpr char kTable[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  std::string out;
  const size_t n = bytes.size();
  const size_t approxEncoded = ((n + 2) / 3) * 4;
  out.reserve(approxEncoded + (lineWidth > 0 ? approxEncoded / lineWidth + 4 : 0));

  size_t col = 0;
  auto pushChar = [&](char c) {
    out.push_back(c);
    if (lineWidth > 0 && ++col >= lineWidth) {
      out.push_back('\n');
      col = 0;
    }
  };

  size_t i = 0;
  while (i + 2 < n) {
    const uint32_t triple = (static_cast<uint32_t>(bytes[i]) << 16) |
                            (static_cast<uint32_t>(bytes[i + 1]) << 8) |
                            static_cast<uint32_t>(bytes[i + 2]);
    pushChar(kTable[(triple >> 18) & 0x3F]);
    pushChar(kTable[(triple >> 12) & 0x3F]);
    pushChar(kTable[(triple >> 6) & 0x3F]);
    pushChar(kTable[triple & 0x3F]);
    i += 3;
  }

  if (i < n) {
    const uint32_t b0 = bytes[i];
    const uint32_t b1 = (i + 1 < n) ? bytes[i + 1] : 0u;
    const uint32_t triple = (b0 << 16) | (b1 << 8);
    pushChar(kTable[(triple >> 18) & 0x3F]);
    pushChar(kTable[(triple >> 12) & 0x3F]);
    pushChar((i + 1 < n) ? kTable[(triple >> 6) & 0x3F] : '=');
    pushChar('=');
  }

  return out;
}

std::string pyEscapeString(const std::string& s)
{
  std::string out;
  out.reserve(s.size() + 4);
  for (char c : s) {
    switch (c) {
      case '\\': out += "\\\\"; break;
      case '"':  out += "\\\""; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:   out.push_back(c); break;
    }
  }
  return out;
}

void appendFloat32LE(std::vector<uint8_t>& dst, float v)
{
  uint32_t bits = 0;
  std::memcpy(&bits, &v, sizeof(bits));
  dst.push_back(static_cast<uint8_t>(bits & 0xFFu));
  dst.push_back(static_cast<uint8_t>((bits >> 8) & 0xFFu));
  dst.push_back(static_cast<uint8_t>((bits >> 16) & 0xFFu));
  dst.push_back(static_cast<uint8_t>((bits >> 24) & 0xFFu));
}

void appendUint32LE(std::vector<uint8_t>& dst, uint32_t bits)
{
  dst.push_back(static_cast<uint8_t>(bits & 0xFFu));
  dst.push_back(static_cast<uint8_t>((bits >> 8) & 0xFFu));
  dst.push_back(static_cast<uint8_t>((bits >> 16) & 0xFFu));
  dst.push_back(static_cast<uint8_t>((bits >> 24) & 0xFFu));
}

struct ExportColorBin
{
  double l = 0.0;
  double u = 0.0;
  bool isLinear = false;
  uint8_t r = 0, g = 0, b = 0, a = 255;
  uint8_t r2 = 0, g2 = 0, b2 = 0, a2 = 255;
};

struct ExtractedColorMapData
{
  std::vector<ExportColorBin> validBins;
  bool hasUnder = false;
  uint8_t underR = 0, underG = 0, underB = 0, underA = 0;
  bool hasOver = false;
  uint8_t overR = 0, overG = 0, overB = 0, overA = 0;
};

ExtractedColorMapData extractExportColorMapBins(const RgColorMap* cm)
{
  ExtractedColorMapData res;
  if (!cm) return res;

  std::vector<ExportColorBin> finiteBins;
  for (const auto& b : cm->bins) {
    if (b.u < -90000.0) continue;
    if (b.l < -90000.0) {
      res.hasUnder = true;
      res.underR = b.r; res.underG = b.g; res.underB = b.b; res.underA = b.a;
      continue;
    }
    if (std::isfinite(b.l) && std::isfinite(b.u) && b.u > b.l) {
      ExportColorBin eb;
      eb.l = b.l;
      eb.u = b.u;
      eb.isLinear = b.isLinear;
      eb.r = b.r; eb.g = b.g; eb.b = b.b; eb.a = b.a;
      eb.r2 = b.isLinear ? b.r2 : b.r;
      eb.g2 = b.isLinear ? b.g2 : b.g;
      eb.b2 = b.isLinear ? b.b2 : b.b;
      eb.a2 = b.isLinear ? b.a2 : b.a;
      finiteBins.push_back(eb);
    }
  }

  size_t firstVis = 0;
  while (firstVis < finiteBins.size() &&
         finiteBins[firstVis].a == 0 && finiteBins[firstVis].a2 == 0) {
    ++firstVis;
  }
  size_t lastVis = finiteBins.size();
  while (lastVis > firstVis &&
         finiteBins[lastVis - 1].a == 0 && finiteBins[lastVis - 1].a2 == 0) {
    --lastVis;
  }
  for (size_t i = firstVis; i < lastVis; ++i) {
    res.validBins.push_back(finiteBins[i]);
  }

  if (!res.validBins.empty()) {
    const double vmin = res.validBins.front().l;
    const double vmax = res.validBins.back().u;
    double bestUnderU = -std::numeric_limits<double>::infinity();
    double bestOverL = std::numeric_limits<double>::infinity();
    for (const auto& b : cm->bins) {
      if (b.u < -90000.0) continue;
      if (std::isfinite(b.u) && b.u <= vmin + 1e-9 && (!std::isfinite(b.l) || b.u > b.l)) {
        if (!res.hasUnder || b.u > bestUnderU) {
          res.hasUnder = true;
          bestUnderU = b.u;
          res.underR = b.isLinear ? b.r2 : b.r;
          res.underG = b.isLinear ? b.g2 : b.g;
          res.underB = b.isLinear ? b.b2 : b.b;
          res.underA = b.isLinear ? b.a2 : b.a;
        }
      }
      if (std::isfinite(b.l) && b.l >= vmax - 1e-9 && !std::isfinite(b.u)) {
        if (!res.hasOver || b.l < bestOverL) {
          res.hasOver = true;
          bestOverL = b.l;
          res.overR = b.r;
          res.overG = b.g;
          res.overB = b.b;
          res.overA = b.a;
        }
      }
    }
    if (!res.hasOver) {
      for (const auto& b : cm->bins) {
        if (std::isfinite(b.l) && !std::isfinite(b.u)) {
          res.hasOver = true;
          res.overR = b.r; res.overG = b.g; res.overB = b.b; res.overA = b.a;
          break;
        }
      }
    }
  }
  return res;
}

std::string formatRgbaTuple(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
  std::ostringstream oss;
  oss.imbue(std::locale::classic());
  oss << "(" << static_cast<int>(r) << ", "
      << static_cast<int>(g) << ", "
      << static_cast<int>(b) << ", "
      << static_cast<int>(a) << ")";
  return oss.str();
}

} // namespace

bool generateVSlicePythonScript(const LoadedVolume& vol,
                                const SliceProbe& probe,
                                const VSlicePythonExportMeta& meta,
                                const VSlicePythonExportOptions& opts,
                                std::string& outScript,
                                std::string& outError)
{
  outScript.clear();
  outError.clear();

  if (!vol.volume) {
    outError = "No volumetric data is loaded for export.";
    return false;
  }
  if (probe.mode != VSliceMode::LineFinished) {
    outError = "Draw a vertical slice transect line before exporting.";
    return false;
  }

  const double widthKm = probe.vsliceWidthKm();
  const double heightKm = probe.vsliceHeightKm;
  if (widthKm <= 1e-4 || heightKm <= 1e-4) {
    outError = "Vertical slice dimensions are too small to export.";
    return false;
  }

  const int nx = std::clamp(opts.gridWidth, 50, 2000);
  const int ny = std::clamp(opts.gridHeight, 50, 1200);
  const float figW = std::clamp(opts.figWidthIn, 2.0f, 24.0f);
  const float figH = std::clamp(opts.figHeightIn, 2.0f, 24.0f);
  const int dpi = std::clamp(opts.dpi, 72, 1200);

  const bool useInterp = probe.interpolate && (!vol.colorMap || vol.colorMap->canInterpolate);
  const VSliceVolume* rawVol = vol.volume.get();

  double dLon = probe.endLon - probe.startLon;
  while (dLon > 180.0) dLon -= 360.0;
  while (dLon < -180.0) dLon += 360.0;
  const double dLat = probe.endLat - probe.startLat;

  // Sample in origin='lower' order: row 0 = h=0, row ny-1 = h=heightKm
  std::vector<uint8_t> rawBytes;
  rawBytes.reserve(static_cast<size_t>(nx) * static_cast<size_t>(ny) * 4u);
  const float nanVal = std::numeric_limits<float>::quiet_NaN();

  for (int row = 0; row < ny; ++row) {
    const double v = (static_cast<double>(row) + 0.5) / static_cast<double>(ny);
    const double hKm = heightKm * v;
    for (int col = 0; col < nx; ++col) {
      const double u = (static_cast<double>(col) + 0.5) / static_cast<double>(nx);
      double lat = probe.startLat + dLat * u;
      double lon = probe.startLon + dLon * u;
      while (lon > 180.0) lon -= 360.0;
      while (lon < -180.0) lon += 360.0;
      lat = std::clamp(lat, -89.4, 89.4);

      double val = RgConstants::MissingData;
      try {
        val = rawVol->sample(lat, lon, hKm, useInterp);
      } catch (...) {
        val = RgConstants::MissingData;
      }

      if (RgConstants::isMissing(val) || RgConstants::isUnavailable(val) ||
          RgConstants::isRangeFolded(val) || !std::isfinite(val)) {
        appendFloat32LE(rawBytes, nanVal);
      } else {
        const double dispVal = vol.colorMapUnitConv.apply(val);
        appendFloat32LE(rawBytes, std::isfinite(dispVal) ? static_cast<float>(dispVal) : nanVal);
      }
    }
  }

  const std::string dataB64 = encodeBase64(rawBytes, 100);

  const ExtractedColorMapData cmData = extractExportColorMapBins(vol.colorMap.get());
  const auto& validBins = cmData.validBins;
  const bool hasUnder = cmData.hasUnder;
  const uint8_t underR = cmData.underR, underG = cmData.underG, underB = cmData.underB, underA = cmData.underA;
  const bool hasOver = cmData.hasOver;
  const uint8_t overR = cmData.overR, overG = cmData.overG, overB = cmData.overB, overA = cmData.overA;

  const double horizScale = opts.englishUnits ? (1.0 / 1.852) : 1.0;
  const double vertScale = opts.englishUnits ? 3.280839895013123 : 1.0;
  const double horizLenDisp = widthKm * horizScale;
  const double vertLenDisp = heightKm * vertScale;
  const char* horizUnit = opts.englishUnits ? "nmi" : "km";
  const char* vertUnit = opts.englishUnits ? "kft" : "km";

  // Precompute optional active layer / radial tilt overlay curve (always embedded when available
  // so CLI flags --overlay / --no-overlay work without re-exporting)
  std::vector<double> ovX;
  std::vector<double> ovY;
  std::string ovLabel;
  if (meta.highlight.kind != VSliceHighlight::Kind::None) {
    if (meta.highlight.kind == VSliceHighlight::Kind::ConstantHeight) {
      if (meta.highlight.heightKm >= 0.0 && meta.highlight.heightKm <= heightKm) {
        const double yDisp = meta.highlight.heightKm * vertScale;
        ovX.push_back(0.0);
        ovX.push_back(horizLenDisp);
        ovY.push_back(yDisp);
        ovY.push_back(yDisp);
        ovLabel = meta.highlightLabel;
      }
    } else if (meta.highlight.kind == VSliceHighlight::Kind::RadialTilt) {
      constexpr int kSamples = 192;
      bool anyValid = false;
      for (int i = 0; i <= kSamples; ++i) {
        const double u = static_cast<double>(i) / static_cast<double>(kSamples);
        double lat = probe.startLat + dLat * u;
        double lon = probe.startLon + dLon * u;
        while (lon > 180.0) lon -= 360.0;
        while (lon < -180.0) lon += 360.0;
        lat = std::clamp(lat, -89.4, 89.4);

        double hKm = 0.0;
        const bool ok = evaluateRadialTiltHeightKm(
          meta.highlight.radarLoc, meta.highlight.elevationDeg,
          meta.highlight.minRangeKm, meta.highlight.maxRangeKm,
          lat, lon, hKm);
        ovX.push_back(u * horizLenDisp);
        if (ok && hKm >= 0.0 && hKm <= heightKm) {
          ovY.push_back(hKm * vertScale);
          anyValid = true;
        } else {
          ovY.push_back(std::numeric_limits<double>::quiet_NaN());
        }
      }
      if (!anyValid) {
        ovX.clear();
        ovY.clear();
      } else {
        ovLabel = meta.highlightLabel;
      }
    }
  }

  const char* themeStr = (opts.theme == 1) ? "dark" : "light";
  const char* fmtStr = "png";
  switch (opts.defaultFormat) {
    case 1: fmtStr = "pdf"; break;
    case 2: fmtStr = "svg"; break;
    case 3: fmtStr = "show"; break;
    default: fmtStr = "png"; break;
  }

  const std::string figStem = meta.suggestedFigureStem.empty()
                                ? std::string("vslice_figure")
                                : meta.suggestedFigureStem;
  const std::string dispName = meta.displayProductName.empty()
                                 ? meta.productName
                                 : meta.displayProductName;

  std::ostringstream py;
  py.imbue(std::locale::classic());
  py << std::setprecision(6);

  py << "#!/usr/bin/env python3\n"
     << "\"\"\"Self-contained RGUI Vertical Slice figure script.\n"
     << "\n"
     << "Requires: numpy, matplotlib\n"
     << "Usage:\n"
     << "  python3 " << pyEscapeString(figStem) << ".py\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --no-title --no-overlay-label --figsize 6.5 3.2 --out figure.pdf\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --title-text \"(a) 02:08 UTC\" --no-colorbar --out fig3a.svg\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --show\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --theme dark --dpi 300\n"
     << "\"\"\"\n\n"
     << "import argparse\n"
     << "import base64\n"
     << "import os\n\n"
     << "import numpy as np\n"
     << "import matplotlib.pyplot as plt\n"
     << "import matplotlib.colors as mcolors\n\n"
     << "# ---------------------------------------------------------------------------\n"
     << "# Slice metadata\n"
     << "# ---------------------------------------------------------------------------\n"
     << "SOURCE_NAME = \"" << pyEscapeString(meta.sourceName) << "\"\n"
     << "PRODUCT_NAME = \"" << pyEscapeString(dispName) << "\"\n"
     << "TIMESTAMP_UTC = \"" << pyEscapeString(meta.timestampUtc) << "\"\n"
     << "UNITS = \"" << pyEscapeString(meta.units) << "\"\n"
     << "COLORMAP_NAME = \"" << pyEscapeString(meta.colormapName) << "\"\n\n"
     << "START_LAT = " << std::fixed << std::setprecision(5) << probe.startLat << "\n"
     << "START_LON = " << probe.startLon << "\n"
     << "END_LAT = " << probe.endLat << "\n"
     << "END_LON = " << probe.endLon << "\n"
     << "HORIZ_LEN = " << std::setprecision(4) << horizLenDisp << "\n"
     << "VERT_LEN = " << vertLenDisp << "\n"
     << "HORIZ_UNIT = \"" << horizUnit << "\"\n"
     << "VERT_UNIT = \"" << vertUnit << "\"\n"
     << "NX = " << nx << "\n"
     << "NY = " << ny << "\n\n"
     << "# Default plotting options\n"
     << "FIG_SIZE = (" << std::setprecision(2) << figW << ", " << figH << ")\n"
     << "DEFAULT_DPI = " << dpi << "\n"
     << "DEFAULT_THEME = \"" << themeStr << "\"\n"
     << "DEFAULT_FORMAT = \"" << fmtStr << "\"  # png, pdf, svg, or show\n"
     << "DEFAULT_STEM = \"" << pyEscapeString(figStem) << "\"\n"
     << "CUSTOM_TITLE = \"" << pyEscapeString(opts.customTitle) << "\"\n"
     << "INCLUDE_COLORBAR = " << (opts.includeColorbar ? "True" : "False") << "\n"
     << "INCLUDE_GRID = " << (opts.includeGrid ? "True" : "False") << "\n"
     << "INCLUDE_TITLE = " << (opts.includeMetadataTitle ? "True" : "False") << "\n"
     << "INCLUDE_SUBTITLE = True\n"
     << "INCLUDE_OVERLAY = " << (opts.includeLayerLine ? "True" : "False") << "\n"
     << "INCLUDE_OVERLAY_LABEL = True\n"
     << "USE_RGUI_COLORMAP = " << ((opts.useRguiColormap && !validBins.empty()) ? "True" : "False") << "\n\n";

  // Colormap bins
  py << "# RGUI colormap bins: (lower, upper, is_linear, rgba_start, rgba_end)\n";
  if (!validBins.empty()) {
    py << std::defaultfloat << std::setprecision(6);
    py << "RGUI_COLORMAP_BINS = [\n";
    for (const auto& b : validBins) {
      py << "    (" << b.l << ", " << b.u << ", " << (b.isLinear ? "True" : "False") << ", "
         << formatRgbaTuple(b.r, b.g, b.b, b.a) << ", "
         << formatRgbaTuple(b.r2, b.g2, b.b2, b.a2) << "),\n";
    }
    py << "]\n"
       << "VMIN = " << validBins.front().l << "\n"
       << "VMAX = " << validBins.back().u << "\n"
       << "UNDER_RGBA = " << (hasUnder ? formatRgbaTuple(underR, underG, underB, underA) : "None") << "\n"
       << "OVER_RGBA = " << (hasOver ? formatRgbaTuple(overR, overG, overB, overA) : "None") << "\n\n";
  } else {
    py << "RGUI_COLORMAP_BINS = []\n"
       << "VMIN = None\n"
       << "VMAX = None\n"
       << "UNDER_RGBA = None\n"
       << "OVER_RGBA = None\n\n";
  }

  // Optional active layer / radial tilt overlay curve
  py << "# Optional active layer / radar tilt overlay line\n";
  if (!ovX.empty() && ovX.size() == ovY.size()) {
    py << std::fixed << std::setprecision(4);
    py << "OVERLAY_LABEL = \"" << pyEscapeString(ovLabel) << "\"\n";
    py << "OVERLAY_X = np.array([";
    for (size_t i = 0; i < ovX.size(); ++i) {
      if (i > 0) py << ", ";
      if (i > 0 && i % 10 == 0) py << "\n    ";
      py << ovX[i];
    }
    py << "], dtype=np.float64)\n";
    py << "OVERLAY_Y = np.array([";
    for (size_t i = 0; i < ovY.size(); ++i) {
      if (i > 0) py << ", ";
      if (i > 0 && i % 10 == 0) py << "\n    ";
      if (std::isfinite(ovY[i])) {
        py << ovY[i];
      } else {
        py << "np.nan";
      }
    }
    py << "], dtype=np.float64)\n\n";
  } else {
    py << "OVERLAY_LABEL = \"\"\n"
       << "OVERLAY_X = None\n"
       << "OVERLAY_Y = None\n\n";
  }

  // Embedded float32 array (origin='lower', row-major [NY, NX], little-endian IEEE-754)
  py << "# Embedded physical values: float32 little-endian, shape (NY, NX), origin='lower'\n"
     << "DATA_B64 = \"\"\"\n"
     << dataB64 << "\n\"\"\"\n\n";

  // Plotting code
  py << R"PY(
def decode_slice_data():
    raw = base64.b64decode("".join(DATA_B64.split()))
    return np.frombuffer(raw, dtype="<f4").reshape((NY, NX)).copy()


def build_rgui_colormap(n_colors=512):
    """Reconstruct RGUI's piecewise colormap as a Matplotlib ListedColormap."""
    if not RGUI_COLORMAP_BINS or VMIN is None or VMAX is None or VMAX <= VMIN:
        return None, None

    xs = np.linspace(VMIN, VMAX, n_colors)
    lut = np.zeros((n_colors, 4), dtype=np.float64)
    for i, x in enumerate(xs):
        chosen = RGUI_COLORMAP_BINS[-1]
        for b in RGUI_COLORMAP_BINS:
            if x <= b[1]:
                chosen = b
                break
        lo, hi, is_lin, c0, c1 = chosen
        if is_lin and hi > lo:
            w = float(np.clip((x - lo) / (hi - lo), 0.0, 1.0))
            rgba = (1.0 - w) * np.array(c0, dtype=np.float64) + w * np.array(c1, dtype=np.float64)
        else:
            rgba = np.array(c0, dtype=np.float64)
        lut[i] = np.clip(rgba / 255.0, 0.0, 1.0)

    cmap = mcolors.ListedColormap(lut, name=COLORMAP_NAME or "rgui")
    cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
    if UNDER_RGBA is not None:
        cmap.set_under(color=tuple(c / 255.0 for c in UNDER_RGBA))
    if OVER_RGBA is not None:
        cmap.set_over(color=tuple(c / 255.0 for c in OVER_RGBA))
    norm = mcolors.Normalize(vmin=VMIN, vmax=VMAX, clip=False)
    return cmap, norm


def _add_bool_arg(parser, name, default, help_text):
    """Add --<name> / --no-<name> boolean flag pair (Python 3.6+ compatible)."""
    dest = name.replace("-", "_")
    group = parser.add_mutually_exclusive_group(required=False)
    group.add_argument(f"--{name}", dest=dest, action="store_true",
                       help=f"{help_text} (default: {default})")
    group.add_argument(f"--no-{name}", dest=dest, action="store_false",
                       help=f"Disable: {help_text}")
    parser.set_defaults(**{dest: default})


def main():
    parser = argparse.ArgumentParser(description="Plot exported RGUI vertical slice.")
    parser.add_argument("--out", default=None, help="Output filename (e.g. fig.png, fig.pdf, fig.svg)")
    parser.add_argument("--dpi", type=int, default=DEFAULT_DPI, help="DPI for raster output")
    parser.add_argument("--theme", choices=("light", "dark"), default=DEFAULT_THEME,
                        help="Plot color theme")
    parser.add_argument("--cmap", default=None, help="Override Matplotlib colormap name (e.g. viridis, turbo)")
    parser.add_argument("--figsize", nargs=2, type=float, metavar=("W", "H"), default=None,
                        help=f"Override figure size in inches (default: {FIG_SIZE[0]} {FIG_SIZE[1]})")
    parser.add_argument("--title-text", default=None, help="Override main title text")
    parser.add_argument("--subtitle-text", default=None, help="Override transect subtitle text")
    parser.add_argument("--xlabel", default=None, help="Override X-axis label")
    parser.add_argument("--ylabel", default=None, help="Override Y-axis label")
    parser.add_argument("--cbar-label", default=None, help="Override colorbar label")
    _add_bool_arg(parser, "overlay", INCLUDE_OVERLAY, "Show active layer / radar tilt overlay line")
    _add_bool_arg(parser, "overlay-label", INCLUDE_OVERLAY_LABEL, "Show badge label on overlay line")
    _add_bool_arg(parser, "title", INCLUDE_TITLE, "Show title block")
    _add_bool_arg(parser, "subtitle", INCLUDE_SUBTITLE, "Show transect subtitle line")
    _add_bool_arg(parser, "colorbar", INCLUDE_COLORBAR, "Show colorbar")
    _add_bool_arg(parser, "grid", INCLUDE_GRID, "Show background grid lines")
    parser.add_argument("--show", action="store_true", help="Display interactive window instead of saving")
    args = parser.parse_args()

    data = decode_slice_data()
    # 1D coordinate vectors (useful for adding contours, e.g. ax.contour(x_coords, y_coords, data, ...))
    x_coords = np.linspace(0.0, HORIZ_LEN, NX)
    y_coords = np.linspace(0.0, VERT_LEN, NY)
    _ = (x_coords, y_coords)

    is_dark = (args.theme == "dark")
    bg_color = "#101218" if is_dark else "#ffffff"
    axes_bg = "#080a0e" if is_dark else "#f7f8fa"
    fg_color = "#f0f2f5" if is_dark else "#111111"
    grid_color = "#445060" if is_dark else "#c8ced6"
    overlay_color = "#40f0ff" if is_dark else "#0b5cab"
    badge_bg = "#0c1822" if is_dark else "#ffffff"

    plt.rcParams.update({
        "font.family": "sans-serif",
        "font.size": 10,
        "axes.titlesize": 11.5,
        "axes.labelsize": 10.5,
        "xtick.labelsize": 9.5,
        "ytick.labelsize": 9.5,
    })

    fig_size = tuple(args.figsize) if args.figsize is not None else FIG_SIZE
    fig, ax = plt.subplots(figsize=fig_size, dpi=args.dpi, facecolor=bg_color)
    ax.set_facecolor(axes_bg)

    if args.cmap:
        cmap = plt.get_cmap(args.cmap).copy()
        cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
        finite_vals = data[np.isfinite(data)]
        vmin = float(np.min(finite_vals)) if finite_vals.size else 0.0
        vmax = float(np.max(finite_vals)) if finite_vals.size else 1.0
        if vmax <= vmin:
            vmax = vmin + 1.0
        norm = mcolors.Normalize(vmin=vmin, vmax=vmax)
    elif USE_RGUI_COLORMAP:
        cmap, norm = build_rgui_colormap()
        if cmap is None:
            cmap = plt.get_cmap("viridis").copy()
            cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
            norm = None
    else:
        cmap = plt.get_cmap("viridis").copy()
        cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
        finite_vals = data[np.isfinite(data)]
        vmin = float(np.min(finite_vals)) if finite_vals.size else 0.0
        vmax = float(np.max(finite_vals)) if finite_vals.size else 1.0
        if vmax <= vmin:
            vmax = vmin + 1.0
        norm = mcolors.Normalize(vmin=vmin, vmax=vmax)

    im = ax.imshow(
        data,
        origin="lower",
        extent=[0.0, HORIZ_LEN, 0.0, VERT_LEN],
        aspect="auto",
        cmap=cmap,
        norm=norm,
        interpolation="nearest",
    )

    if args.overlay and OVERLAY_X is not None and OVERLAY_Y is not None:
        ax.plot(OVERLAY_X, OVERLAY_Y, color=overlay_color, linestyle="--", linewidth=1.6, zorder=4)
        if args.overlay_label and OVERLAY_LABEL:
            valid_idx = np.where(np.isfinite(OVERLAY_Y))[0]
            if valid_idx.size > 0:
                idx = valid_idx[-1]
                ax.annotate(
                    OVERLAY_LABEL,
                    xy=(OVERLAY_X[idx], OVERLAY_Y[idx]),
                    xytext=(-6, 0),
                    textcoords="offset points",
                    ha="right",
                    va="center",
                    fontsize=8.5,
                    color=overlay_color,
                    bbox=dict(boxstyle="round,pad=0.22", facecolor=badge_bg,
                              edgecolor=overlay_color, linewidth=0.9, alpha=0.9),
                    zorder=5,
                )

    ax.set_xlim(0.0, HORIZ_LEN)
    ax.set_ylim(0.0, VERT_LEN)
    xlabel = args.xlabel if args.xlabel is not None else f"Distance ({HORIZ_UNIT})"
    ylabel = args.ylabel if args.ylabel is not None else f"Height ({VERT_UNIT})"
    ax.set_xlabel(xlabel, color=fg_color)
    ax.set_ylabel(ylabel, color=fg_color)
    ax.tick_params(colors=fg_color, which="both", direction="out")
    for spine in ax.spines.values():
        spine.set_color(fg_color)
        spine.set_linewidth(0.9)

    if args.grid:
        ax.grid(True, linestyle=":", linewidth=0.7, color=grid_color, alpha=0.75)

    if args.title:
        if args.title_text is not None:
            main_title = args.title_text
        elif CUSTOM_TITLE:
            main_title = CUSTOM_TITLE
        else:
            main_title = f"{SOURCE_NAME} - {PRODUCT_NAME}" if SOURCE_NAME else PRODUCT_NAME
            if TIMESTAMP_UTC:
                main_title = f"{main_title}  ({TIMESTAMP_UTC})"
        if args.subtitle:
            if args.subtitle_text is not None:
                subtitle = args.subtitle_text
            else:
                subtitle = (
                    f"Transect: ({START_LAT:.2f}, {START_LON:.2f}) to "
                    f"({END_LAT:.2f}, {END_LON:.2f})  |  Length: {HORIZ_LEN:.1f} {HORIZ_UNIT}"
                )
            title_full = f"{main_title}\n{subtitle}" if subtitle else main_title
        else:
            title_full = main_title
        ax.set_title(title_full, color=fg_color, pad=10, fontsize=10.5)

    if args.colorbar:
        cbar = fig.colorbar(im, ax=ax, pad=0.025, fraction=0.046)
        cbar_label = args.cbar_label if args.cbar_label is not None else UNITS
        if cbar_label:
            cbar.set_label(cbar_label, color=fg_color)
        cbar.ax.tick_params(colors=fg_color)
        cbar.outline.set_edgecolor(fg_color)
        cbar.outline.set_linewidth(0.8)

    fig.tight_layout()

    if args.show or (args.out is None and DEFAULT_FORMAT == "show"):
        plt.show()
    else:
        out_path = args.out if args.out else f"{DEFAULT_STEM}.{DEFAULT_FORMAT}"
        ext = os.path.splitext(out_path)[1].lower()
        save_kwargs = {"bbox_inches": "tight", "facecolor": fig.get_facecolor()}
        if ext not in (".pdf", ".svg", ".eps", ".ps"):
            save_kwargs["dpi"] = args.dpi
        fig.savefig(out_path, **save_kwargs)
        print(f"Saved {out_path}")


if __name__ == "__main__":
    main()
)PY";

  outScript = py.str();
  return true;
}

bool generateIsoPythonScript(const LoadedVolume& vol,
                             const IsoBoxState& iso,
                             const IsoPythonExportMeta& meta,
                             const IsoPythonExportOptions& opts,
                             std::string& outScript,
                             std::string& outError)
{
  outScript.clear();
  outError.clear();

  bool anyMesh = false;
  for (int s = 0; s < kMaxIsoSurfaces; ++s) {
    if (iso.slots[s].enabled &&
        !iso.slots[s].llhVerts.empty() &&
        iso.slots[s].mesh.indices.size() >= 3) {
      anyMesh = true;
      break;
    }
  }
  if (!anyMesh) {
    outError = "No active isosurface triangles are available to export.";
    return false;
  }

  float hx = 1.0f, hy = 1.0f, hz = 0.8f;
  double widthKm = 100.0, depthKm = 100.0;
  iso.computeChartExtents(hx, hy, hz, &widthKm, &depthKm);

  auto wrapDLon = [](double d) {
    while (d > 180.0) d -= 360.0;
    while (d < -180.0) d += 360.0;
    return d;
  };
  const double dLon = std::max(wrapDLon(iso.maxLon - iso.minLon), 0.04);
  const double dLat = std::max(iso.maxLat - iso.minLat, 0.04);
  const double loHKm = std::max(0.0, std::min(iso.minHeightKm, iso.maxHeightKm - 0.5));
  const double hiHKm = std::max(loHKm + 0.5, iso.maxHeightKm);

  // Encode 2D composite floor scalar grid (row 0 = minLat, col 0 = minLon)
  const int fNx = (iso.gridNx >= 2 && iso.gridNy >= 2 && iso.gridNz >= 1 && !iso.scalars.empty()) ? iso.gridNx : 0;
  const int fNy = (fNx > 0) ? iso.gridNy : 0;
  std::string floorB64;
  if (fNx > 0 && fNy > 0) {
    std::vector<uint8_t> floorBytes;
    floorBytes.reserve(static_cast<size_t>(fNx) * static_cast<size_t>(fNy) * 4);
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    const IsoFloorMode floorMode = iso.effectiveFloorMode();
    for (int y = 0; y < fNy; ++y) {
      for (int x = 0; x < fNx; ++x) {
        float bestVal = -1e9f;
        bool found = false;
        for (int z = 0; z < iso.gridNz; ++z) {
          const size_t idx = (static_cast<size_t>(z) * static_cast<size_t>(iso.gridNy) + static_cast<size_t>(y)) *
                             static_cast<size_t>(iso.gridNx) + static_cast<size_t>(x);
          const float v = iso.scalars[idx];
          if (v > -1e8f) {
            if (!found) {
              bestVal = v;
              found = true;
              if (floorMode == IsoFloorMode::Base) break;
            } else if (floorMode == IsoFloorMode::Max) {
              if (v > bestVal) bestVal = v;
            } else if (floorMode == IsoFloorMode::Min) {
              if (v < bestVal) bestVal = v;
            } else if (floorMode == IsoFloorMode::MaxAbs) {
              if (std::abs(v) > std::abs(bestVal)) bestVal = v;
            }
          }
        }
        appendFloat32LE(floorBytes, found ? bestVal : nanVal);
      }
    }
    floorB64 = encodeBase64(floorBytes, 100);
  }

  const ExtractedColorMapData cmData = extractExportColorMapBins(vol.colorMap.get());
  const char* defaultFmtStr = "png";
  if (opts.defaultFormat == 1) defaultFmtStr = "pdf";
  else if (opts.defaultFormat == 2) defaultFmtStr = "svg";
  else if (opts.defaultFormat == 3) defaultFmtStr = "show";

  const double defaultElev = std::clamp(static_cast<double>(iso.chartPitchDeg), -88.0, 88.0);
  const double defaultAzim = static_cast<double>(iso.chartYawDeg) - 90.0;

  std::ostringstream py;
  py.imbue(std::locale::classic());
  py << std::setprecision(6);

  py << "#!/usr/bin/env python3\n";
  py << "\"\"\"Self-contained 3D Isosurface figure exported by RGUI.\n\n";
  py << "Requires only numpy and matplotlib.\n";
  py << "Examples:\n";
  py << "  python3 " << meta.suggestedFigureStem << ".py\n";
  py << "  python3 " << meta.suggestedFigureStem << ".py --out fig.pdf --theme light\n";
  py << "  python3 " << meta.suggestedFigureStem << ".py --no-floor --no-legend --elev 22 --azim -125\n";
  py << "  python3 " << meta.suggestedFigureStem << ".py --title-text \"Custom Title\" --show\n";
  py << "\"\"\"\n\n";
  py << "import argparse\n";
  py << "import base64\n";
  py << "import os\n";
  py << "import sys\n\n";
  py << "import numpy as np\n";
  py << "import matplotlib as mpl\n";
  py << "import matplotlib.pyplot as plt\n";
  py << "from matplotlib.colors import ListedColormap, Normalize\n";
  py << "from matplotlib.patches import Patch\n";
  py << "from mpl_toolkits.mplot3d import Axes3D  # noqa: F401\n";
  py << "from mpl_toolkits.mplot3d.art3d import Poly3DCollection\n\n";

  py << "# --- Embedded Metadata ---\n";
  py << "SOURCE_NAME = \"" << pyEscapeString(meta.sourceName) << "\"\n";
  py << "PRODUCT_NAME = \"" << pyEscapeString(meta.displayProductName.empty() ? meta.productName : meta.displayProductName) << "\"\n";
  py << "TIMESTAMP_UTC = \"" << pyEscapeString(meta.timestampUtc) << "\"\n";
  py << "UNITS = \"" << pyEscapeString(meta.units) << "\"\n";
  py << "MIN_LAT = " << iso.minLat << "\n";
  py << "MAX_LAT = " << iso.maxLat << "\n";
  py << "MIN_LON = " << iso.minLon << "\n";
  py << "MAX_LON = " << iso.maxLon << "\n";
  py << "WIDTH_KM = " << widthKm << "\n";
  py << "DEPTH_KM = " << depthKm << "\n";
  py << "Z_MIN_KM = " << loHKm << "\n";
  py << "Z_MAX_KM = " << hiHKm << "\n";
  py << "ENGLISH_UNITS = " << (opts.englishUnits ? "True" : "False") << "\n";
  py << "DEFAULT_THEME = \"" << (opts.theme == 1 ? "dark" : "light") << "\"\n";
  py << "DEFAULT_FORMAT = \"" << defaultFmtStr << "\"\n";
  py << "DEFAULT_STEM = \"" << pyEscapeString(meta.suggestedFigureStem) << "\"\n";
  py << "DEFAULT_FIGSIZE = (" << opts.figWidthIn << ", " << opts.figHeightIn << ")\n";
  py << "DEFAULT_DPI = " << std::clamp(opts.dpi, 72, 1200) << "\n";
  py << "DEFAULT_ELEV = " << defaultElev << "\n";
  py << "DEFAULT_AZIM = " << defaultAzim << "\n";
  py << "DEFAULT_Z_SCALE = " << std::clamp(static_cast<double>(iso.chartZScale), 0.5, 12.0) << "\n";
  py << "INCLUDE_FLOOR = " << (opts.includeFloorMap ? "True" : "False") << "\n";
  py << "INCLUDE_COLORBAR = " << (opts.includeColorbar ? "True" : "False") << "\n";
  py << "INCLUDE_LEGEND = " << (opts.includeLegend ? "True" : "False") << "\n";
  py << "INCLUDE_GRID = " << (opts.includeGrid ? "True" : "False") << "\n";
  py << "INCLUDE_TITLE = " << (opts.includeMetadataTitle ? "True" : "False") << "\n";
  if (!opts.customTitle.empty()) {
    py << "CUSTOM_TITLE = \"" << pyEscapeString(opts.customTitle) << "\"\n";
  } else {
    py << "CUSTOM_TITLE = None\n";
  }

  py << "\n# --- Embedded 2D Floor Composite (float32 LE, row 0 = south/minLat) ---\n";
  py << "FLOOR_NX = " << fNx << "\n";
  py << "FLOOR_NY = " << fNy << "\n";
  py << "FLOOR_B64 = \"\"\"\n" << floorB64 << "\n\"\"\"\n\n";

  // Emit exact RGUI colormap bins
  if (!cmData.validBins.empty()) {
    py << "VMIN = " << cmData.validBins.front().l << "\n";
    py << "VMAX = " << cmData.validBins.back().u << "\n";
  } else {
    py << "VMIN = " << iso.rangeMin << "\n";
    py << "VMAX = " << iso.rangeMax << "\n";
  }
  py << "UNDER_RGBA = " << (cmData.hasUnder ? formatRgbaTuple(cmData.underR, cmData.underG, cmData.underB, cmData.underA) : "(0, 0, 0, 0)") << "\n";
  py << "OVER_RGBA = " << (cmData.hasOver ? formatRgbaTuple(cmData.overR, cmData.overG, cmData.overB, cmData.overA) : "(0, 0, 0, 0)") << "\n";
  py << "RGUI_COLORMAP_BINS = [\n";
  for (const auto& b : cmData.validBins) {
    py << "    (" << b.l << ", " << b.u << ", "
       << (b.isLinear ? "True" : "False") << ", "
       << formatRgbaTuple(b.r, b.g, b.b, b.a) << ", "
       << formatRgbaTuple(b.r2, b.g2, b.b2, b.a2) << "),\n";
  }
  py << "]\n\n";

  // Emit active Marching Cubes meshes in physical (x_km, y_km, z_km)
  py << "# --- Embedded 3D Isosurface Meshes (float32 LE verts km, uint32 LE triangle indices) ---\n";
  py << "SHELLS = [\n";
  for (int s = 0; s < kMaxIsoSurfaces; ++s) {
    const IsoSurfaceSlot& slot = iso.slots[s];
    if (!slot.enabled || slot.llhVerts.empty() || slot.mesh.indices.size() < 3) continue;
    const size_t nVerts = slot.llhVerts.size() / 3;
    const size_t nFaces = slot.mesh.indices.size() / 3;

    std::vector<uint8_t> vBytes;
    vBytes.reserve(nVerts * 12);
    for (size_t i = 0; i < nVerts; ++i) {
      const double lat = slot.llhVerts[i * 3 + 0];
      const double lon = slot.llhVerts[i * 3 + 1];
      const double hKm = slot.llhVerts[i * 3 + 2];
      const double xKm = std::clamp(wrapDLon(lon - iso.minLon) / dLon, 0.0, 1.0) * widthKm;
      const double yKm = std::clamp((lat - iso.minLat) / dLat, 0.0, 1.0) * depthKm;
      appendFloat32LE(vBytes, static_cast<float>(xKm));
      appendFloat32LE(vBytes, static_cast<float>(yKm));
      appendFloat32LE(vBytes, static_cast<float>(hKm));
    }

    std::vector<uint8_t> fBytes;
    fBytes.reserve(nFaces * 12);
    for (size_t i = 0; i < nFaces * 3; ++i) {
      appendUint32LE(fBytes, slot.mesh.indices[i]);
    }

    py << "    {\n";
    py << "        \"iso_value\": " << slot.isoValue << ",\n";
    py << "        \"below\": " << (slot.belowThreshold ? "True" : "False") << ",\n";
    py << "        \"opacity\": " << std::clamp(slot.opacity, 0.05f, 1.0f) << ",\n";
    py << "        \"rgb\": (" << slot.color[0] << ", " << slot.color[1] << ", " << slot.color[2] << "),\n";
    py << "        \"num_verts\": " << nVerts << ",\n";
    py << "        \"num_faces\": " << nFaces << ",\n";
    py << "        \"verts_b64\": \"\"\"\n" << encodeBase64(vBytes, 100) << "\n\"\"\",\n";
    py << "        \"faces_b64\": \"\"\"\n" << encodeBase64(fBytes, 100) << "\n\"\"\",\n";
    py << "    },\n";
  }
  py << "]\n\n";

  // Emit self-contained Matplotlib 3D plotting script
  py << R"PY(def _add_bool_arg(parser, name, default, help_on, help_off):
    group = parser.add_mutually_exclusive_group()
    group.add_argument(f"--{name}", dest=name.replace("-", "_"), action="store_true", help=help_on)
    group.add_argument(f"--no-{name}", dest=name.replace("-", "_"), action="store_false", help=help_off)
    parser.set_defaults(**{name.replace("-", "_"): default})


def build_rgui_colormap(n_entries=512):
    if not RGUI_COLORMAP_BINS or VMAX <= VMIN:
        return plt.get_cmap("turbo"), Normalize(vmin=VMIN, vmax=max(VMAX, VMIN + 1.0))
    xs = np.linspace(VMIN, VMAX, n_entries)
    lut = np.zeros((n_entries, 4), dtype=np.float32)
    for lo, hi, is_lin, c1, c2 in RGUI_COLORMAP_BINS:
        mask = (xs >= lo) & (xs <= hi)
        if not np.any(mask):
            continue
        c1f = np.array(c1, dtype=np.float32) / 255.0
        c2f = np.array(c2, dtype=np.float32) / 255.0
        if is_lin and hi > lo:
            t = ((xs[mask] - lo) / (hi - lo))[:, None]
            lut[mask] = c1f + t * (c2f - c1f)
        else:
            lut[mask] = c1f
    cmap = ListedColormap(lut, name="rgui_cmap")
    if UNDER_RGBA[3] > 0:
        cmap.set_under(np.array(UNDER_RGBA, dtype=np.float32) / 255.0)
    else:
        cmap.set_under((0.0, 0.0, 0.0, 0.0))
    if OVER_RGBA[3] > 0:
        cmap.set_over(np.array(OVER_RGBA, dtype=np.float32) / 255.0)
    cmap.set_bad((0.0, 0.0, 0.0, 0.0))
    return cmap, Normalize(vmin=VMIN, vmax=VMAX)


def decode_b64_array(b64_str, dtype, shape):
    raw = base64.b64decode("".join(b64_str.split()))
    return np.frombuffer(raw, dtype=dtype).copy().reshape(shape)


def parse_args():
    p = argparse.ArgumentParser(description="Render RGUI 3D Isosurface figure.")
    p.add_argument("--out", default=None, help="Output image path (.png, .pdf, .svg).")
    p.add_argument("--dpi", type=int, default=DEFAULT_DPI, help="DPI for raster outputs.")
    p.add_argument("--theme", choices=("light", "dark"), default=DEFAULT_THEME, help="Background theme.")
    p.add_argument("--figsize", type=float, nargs=2, default=DEFAULT_FIGSIZE, metavar=("W", "H"), help="Figure size in inches.")
    p.add_argument("--elev", type=float, default=DEFAULT_ELEV, help="Camera elevation angle (deg).")
    p.add_argument("--azim", type=float, default=DEFAULT_AZIM, help="Camera azimuth angle (deg).")
    p.add_argument("--z-scale", type=float, default=DEFAULT_Z_SCALE, help="Vertical exaggeration factor.")
    p.add_argument("--title-text", default=None, help="Override main title text.")
    p.add_argument("--subtitle-text", default=None, help="Override subtitle text.")
    p.add_argument("--xlabel", default=None, help="Override X-axis label.")
    p.add_argument("--ylabel", default=None, help="Override Y-axis label.")
    p.add_argument("--zlabel", default=None, help="Override Z-axis label.")
    p.add_argument("--cbar-label", default=None, help="Override colorbar label.")
    _add_bool_arg(p, "floor", INCLUDE_FLOOR, "Show 2D composite floor map.", "Hide 2D composite floor map.")
    _add_bool_arg(p, "colorbar", INCLUDE_COLORBAR, "Show colorbar.", "Hide colorbar.")
    _add_bool_arg(p, "legend", INCLUDE_LEGEND, "Show shell legend.", "Hide shell legend.")
    _add_bool_arg(p, "grid", INCLUDE_GRID, "Show 3D grid lines.", "Hide 3D grid lines.")
    _add_bool_arg(p, "title", INCLUDE_TITLE, "Show figure title.", "Hide figure title.")
    _add_bool_arg(p, "subtitle", True, "Show box metadata subtitle.", "Hide subtitle.")
    p.add_argument("--show", action="store_true", help="Open interactive 3D Matplotlib window.")
    return p.parse_args()


def main():
    args = parse_args()
    is_dark = (args.theme == "dark")
    bg_color = "#131820" if is_dark else "#f8f9fc"
    pane_color = (0.11, 0.14, 0.18, 0.90) if is_dark else (0.91, 0.93, 0.96, 0.92)
    fg_color = "#dde6f2" if is_dark else "#1c222c"
    grid_color = (0.45, 0.54, 0.66, 0.35) if is_dark else (0.58, 0.63, 0.70, 0.45)

    h_scale = (1.0 / 1.852) if ENGLISH_UNITS else 1.0
    v_scale = 3.280839895013123 if ENGLISH_UNITS else 1.0
    h_unit = "nmi" if ENGLISH_UNITS else "km"
    v_unit = "kft" if ENGLISH_UNITS else "km"

    w_disp = WIDTH_KM * h_scale
    d_disp = DEPTH_KM * h_scale
    z_min_disp = Z_MIN_KM * v_scale
    z_max_disp = Z_MAX_KM * v_scale

    fig = plt.figure(figsize=tuple(args.figsize), facecolor=bg_color)
    ax = fig.add_subplot(111, projection="3d", facecolor=bg_color)

    for axis in (ax.xaxis, ax.yaxis, ax.zaxis):
        axis.pane.set_facecolor(pane_color)
        axis.pane.set_edgecolor(grid_color)
        try:
            axis._axinfo["grid"]["color"] = grid_color
        except Exception:
            pass
        axis.label.set_color(fg_color)
    ax.tick_params(colors=fg_color)
    ax.grid(bool(args.grid))

    cmap, norm = build_rgui_colormap()

    if args.floor and FLOOR_NX >= 2 and FLOOR_NY >= 2 and FLOOR_B64.strip():
        floor_grid = decode_b64_array(FLOOR_B64, "<f4", (FLOOR_NY, FLOOR_NX))
        xs = np.linspace(0.0, w_disp, FLOOR_NX)
        ys = np.linspace(0.0, d_disp, FLOOR_NY)
        XX, YY = np.meshgrid(xs, ys)
        ZZ = np.full_like(XX, z_min_disp)
        f_rgba = cmap(norm(np.ma.masked_invalid(floor_grid)))
        ax.plot_surface(XX, YY, ZZ, facecolors=f_rgba, rstride=1, cstride=1,
                        shade=False, antialiased=False)

    # Compute visual box aspect and camera vectors for portable two-sided NumPy shading
    z_box = max(0.1, (Z_MAX_KM - Z_MIN_KM) * max(0.5, float(args.z_scale)) * 0.65)
    z_span_km = max(Z_MAX_KM - Z_MIN_KM, 1e-3)
    z_visual_scale = z_box / z_span_km
    el_rad = np.deg2rad(float(args.elev))
    az_rad = np.deg2rad(float(args.azim))
    view_dir = np.array([np.cos(el_rad) * np.cos(az_rad),
                         np.cos(el_rad) * np.sin(az_rad),
                         np.sin(el_rad)], dtype=np.float32)
    up_dir = np.array([0.0, 0.0, 1.0], dtype=np.float32)
    light_dir = view_dir + 0.35 * up_dir
    light_dir /= max(float(np.linalg.norm(light_dir)), 1e-6)
    half_dir = light_dir + view_dir
    half_dir /= max(float(np.linalg.norm(half_dir)), 1e-6)

    # Render opaque inner cores first, then translucent shells sorted high opacity -> low
    ordered = sorted(SHELLS, key=lambda sh: (0 if sh["opacity"] >= 0.98 else 1, -sh["opacity"], -abs(sh["iso_value"])))
    legend_handles = []
    for sh in ordered:
        verts_km = decode_b64_array(sh["verts_b64"], "<f4", (sh["num_verts"], 3)).copy()
        faces = decode_b64_array(sh["faces_b64"], "<u4", (sh["num_faces"], 3))

        # Shade triangles in visual aspect space (matches RGUI kIsoFS lighting, works on all Matplotlib versions)
        v_vis = verts_km.copy()
        v_vis[:, 2] = (v_vis[:, 2] - Z_MIN_KM) * z_visual_scale
        tris_vis = v_vis[faces]
        normals = np.cross(tris_vis[:, 1] - tris_vis[:, 0], tris_vis[:, 2] - tris_vis[:, 0])
        norms = np.linalg.norm(normals, axis=1, keepdims=True)
        normals = np.divide(normals, np.maximum(norms, 1e-8))
        ndv = normals @ view_dir
        normals = np.where(ndv[:, None] < 0.0, -normals, normals)
        diff = np.clip(normals @ light_dir, 0.0, 1.0)
        hemi = 0.5 + 0.5 * (normals @ up_dir)
        spec = (np.clip(normals @ half_dir, 0.0, 1.0) ** 24.0) * 0.24

        rgb = np.array(sh["rgb"], dtype=np.float32)
        op = float(sh["opacity"])
        shaded_rgb = np.clip(rgb[None, :] * (0.44 + 0.46 * diff[:, None] + 0.22 * hemi[:, None]) + spec[:, None],
                             0.0, 1.0)
        face_rgba = np.empty((faces.shape[0], 4), dtype=np.float32)
        face_rgba[:, :3] = shaded_rgb
        face_rgba[:, 3] = op

        verts = verts_km
        verts[:, 0] *= h_scale
        verts[:, 1] *= h_scale
        verts[:, 2] *= v_scale
        tris = verts[faces]
        coll = Poly3DCollection(tris, facecolors=face_rgba, edgecolors="none", linewidths=0.0)
        ax.add_collection3d(coll)

    any_below = any(sh.get("below", False) for sh in SHELLS)
    for sh in sorted(SHELLS, key=lambda s: (-s["opacity"], -abs(s["iso_value"]))):
        pfx = "<= " if sh.get("below", False) else (">= " if any_below else "")
        lbl = f"{pfx}{sh['iso_value']:.1f} {UNITS} ({int(round(sh['opacity'] * 100))}%)" if UNITS else f"{pfx}{sh['iso_value']:.1f} ({int(round(sh['opacity'] * 100))}%)"
        legend_handles.append(Patch(facecolor=sh["rgb"], edgecolor=fg_color, alpha=max(0.35, sh["opacity"]), label=lbl))

    ax.set_xlim(0.0, w_disp)
    ax.set_ylim(0.0, d_disp)
    ax.set_zlim(z_min_disp, z_max_disp)
    if hasattr(ax, "set_box_aspect"):
        ax.set_box_aspect((WIDTH_KM, DEPTH_KM, z_box))
    ax.view_init(elev=args.elev, azim=args.azim)

    ax.set_xlabel(args.xlabel if args.xlabel is not None else f"East-West ({h_unit})", labelpad=8)
    ax.set_ylabel(args.ylabel if args.ylabel is not None else f"North-South ({h_unit})", labelpad=8)
    ax.set_zlabel(args.zlabel if args.zlabel is not None else f"Height ({v_unit})", labelpad=8)

    if args.legend and legend_handles:
        leg = ax.legend(handles=legend_handles, loc="upper right",
                        facecolor=bg_color, edgecolor=grid_color, framealpha=0.88)
        for text in leg.get_texts():
            text.set_color(fg_color)

    if args.colorbar:
        sm = mpl.cm.ScalarMappable(norm=norm, cmap=cmap)
        sm.set_array([])
        cbar = fig.colorbar(sm, ax=ax, shrink=0.68, pad=0.08)
        cbar_label = args.cbar_label if args.cbar_label is not None else UNITS
        if cbar_label:
            cbar.set_label(cbar_label, color=fg_color)
        cbar.ax.tick_params(colors=fg_color)

    if args.title:
        main_title = args.title_text if args.title_text is not None else (
            CUSTOM_TITLE if CUSTOM_TITLE else f"{SOURCE_NAME} - {PRODUCT_NAME} ({TIMESTAMP_UTC})"
        )
        if args.subtitle:
            subtitle = args.subtitle_text if args.subtitle_text is not None else (
                f"Box: [{MIN_LAT:.2f}, {MIN_LON:.2f}] to [{MAX_LAT:.2f}, {MAX_LON:.2f}]  |  Z Scale: {args.z_scale:.1f}x"
            )
            title_full = f"{main_title}\n{subtitle}" if subtitle else main_title
        else:
            title_full = main_title
        ax.set_title(title_full, color=fg_color, pad=12, fontsize=10.5)

    fig.tight_layout()

    if args.show or (args.out is None and DEFAULT_FORMAT == "show"):
        plt.show()
    else:
        out_path = args.out if args.out else f"{DEFAULT_STEM}.{DEFAULT_FORMAT}"
        ext = os.path.splitext(out_path)[1].lower()
        save_kwargs = {"bbox_inches": "tight", "facecolor": fig.get_facecolor()}
        if ext not in (".pdf", ".svg", ".eps", ".ps"):
            save_kwargs["dpi"] = args.dpi
        fig.savefig(out_path, **save_kwargs)
        print(f"Saved {out_path}")


if __name__ == "__main__":
    main()
)PY";

  outScript = py.str();
  return true;
}

bool generateTimeHeightPythonScript(const LoadedProduct& loaded,
                                    const TimeHeightPythonExportMeta& meta,
                                    const TimeHeightPythonExportOptions& opts,
                                    std::string& outScript,
                                    std::string& outError)
{
  outScript.clear();
  outError.clear();

  if (loaded.data.kind != RgProductData::Kind::TimeHeightGrid ||
      !loaded.data.timeHeight || !loaded.data.timeHeight->valid()) {
    outError = "No valid TimeHeightGrid data is loaded for export.";
    return false;
  }

  const RgTimeHeightData& th = *loaded.data.timeHeight;
  const size_t nt = th.numTimes;
  const size_t nh = th.numHeights;
  const double medianDtSec = th.medianTimeStepSec();

  // Encode in shape (NUM_HEIGHTS, NUM_TIMES), origin='lower' (row 0 = lowest height)
  std::vector<uint8_t> rawBytes;
  rawBytes.reserve(nt * nh * 4u);
  const float nanVal = std::numeric_limits<float>::quiet_NaN();
  for (size_t hi = 0; hi < nh; ++hi) {
    for (size_t ti = 0; ti < nt; ++ti) {
      const double val = static_cast<double>(th.valueAt(ti, hi));
      if (RgConstants::isMissing(val) || RgConstants::isUnavailable(val) ||
          RgConstants::isRangeFolded(val) || !std::isfinite(val)) {
        appendFloat32LE(rawBytes, nanVal);
      } else {
        const double dispVal = loaded.toColorMapValue(val);
        appendFloat32LE(rawBytes, std::isfinite(dispVal) ? static_cast<float>(dispVal) : nanVal);
      }
    }
  }
  const std::string dataB64 = encodeBase64(rawBytes, 100);

  const ExtractedColorMapData cmData = extractExportColorMapBins(loaded.colorMap.get());
  const auto& validBins = cmData.validBins;

  const float figW = std::clamp(opts.figWidthIn, 2.0f, 24.0f);
  const float figH = std::clamp(opts.figHeightIn, 2.0f, 24.0f);
  const int dpi = std::clamp(opts.dpi, 72, 1200);
  const char* themeStr = (opts.theme == 1) ? "dark" : "light";
  const char* fmtStr = "png";
  switch (opts.defaultFormat) {
    case 1: fmtStr = "pdf"; break;
    case 2: fmtStr = "svg"; break;
    case 3: fmtStr = "show"; break;
    default: fmtStr = "png"; break;
  }

  const std::string figStem = meta.suggestedFigureStem.empty()
                                ? std::string("timeheight_figure")
                                : meta.suggestedFigureStem;
  const std::string dispName = meta.displayProductName.empty()
                                 ? meta.productName
                                 : meta.displayProductName;

  std::ostringstream py;
  py.imbue(std::locale::classic());
  py << std::setprecision(6);

  py << "#!/usr/bin/env python3\n"
     << "\"\"\"Self-contained RGUI Time-Height Profile figure script.\n"
     << "\n"
     << "Requires: numpy, matplotlib\n"
     << "Usage:\n"
     << "  python3 " << pyEscapeString(figStem) << ".py\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --linear --theme light --out figure.pdf\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --relative-time --no-mask-gaps --out fig.png\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --title-text \"(a) QVP Reflectivity\" --show\n"
     << "\"\"\"\n\n"
     << "import argparse\n"
     << "import base64\n"
     << "import copy\n"
     << "from datetime import datetime, timezone\n"
     << "import os\n\n"
     << "import numpy as np\n"
     << "import matplotlib.pyplot as plt\n"
     << "import matplotlib.colors as mcolors\n"
     << "import matplotlib.dates as mdates\n\n"
     << "# ---------------------------------------------------------------------------\n"
     << "# Profile metadata\n"
     << "# ---------------------------------------------------------------------------\n"
     << "SOURCE_NAME = \"" << pyEscapeString(meta.sourceName) << "\"\n"
     << "PRODUCT_NAME = \"" << pyEscapeString(dispName) << "\"\n"
     << "SUBTYPE = \"" << pyEscapeString(meta.subtype) << "\"\n"
     << "TIMESTAMP_UTC = \"" << pyEscapeString(meta.timestampUtc) << "\"\n"
     << "UNITS = \"" << pyEscapeString(meta.units) << "\"\n"
     << "COLORMAP_NAME = \"" << pyEscapeString(meta.colormapName) << "\"\n\n"
     << "STATION_LAT = " << std::fixed << std::setprecision(5) << th.location.latDeg << "\n"
     << "STATION_LON = " << th.location.lonDeg << "\n"
     << "STATION_HEIGHT_KM = " << std::setprecision(4) << th.location.heightKm << "\n"
     << "BASE_EPOCH_SEC = " << th.baseTime.epochSec << "\n"
     << "MEDIAN_DT_SEC = " << std::setprecision(3) << medianDtSec << "\n"
     << "NUM_TIMES = " << nt << "\n"
     << "NUM_HEIGHTS = " << nh << "\n\n";

  // Zoom bounds tuple (seconds since baseTime, height in km)
  if (meta.hasZoomBounds && meta.viewTMax > meta.viewTMin && meta.viewHMax > meta.viewHMin) {
    py << std::setprecision(4)
       << "ZOOM_BOUNDS = (" << meta.viewTMin << ", " << meta.viewTMax << ", "
       << meta.viewHMin << ", " << meta.viewHMax << ")\n";
  } else {
    py << "ZOOM_BOUNDS = None\n";
  }

  py << "\n# Default plotting options\n"
     << "FIG_SIZE = (" << std::setprecision(2) << figW << ", " << figH << ")\n"
     << "DEFAULT_DPI = " << dpi << "\n"
     << "DEFAULT_THEME = \"" << themeStr << "\"\n"
     << "DEFAULT_FORMAT = \"" << fmtStr << "\"  # png, pdf, svg, or show\n"
     << "DEFAULT_STEM = \"" << pyEscapeString(figStem) << "\"\n"
     << "CUSTOM_TITLE = \"" << pyEscapeString(opts.customTitle) << "\"\n"
     << "ENGLISH_UNITS = " << (opts.englishUnits ? "True" : "False") << "\n"
     << "RELATIVE_TIME = " << (opts.relativeTimeAxis ? "True" : "False") << "\n"
     << "LINEAR_INTERP = " << (opts.linearInterp ? "True" : "False") << "\n"
     << "MASK_GAPS = " << (opts.maskTimeGaps ? "True" : "False") << "\n"
     << "USE_ZOOM = " << ((opts.exportCurrentZoom && meta.hasZoomBounds) ? "True" : "False") << "\n"
     << "INCLUDE_COLORBAR = " << (opts.includeColorbar ? "True" : "False") << "\n"
     << "INCLUDE_GRID = " << (opts.includeGrid ? "True" : "False") << "\n"
     << "INCLUDE_TITLE = " << (opts.includeMetadataTitle ? "True" : "False") << "\n"
     << "INCLUDE_SUBTITLE = True\n"
     << "USE_RGUI_COLORMAP = " << ((opts.useRguiColormap && !validBins.empty()) ? "True" : "False") << "\n\n";

  // Coordinate arrays
  py << std::defaultfloat << std::setprecision(6);
  py << "TIME_OFFSETS_SEC = np.array([\n    ";
  for (size_t i = 0; i < nt; ++i) {
    if (i > 0) py << ((i % 10 == 0) ? ",\n    " : ", ");
    py << th.timeOffsetsSec[i];
  }
  py << "\n], dtype=np.float64)\n\n";

  py << "HEIGHTS_KM = np.array([\n    ";
  for (size_t i = 0; i < nh; ++i) {
    if (i > 0) py << ((i % 10 == 0) ? ",\n    " : ", ");
    py << th.heightsKm[i];
  }
  py << "\n], dtype=np.float64)\n\n";

  // Colormap bins
  py << "# RGUI colormap bins: (lower, upper, is_linear, rgba_start, rgba_end)\n";
  if (!validBins.empty()) {
    py << "RGUI_COLORMAP_BINS = [\n";
    for (const auto& b : validBins) {
      py << "    (" << b.l << ", " << b.u << ", " << (b.isLinear ? "True" : "False") << ", "
         << formatRgbaTuple(b.r, b.g, b.b, b.a) << ", "
         << formatRgbaTuple(b.r2, b.g2, b.b2, b.a2) << "),\n";
    }
    py << "]\n"
       << "VMIN = " << validBins.front().l << "\n"
       << "VMAX = " << validBins.back().u << "\n"
       << "UNDER_RGBA = " << (cmData.hasUnder ? formatRgbaTuple(cmData.underR, cmData.underG, cmData.underB, cmData.underA) : "None") << "\n"
       << "OVER_RGBA = " << (cmData.hasOver ? formatRgbaTuple(cmData.overR, cmData.overG, cmData.overB, cmData.overA) : "None") << "\n\n";
  } else {
    py << "RGUI_COLORMAP_BINS = []\n"
       << "VMIN = None\n"
       << "VMAX = None\n"
       << "UNDER_RGBA = None\n"
       << "OVER_RGBA = None\n\n";
  }

  // Base64 float32 data
  py << "# Little-endian float32 data, shape (NUM_HEIGHTS, NUM_TIMES), origin='lower' (NaN = missing)\n"
     << "DATA_B64 = \"\"\"\n"
     << dataB64
     << "\n\"\"\"\n";

  py << R"PY(
def decode_time_height_data():
    raw = base64.b64decode("".join(DATA_B64.split()))
    return np.frombuffer(raw, dtype="<f4").reshape((NUM_HEIGHTS, NUM_TIMES)).copy()


def build_rgui_colormap(n_colors=512):
    if not RGUI_COLORMAP_BINS or VMIN is None or VMAX is None or VMAX <= VMIN:
        return None, None
    xs = np.linspace(VMIN, VMAX, n_colors)
    lut = np.zeros((n_colors, 4), dtype=np.float64)
    for i, x in enumerate(xs):
        chosen = RGUI_COLORMAP_BINS[-1]
        for b in RGUI_COLORMAP_BINS:
            if x <= b[1]:
                chosen = b
                break
        lo, hi, is_lin, c0, c1 = chosen
        if is_lin and hi > lo:
            w = float(np.clip((x - lo) / (hi - lo), 0.0, 1.0))
            rgba = (1.0 - w) * np.array(c0, dtype=np.float64) + w * np.array(c1, dtype=np.float64)
        else:
            rgba = np.array(c0, dtype=np.float64)
        lut[i] = np.clip(rgba / 255.0, 0.0, 1.0)
    cmap = mcolors.ListedColormap(lut, name=COLORMAP_NAME or "rgui")
    cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
    if UNDER_RGBA is not None:
        cmap.set_under(color=tuple(c / 255.0 for c in UNDER_RGBA))
    if OVER_RGBA is not None:
        cmap.set_over(color=tuple(c / 255.0 for c in OVER_RGBA))
    norm = mcolors.Normalize(vmin=VMIN, vmax=VMAX, clip=False)
    return cmap, norm


def compute_edges(coords, fallback_half):
    """Build Voronoi midpoint cell edges of length len(coords) + 1."""
    c = np.asarray(coords, dtype=np.float64)
    n = c.size
    if n == 0:
        return np.array([], dtype=np.float64)
    if n == 1:
        return np.array([c[0] - fallback_half, c[0] + fallback_half], dtype=np.float64)
    mids = 0.5 * (c[:-1] + c[1:])
    first = c[0] - 0.5 * (c[1] - c[0])
    last = c[-1] + 0.5 * (c[-1] - c[-2])
    return np.concatenate(([first], mids, [last]))


def split_time_segments(times_sec, mask_gaps):
    """Split sorted time indices into contiguous segments across outage gaps."""
    n = len(times_sec)
    if n == 0:
        return []
    if not mask_gaps or n < 2:
        return [slice(0, n)]
    gap_sec = max(60.0, 2.5 * float(MEDIAN_DT_SEC))
    segments = []
    start = 0
    for i in range(1, n):
        if (times_sec[i] - times_sec[i - 1]) > gap_sec:
            segments.append(slice(start, i))
            start = i
    segments.append(slice(start, n))
    return segments


def resample_segment_bilinear(seg_t, heights, seg_data, nx=None, ny=None):
    """Vectorized sentinel-aware bilinear resampling (wSum >= 0.5) matching RGUI."""
    nt_s = len(seg_t)
    nh_s = len(heights)
    if nt_s < 2 or nh_s < 2:
        return None
    if nx is None:
        nx = max(120, min(600, nt_s * 12))
    if ny is None:
        ny = max(120, min(420, nh_s * 8))

    tq = np.linspace(seg_t[0], seg_t[-1], nx)
    hq = np.linspace(heights[0], heights[-1], ny)

    it1 = np.clip(np.searchsorted(seg_t, tq, side="right"), 1, nt_s - 1)
    it0 = it1 - 1
    dt = np.maximum(seg_t[it1] - seg_t[it0], 1e-9)
    ft = np.clip((tq - seg_t[it0]) / dt, 0.0, 1.0)[None, :]

    ih1 = np.clip(np.searchsorted(heights, hq, side="right"), 1, nh_s - 1)
    ih0 = ih1 - 1
    dh = np.maximum(heights[ih1] - heights[ih0], 1e-9)
    fh = np.clip((hq - heights[ih0]) / dh, 0.0, 1.0)[:, None]

    v00 = seg_data[ih0[:, None], it0[None, :]]
    v10 = seg_data[ih0[:, None], it1[None, :]]
    v01 = seg_data[ih1[:, None], it0[None, :]]
    v11 = seg_data[ih1[:, None], it1[None, :]]

    w00 = (1.0 - ft) * (1.0 - fh)
    w10 = ft * (1.0 - fh)
    w01 = (1.0 - ft) * fh
    w11 = ft * fh

    g00 = np.isfinite(v00)
    g10 = np.isfinite(v10)
    g01 = np.isfinite(v01)
    g11 = np.isfinite(v11)

    wsum = (
        np.where(g00, w00, 0.0)
        + np.where(g10, w10, 0.0)
        + np.where(g01, w01, 0.0)
        + np.where(g11, w11, 0.0)
    )
    vsum = (
        np.where(g00, w00 * np.nan_to_num(v00), 0.0)
        + np.where(g10, w10 * np.nan_to_num(v10), 0.0)
        + np.where(g01, w01 * np.nan_to_num(v01), 0.0)
        + np.where(g11, w11 * np.nan_to_num(v11), 0.0)
    )

    out = np.full((ny, nx), np.nan, dtype=np.float64)
    ok = wsum >= 0.5
    out[ok] = vsum[ok] / wsum[ok]
    return out


def time_sec_to_x(t_sec, relative):
    t_arr = np.asarray(t_sec, dtype=np.float64)
    if relative:
        return t_arr / 60.0
    dt_vals = [datetime.fromtimestamp(BASE_EPOCH_SEC + float(s), timezone.utc) for s in t_arr.ravel()]
    return np.asarray(mdates.date2num(dt_vals), dtype=np.float64).reshape(t_arr.shape)


def _add_bool_arg(parser, name, default, help_text):
    dest = name.replace("-", "_")
    group = parser.add_mutually_exclusive_group(required=False)
    group.add_argument(f"--{name}", dest=dest, action="store_true",
                       help=f"{help_text} (default: {default})")
    group.add_argument(f"--no-{name}", dest=dest, action="store_false",
                       help=f"Disable: {help_text}")
    parser.set_defaults(**{dest: default})


def main():
    parser = argparse.ArgumentParser(description="Plot exported RGUI Time-Height profile.")
    parser.add_argument("--out", default=None, help="Output filename (e.g. fig.png, fig.pdf, fig.svg)")
    parser.add_argument("--dpi", type=int, default=DEFAULT_DPI, help="DPI for raster output")
    parser.add_argument("--theme", choices=("light", "dark"), default=DEFAULT_THEME,
                        help="Plot color theme")
    parser.add_argument("--cmap", default=None, help="Override Matplotlib colormap name (e.g. viridis, turbo)")
    parser.add_argument("--figsize", nargs=2, type=float, metavar=("W", "H"), default=None,
                        help=f"Override figure size in inches (default: {FIG_SIZE[0]} {FIG_SIZE[1]})")
    parser.add_argument("--title-text", default=None, help="Override main title text")
    parser.add_argument("--subtitle-text", default=None, help="Override subtitle text")
    parser.add_argument("--xlabel", default=None, help="Override X-axis label")
    parser.add_argument("--ylabel", default=None, help="Override Y-axis label")
    parser.add_argument("--cbar-label", default=None, help="Override colorbar label")

    interp_grp = parser.add_mutually_exclusive_group(required=False)
    interp_grp.add_argument("--linear", dest="linear", action="store_true",
                            help="Use sentinel-aware bilinear interpolation")
    interp_grp.add_argument("--cell", dest="linear", action="store_false",
                            help="Use exact Voronoi midpoint cells (pcolormesh)")
    parser.set_defaults(linear=LINEAR_INTERP)

    time_grp = parser.add_mutually_exclusive_group(required=False)
    time_grp.add_argument("--relative-time", dest="relative_time", action="store_true",
                          help="Use +minutes relative to base time on X-axis")
    time_grp.add_argument("--utc-time", dest="relative_time", action="store_false",
                          help="Use UTC clock time on X-axis")
    parser.set_defaults(relative_time=RELATIVE_TIME)

    zoom_grp = parser.add_mutually_exclusive_group(required=False)
    zoom_grp.add_argument("--zoom", dest="use_zoom", action="store_true",
                          help="Crop plot limits to the exported RGUI zoom window")
    zoom_grp.add_argument("--full-domain", dest="use_zoom", action="store_false",
                          help="Show full Time-Height domain")
    parser.set_defaults(use_zoom=USE_ZOOM)

    _add_bool_arg(parser, "mask-gaps", MASK_GAPS, "Mask large time outage gaps")
    _add_bool_arg(parser, "english-units", ENGLISH_UNITS, "Use kft instead of km on Y-axis")
    _add_bool_arg(parser, "title", INCLUDE_TITLE, "Show title block")
    _add_bool_arg(parser, "subtitle", INCLUDE_SUBTITLE, "Show station subtitle line")
    _add_bool_arg(parser, "colorbar", INCLUDE_COLORBAR, "Show colorbar")
    _add_bool_arg(parser, "grid", INCLUDE_GRID, "Show background grid lines")
    parser.add_argument("--show", action="store_true", help="Display interactive window instead of saving")
    args = parser.parse_args()

    data = decode_time_height_data()
    ht_scale = 3.280839895013123 if args.english_units else 1.0
    ht_unit = "kft" if args.english_units else "km"
    heights = HEIGHTS_KM * ht_scale

    is_dark = (args.theme == "dark")
    bg_color = "#0d1117" if is_dark else "#ffffff"
    axes_bg = "#0c1016" if is_dark else "#f4f6fa"
    fg_color = "#e6ecf5" if is_dark else "#181e28"
    grid_color = "#6e809a" if is_dark else "#94a0b2"

    plt.rcParams.update({
        "font.family": "sans-serif",
        "font.size": 10,
        "axes.titlesize": 11.5,
        "axes.labelsize": 10.5,
        "xtick.labelsize": 9.5,
        "ytick.labelsize": 9.5,
    })

    fig_size = tuple(args.figsize) if args.figsize is not None else FIG_SIZE
    fig, ax = plt.subplots(figsize=fig_size, dpi=args.dpi, facecolor=bg_color)
    ax.set_facecolor(axes_bg)

    if args.cmap:
        cmap = copy.copy(plt.get_cmap(args.cmap))
        cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
        finite_vals = data[np.isfinite(data)]
        vmin = float(np.min(finite_vals)) if finite_vals.size else 0.0
        vmax = float(np.max(finite_vals)) if finite_vals.size else 1.0
        if vmax <= vmin:
            vmax = vmin + 1.0
        norm = mcolors.Normalize(vmin=vmin, vmax=vmax)
    elif USE_RGUI_COLORMAP:
        cmap, norm = build_rgui_colormap()
        if cmap is None:
            cmap = copy.copy(plt.get_cmap("viridis"))
            cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
            norm = None
    else:
        cmap = copy.copy(plt.get_cmap("viridis"))
        cmap.set_bad(color=(0.0, 0.0, 0.0, 0.0))
        finite_vals = data[np.isfinite(data)]
        vmin = float(np.min(finite_vals)) if finite_vals.size else 0.0
        vmax = float(np.max(finite_vals)) if finite_vals.size else 1.0
        if vmax <= vmin:
            vmax = vmin + 1.0
        norm = mcolors.Normalize(vmin=vmin, vmax=vmax)

    segments = split_time_segments(TIME_OFFSETS_SEC, args.mask_gaps)
    fallback_dt = max(30.0, 0.5 * float(MEDIAN_DT_SEC))
    h_edges = compute_edges(heights, 0.25 * ht_scale)

    mappable = None
    for seg in segments:
        seg_t = TIME_OFFSETS_SEC[seg]
        seg_d = data[:, seg]
        if args.linear and len(seg_t) >= 2 and len(heights) >= 2:
            resampled = resample_segment_bilinear(seg_t, heights, seg_d)
            if resampled is not None:
                x0 = float(time_sec_to_x(seg_t[0], args.relative_time))
                x1 = float(time_sec_to_x(seg_t[-1], args.relative_time))
                mappable = ax.imshow(
                    resampled,
                    origin="lower",
                    extent=[x0, x1, float(heights[0]), float(heights[-1])],
                    aspect="auto",
                    cmap=cmap,
                    norm=norm,
                    interpolation="bilinear",
                )
                continue

        t_edges = compute_edges(seg_t, fallback_dt)
        x_edges = time_sec_to_x(t_edges, args.relative_time)
        mappable = ax.pcolormesh(
            x_edges,
            h_edges,
            seg_d,
            cmap=cmap,
            norm=norm,
            shading="flat",
        )

    if args.use_zoom and ZOOM_BOUNDS is not None:
        zt0, zt1, zh0, zh1 = ZOOM_BOUNDS
        ax.set_xlim(float(time_sec_to_x(zt0, args.relative_time)),
                    float(time_sec_to_x(zt1, args.relative_time)))
        ax.set_ylim(float(zh0 * ht_scale), float(zh1 * ht_scale))
    else:
        full_t_edges = compute_edges(TIME_OFFSETS_SEC, fallback_dt)
        ax.set_xlim(float(time_sec_to_x(full_t_edges[0], args.relative_time)),
                    float(time_sec_to_x(full_t_edges[-1], args.relative_time)))
        ax.set_ylim(max(0.0, float(h_edges[0])), float(h_edges[-1]))

    if not args.relative_time:
        ax.xaxis_date()
        ax.xaxis.set_major_formatter(mdates.DateFormatter("%H:%M", tz=timezone.utc))
        base_str = datetime.fromtimestamp(BASE_EPOCH_SEC, timezone.utc).strftime("%Y-%m-%d")
        default_xlabel = f"Time (UTC, {base_str})"
    else:
        default_xlabel = "Elapsed Time (min)"

    ax.set_xlabel(args.xlabel if args.xlabel is not None else default_xlabel, color=fg_color)
    ax.set_ylabel(args.ylabel if args.ylabel is not None else f"Height ({ht_unit})", color=fg_color)
    ax.tick_params(colors=fg_color, which="both", direction="out")
    for spine in ax.spines.values():
        spine.set_color(fg_color)
        spine.set_linewidth(0.9)

    if args.grid:
        ax.grid(True, linestyle=":", linewidth=0.75, color=grid_color, alpha=0.65)

    if args.colorbar and mappable is not None:
        cbar = fig.colorbar(mappable, ax=ax, pad=0.025)
        cbar_label = args.cbar_label if args.cbar_label is not None else UNITS
        if cbar_label:
            cbar.set_label(cbar_label, color=fg_color)
        cbar.ax.tick_params(colors=fg_color)
        cbar.outline.set_edgecolor(fg_color)

    if args.title:
        main_title = args.title_text if args.title_text is not None else (
            CUSTOM_TITLE if CUSTOM_TITLE else f"{SOURCE_NAME} - {PRODUCT_NAME}"
            + (f" ({SUBTYPE})" if SUBTYPE else "")
        )
        if args.subtitle:
            subtitle = args.subtitle_text if args.subtitle_text is not None else (
                f"Base: {TIMESTAMP_UTC}  |  Location: ({STATION_LAT:.3f}, {STATION_LON:.3f})  |  {NUM_TIMES}x{NUM_HEIGHTS}"
            )
            title_full = f"{main_title}\n{subtitle}" if subtitle else main_title
        else:
            title_full = main_title
        ax.set_title(title_full, color=fg_color, pad=10, fontsize=10.5)

    fig.tight_layout()

    if args.show or (args.out is None and DEFAULT_FORMAT == "show"):
        plt.show()
    else:
        out_path = args.out if args.out else f"{DEFAULT_STEM}.{DEFAULT_FORMAT}"
        ext = os.path.splitext(out_path)[1].lower()
        save_kwargs = {"bbox_inches": "tight", "facecolor": fig.get_facecolor()}
        if ext not in (".pdf", ".svg", ".eps", ".ps"):
            save_kwargs["dpi"] = args.dpi
        fig.savefig(out_path, **save_kwargs)
        print(f"Saved {out_path}")


if __name__ == "__main__":
    main()
)PY";

  outScript = py.str();
  return true;
}

bool generateDataTableTrendPythonScript(const DataTableTrendSeries& series,
                                        const DataTableTrendPythonExportMeta& meta,
                                        const DataTableTrendPythonExportOptions& opts,
                                        std::string& outScript,
                                        std::string& outError)
{
  outScript.clear();
  outError.clear();

  if (series.samples.empty()) {
    outError = "No trend samples are available for the selected cell.";
    return false;
  }

  const float figW = std::clamp(opts.figWidthIn, 2.0f, 24.0f);
  const float figH = std::clamp(opts.figHeightIn, 2.0f, 24.0f);
  const int dpi = std::clamp(opts.dpi, 72, 1200);
  const char* themeStr = (opts.theme == 1) ? "dark" : "light";
  const char* fmtStr = "png";
  switch (opts.defaultFormat) {
    case 1: fmtStr = "pdf"; break;
    case 2: fmtStr = "svg"; break;
    case 3: fmtStr = "show"; break;
    default: fmtStr = "png"; break;
  }

  const std::string figStem = meta.suggestedFigureStem.empty()
                                ? std::string("trend_figure")
                                : meta.suggestedFigureStem;
  const std::string dispName = meta.displayProductName.empty()
                                 ? meta.productName
                                 : meta.displayProductName;

  std::ostringstream py;
  py.imbue(std::locale::classic());
  py << std::setprecision(6);

  py << "#!/usr/bin/env python3\n"
     << "\"\"\"Self-contained RGUI Storm-Cell Attribute Trend figure script.\n"
     << "\n"
     << "Requires: numpy, matplotlib\n"
     << "Usage:\n"
     << "  python3 " << pyEscapeString(figStem) << ".py\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --theme light --out trend.pdf\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --no-current-line --no-legend --show\n"
     << "\"\"\"\n\n"
     << "import argparse\n"
     << "from datetime import datetime, timezone\n"
     << "import os\n\n"
     << "import numpy as np\n"
     << "import matplotlib.pyplot as plt\n"
     << "import matplotlib.dates as mdates\n\n"
     << "# ---------------------------------------------------------------------------\n"
     << "# Trend metadata\n"
     << "# ---------------------------------------------------------------------------\n"
     << "SOURCE_NAME = \"" << pyEscapeString(meta.sourceName) << "\"\n"
     << "PRODUCT_NAME = \"" << pyEscapeString(dispName) << "\"\n"
     << "SUBTYPE = \"" << pyEscapeString(meta.subtype) << "\"\n"
     << "CELL_ID = \"" << pyEscapeString(series.cellId) << "\"\n"
     << "TIMESTAMP_UTC = \"" << pyEscapeString(meta.timestampUtc) << "\"\n"
     << "Y1_NAME = \"" << pyEscapeString(series.y1Name) << "\"\n"
     << "Y1_UNITS = \"" << pyEscapeString(series.y1Units) << "\"\n"
     << "Y2_NAME = \"" << pyEscapeString(series.hasY2Axis ? series.y2Name : std::string()) << "\"\n"
     << "Y2_UNITS = \"" << pyEscapeString(series.hasY2Axis ? series.y2Units : std::string()) << "\"\n"
     << "CURRENT_EPOCH = " << series.currentTime.epochSec << "\n\n"
     << "# Default plotting options\n"
     << "FIG_SIZE = (" << std::fixed << std::setprecision(2) << figW << ", " << figH << ")\n"
     << "DEFAULT_DPI = " << dpi << "\n"
     << "DEFAULT_THEME = \"" << themeStr << "\"\n"
     << "DEFAULT_FORMAT = \"" << fmtStr << "\"\n"
     << "DEFAULT_STEM = \"" << pyEscapeString(figStem) << "\"\n"
     << "CUSTOM_TITLE = \"" << pyEscapeString(opts.customTitle) << "\"\n"
     << "INCLUDE_GRID = " << (opts.includeGrid ? "True" : "False") << "\n"
     << "INCLUDE_LEGEND = " << (opts.includeLegend ? "True" : "False") << "\n"
     << "INCLUDE_CURRENT_LINE = " << (opts.includeCurrentTimeLine ? "True" : "False") << "\n"
     << "INCLUDE_TITLE = " << (opts.includeMetadataTitle ? "True" : "False") << "\n"
     << "INCLUDE_SUBTITLE = True\n\n";

  py << std::defaultfloat << std::setprecision(6);
  py << "TIME_EPOCHS = np.array([";
  for (size_t i = 0; i < series.samples.size(); ++i) {
    if (i > 0) py << ", ";
    py << series.samples[i].time.epochSec;
  }
  py << "], dtype=np.float64)\n";

  py << "Y1_VALUES = np.array([";
  for (size_t i = 0; i < series.samples.size(); ++i) {
    if (i > 0) py << ", ";
    if (series.samples[i].hasY1 && std::isfinite(series.samples[i].y1)) {
      py << series.samples[i].y1;
    } else {
      py << "np.nan";
    }
  }
  py << "], dtype=np.float64)\n";

  if (series.hasY2Axis) {
    py << "Y2_VALUES = np.array([";
    for (size_t i = 0; i < series.samples.size(); ++i) {
      if (i > 0) py << ", ";
      if (series.samples[i].hasY2 && std::isfinite(series.samples[i].y2)) {
        py << series.samples[i].y2;
      } else {
        py << "np.nan";
      }
    }
    py << "], dtype=np.float64)\n";
  } else {
    py << "Y2_VALUES = None\n";
  }

  py << R"PY(

def _add_bool_arg(parser, name, default, help_text):
    dest = name.replace("-", "_")
    group = parser.add_mutually_exclusive_group(required=False)
    group.add_argument(f"--{name}", dest=dest, action="store_true",
                       help=f"{help_text} (default: {default})")
    group.add_argument(f"--no-{name}", dest=dest, action="store_false",
                       help=f"Disable: {help_text}")
    parser.set_defaults(**{dest: default})


def main():
    parser = argparse.ArgumentParser(description="Plot exported RGUI storm-cell attribute trend.")
    parser.add_argument("--out", default=None, help="Output filename (e.g. trend.png, trend.pdf, trend.svg)")
    parser.add_argument("--dpi", type=int, default=DEFAULT_DPI, help="DPI for raster output")
    parser.add_argument("--theme", choices=("light", "dark"), default=DEFAULT_THEME,
                        help="Plot color theme")
    parser.add_argument("--figsize", nargs=2, type=float, metavar=("W", "H"), default=None,
                        help=f"Override figure size in inches (default: {FIG_SIZE[0]} {FIG_SIZE[1]})")
    parser.add_argument("--title-text", default=None, help="Override main title text")
    parser.add_argument("--subtitle-text", default=None, help="Override subtitle text")
    parser.add_argument("--xlabel", default=None, help="Override X-axis label")
    parser.add_argument("--ylabel", default=None, help="Override primary Y-axis label")
    parser.add_argument("--y2label", default=None, help="Override secondary Y-axis label")
    _add_bool_arg(parser, "title", INCLUDE_TITLE, "Show title block")
    _add_bool_arg(parser, "subtitle", INCLUDE_SUBTITLE, "Show subtitle line")
    _add_bool_arg(parser, "grid", INCLUDE_GRID, "Show background grid lines")
    _add_bool_arg(parser, "legend", INCLUDE_LEGEND, "Show legend")
    _add_bool_arg(parser, "current-line", INCLUDE_CURRENT_LINE, "Show current scan vertical line")
    parser.add_argument("--show", action="store_true", help="Display interactive window instead of saving")
    args = parser.parse_args()

    is_dark = (args.theme == "dark")
    bg_color = "#0d1117" if is_dark else "#ffffff"
    axes_bg = "#0c1016" if is_dark else "#f8fafc"
    fg_color = "#e6ecf5" if is_dark else "#181e28"
    grid_color = "#4b5a70" if is_dark else "#cbd5e1"
    c1 = "#38bdf8" if is_dark else "#0284c7"
    c2 = "#fbbf24" if is_dark else "#d97706"
    cur_col = "#f87171" if is_dark else "#dc2626"

    times = [datetime.fromtimestamp(float(t), timezone.utc) for t in TIME_EPOCHS]
    x_vals = mdates.date2num(times)

    fig_size = tuple(args.figsize) if args.figsize is not None else FIG_SIZE
    fig, ax1 = plt.subplots(figsize=fig_size, dpi=args.dpi, facecolor=bg_color)
    ax1.set_facecolor(axes_bg)

    y1_lbl = Y1_NAME + (f" ({Y1_UNITS})" if Y1_UNITS else "")
    handles = []
    labels = []

    l1, = ax1.plot(x_vals, Y1_VALUES, color=c1, marker="o", linewidth=2.0, markersize=5.5, label=y1_lbl)
    handles.append(l1)
    labels.append(y1_lbl)
    ax1.set_ylabel(args.ylabel if args.ylabel is not None else y1_lbl, color=c1)
    ax1.tick_params(axis="y", colors=c1)
    ax1.tick_params(axis="x", colors=fg_color)
    for spine in ax1.spines.values():
        spine.set_color(fg_color)

    if Y2_VALUES is not None and Y2_NAME:
        ax2 = ax1.twinx()
        y2_lbl = Y2_NAME + (f" ({Y2_UNITS})" if Y2_UNITS else "")
        l2, = ax2.plot(x_vals, Y2_VALUES, color=c2, marker="s", linestyle="--",
                       linewidth=1.8, markersize=5.0, label=y2_lbl)
        handles.append(l2)
        labels.append(y2_lbl)
        ax2.set_ylabel(args.y2label if args.y2label is not None else y2_lbl, color=c2)
        ax2.tick_params(axis="y", colors=c2)
        for spine in ax2.spines.values():
            spine.set_color(fg_color)

    if args.current_line and CURRENT_EPOCH > 0:
        cx = mdates.date2num(datetime.fromtimestamp(float(CURRENT_EPOCH), timezone.utc))
        lc = ax1.axvline(cx, color=cur_col, linestyle=":", linewidth=1.5, alpha=0.85, label="Current Scan")
        handles.append(lc)
        labels.append("Current Scan")

    ax1.xaxis_date()
    ax1.xaxis.set_major_formatter(mdates.DateFormatter("%H:%M", tz=timezone.utc))
    date_str = times[0].strftime("%Y-%m-%d") if times else ""
    default_xlabel = f"Time (UTC, {date_str})" if date_str else "Time (UTC)"
    ax1.set_xlabel(args.xlabel if args.xlabel is not None else default_xlabel, color=fg_color)

    if args.grid:
        ax1.grid(True, linestyle=":", linewidth=0.8, color=grid_color, alpha=0.7)

    if args.legend and handles:
        leg = ax1.legend(handles, labels, loc="best", facecolor=bg_color, edgecolor=grid_color, framealpha=0.9)
        for txt in leg.get_texts():
            txt.set_color(fg_color)

    if args.title:
        main_title = args.title_text if args.title_text is not None else (
            CUSTOM_TITLE if CUSTOM_TITLE else f"{SOURCE_NAME} - {PRODUCT_NAME}"
            + (f" ({SUBTYPE})" if SUBTYPE else "")
            + (f" | Cell {CELL_ID}" if CELL_ID else "")
        )
        if args.subtitle:
            subtitle = args.subtitle_text if args.subtitle_text is not None else (
                f"Scan: {TIMESTAMP_UTC}  |  {len(TIME_EPOCHS)} time step(s)"
            )
            full_title = f"{main_title}\n{subtitle}" if subtitle else main_title
        else:
            full_title = main_title
        ax1.set_title(full_title, color=fg_color, pad=10, fontsize=11)

    fig.tight_layout()

    if args.show or (args.out is None and DEFAULT_FORMAT == "show"):
        plt.show()
    else:
        out_path = args.out if args.out else f"{DEFAULT_STEM}.{DEFAULT_FORMAT}"
        ext = os.path.splitext(out_path)[1].lower()
        save_kwargs = {"bbox_inches": "tight", "facecolor": fig.get_facecolor()}
        if ext not in (".pdf", ".svg", ".eps", ".ps"):
            save_kwargs["dpi"] = args.dpi
        fig.savefig(out_path, **save_kwargs)
        print(f"Saved {out_path}")


if __name__ == "__main__":
    main()
)PY";

  outScript = py.str();
  return true;
}

bool generateTable2DPythonScript(const LoadedProduct& loaded,
                                 const Table2DPythonExportMeta& meta,
                                 const Table2DPythonExportOptions& opts,
                                 std::string& outScript,
                                 std::string& outError)
{
  outScript.clear();
  outError.clear();

  if (!loaded.data.isValid()) {
    outError = "No valid 2D table product is loaded.";
    return false;
  }

  size_t numRows = 0, numCols = 0;
  productGridDimensions(loaded.data, numRows, numCols);
  if (numRows == 0 || numCols == 0) {
    outError = "Active product has no 2D grid data.";
    return false;
  }

  if (meta.lastRowPlus1 <= meta.firstRow || meta.lastColPlus1 <= meta.firstCol ||
      meta.firstRow >= numRows || meta.firstCol >= numCols) {
    outError = "Export table window is empty or out of bounds.";
    return false;
  }

  const size_t r0 = meta.firstRow;
  const size_t r1 = std::min(meta.lastRowPlus1, numRows);
  const size_t c0 = meta.firstCol;
  const size_t c1 = std::min(meta.lastColPlus1, numCols);
  const size_t nR = r1 - r0;
  const size_t nC = c1 - c0;

  if (nR > 200 || nC > 200) {
    outError = "Python table figure is capped at 200x200 cells (got " +
               std::to_string(nR) + "x" + std::to_string(nC) +
               "). Use CSV export for full-grid dumps.";
    return false;
  }

  const RgRadialData* rs = (loaded.data.kind == RgProductData::Kind::Radial) ? loaded.data.radial.get() : nullptr;
  const RgTimeHeightData* thg = (loaded.data.kind == RgProductData::Kind::TimeHeightGrid) ? loaded.data.timeHeight.get() : nullptr;
  const RgGridData* llg = loaded.data.activeGrid(meta.heightLayerIdx);

  const char* rowAxisLabel = "Row";
  const char* colAxisLabel = "Column";
  if (rs) {
    rowAxisLabel = "Range (km)";
    colAxisLabel = "Azimuth (deg)";
  } else if (thg) {
    rowAxisLabel = opts.englishUnits ? "Height (kft)" : "Height (km)";
    colAxisLabel = "Time (UTC)";
  } else if (llg) {
    rowAxisLabel = "Latitude (deg)";
    colAxisLabel = "Longitude (deg)";
  }

  const ExtractedColorMapData cmData = extractExportColorMapBins(loaded.colorMap.get());
  const auto& validBins = cmData.validBins;

  const float figW = std::clamp(opts.figWidthIn, 2.5f, 30.0f);
  const float figH = std::clamp(opts.figHeightIn, 2.0f, 30.0f);
  const int dpi = std::clamp(opts.dpi, 72, 1200);
  const float cellFontPt = std::clamp(opts.cellFontSizePt, 3.0f, 24.0f);
  const char* themeStr = (opts.theme == 1) ? "dark" : "light";
  const char* fmtStr = "png";
  switch (opts.defaultFormat) {
    case 1: fmtStr = "pdf"; break;
    case 2: fmtStr = "svg"; break;
    case 3: fmtStr = "show"; break;
    default: fmtStr = "png"; break;
  }

  const std::string figStem = meta.suggestedFigureStem.empty()
                                ? std::string("table2d_figure")
                                : meta.suggestedFigureStem;
  const std::string dispName = meta.displayProductName.empty()
                                 ? meta.productName
                                 : meta.displayProductName;

  const bool trackedInWindow = meta.hasTrackedCell &&
                               meta.trackedRow >= r0 && meta.trackedRow < r1 &&
                               meta.trackedCol >= c0 && meta.trackedCol < c1;

  std::ostringstream py;
  py.imbue(std::locale::classic());
  py << std::setprecision(6);

  py << "#!/usr/bin/env python3\n"
     << "\"\"\"Self-contained RGUI 2D Tracking Table Matplotlib figure script.\n"
     << "\n"
     << "Requires: numpy, matplotlib\n"
     << "Usage:\n"
     << "  python3 " << pyEscapeString(figStem) << ".py\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --theme light --format pdf --output table.pdf\n"
     << "  python3 " << pyEscapeString(figStem) << ".py --font-size 9 --no-colorbar --title \"Hook Echo\"\n"
     << "\"\"\"\n\n"
     << "import argparse\n"
     << "import math\n"
     << "import os\n\n"
     << "import numpy as np\n"
     << "import matplotlib.pyplot as plt\n"
     << "import matplotlib.colors as mcolors\n"
     << "import matplotlib.patches as mpatches\n\n"
     << "# ---------------------------------------------------------------------------\n"
     << "# Table metadata\n"
     << "# ---------------------------------------------------------------------------\n"
     << "SOURCE_NAME = \"" << pyEscapeString(meta.sourceName) << "\"\n"
     << "PRODUCT_NAME = \"" << pyEscapeString(dispName) << "\"\n"
     << "SUBTYPE = \"" << pyEscapeString(meta.subtype) << "\"\n"
     << "TIMESTAMP_UTC = \"" << pyEscapeString(meta.timestampUtc) << "\"\n"
     << "UNITS = \"" << pyEscapeString(meta.units) << "\"\n"
     << "COLORMAP_NAME = \"" << pyEscapeString(meta.colormapName) << "\"\n"
     << "ROW_AXIS_LABEL = \"" << pyEscapeString(rowAxisLabel) << "\"\n"
     << "COL_AXIS_LABEL = \"" << pyEscapeString(colAxisLabel) << "\"\n"
     << "TRACK_MODE = " << meta.trackMode << "  # 0=Mouse, 1=Pin, 2=Camera\n";
  if (trackedInWindow) {
    py << "TRACKED_CELL = (" << (meta.trackedRow - r0) << ", " << (meta.trackedCol - c0) << ")\n";
  } else {
    py << "TRACKED_CELL = None\n";
  }

  py << "\n# Default figure options\n"
     << "FIG_SIZE = (" << std::fixed << std::setprecision(2) << figW << ", " << figH << ")\n"
     << "DEFAULT_DPI = " << dpi << "\n"
     << "DEFAULT_FONT_SIZE = " << std::setprecision(1) << cellFontPt << "\n"
     << "DEFAULT_THEME = \"" << themeStr << "\"\n"
     << "DEFAULT_FORMAT = \"" << fmtStr << "\"\n"
     << "DEFAULT_STEM = \"" << pyEscapeString(figStem) << "\"\n"
     << "CUSTOM_TITLE = \"" << pyEscapeString(opts.customTitle) << "\"\n"
     << "INCLUDE_VALUES = " << (opts.includeValues ? "True" : "False") << "\n"
     << "INCLUDE_COLORBAR = " << (opts.includeColorbar ? "True" : "False") << "\n"
     << "INCLUDE_GRID = " << (opts.includeGrid ? "True" : "False") << "\n"
     << "INCLUDE_HIGHLIGHT = " << (opts.highlightTrackedCell ? "True" : "False") << "\n"
     << "INCLUDE_TITLE = " << (opts.includeMetadataTitle ? "True" : "False") << "\n\n";

  // Headers
  char buf[64];
  py << std::defaultfloat << std::setprecision(6);
  py << "ROW_HEADERS = [";
  for (size_t r = r0; r < r1; ++r) {
    if (r > r0) py << ", ";
    if (rs) {
      const size_t irow = numRows - 1 - r;
      const double rngKm = rs->distToFirstGateM * 0.001 + static_cast<double>(irow) * rs->gateWidthKm;
      std::snprintf(buf, sizeof(buf), "%.2f", rngKm);
    } else if (thg) {
      const size_t hIdx = numRows - 1 - r;
      if (hIdx < thg->heightsKm.size()) {
        const double hv = opts.englishUnits
          ? (static_cast<double>(thg->heightsKm[hIdx]) * 3.280839895013123)
          : static_cast<double>(thg->heightsKm[hIdx]);
        std::snprintf(buf, sizeof(buf), "%.2f", hv);
      } else {
        buf[0] = '\0';
      }
    } else if (llg) {
      std::snprintf(buf, sizeof(buf), "%.2f", llg->origin.latDeg - static_cast<double>(r) * llg->latSpacingDeg);
    } else {
      std::snprintf(buf, sizeof(buf), "%zu", r);
    }
    py << "\"" << pyEscapeString(buf) << "\"";
  }
  py << "]\n\n";

  py << "COL_HEADERS = [";
  for (size_t c = c0; c < c1; ++c) {
    if (c > c0) py << ", ";
    if (rs && c < rs->azimuths.size()) {
      std::snprintf(buf, sizeof(buf), "%.2f", rs->azimuths[c]);
    } else if (thg && c < thg->timeOffsetsSec.size()) {
      const RgTime ct(thg->baseTime.epochSec + static_cast<int64_t>(std::llround(thg->timeOffsetsSec[c])));
      std::snprintf(buf, sizeof(buf), "%s", ct.formatUTC("%H:%M").c_str());
    } else if (llg) {
      std::snprintf(buf, sizeof(buf), "%.2f", llg->origin.lonDeg + static_cast<double>(c) * llg->lonSpacingDeg);
    } else {
      std::snprintf(buf, sizeof(buf), "%zu", c);
    }
    py << "\"" << pyEscapeString(buf) << "\"";
  }
  py << "]\n\n";

  // Values & labels
  py << "VALUES = np.array([\n";
  std::ostringstream lblStream;
  lblStream.imbue(std::locale::classic());
  lblStream << "CELL_LABELS = [\n";
  for (size_t r = r0; r < r1; ++r) {
    py << "    [";
    lblStream << "    [";
    for (size_t c = c0; c < c1; ++c) {
      if (c > c0) {
        py << ", ";
        lblStream << ", ";
      }
      double rawVal = RgConstants::MissingData;
      bool haveVal = false;
      if (rs) {
        const size_t irow = numRows - 1 - r;
        if (c < rs->numRadials && irow < rs->numGates) {
          rawVal = rs->valueAt(c, irow);
          haveVal = !RgConstants::isMissing(rawVal) && !RgConstants::isUnavailable(rawVal);
        }
      } else if (thg) {
        const size_t hIdx = numRows - 1 - r;
        if (c < thg->numTimes && hIdx < thg->numHeights) {
          rawVal = thg->valueAt(c, hIdx);
          haveVal = !RgConstants::isMissing(rawVal) && !RgConstants::isUnavailable(rawVal);
        }
      } else if (llg) {
        if (r < llg->numLats && c < llg->numLons) {
          rawVal = llg->valueAt(r, c);
          haveVal = !RgConstants::isMissing(rawVal) && !RgConstants::isUnavailable(rawVal);
        }
      }

      if (!haveVal) {
        py << "np.nan";
        lblStream << "\"\"";
      } else if (RgConstants::isRangeFolded(rawVal)) {
        py << "np.nan";
        lblStream << "\"RF\"";
      } else {
        const double dv = loaded.toColorMapValue(rawVal);
        if (!std::isfinite(dv)) {
          py << "np.nan";
          lblStream << "\"\"";
        } else {
          py << dv;
          if (std::fabs(dv) > 1.0) {
            std::snprintf(buf, sizeof(buf), "%0.2f", dv);
          } else {
            std::snprintf(buf, sizeof(buf), "%0.5f", dv);
          }
          lblStream << "\"" << buf << "\"";
        }
      }
    }
    py << "],\n";
    lblStream << "],\n";
  }
  py << "], dtype=np.float64)\n\n";
  lblStream << "]\n\n";
  py << lblStream.str();

  // Colormap bins
  if (!validBins.empty()) {
    py << "RGUI_COLORMAP_BINS = [\n";
    for (const auto& b : validBins) {
      py << "    (" << b.l << ", " << b.u << ", " << (b.isLinear ? "True" : "False") << ", "
         << formatRgbaTuple(b.r, b.g, b.b, b.a) << ", "
         << formatRgbaTuple(b.r2, b.g2, b.b2, b.a2) << "),\n";
    }
    py << "]\n"
       << "VMIN = " << validBins.front().l << "\n"
       << "VMAX = " << validBins.back().u << "\n"
       << "UNDER_RGBA = " << (cmData.hasUnder ? formatRgbaTuple(cmData.underR, cmData.underG, cmData.underB, cmData.underA) : "None") << "\n"
       << "OVER_RGBA = " << (cmData.hasOver ? formatRgbaTuple(cmData.overR, cmData.overG, cmData.overB, cmData.overA) : "None") << "\n";
  } else {
    py << "RGUI_COLORMAP_BINS = []\n"
       << "VMIN = None\n"
       << "VMAX = None\n"
       << "UNDER_RGBA = None\n"
       << "OVER_RGBA = None\n";
  }

  py << R"PY(

def build_rgui_colormap(bad_rgba, n_colors=512):
    if not RGUI_COLORMAP_BINS or VMIN is None or VMAX is None or VMAX <= VMIN:
        cmap = plt.get_cmap("viridis").copy()
        cmap.set_bad(color=bad_rgba)
        return cmap, None
    xs = np.linspace(VMIN, VMAX, n_colors)
    lut = np.zeros((n_colors, 4), dtype=np.float64)
    for i, x in enumerate(xs):
        chosen = RGUI_COLORMAP_BINS[-1]
        for b in RGUI_COLORMAP_BINS:
            if x <= b[1]:
                chosen = b
                break
        lo, hi, is_lin, c0, c1 = chosen
        if is_lin and hi > lo:
            w = float(np.clip((x - lo) / (hi - lo), 0.0, 1.0))
            rgba = (1.0 - w) * np.array(c0, dtype=np.float64) + w * np.array(c1, dtype=np.float64)
        else:
            rgba = np.array(c0, dtype=np.float64)
        lut[i] = np.clip(rgba / 255.0, 0.0, 1.0)
    cmap = mcolors.ListedColormap(lut, name=COLORMAP_NAME or "rgui")
    cmap.set_bad(color=bad_rgba)
    if UNDER_RGBA is not None:
        cmap.set_under(color=tuple(c / 255.0 for c in UNDER_RGBA))
    if OVER_RGBA is not None:
        cmap.set_over(color=tuple(c / 255.0 for c in OVER_RGBA))
    norm = mcolors.Normalize(vmin=VMIN, vmax=VMAX, clip=False)
    return cmap, norm


def contrast_text_color(rgba):
    lum = 0.2126 * rgba[0] + 0.7152 * rgba[1] + 0.0722 * rgba[2]
    return "#111827" if lum > 0.48 else "#f8fafc"


def main():
    parser = argparse.ArgumentParser(description="Render RGUI 2D Tracking Table figure.")
    parser.add_argument("--theme", choices=["light", "dark"], default=DEFAULT_THEME)
    parser.add_argument("--format", choices=["png", "pdf", "svg", "show"], default=DEFAULT_FORMAT)
    parser.add_argument("--output", "--out", dest="output", default=None)
    parser.add_argument("--dpi", type=int, default=DEFAULT_DPI)
    parser.add_argument("--font-size", type=float, default=DEFAULT_FONT_SIZE)
    parser.add_argument("--figsize", type=float, nargs=2, metavar=("W", "H"), default=None)
    parser.add_argument("--no-values", action="store_false", dest="values", default=INCLUDE_VALUES)
    parser.add_argument("--no-grid", action="store_false", dest="grid", default=INCLUDE_GRID)
    parser.add_argument("--no-colorbar", action="store_false", dest="colorbar", default=INCLUDE_COLORBAR)
    parser.add_argument("--no-highlight", action="store_false", dest="highlight", default=INCLUDE_HIGHLIGHT)
    parser.add_argument("--no-title", action="store_false", dest="title", default=INCLUDE_TITLE)
    parser.add_argument("--title", dest="title_text", default=None)
    parser.add_argument("--show", action="store_true")
    args = parser.parse_args()

    is_dark = (args.theme == "dark")
    bg_color = "#0b0f17" if is_dark else "#ffffff"
    axes_bg = "#0f141d" if is_dark else "#f1f5f9"
    fg_color = "#e6edf7" if is_dark else "#111827"
    muted_color = "#94a3b8" if is_dark else "#475569"
    grid_color = "#0b0f17" if is_dark else "#64748b"
    bad_rgba = (0.06, 0.08, 0.11, 1.0) if is_dark else (0.945, 0.96, 0.976, 1.0)

    cmap, norm = build_rgui_colormap(bad_rgba)
    nrows, ncols = VALUES.shape

    fig_size = tuple(args.figsize) if args.figsize is not None else FIG_SIZE
    fig, ax = plt.subplots(figsize=fig_size, dpi=args.dpi, facecolor=bg_color)
    ax.set_facecolor(axes_bg)

    masked = np.ma.masked_invalid(VALUES)
    im = ax.imshow(
        masked,
        cmap=cmap,
        norm=norm,
        aspect="auto",
        origin="upper",
        interpolation="nearest",
    )

    if args.grid:
        ax.set_xticks(np.arange(-0.5, ncols, 1.0), minor=True)
        ax.set_yticks(np.arange(-0.5, nrows, 1.0), minor=True)
        ax.grid(which="minor", color=grid_color, linestyle="-", linewidth=0.7, alpha=0.85)
        ax.tick_params(which="minor", bottom=False, left=False, top=False, right=False)

    if args.values:
        for r in range(nrows):
            for c in range(ncols):
                lbl = CELL_LABELS[r][c]
                if not lbl:
                    continue
                val = VALUES[r, c]
                if math.isfinite(val):
                    if norm is not None:
                        rgba = cmap(norm(val))
                    else:
                        vmin_f = float(np.nanmin(VALUES))
                        vmax_f = float(np.nanmax(VALUES))
                        w = 0.5 if vmax_f <= vmin_f else (val - vmin_f) / (vmax_f - vmin_f)
                        rgba = cmap(float(np.clip(w, 0.0, 1.0)))
                    tcol = contrast_text_color(rgba)
                else:
                    tcol = fg_color
                ax.text(
                    c, r, lbl,
                    ha="center", va="center",
                    fontsize=args.font_size,
                    color=tcol,
                    fontfamily="DejaVu Sans",
                )

    if args.highlight and TRACKED_CELL is not None:
        tr, tc = TRACKED_CELL
        if 0 <= tr < nrows and 0 <= tc < ncols:
            if TRACK_MODE == 1:
                hcol = "#ffd228" if is_dark else "#d97706"
            elif TRACK_MODE == 2:
                hcol = "#5ae1ff" if is_dark else "#0284c7"
            else:
                hcol = "#ffffff" if is_dark else "#111827"
            rect = mpatches.Rectangle(
                (tc - 0.48, tr - 0.48), 0.96, 0.96,
                fill=False, edgecolor=hcol, linewidth=2.2, zorder=6,
            )
            ax.add_patch(rect)

    # Smart tick thinning for large sub-tables
    x_step = max(1, math.ceil(ncols / 24))
    y_step = max(1, math.ceil(nrows / 30))
    x_idx = np.arange(0, ncols, x_step)
    y_idx = np.arange(0, nrows, y_step)
    ax.set_xticks(x_idx)
    ax.set_xticklabels([COL_HEADERS[i] for i in x_idx], fontsize=max(6.0, args.font_size), color=fg_color)
    ax.set_yticks(y_idx)
    ax.set_yticklabels([ROW_HEADERS[i] for i in y_idx], fontsize=max(6.0, args.font_size), color=fg_color)

    ax.xaxis.set_ticks_position("top")
    ax.xaxis.set_label_position("top")
    ax.set_xlabel(COL_AXIS_LABEL, color=fg_color, labelpad=8, fontsize=max(8.0, args.font_size + 1.5))
    ax.set_ylabel(ROW_AXIS_LABEL, color=fg_color, labelpad=8, fontsize=max(8.0, args.font_size + 1.5))
    ax.tick_params(axis="both", which="major", colors=fg_color, length=3.0)
    for spine in ax.spines.values():
        spine.set_color(muted_color)
        spine.set_linewidth(0.9)

    if args.colorbar:
        cb = fig.colorbar(im, ax=ax, pad=0.025, fraction=0.04)
        cb.outline.set_edgecolor(muted_color)
        cb.ax.tick_params(colors=fg_color, labelsize=max(7.0, args.font_size))
        if UNITS:
            cb.set_label(UNITS, color=fg_color, fontsize=max(8.0, args.font_size + 1.0))

    if args.title:
        main_title = args.title_text if args.title_text is not None else (
            CUSTOM_TITLE if CUSTOM_TITLE else f"{SOURCE_NAME} - {PRODUCT_NAME}"
            + (f" ({SUBTYPE})" if SUBTYPE else "")
        )
        sub_bits = []
        if TIMESTAMP_UTC:
            sub_bits.append(TIMESTAMP_UTC)
        sub_bits.append(f"{nrows} x {ncols} cells")
        full_title = f"{main_title}\n" + "  |  ".join(sub_bits)
        ax.set_title(full_title, color=fg_color, pad=14, fontsize=max(10.0, args.font_size + 3.0))

    fig.tight_layout()

    if args.show or (args.output is None and args.format == "show"):
        plt.show()
    else:
        fmt = args.format if args.format != "show" else "png"
        out_path = args.output if args.output else f"{DEFAULT_STEM}.{fmt}"
        ext = os.path.splitext(out_path)[1].lower()
        save_kwargs = {"bbox_inches": "tight", "facecolor": fig.get_facecolor()}
        if ext not in (".pdf", ".svg", ".eps", ".ps"):
            save_kwargs["dpi"] = args.dpi
        fig.savefig(out_path, **save_kwargs)
        print(f"Saved {out_path}")


if __name__ == "__main__":
    main()
)PY";

  outScript = py.str();
  return true;
}

} // namespace w2sdl
