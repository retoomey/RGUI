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

struct ExportColorBin
{
  double l = 0.0;
  double u = 0.0;
  bool isLinear = false;
  uint8_t r = 0, g = 0, b = 0, a = 255;
  uint8_t r2 = 0, g2 = 0, b2 = 0, a2 = 255;
};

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

  // Extract finite visible colormap bins + under/over colors
  std::vector<ExportColorBin> validBins;
  bool hasUnder = false;
  double bestUnderU = -std::numeric_limits<double>::infinity();
  uint8_t underR = 0, underG = 0, underB = 0, underA = 0;

  bool hasOver = false;
  double bestOverL = std::numeric_limits<double>::infinity();
  uint8_t overR = 0, overG = 0, overB = 0, overA = 0;

  if (vol.colorMap) {
    // First collect all finite, non-sentinel bins
    std::vector<ExportColorBin> finiteBins;
    for (const auto& b : vol.colorMap->bins) {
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

    // Trim leading/trailing completely transparent bins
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
      validBins.push_back(finiteBins[i]);
    }

    if (!validBins.empty()) {
      const double vmin = validBins.front().l;
      const double vmax = validBins.back().u;
      for (const auto& b : vol.colorMap->bins) {
        if (b.u < -90000.0) continue;
        if (std::isfinite(b.u) && b.u <= vmin + 1e-9 && (!std::isfinite(b.l) || b.u > b.l)) {
          if (!hasUnder || b.u > bestUnderU) {
            hasUnder = true;
            bestUnderU = b.u;
            underR = b.isLinear ? b.r2 : b.r;
            underG = b.isLinear ? b.g2 : b.g;
            underB = b.isLinear ? b.b2 : b.b;
            underA = b.isLinear ? b.a2 : b.a;
          }
        }
        if (std::isfinite(b.l) && b.l >= vmax - 1e-9 && !std::isfinite(b.u)) {
          if (!hasOver || b.l < bestOverL) {
            hasOver = true;
            bestOverL = b.l;
            overR = b.r;
            overG = b.g;
            overB = b.b;
            overA = b.a;
          }
        }
      }
      // Also handle finite trailing transparent bin as over color fallback if none set
      if (!hasOver) {
        for (const auto& b : vol.colorMap->bins) {
          if (std::isfinite(b.l) && !std::isfinite(b.u)) {
            hasOver = true;
            overR = b.r; overG = b.g; overB = b.b; overA = b.a;
            break;
          }
        }
      }
    }
  }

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

} // namespace w2sdl
