#include "rgVSliceExport.h"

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
    for (int y = 0; y < fNy; ++y) {
      for (int x = 0; x < fNx; ++x) {
        float maxVal = -1e9f;
        bool found = false;
        for (int z = 0; z < iso.gridNz; ++z) {
          const size_t idx = (static_cast<size_t>(z) * static_cast<size_t>(iso.gridNy) + static_cast<size_t>(y)) *
                             static_cast<size_t>(iso.gridNx) + static_cast<size_t>(x);
          const float v = iso.scalars[idx];
          if (v > -1e8f) {
            if (!found || v > maxVal) {
              maxVal = v;
              found = true;
            }
          }
        }
        appendFloat32LE(floorBytes, found ? maxVal : nanVal);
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

    # Render opaque inner cores first, then translucent shells sorted high -> low
    ordered = sorted(SHELLS, key=lambda sh: (0 if sh["opacity"] >= 0.98 else 1, -sh["iso_value"]))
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

    for sh in sorted(SHELLS, key=lambda s: -s["iso_value"]):
        lbl = f"{sh['iso_value']:.1f} {UNITS} ({int(round(sh['opacity'] * 100))}%)" if UNITS else f"{sh['iso_value']:.1f} ({int(round(sh['opacity'] * 100))}%)"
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

} // namespace w2sdl
