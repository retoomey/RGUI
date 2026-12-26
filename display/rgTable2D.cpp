#include "rgApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace w2sdl
{

Table2DMetrics computeTable2DMetrics()
{
  Table2DMetrics m;
  m.cellH = std::floor(ImGui::GetFontSize() + 6.0f);
  m.topHeaderH = m.cellH;
  m.cellW = std::floor(std::max(ImGui::CalcTextSize("-9999.99").x + 8.0f, 62.0f));
  m.leftHeaderW = std::floor(std::max(ImGui::CalcTextSize("-180.00").x + 12.0f, 64.0f));
  return m;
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

  dl->PushClipRect(minPt, maxPt, true);
  dl->AddRectFilled(minPt, maxPt, IM_COL32(0, 0, 0, 255));

  size_t numRows = 0;
  size_t numCols = 0;
  if (loaded && loaded->data.isValid() && loaded->colorMap) {
    productGridDimensions(loaded->data, numRows, numCols);
  }

  if (numRows == 0 || numCols == 0) {
    pane.table2D.hasVisibleRange = false;
    const ProductLayer* target = resolvePaneSliceTarget(pane);
    std::string msgStr;
    if (pane.slice.pinProduct && !target) {
      msgStr = "Pinned product is no longer in pane";
    } else if (target && target->hasRecord &&
               myData.isProductLoading(target->sourceName, target->currentRecord)) {
      msgStr = "Loading " + myData.getShortName(target->productName) + "...";
    } else if (target) {
      msgStr = "No 2D table data for " + myData.getShortName(target->productName);
    } else {
      msgStr = "No 2D table data available";
    }
    const char* msg = msgStr.c_str();
    ImVec2 tsz = ImGui::CalcTextSize(msg);
    ImVec2 tpos(minPt.x + std::max(4.0f, (w - tsz.x) * 0.5f),
                minPt.y + std::max(4.0f, (h - tsz.y) * 0.5f));
    dl->AddText(tpos, IM_COL32(160, 160, 170, 255), msg);

    ImGui::SetCursorScreenPos(minPt);
    ImGui::InvisibleButton("##table2d_empty", ImVec2(w, h));
    if (ImGui::IsItemHovered() &&
        (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
         ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
      wantActivatePane = true;
    }
    dl->PopClipRect();
    return;
  }

  const Table2DMetrics m = computeTable2DMetrics();
  const float leftW = std::min(m.leftHeaderW, w * 0.45f);
  const float topH = std::min(m.topHeaderH, h * 0.45f);
  const ImVec2 dataMin(minPt.x + leftW, minPt.y + topH);
  const ImVec2 dataMax(maxPt.x, maxPt.y);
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

  ImGui::SetCursorScreenPos(minPt);
  std::string btnId = "##table2d_hit_" + std::to_string(pane.id);
  ImGui::InvisibleButton(btnId.c_str(), ImVec2(w, h));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  ImGuiIO& io = ImGui::GetIO();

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

  const ImVec2 clickPos = io.MouseClickedPos[ImGuiMouseButton_Left];
  const bool pressInCornerBadge =
    (clickPos.x >= minPt.x && clickPos.x < dataMin.x &&
     clickPos.y >= minPt.y && clickPos.y < dataMin.y);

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
      if (mp.x >= minPt.x && mp.x < dataMin.x && mp.y >= minPt.y && mp.y < dataMin.y) {
        if (tMode == TableTrackMode::Mouse) {
          if (!pane.table2D.hasPinLocation) seedTablePinLocation(pane);
          pane.table2D.trackMode = TableTrackMode::Location;
        } else if (tMode == TableTrackMode::Location) {
          pane.table2D.trackMode = TableTrackMode::Camera;
        } else {
          pane.table2D.trackMode = TableTrackMode::Mouse;
        }
        pane.table2D.hasSyncedTarget = false;
      } else if (mp.x >= dataMin.x && mp.y >= dataMin.y) {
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

  const RgRadialData* rs = (loaded->data.kind == RgProductData::Kind::Radial) ? loaded->data.radial.get() : nullptr;
  const RgGridData* llg = loaded->data.activeGrid(heightLayerIdx);

  const double rsDistFirst = rs ? (rs->distToFirstGateM * 0.001) : 0.0;
  const double rsGateW = rs ? rs->gateWidthKm : 0.0;
  const double llgLatNW = llg ? llg->origin.latDeg : 0.0;
  const double llgLonNW = llg ? llg->origin.lonDeg : 0.0;
  const double llgDLat = llg ? llg->latSpacingDeg : 0.0;
  const double llgDLon = llg ? llg->lonSpacingDeg : 0.0;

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
      bool haveVal = false;
      if (rs) {
        const size_t irow = numRows - 1 - row;
        if (col < rs->numRadials && irow < rs->numGates) {
          rawVal = rs->valueAt(col, irow);
          haveVal = !RgConstants::isMissing(rawVal) && !RgConstants::isUnavailable(rawVal);
        }
      } else if (llg) {
        if (row < llg->numLats && col < llg->numLons) {
          rawVal = llg->valueAt(row, col);
          haveVal = !RgConstants::isMissing(rawVal) && !RgConstants::isUnavailable(rawVal);
        }
      }

      const bool isTracked = pane.table2D.hasTrackedCell &&
                             pane.table2D.trackedRow == row &&
                             pane.table2D.trackedCol == col;

      if (!haveVal) {
        if (isTracked) {
          const ImU32 trkCol = (pane.table2D.trackMode == TableTrackMode::Location)
            ? IM_COL32(255, 210, 40, 235)
            : ((pane.table2D.trackMode == TableTrackMode::Camera)
                 ? IM_COL32(90, 225, 255, 235)
                 : IM_COL32(255, 255, 255, 160));
          dl->AddRect(ImVec2(x0 + 1.5f, y0 + 1.5f), ImVec2(x1 - 1.5f, y1 - 1.5f),
                      trkCol, 0.0f, 0, 2.0f);
        }
        continue;
      }

      RgColor c = loaded->colorForRawValue(rawVal);
      c.a = 0xFF;
      RgColor cText = c.getContrastingColor();

      dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(c.r, c.g, c.b, 255));

      if (RgConstants::isRangeFolded(rawVal)) {
        std::snprintf(valBuf, sizeof(valBuf), "RF");
      } else if (RgConstants::isUnavailable(rawVal)) {
        std::snprintf(valBuf, sizeof(valBuf), "unavail");
      } else {
        const double dispVal = loaded->toColorMapValue(rawVal);
        if (std::fabs(dispVal) > 1.0) {
          std::snprintf(valBuf, sizeof(valBuf), "%0.2f", dispVal);
        } else {
          std::snprintf(valBuf, sizeof(valBuf), "%0.5f", dispVal);
        }
      }

      const ImVec2 cellMin(x0 + 2.0f, y0 + 1.0f);
      const ImVec2 cellMax(x1 - 2.0f, y1 - 1.0f);
      dl->PushClipRect(cellMin, cellMax, true);
      dl->AddText(ImVec2(x0 + 3.0f, y0 + 2.0f),
                  IM_COL32(cText.r, cText.g, cText.b, 255), valBuf);
      dl->PopClipRect();

      dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(0, 0, 0, 255));
      if (isTracked) {
        const ImU32 trkCol = (pane.table2D.trackMode == TableTrackMode::Location)
          ? IM_COL32(255, 210, 40, 235)
          : ((pane.table2D.trackMode == TableTrackMode::Camera)
               ? IM_COL32(90, 225, 255, 235)
               : IM_COL32(cText.r, cText.g, cText.b, 180));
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
                      IM_COL32(180, 180, 195, 140), 2.0f);
  }
  if (maxScrollY > 1.0) {
    const float barFrac = static_cast<float>(std::clamp(dataH / totalH, 0.05, 1.0));
    const float barPosFrac = static_cast<float>(pane.table2D.scrollY / maxScrollY);
    const float barLen = std::max(16.0f, static_cast<float>(dataH) * barFrac);
    const float by0 = dataMin.y + (static_cast<float>(dataH) - barLen) * barPosFrac;
    dl->AddRectFilled(ImVec2(dataMax.x - 4.0f, by0), ImVec2(dataMax.x, by0 + barLen),
                      IM_COL32(180, 180, 195, 140), 2.0f);
  }
  dl->PopClipRect();

  // 2. Top header (azimuth deg for RadialSet, longitude deg for LatLonGrid)
  const ImVec2 topMin(dataMin.x, minPt.y);
  const ImVec2 topMax(dataMax.x, dataMin.y);
  dl->PushClipRect(topMin, topMax, true);
  for (size_t col = firstCol; col < lastColPlus1; ++col) {
    const float x0 = dataMin.x + static_cast<float>(static_cast<double>(col) * m.cellW - pane.table2D.scrollX);
    const float x1 = x0 + m.cellW;
    dl->AddRectFilled(ImVec2(x0, topMin.y), ImVec2(x1, topMax.y), IM_COL32(255, 192, 192, 255));
    if (rs && col < rs->azimuths.size()) {
      std::snprintf(valBuf, sizeof(valBuf), "%6.2f", rs->azimuths[col]);
    } else if (llg) {
      std::snprintf(valBuf, sizeof(valBuf), "%6.2f", llgLonNW + static_cast<double>(col) * llgDLon);
    } else {
      valBuf[0] = '\0';
    }
    dl->AddText(ImVec2(x0 + 3.0f, topMin.y + 2.0f), IM_COL32(0, 0, 0, 255), valBuf);
    dl->AddLine(ImVec2(x1, topMin.y), ImVec2(x1, topMax.y), IM_COL32(0, 0, 0, 180));
  }
  dl->PopClipRect();

  // 3. Left header (range km for RadialSet, latitude deg for LatLonGrid)
  const ImVec2 leftMin(minPt.x, dataMin.y);
  const ImVec2 leftMax(dataMin.x, dataMax.y);
  dl->PushClipRect(leftMin, leftMax, true);
  for (size_t row = firstRow; row < lastRowPlus1; ++row) {
    const float y0 = dataMin.y + static_cast<float>(static_cast<double>(row) * m.cellH - pane.table2D.scrollY);
    const float y1 = y0 + m.cellH;
    dl->AddRectFilled(ImVec2(leftMin.x, y0), ImVec2(leftMax.x, y1), IM_COL32(255, 192, 192, 255));
    if (rs) {
      const size_t irow = numRows - 1 - row;
      const double rngKm = rsDistFirst + static_cast<double>(irow) * rsGateW;
      std::snprintf(valBuf, sizeof(valBuf), "%6.2f", rngKm);
    } else if (llg) {
      std::snprintf(valBuf, sizeof(valBuf), "%6.2f", llgLatNW - static_cast<double>(row) * llgDLat);
    } else {
      valBuf[0] = '\0';
    }
    dl->AddText(ImVec2(leftMin.x + 3.0f, y0 + 2.0f), IM_COL32(0, 0, 0, 255), valBuf);
  }
  dl->PopClipRect();

  // 4. Top-left header intersection (mode indicator + click cycle PIN / CAM / MSE)
  const TableTrackMode dispMode = pane.table2D.trackMode;
  const ImU32 cornerBg = (dispMode == TableTrackMode::Location)
    ? IM_COL32(55, 42, 10, 255)
    : ((dispMode == TableTrackMode::Camera) ? IM_COL32(14, 46, 58, 255) : IM_COL32(0, 0, 0, 255));
  dl->AddRectFilled(minPt, dataMin, cornerBg);
  if (dispMode != TableTrackMode::Mouse) {
    const ImU32 borderCol = (dispMode == TableTrackMode::Location)
      ? IM_COL32(255, 210, 40, 230)
      : IM_COL32(90, 225, 255, 230);
    dl->AddRect(ImVec2(minPt.x + 0.5f, minPt.y + 0.5f),
                ImVec2(dataMin.x - 0.5f, dataMin.y - 0.5f), borderCol);
  }
  const char* modeLbl = (dispMode == TableTrackMode::Location)
    ? "PIN"
    : ((dispMode == TableTrackMode::Camera) ? "CAM" : "MSE");
  const ImVec2 lblSz = ImGui::CalcTextSize(modeLbl);
  const float cw = dataMin.x - minPt.x;
  const float ch = dataMin.y - minPt.y;
  if (cw >= lblSz.x + 2.0f && ch >= lblSz.y) {
    const ImU32 lblCol = (dispMode == TableTrackMode::Location)
      ? IM_COL32(255, 215, 70, 255)
      : ((dispMode == TableTrackMode::Camera)
           ? IM_COL32(90, 225, 255, 255)
           : IM_COL32(150, 155, 165, 200));
    dl->AddText(ImVec2(minPt.x + (cw - lblSz.x) * 0.5f, minPt.y + (ch - lblSz.y) * 0.5f),
                lblCol, modeLbl);
  }
  if (hovered && io.MousePos.x >= minPt.x && io.MousePos.x < dataMin.x &&
      io.MousePos.y >= minPt.y && io.MousePos.y < dataMin.y) {
    const ProductLayer* target = resolvePaneSliceTarget(pane);
    std::string prodNote;
    if (pane.slice.pinProduct) {
      const std::string src = target ? target->sourceName : pane.slice.pinnedSourceName;
      const std::string prod = target ? target->productName : pane.slice.pinnedProductName;
      prodNote = "\nProduct: " + src + " " + myData.getShortName(prod) + " (Pinned)";
    } else if (target) {
      prodNote = "\nProduct: " + target->sourceName + " " +
                 myData.getShortName(target->productName) + " (Following Selected)";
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
  dl->PopClipRect();
}

} // namespace w2sdl
