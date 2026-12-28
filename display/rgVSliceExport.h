#pragma once

#include "rgDataManager.h"
#include "rgDataTable.h"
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

struct TimeHeightPythonExportOptions
{
  int theme = 0;                    // 0 = Paper (Light), 1 = Screen (Dark)
  int defaultFormat = 0;            // 0 = PNG (300 DPI), 1 = PDF (Vector), 2 = SVG (Vector), 3 = Interactive Window
  float figWidthIn = 8.4f;          // inches
  float figHeightIn = 4.4f;         // inches
  int dpi = 300;                    // raster DPI
  bool englishUnits = false;        // false = km, true = kft
  bool relativeTimeAxis = false;    // false = UTC clock, true = +minutes
  bool linearInterp = false;        // false = Cell (Voronoi), true = Linear (Bilinear)
  bool maskTimeGaps = true;
  bool exportCurrentZoom = false;
  bool includeColorbar = true;
  bool includeGrid = true;
  bool includeMetadataTitle = true;
  bool useRguiColormap = true;
  std::string customTitle;
};

struct TimeHeightPythonExportMeta
{
  std::string sourceName;
  std::string productName;
  std::string displayProductName;
  std::string subtype;
  std::string timestampUtc;
  std::string units;
  std::string colormapName;
  std::string suggestedFigureStem;
  bool hasZoomBounds = false;
  double viewTMin = 0.0;
  double viewTMax = 0.0;
  double viewHMin = 0.0;
  double viewHMax = 0.0;
};

bool generateTimeHeightPythonScript(const LoadedProduct& loaded,
                                    const TimeHeightPythonExportMeta& meta,
                                    const TimeHeightPythonExportOptions& opts,
                                    std::string& outScript,
                                    std::string& outError);

struct DataTableTrendPythonExportOptions
{
  int theme = 0;                    // 0 = Paper (Light), 1 = Screen (Dark)
  int defaultFormat = 0;            // 0 = PNG, 1 = PDF, 2 = SVG, 3 = Interactive Window
  float figWidthIn = 8.0f;
  float figHeightIn = 4.2f;
  int dpi = 300;
  bool includeGrid = true;
  bool includeLegend = true;
  bool includeCurrentTimeLine = true;
  bool includeMetadataTitle = true;
  std::string customTitle;
};

struct DataTableTrendPythonExportMeta
{
  std::string sourceName;
  std::string productName;
  std::string displayProductName;
  std::string subtype;
  std::string timestampUtc;
  std::string suggestedFigureStem;
};

bool generateDataTableTrendPythonScript(const DataTableTrendSeries& series,
                                        const DataTableTrendPythonExportMeta& meta,
                                        const DataTableTrendPythonExportOptions& opts,
                                        std::string& outScript,
                                        std::string& outError);

struct Table2DPythonExportOptions
{
  int regionMode = 1;               // 0 = Visible Window, 1 = Centered on Tracked Cell
  int centerRows = 15;              // clamped 3..100
  int centerCols = 11;              // clamped 3..100
  int theme = 0;                    // 0 = Paper (Light), 1 = Screen (Dark)
  int defaultFormat = 0;            // 0 = PNG (300 DPI), 1 = PDF (Vector), 2 = SVG (Vector), 3 = Interactive Window
  float figWidthIn = 9.0f;          // inches
  float figHeightIn = 6.0f;         // inches
  int dpi = 300;                    // raster DPI
  float cellFontSizePt = 8.0f;      // pt
  bool englishUnits = false;        // km vs nmi/kft labels where applicable
  bool includeValues = true;
  bool includeColorbar = true;
  bool includeGrid = true;
  bool highlightTrackedCell = true;
  bool includeMetadataTitle = true;
  std::string customTitle;
};

struct Table2DPythonExportMeta
{
  std::string sourceName;
  std::string productName;
  std::string displayProductName;
  std::string subtype;
  std::string timestampUtc;
  std::string units;
  std::string colormapName;
  std::string suggestedFigureStem;
  int heightLayerIdx = 0;
  size_t firstRow = 0;
  size_t lastRowPlus1 = 0;
  size_t firstCol = 0;
  size_t lastColPlus1 = 0;
  bool hasTrackedCell = false;
  size_t trackedRow = 0;
  size_t trackedCol = 0;
  int trackMode = 0;                // 0 = Mouse, 1 = Location/Pin, 2 = Camera
};

bool generateTable2DPythonScript(const LoadedProduct& loaded,
                                 const Table2DPythonExportMeta& meta,
                                 const Table2DPythonExportOptions& opts,
                                 std::string& outScript,
                                 std::string& outError);

} // namespace w2sdl
