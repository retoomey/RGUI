#pragma once

#include "rgIsosurface.h"
#include "rgVSlice.h"

#include <string>

namespace w2sdl
{

struct VSlicePythonExportOptions
{
  int gridWidth = 500;              // sampled horizontal bins (50..2000)
  int gridHeight = 300;             // sampled vertical bins (50..1200)
  int theme = 0;                    // 0 = Paper (Light), 1 = Screen (Dark)
  int defaultFormat = 0;            // 0 = PNG (300 DPI), 1 = PDF (Vector), 2 = SVG (Vector), 3 = Interactive Window
  float figWidthIn = 8.0f;          // inches
  float figHeightIn = 4.2f;         // inches
  int dpi = 300;                    // raster DPI
  bool englishUnits = false;        // false = km/km, true = nmi/kft
  bool includeColorbar = true;
  bool includeLayerLine = true;
  bool includeGrid = true;
  bool includeMetadataTitle = true;
  bool useRguiColormap = true;
  std::string customTitle;
};

struct VSlicePythonExportMeta
{
  std::string sourceName;
  std::string productName;
  std::string displayProductName;
  std::string timestampUtc;         // e.g. "1999-05-04 02:07:09 UTC"
  std::string units;                // e.g. "dBZ", "m/s", "kts"
  std::string colormapName;
  VSliceHighlight highlight;
  std::string highlightLabel;       // e.g. "9.00 km (29.5 Kft)" or "4.3 deg"
  std::string suggestedFigureStem;  // basename without extension, e.g. "vslice_KTLX_Reflectivity_..."
};

bool generateVSlicePythonScript(const LoadedVolume& vol,
                                const SliceProbe& probe,
                                const VSlicePythonExportMeta& meta,
                                const VSlicePythonExportOptions& opts,
                                std::string& outScript,
                                std::string& outError);

struct IsoPythonExportOptions
{
  int theme = 0;                    // 0 = Paper (Light), 1 = Screen (Dark)
  int defaultFormat = 0;            // 0 = PNG (300 DPI), 1 = PDF (Vector), 2 = SVG (Vector), 3 = Interactive Window
  float figWidthIn = 8.0f;          // inches
  float figHeightIn = 6.2f;         // inches
  int dpi = 300;                    // raster DPI
  bool englishUnits = false;        // false = km/km, true = nmi/kft
  bool includeFloorMap = true;
  bool includeColorbar = true;
  bool includeLegend = true;
  bool includeGrid = true;
  bool includeMetadataTitle = true;
  std::string customTitle;
};

struct IsoPythonExportMeta
{
  std::string sourceName;
  std::string productName;
  std::string displayProductName;
  std::string timestampUtc;
  std::string units;
  std::string colormapName;
  std::string suggestedFigureStem;
};

bool generateIsoPythonScript(const LoadedVolume& vol,
                             const IsoBoxState& iso,
                             const IsoPythonExportMeta& meta,
                             const IsoPythonExportOptions& opts,
                             std::string& outScript,
                             std::string& outError);

} // namespace w2sdl
