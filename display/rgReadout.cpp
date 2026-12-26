#include "rgApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace w2sdl
{

namespace
{

struct ReadoutRow
{
  std::string headerLabel;
  std::string valueText;
  std::string suffixText;
  RgColor backColor;
};

std::string buildReadoutHeader(const char* prefix,
                               const ReadoutPrefs& prefs,
                               const ProductReadoutSample& sample,
                               const ReadoutPoint3D& targetPt)
{
  std::string header = prefix;
  const bool eng = prefs.englishUnits;
  auto appendHt = [&](double kmVal, const char* tag) {
    const double v = eng ? (kmVal * 3.280839895013123) : kmVal;
    const char* u = eng ? "Kft" : "km";
    char buf[64];
    std::snprintf(buf, sizeof(buf), " %.1f %s %s", v, u, tag);
    header += buf;
  };
  if (prefs.showHtSurface && sample.hasMslHeight) {
    appendHt(sample.mslHeightKm, "MSL");
  }
  if (prefs.showHtRadar && sample.hasArlHeight) {
    appendHt(sample.arlHeightKm, "ARL");
  }
  if (prefs.showAzRan && sample.hasAzRan) {
    const double rng = eng ? (sample.rangeKm / 1.852) : sample.rangeKm;
    const char* ru = eng ? "nmi" : "km";
    char buf[64];
    std::snprintf(buf, sizeof(buf), " %.1f deg %.2f %s", sample.azDeg, rng, ru);
    header += buf;
  }
  if (prefs.showLatLon) {
    const double ht = eng ? (targetPt.heightKm * 3.280839895013123) : targetPt.heightKm;
    const char* hu = eng ? "Kft" : "km";
    char buf[96];
    std::snprintf(buf, sizeof(buf), " [%5.2f,%6.2f,%6.2f%s]",
                  targetPt.latDeg, targetPt.lonDeg, ht, hu);
    header += buf;
  }
  return header;
}

void drawReadoutBoxAndCrosshair(ImDrawList* dl,
                                const ImVec2& clipMin,
                                const ImVec2& clipMax,
                                const ImVec2& screenPt,
                                const std::vector<ReadoutRow>& rows,
                                const ReadoutPoint3D& targetPt,
                                const ReadoutPrefs& prefs,
                                float bottomRightInsetY = 0.0f)
{
  dl->PushClipRect(clipMin, clipMax, true);

  // Draw crisp 2D crosshair (configurable arm size & color + dark outline for contrast)
  const float cx = std::round(screenPt.x);
  const float cy = std::round(screenPt.y);
  if (prefs.showCrosshair) {
    const float arm = static_cast<float>(std::clamp(prefs.crosshairSizePx, 3, 16));
    const ImU32 xCol = IM_COL32(prefs.crosshairR, prefs.crosshairG, prefs.crosshairB, 255);
    dl->AddLine(ImVec2(cx - arm, cy), ImVec2(cx - 1.0f, cy), IM_COL32(0, 0, 0, 180), 3.0f);
    dl->AddLine(ImVec2(cx + 1.0f, cy), ImVec2(cx + arm, cy), IM_COL32(0, 0, 0, 180), 3.0f);
    dl->AddLine(ImVec2(cx, cy - arm), ImVec2(cx, cy - 1.0f), IM_COL32(0, 0, 0, 180), 3.0f);
    dl->AddLine(ImVec2(cx, cy + 1.0f), ImVec2(cx, cy + arm), IM_COL32(0, 0, 0, 180), 3.0f);
    dl->AddLine(ImVec2(cx - arm, cy), ImVec2(cx - 1.0f, cy), xCol, 1.0f);
    dl->AddLine(ImVec2(cx + 1.0f, cy), ImVec2(cx + arm, cy), xCol, 1.0f);
    dl->AddLine(ImVec2(cx, cy - arm), ImVec2(cx, cy - 1.0f), xCol, 1.0f);
    dl->AddLine(ImVec2(cx, cy + 1.0f), ImVec2(cx, cy + arm), xCol, 1.0f);
  }
  const unsigned char bgA = static_cast<unsigned char>(
    std::clamp(prefs.boxBgOpacity, 0.20f, 1.0f) * 255.0f);
  const ImU32 boxBgCol = IM_COL32(0, 0, 0, bgA);

  constexpr float kPad = 2.0f;
  constexpr float kRowGap = 1.0f;
  constexpr float kColGap = 1.0f;
  constexpr float kIndent = 10.0f;
  constexpr float kOffset = 20.0f;
  const float vpLeft = clipMin.x + 4.0f;
  const float vpTop = clipMin.y + 4.0f;
  const float vpRight = clipMax.x - 4.0f;
  const float vpBottom = clipMax.y - 4.0f;

  auto computeBoxOrigin = [&](float bw, float bh, float& outX, float& outY) {
    const int mode = std::clamp(prefs.placement, 0, 4);
    constexpr float kCornerPad = 6.0f;
    switch (mode) {
      case 1: // Top-Left
        outX = clipMin.x + kCornerPad;
        outY = clipMin.y + kCornerPad;
        break;
      case 2: // Top-Right
        outX = clipMax.x - kCornerPad - bw;
        outY = clipMin.y + kCornerPad;
        break;
      case 3: // Bottom-Left
        outX = clipMin.x + kCornerPad;
        outY = clipMax.y - kCornerPad - bh;
        break;
      case 4: // Bottom-Right
        outX = clipMax.x - kCornerPad - bw;
        outY = clipMax.y - kCornerPad - std::max(0.0f, bottomRightInsetY) - bh;
        break;
      default: // 0: Follow Cursor
        outX = cx + kOffset;
        outY = cy + kOffset;
        break;
    }
    const float maxX = std::max(vpLeft, vpRight - bw);
    const float maxY = std::max(vpTop, vpBottom - bh);
    outX = std::clamp(outX, vpLeft, maxX);
    outY = std::clamp(outY, vpTop, maxY);
  };

  if (!rows.empty()) {
    float curY = 0.0f;
    float maxW = 0.0f;
    std::string lastHeader;
    for (const auto& r : rows) {
      if (lastHeader != r.headerLabel) {
        const ImVec2 hSz = ImGui::CalcTextSize(r.headerLabel.c_str());
        maxW = std::max(maxW, hSz.x + 2.0f * kPad);
        curY += hSz.y + 2.0f * kPad + kRowGap;
        lastHeader = r.headerLabel;
      }
      const ImVec2 vSz = ImGui::CalcTextSize(r.valueText.c_str());
      const ImVec2 sSz = ImGui::CalcTextSize(r.suffixText.c_str());
      const float rowW = kIndent + (vSz.x + 2.0f * kPad) + kColGap + (sSz.x + 2.0f * kPad);
      const float rowH = std::max(vSz.y, sSz.y) + 2.0f * kPad;
      maxW = std::max(maxW, rowW);
      curY += rowH + kRowGap;
    }
    const float totalH = std::max(0.0f, curY - kRowGap);

    float boxX = 0.0f;
    float boxY = 0.0f;
    computeBoxOrigin(maxW, totalH, boxX, boxY);

    float y = boxY;
    lastHeader.clear();
    for (const auto& r : rows) {
      if (lastHeader != r.headerLabel) {
        const ImVec2 hSz = ImGui::CalcTextSize(r.headerLabel.c_str());
        const float hW = hSz.x + 2.0f * kPad;
        const float hH = hSz.y + 2.0f * kPad;
        dl->AddRectFilled(ImVec2(boxX, y), ImVec2(boxX + hW, y + hH), boxBgCol);
        dl->AddText(ImVec2(boxX + kPad, y + kPad), IM_COL32(255, 255, 255, 255), r.headerLabel.c_str());
        y += hH + kRowGap;
        lastHeader = r.headerLabel;
      }

      const ImVec2 vSz = ImGui::CalcTextSize(r.valueText.c_str());
      const ImVec2 sSz = ImGui::CalcTextSize(r.suffixText.c_str());
      const float vW = vSz.x + 2.0f * kPad;
      const float sW = sSz.x + 2.0f * kPad;
      const float rowH = std::max(vSz.y, sSz.y) + 2.0f * kPad;

      const float vx = boxX + kIndent;
      const float sx = vx + vW + kColGap;
      const RgColor con = r.backColor.getContrastingColor();

      dl->AddRectFilled(ImVec2(vx, y), ImVec2(vx + vW, y + rowH),
                        IM_COL32(r.backColor.r, r.backColor.g, r.backColor.b, 255));
      dl->AddText(ImVec2(vx + kPad, y + kPad),
                  IM_COL32(con.r, con.g, con.b, 255), r.valueText.c_str());

      dl->AddRectFilled(ImVec2(sx, y), ImVec2(sx + sW, y + rowH), boxBgCol);
      dl->AddText(ImVec2(sx + kPad, y + kPad),
                  IM_COL32(255, 255, 255, 255), r.suffixText.c_str());

      y += rowH + kRowGap;
    }
  } else {
    char buf[96];
    if (std::abs(targetPt.heightKm) > 1e-3) {
      const double ht = prefs.englishUnits ? (targetPt.heightKm * 3.280839895013123) : targetPt.heightKm;
      const char* hu = prefs.englishUnits ? "Kft" : "km";
      std::snprintf(buf, sizeof(buf), "[%5.2f, %6.2f, %6.2f %s]",
                    targetPt.latDeg, targetPt.lonDeg, ht, hu);
    } else {
      std::snprintf(buf, sizeof(buf), "[%5.2f, %6.2f]",
                    targetPt.latDeg, targetPt.lonDeg);
    }
    const ImVec2 tSz = ImGui::CalcTextSize(buf);
    const float w = tSz.x + 2.0f * kPad;
    const float h = tSz.y + 2.0f * kPad;
    float boxX = 0.0f;
    float boxY = 0.0f;
    computeBoxOrigin(w, h, boxX, boxY);
    dl->AddRectFilled(ImVec2(boxX, boxY), ImVec2(boxX + w, boxY + h), boxBgCol);
    dl->AddText(ImVec2(boxX + kPad, boxY + kPad), IM_COL32(255, 255, 255, 255), buf);
  }

  dl->PopClipRect();
}

} // namespace

void wg_App::drawSingleSampleFloatingReadout(ImDrawList* dl, const ImVec2& clipMin, const ImVec2& clipMax,
                                             const ImVec2& screenPt, const char* prefix,
                                             const ReadoutPoint3D& pt, const ProductReadoutSample& sample)
{
  if (!dl || !pt.valid) return;
  if (screenPt.x < clipMin.x || screenPt.x > clipMax.x ||
      screenPt.y < clipMin.y || screenPt.y > clipMax.y) {
    return;
  }

  std::vector<ReadoutRow> rows;
  if (sample.valid) {
    std::string header = buildReadoutHeader(prefix, myReadoutPrefs, sample, pt);
    std::string suffix;
    if (!sample.isMissing && !sample.units.empty()) {
      suffix += " " + sample.units;
    }
    suffix += " " + sample.shortProductName;
    rows.push_back({std::move(header), sample.valueText, std::move(suffix), sample.backColor});
  }
  drawReadoutBoxAndCrosshair(dl, clipMin, clipMax, screenPt, rows, pt, myReadoutPrefs, 0.0f);
}

void wg_App::drawPaneFloatingReadout(const DisplayPane& pane, ImDrawList* dl,
                                     const ImVec2& imgPos, const ImVec2& imgSize,
                                     double aspect, const ReadoutPoint3D& targetPt,
                                     float bottomRightInsetY)
{
  if (!dl || !targetPt.valid) return;

  const Vec3d projEcef = pane.flatProjection
                         ? latLonHeightToECEF(targetPt.latDeg, targetPt.lonDeg, 0.25)
                         : targetPt.ecef;
  ImVec2 screenPt;
  if (!projectECEFToScreen(pane.camera, aspect, imgPos, imgSize, projEcef, screenPt)) return;
  if (screenPt.x < imgPos.x || screenPt.x > imgPos.x + imgSize.x ||
      screenPt.y < imgPos.y || screenPt.y > imgPos.y + imgSize.y) {
    return;
  }

  std::vector<const ProductLayer*> visibleLayers;
  std::vector<std::string> distinctSources;
  const ProductLayer* selLayer = nullptr;
  if (pane.selectedProductIdx >= 0 && pane.selectedProductIdx < static_cast<int>(pane.products.size())) {
    selLayer = &pane.products[pane.selectedProductIdx];
  }
  for (size_t idx = 0; idx < pane.products.size(); ++idx) {
    const auto& pl = pane.products[idx];
    if (shouldProductShow(pane, idx)) {
      if (std::find(distinctSources.begin(), distinctSources.end(), pl.sourceName) == distinctSources.end()) {
        distinctSources.push_back(pl.sourceName);
      }
    }
    if (!pl.visible || !pl.hasRecord) continue;
    visibleLayers.push_back(&pl);
  }
  if (!selLayer && !visibleLayers.empty()) {
    selLayer = visibleLayers.front();
  }
  const bool onlyOneSource = (distinctSources.size() <= 1);

  std::vector<const ProductLayer*> matchedLayers;
  if (selLayer) {
    for (const ProductLayer* pl : visibleLayers) {
      if (myReadoutPrefs.displayMode == 0) {
        if (pl->sourceName == selLayer->sourceName && pl->productName == selLayer->productName) {
          matchedLayers.push_back(pl);
        }
      } else if (myReadoutPrefs.displayMode == 1) {
        if (pl->sourceName == selLayer->sourceName) {
          matchedLayers.push_back(pl);
        }
      } else {
        matchedLayers.push_back(pl);
      }
    }
    std::stable_sort(matchedLayers.begin(), matchedLayers.end(),
                     [&](const ProductLayer* a, const ProductLayer* b) {
                       if (a == selLayer) return true;
                       if (b == selLayer) return false;
                       const bool aSame = (a->sourceName == selLayer->sourceName);
                       const bool bSame = (b->sourceName == selLayer->sourceName);
                       if (aSame != bSame) return aSame;
                       if (a->sourceName != b->sourceName) return a->sourceName < b->sourceName;
                       return a->productName < b->productName;
                     });
  }

  std::vector<ReadoutRow> rows;
  if (targetPt.heightKm > 0.01 &&
      pane.slice.supportStatus == SliceSupportStatus::Supported &&
      pane.slice.volume) {
    const SliceProbe& probe = sliceProbeForPane(pane);
    ProductReadoutSample vsSample;
    const std::string dispName = pane.slice.activeDisplayProductName(probe, myReadoutPrefs.englishUnits);
    if (pane.slice.volume->sampleReadout(targetPt.latDeg, targetPt.lonDeg, targetPt.heightKm,
                                         probe.interpolate, dispName, myData, vsSample)) {
      std::string prefixStr = onlyOneSource ? "VS:" : (pane.slice.boundSourceName + " VS:");
      std::string header = buildReadoutHeader(prefixStr.c_str(), myReadoutPrefs, vsSample, targetPt);
      std::string suffix;
      if (!vsSample.isMissing && !vsSample.units.empty()) {
        suffix += " " + vsSample.units;
      }
      suffix += " " + vsSample.shortProductName;
      rows.push_back({std::move(header), std::move(vsSample.valueText), std::move(suffix), vsSample.backColor});
    }
  }

  for (const ProductLayer* pl : matchedLayers) {
    const LoadedProduct* loaded = myData.requestProduct(pl->sourceName, pl->currentRecord);
    if (!loaded) continue;
    ProductReadoutSample sample;
    if (!myData.sampleReadout(*loaded, targetPt.latDeg, targetPt.lonDeg, targetPt.heightKm,
                              sample, pl->heightLayerIdx)) {
      continue;
    }
    const bool is3D = (loaded->data.kind == RgProductData::Kind::LatLonHeightGrid);
    std::string prefixStr = is3D
      ? (onlyOneSource ? "3D:" : (pl->sourceName + " 3D:"))
      : (onlyOneSource ? "PPI:" : (pl->sourceName + " PPI:"));

    std::string header = buildReadoutHeader(prefixStr.c_str(), myReadoutPrefs, sample, targetPt);
    std::string suffix;
    if (!sample.isMissing && !sample.units.empty()) {
      suffix += " " + sample.units;
    }
    suffix += " " + sample.shortProductName;

    rows.push_back({std::move(header), std::move(sample.valueText), std::move(suffix), sample.backColor});
  }

  const ImVec2 imgMax(imgPos.x + imgSize.x, imgPos.y + imgSize.y);
  drawReadoutBoxAndCrosshair(dl, imgPos, imgMax, screenPt, rows, targetPt, myReadoutPrefs,
                             bottomRightInsetY);
}

} // namespace w2sdl
