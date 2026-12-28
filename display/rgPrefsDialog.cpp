#include "rgPrefsDialog.h"
#include "rgApp.h"
#include "rgThemes.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace w2sdl
{

namespace
{

struct PrefPageDesc
{
  wg_PrefsDialog::PageId id;
  const char* group;
  const char* label;
  const char* bannerTitle;
  const char* keywords;
};

constexpr std::array<PrefPageDesc, 11> kPrefPages = {{
  {
    wg_PrefsDialog::PageId::ThemeInterface,
    "APPEARANCE",
    "Theme & Interface",
    "Theme & Dear ImGui Interface",
    "theme ou slate dark classic light scale dpi font size family rounding compact spacing"
  },
  {
    wg_PrefsDialog::PageId::MapViewport,
    "APPEARANCE",
    "Overlays & Viewport",
    "Overlays & Viewport",
    "units english metric overlay font size product opacity active pane border highlight colorkey"
  },
  {
    wg_PrefsDialog::PageId::Toolbar,
    "APPEARANCE",
    "Toolbar",
    "Toolbar",
    "toolbar status text pattern icons buttons format token simtime utc"
  },
  {
    wg_PrefsDialog::PageId::Readout,
    "READOUT & STATUS",
    "Readout",
    "Readout & Crosshair",
    "readout cursor mode single multi pig lat lon azimuth range height msl radar arl crosshair size color tooltip box opacity"
  },
  {
    wg_PrefsDialog::PageId::StatusText,
    "READOUT & STATUS",
    "Status Text",
    "Status Text",
    "status text caption window snapshot pattern format token simtime utc vcp box opacity"
  },
  {
    wg_PrefsDialog::PageId::WindowsNav,
    "WORKFLOW",
    "Windows & Navigation",
    "Windows & Navigation Defaults",
    "new window title bars projection flat 2d 3d globe earth colorkey readout auto update home view latitude longitude zoom wheel speed invert confirm exit close"
  },
  {
    wg_PrefsDialog::PageId::WindowSync,
    "WORKFLOW",
    "Window Sync",
    "Window Synchronization",
    "window grouping sync camera time subtype layer height source cursor readout"
  },
  {
    wg_PrefsDialog::PageId::Looping,
    "WORKFLOW",
    "Looping",
    "Looping Through Data",
    "loop playback frame interval minutes number speed milliseconds dwell rock"
  },
  {
    wg_PrefsDialog::PageId::Snapshots,
    "WORKFLOW",
    "Snapshots",
    "Snapshot Export",
    "snapshot screenshot directory filename pattern substitution custom size width height"
  },
  {
    wg_PrefsDialog::PageId::DataPerformance,
    "SYSTEM",
    "Data & Performance",
    "Data, Polling & Performance",
    "cache ram products color maps clear poll interval refresh slice vslice resolution vsync fps frame rate hud"
  },
  {
    wg_PrefsDialog::PageId::AdvancedLegacy,
    "SYSTEM",
    "Advanced & Legacy",
    "Advanced Diagnostics & Legacy (wg)",
    "debug whine lag seconds legacy wg opengl shaders compression triangles lod octtree 3d height scale volume radialset disk vslice cache directory remote url sourcelist autoopen viewer experimental"
  }
}};

constexpr const char* kLegacyKeywords =
  "legacy wg opengl shaders compression triangles lod octtree 3d height scale volume radialset disk vslice cache directory remote url sourcelist autoopen viewer experimental";

std::string toLowerCopy(const char* s)
{
  std::string out;
  if (!s) return out;
  while (*s) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    ++s;
  }
  return out;
}

bool containsLower(const char* haystack, const std::string& needleLower)
{
  if (needleLower.empty()) return true;
  if (!haystack || !*haystack) return false;
  return toLowerCopy(haystack).find(needleLower) != std::string::npos;
}

bool pageMatchesFilter(const PrefPageDesc& page, const std::string& filterLower)
{
  if (filterLower.empty()) return true;
  return containsLower(page.group, filterLower) ||
         containsLower(page.label, filterLower) ||
         containsLower(page.bannerTitle, filterLower) ||
         containsLower(page.keywords, filterLower);
}

const PrefPageDesc& findPageDesc(wg_PrefsDialog::PageId id)
{
  for (const auto& p : kPrefPages) {
    if (p.id == id) return p;
  }
  return kPrefPages[0];
}

bool inputTextString(const char* label, std::string& val, size_t maxLen = 512)
{
  std::vector<char> buf(std::max<size_t>(maxLen, val.size() + 64), '\0');
  std::snprintf(buf.data(), buf.size(), "%s", val.c_str());
  if (ImGui::InputText(label, buf.data(), buf.size())) {
    val = buf.data();
    return true;
  }
  return false;
}

bool inputIntClamped(const char* label, int& val, int minVal, int maxVal, int step = 1, int stepFast = 10)
{
  int tmp = val;
  if (ImGui::InputInt(label, &tmp, step, stepFast)) {
    val = std::clamp(tmp, minVal, maxVal);
    return true;
  }
  return false;
}

bool inputDoubleClamped(const char* label, double& val, double minVal, double maxVal,
                        double step = 0.5, double stepFast = 5.0, const char* fmt = "%.3f")
{
  double tmp = val;
  if (ImGui::InputDouble(label, &tmp, step, stepFast, fmt)) {
    val = std::clamp(tmp, minVal, maxVal);
    return true;
  }
  return false;
}

bool colorEdit3U8(const char* label, unsigned char& r, unsigned char& g, unsigned char& b)
{
  float col[3] = { r / 255.0f, g / 255.0f, b / 255.0f };
  if (ImGui::ColorEdit3(label, col)) {
    r = static_cast<unsigned char>(std::clamp(col[0] * 255.0f, 0.0f, 255.0f));
    g = static_cast<unsigned char>(std::clamp(col[1] * 255.0f, 0.0f, 255.0f));
    b = static_cast<unsigned char>(std::clamp(col[2] * 255.0f, 0.0f, 255.0f));
    return true;
  }
  return false;
}

void drawSectionHeader(const char* title)
{
  ImGui::Spacing();
  ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", title);
  ImGui::Separator();
  ImGui::Spacing();
}

void drawFormatTokenHelp(float uiScale, bool includeNewline)
{
  drawSectionHeader("Format Token Help");
  struct HelpRow
  {
    const char* token;
    const char* desc;
    bool toolbarOnly;
  };
  static constexpr HelpRow kHelpRows[] = {
    { "%nt",  "Simulation time of window", false },
    { "\\n",  "Add newline in toolbar status", true },
    { "%s",   "Current source name", false },
    { "%t",   "Current product timestamp (index 0)", false },
    { "%p",   "Current product name (index 1)", false },
    { "%e",   "Current elevation (index 2)", false },
    { "%vcp", "VCP of product", false },
    { "%ut",  "UtcTime from index record [YYYY MM/DD HH:MM:SS UTC]", false },
    { "%fu",  "UtcTime from index record YYYY-MM-DD-HH:MM:SS UTC", false },
    { "%dt",  "Delta time from current [ahead/behind]", false }
  };
  const float fmtColW = std::max(
    70.0f * uiScale,
    ImGui::CalcTextSize("Format").x + ImGui::GetStyle().CellPadding.x * 2.0f + 14.0f);
  const float helpTblH = std::max(120.0f * uiScale, ImGui::GetContentRegionAvail().y - 2.0f);
  if (ImGui::BeginTable("##status_help", 2,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                        ImVec2(0.0f, helpTblH))) {
    ImGui::TableSetupColumn("Format", ImGuiTableColumnFlags_WidthFixed, fmtColW);
    ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();
    for (const auto& row : kHelpRows) {
      if (row.toolbarOnly && !includeNewline) continue;
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted(row.token);
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(row.desc);
    }
    ImGui::EndTable();
  }
}

} // namespace

void wg_PrefsDialog::open()
{
  myOpen = true;
  myFocusRequested = true;
}

void wg_PrefsDialog::open(PageId page)
{
  myOpen = true;
  myFocusRequested = true;
  mySelectedPage = page;
  myFilterBuf[0] = '\0';
}

void wg_PrefsDialog::draw(PrefsDialogContext& ctx)
{
  if (!myOpen) return;

  const float uiScale = std::max(std::clamp(ctx.gui.displayScale, 0.75f, 2.0f),
                                 ImGui::GetFontSize() / 14.0f);
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const ImVec2 initSize(std::min(900.0f * uiScale, vp->WorkSize.x * 0.92f),
                        std::min(610.0f * uiScale, vp->WorkSize.y * 0.90f));
  const ImVec2 minSize(std::min(640.0f * uiScale, vp->WorkSize.x * 0.92f),
                       std::min(420.0f * uiScale, vp->WorkSize.y * 0.90f));
  if (myLastLayoutGen == 0) {
    myLastLayoutGen = ctx.uiLayoutGen;
  }
  const bool doRelayout = (ctx.uiLayoutGen != 0 && myLastLayoutGen != ctx.uiLayoutGen &&
                           !ImGui::IsAnyItemActive());
  ImGui::SetNextWindowSize(initSize, doRelayout ? ImGuiCond_Always : ImGuiCond_Appearing);
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSizeConstraints(minSize, ImVec2(vp->WorkSize.x, vp->WorkSize.y));
  if (myFocusRequested) {
    ImGui::SetNextWindowFocus();
    myFocusRequested = false;
  }

  ImGuiWindowFlags winFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse;
  if (!ImGui::Begin("Edit Preferences", &myOpen, winFlags)) {
    ImGui::End();
    return;
  }

  if (doRelayout) {
    myLastLayoutGen = ctx.uiLayoutGen;
    const ImVec2 curPos = ImGui::GetWindowPos();
    const ImVec2 curSz = ImGui::GetWindowSize();
    const float clampedX = std::clamp(curPos.x, vp->WorkPos.x,
                                      vp->WorkPos.x + std::max(0.0f, vp->WorkSize.x - curSz.x));
    const float clampedY = std::clamp(curPos.y, vp->WorkPos.y,
                                      vp->WorkPos.y + std::max(0.0f, vp->WorkSize.y - curSz.y));
    if (std::abs(clampedX - curPos.x) > 1.0f || std::abs(clampedY - curPos.y) > 1.0f) {
      ImGui::SetWindowPos(ImVec2(clampedX, clampedY));
    }
  }

  const ImGuiStyle& style = ImGui::GetStyle();
  const float footerH = ImGui::GetFrameHeightWithSpacing() + 10.0f;
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float bodyH = std::max(140.0f, avail.y - footerH);

  float longestLblW = 0.0f;
  for (const auto& p : kPrefPages) {
    longestLblW = std::max(longestLblW, ImGui::CalcTextSize(p.label).x);
  }
  const float measuredSidebarW = longestLblW + style.WindowPadding.x * 2.0f +
                                 style.ScrollbarSize + 24.0f;
  const float sidebarW = std::clamp(std::max(210.0f * uiScale, measuredSidebarW),
                                    185.0f, std::max(185.0f, avail.x * 0.36f));

  const std::string filterLower = toLowerCopy(myFilterBuf);
  const bool filterMatchesLegacy = !filterLower.empty() && containsLower(kLegacyKeywords, filterLower);

  // Left flat grouped category sidebar + live filter
  if (ImGui::BeginChild("##pref_tree", ImVec2(sidebarW, bodyH), true)) {
    drawCategorySidebar(uiScale);
  }
  ImGui::EndChild();

  ImGui::SameLine();

  // Right page area
  if (ImGui::BeginChild("##pref_right", ImVec2(0.0f, bodyH), true)) {
    const PrefPageDesc& activeDesc = findPageDesc(mySelectedPage);
    const ImVec2 hdrMin = ImGui::GetCursorScreenPos();
    const float hdrW = ImGui::GetContentRegionAvail().x;
    const float hdrH = ImGui::GetFontSize() + 14.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(hdrMin, ImVec2(hdrMin.x + hdrW, hdrMin.y + hdrH),
                      ImGui::GetColorU32(ImGuiCol_TitleBgActive), style.FrameRounding);
    dl->AddRect(hdrMin, ImVec2(hdrMin.x + hdrW, hdrMin.y + hdrH),
                ImGui::GetColorU32(ImGuiCol_Border), style.FrameRounding);
    dl->AddText(ImVec2(hdrMin.x + 10.0f, hdrMin.y + (hdrH - ImGui::GetFontSize()) * 0.5f),
                ImGui::GetColorU32(ImGuiCol_Text), activeDesc.bannerTitle);
    ImGui::Dummy(ImVec2(hdrW, hdrH + 4.0f));

    if (ImGui::BeginChild("##pref_page_scroll", ImVec2(0.0f, 0.0f), false)) {
      drawActivePage(ctx, filterMatchesLegacy);
    }
    ImGui::EndChild();
  }
  ImGui::EndChild();

  // Bottom footer bar
  ImGui::Separator();
  if (ImGui::Button("Reset Section Defaults")) {
    resetCurrentPageDefaults(ctx);
  }
  const float btnW = std::max(
    110.0f * uiScale,
    ImGui::CalcTextSize("Save Settings").x + style.FramePadding.x * 2.0f + 16.0f);
  const float rightX = ImGui::GetWindowContentRegionMax().x - (btnW * 2.0f + style.ItemSpacing.x);
  if (rightX > ImGui::GetCursorPosX() + 10.0f) {
    ImGui::SameLine(rightX);
  } else {
    ImGui::SameLine();
  }
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.45f, 0.28f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.56f, 0.35f, 1.0f));
  if (ImGui::Button("Save Settings", ImVec2(btnW, 0.0f))) {
    if (ctx.onSaveSettings) ctx.onSaveSettings();
  }
  ImGui::PopStyleColor(2);
  ImGui::SameLine();
  if (ImGui::Button("Close", ImVec2(btnW, 0.0f))) {
    myOpen = false;
  }

  ImGui::End();
}

void wg_PrefsDialog::drawCategorySidebar(float uiScale)
{
  (void)uiScale;
  const ImGuiStyle& st = ImGui::GetStyle();
  const bool hasFilter = (myFilterBuf[0] != '\0');
  const float clearW = hasFilter ? (ImGui::CalcTextSize("X").x + st.FramePadding.x * 2.0f + st.ItemSpacing.x) : 0.0f;
  ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - clearW));
  ImGui::InputTextWithHint("##pref_filter", "Filter settings...", myFilterBuf, sizeof(myFilterBuf));
  const bool filterActive = ImGui::IsItemActive();
  if (hasFilter) {
    ImGui::SameLine();
    if (ImGui::Button("X##pref_filter_clr")) {
      myFilterBuf[0] = '\0';
    }
  }
  ImGui::Spacing();
  ImGui::Separator();

  const std::string filterLower = toLowerCopy(myFilterBuf);
  std::vector<const PrefPageDesc*> visiblePages;
  visiblePages.reserve(kPrefPages.size());
  int selectedVisibleIdx = -1;

  for (const auto& p : kPrefPages) {
    if (pageMatchesFilter(p, filterLower)) {
      if (p.id == mySelectedPage) {
        selectedVisibleIdx = static_cast<int>(visiblePages.size());
      }
      visiblePages.push_back(&p);
    }
  }

  if (visiblePages.empty()) {
    ImGui::Spacing();
    ImGui::TextDisabled("No matching settings.");
    return;
  }

  if (selectedVisibleIdx < 0) {
    selectedVisibleIdx = 0;
    mySelectedPage = visiblePages[0]->id;
  }

  if (filterActive) {
    int delta = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) --delta;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) ++delta;
    if (delta != 0) {
      const int nextIdx = std::clamp(selectedVisibleIdx + delta,
                                     0, static_cast<int>(visiblePages.size()) - 1);
      mySelectedPage = visiblePages[static_cast<size_t>(nextIdx)]->id;
    }
  }

  const char* lastGroup = nullptr;
  for (const PrefPageDesc* p : visiblePages) {
    if (!lastGroup || std::strcmp(lastGroup, p->group) != 0) {
      ImGui::Spacing();
      ImGui::TextDisabled("%s", p->group);
      lastGroup = p->group;
    }

    const bool sel = (mySelectedPage == p->id);
    if (sel) {
      ImGui::SetItemDefaultFocus();
    }
    if (ImGui::Selectable(p->label, sel)) {
      mySelectedPage = p->id;
    }
    if (!filterActive && ImGui::IsItemFocused() && mySelectedPage != p->id) {
      mySelectedPage = p->id;
    }
  }
}

void wg_PrefsDialog::drawLoopPreview(const LoopPrefs& lp)
{
  const float availW = std::max(120.0f, ImGui::GetContentRegionAvail().x - 4.0f);
  const float barH = std::max(22.0f, ImGui::GetFontSize() + 8.0f);
  ImGui::Dummy(ImVec2(availW, barH));
  const ImVec2 pMin = ImGui::GetItemRectMin();
  const ImVec2 pMax = ImGui::GetItemRectMax();
  ImDrawList* dl = ImGui::GetWindowDrawList();

  dl->AddRectFilled(pMin, pMax, IM_COL32(255, 255, 255, 255));

  const int numIntervals = std::max(2, lp.numberOfFrames);
  const int fd = std::max(0, lp.firstDwellSec);
  const int ld = std::max(0, lp.endDwellSec);
  const float sf = static_cast<float>(std::max(50, lp.millisecPerFrame)) / 1000.0f;
  const float totalSec = static_cast<float>(numIntervals) * sf + static_cast<float>(fd + ld);

  float innerW = std::max(1.0f, (pMax.x - pMin.x) - 2.0f);
  float fdW = (fd > 0 && totalSec > 0.0f) ? (static_cast<float>(fd) / totalSec) * innerW : 0.0f;
  float ldW = (ld > 0 && totalSec > 0.0f) ? (static_cast<float>(ld) / totalSec) * innerW : 0.0f;
  float framesW = std::max(1.0f, innerW - fdW - ldW);
  float stepW = framesW / static_cast<float>(numIntervals);

  float x = pMin.x + 1.0f;
  for (int i = 0; i <= numIntervals; ++i) {
    dl->AddLine(ImVec2(std::floor(x), pMin.y), ImVec2(std::floor(x), pMax.y), IM_COL32(0, 0, 0, 255));
    x += stepW;
    if (i == 0 && fdW > 0.5f) {
      dl->AddRectFilled(ImVec2(x, pMin.y + 1.0f), ImVec2(x + fdW, pMax.y - 1.0f), IM_COL32(30, 80, 235, 255));
      dl->AddLine(ImVec2(std::floor(x), pMin.y), ImVec2(std::floor(x), pMax.y), IM_COL32(0, 0, 0, 255));
      x += fdW;
    }
    if (i == numIntervals - 1 && ldW > 0.5f) {
      dl->AddRectFilled(ImVec2(x, pMin.y + 1.0f), ImVec2(x + ldW, pMax.y - 1.0f), IM_COL32(30, 80, 235, 255));
      dl->AddLine(ImVec2(std::floor(x), pMin.y), ImVec2(std::floor(x), pMax.y), IM_COL32(0, 0, 0, 255));
      x += ldW;
    }
  }
  dl->AddRect(pMin, pMax, IM_COL32(0, 0, 0, 255));

  ImGui::TextDisabled("Frames in White, Dwell in Blue");
  ImGui::Text("<--- %.1f seconds to view one loop --->", totalSec);
  ImGui::Text("<--- Loop for %d minutes worth of data --->", (numIntervals - 1) * std::max(1, lp.minPerFrame));
}

void wg_PrefsDialog::drawActivePage(PrefsDialogContext& ctx, bool filterMatchesLegacy)
{
  const float uiScale = std::max(std::clamp(ctx.gui.displayScale, 0.75f, 2.0f),
                                 ImGui::GetFontSize() / 14.0f);
  const float colAvail = ImGui::GetContentRegionAvail().x;

  switch (mySelectedPage) {
    case PageId::ThemeInterface: {
      drawSectionHeader("Theme & Widget Geometry");
      bool changed = false;

      ctx.gui.theme = clampGuiThemeIndex(ctx.gui.theme);
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.52f));
      if (ImGui::Combo("Color Theme", &ctx.gui.theme, guiThemeNames(), guiThemeCount())) {
        changed = true;
      }

      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.52f));
      if (ImGui::SliderFloat("Corner Rounding", &ctx.gui.frameRounding, 0.0f, 8.0f, "%.1f px")) {
        changed = true;
      }

      if (ImGui::Checkbox("Compact Widget Spacing", &ctx.gui.compactLayout)) {
        changed = true;
      }

      drawSectionHeader("Display Scaling & Typography");
      if (!myEditingDisplayScale) {
        myPendingDisplayScale = std::clamp(ctx.gui.displayScale, 0.75f, 2.0f);
      }
      float pct = myPendingDisplayScale * 100.0f;
      ImGui::SetNextItemWidth(std::min(240.0f * uiScale, colAvail * 0.52f));
      if (ImGui::SliderFloat("GUI Display Scale", &pct, 75.0f, 200.0f, "%.0f%%")) {
        myPendingDisplayScale = std::clamp(pct / 100.0f, 0.75f, 2.0f);
        myEditingDisplayScale = true;
      }
      if (ImGui::IsItemActive()) {
        myEditingDisplayScale = true;
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) {
        const float committed = std::clamp(myPendingDisplayScale, 0.75f, 2.0f);
        if (std::abs(committed - ctx.gui.displayScale) > 0.001f) {
          ctx.gui.displayScale = committed;
          changed = true;
        }
        myEditingDisplayScale = false;
      } else if (myEditingDisplayScale && !ImGui::IsItemActive()) {
        myEditingDisplayScale = false;
      }

      static constexpr float kPresets[] = { 0.75f, 1.00f, 1.25f, 1.50f, 1.75f, 2.00f };
      const ImGuiStyle& st = ImGui::GetStyle();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Scale Presets:");
      for (size_t i = 0; i < sizeof(kPresets) / sizeof(kPresets[0]); ++i) {
        char visLbl[16];
        char pLbl[24];
        std::snprintf(visLbl, sizeof(visLbl), "%.0f%%", kPresets[i] * 100.0f);
        std::snprintf(pLbl, sizeof(pLbl), "%s##scl_%zu", visLbl, i);
        const float presetBtnW = ImGui::CalcTextSize(visLbl).x + st.FramePadding.x * 2.0f;
        const float curRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
        const float maxRight = ImGui::GetWindowContentRegionMax().x;
        if (curRight + st.ItemSpacing.x + presetBtnW <= maxRight) {
          ImGui::SameLine();
        }
        const bool active = std::abs(ctx.gui.displayScale - kPresets[i]) < 0.02f;
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImGui::GetStyleColorVec4(active ? ImGuiCol_TabSelected : ImGuiCol_Tab));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImGui::GetStyleColorVec4(ImGuiCol_TabHovered));
        if (ImGui::Button(pLbl)) {
          ctx.gui.displayScale = kPresets[i];
          myPendingDisplayScale = ctx.gui.displayScale;
          myEditingDisplayScale = false;
          changed = true;
        }
        ImGui::PopStyleColor(2);
      }

      ImGui::Spacing();
      ImGui::SetNextItemWidth(std::min(145.0f * uiScale, colAvail * 0.40f));
      if (inputIntClamped("GUI Font Size (px)", ctx.gui.fontSize, 10, 24)) {
        changed = true;
      }
      ImGui::SameLine();
      ImGui::TextDisabled("(= %.1f px)", ImGui::GetFontSize());

      if (!ctx.availableFonts.empty()) {
        int fIdx = std::clamp(ctx.gui.fontFamily, 0, static_cast<int>(ctx.availableFonts.size()) - 1);
        ImGui::SetNextItemWidth(std::min(270.0f * uiScale, colAvail * 0.58f));
        if (ImGui::BeginCombo("GUI Font Family", ctx.availableFonts[fIdx].label.c_str())) {
          for (size_t i = 0; i < ctx.availableFonts.size(); ++i) {
            const bool isSel = (static_cast<int>(i) == fIdx);
            if (ImGui::Selectable(ctx.availableFonts[i].label.c_str(), isSel)) {
              ctx.gui.fontFamily = static_cast<int>(i);
              changed = true;
            }
          }
          ImGui::EndCombo();
        }
      }

      if (changed && ctx.onGuiStyleChanged) {
        ctx.onGuiStyleChanged();
      }
      break;
    }

    case PageId::MapViewport: {
      drawSectionHeader("Units, Overlay Text & Opacity");
      if (ImGui::RadioButton("English (nautical miles, Kft)", ctx.readout.englishUnits)) {
        if (!ctx.readout.englishUnits) {
          ctx.readout.englishUnits = true;
          if (ctx.onUnitsChanged) ctx.onUnitsChanged();
        }
      }
      if (ImGui::RadioButton("Metric (kilometers, meters/sec)", !ctx.readout.englishUnits)) {
        if (ctx.readout.englishUnits) {
          ctx.readout.englishUnits = false;
          if (ctx.onUnitsChanged) ctx.onUnitsChanged();
        }
      }
      ImGui::SetNextItemWidth(150.0f * uiScale);
      inputIntClamped("Overlay Font Size (pixels)", ctx.display.fontSize, 10, 24);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Controls ColorKey labels, status caption, and map overlay text size.");
      }

      float opPct = std::clamp(ctx.display.defaultProductOpacity, 0.1f, 1.0f) * 100.0f;
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.50f));
      if (ImGui::SliderFloat("Default Product Opacity", &opPct, 10.0f, 100.0f, "%.0f%%")) {
        ctx.display.defaultProductOpacity = std::clamp(opPct / 100.0f, 0.1f, 1.0f);
      }

      drawSectionHeader("Active Pane Highlight");
      ImGui::Checkbox("Show Active Pane Border", &ctx.display.showActivePaneBorder);
      ImGui::BeginDisabled(!ctx.display.showActivePaneBorder);
      ImGui::SetNextItemWidth(220.0f * uiScale);
      colorEdit3U8("Active Pane Border Color",
                   ctx.display.activeBorderR, ctx.display.activeBorderG, ctx.display.activeBorderB);
      ImGui::SetNextItemWidth(std::min(180.0f * uiScale, colAvail * 0.45f));
      ImGui::SliderFloat("Active Border Width", &ctx.display.activePaneBorderWidth, 1.0f, 4.0f, "%.1f px");
      ImGui::EndDisabled();

      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Note: Color Key, Status Text, and Readout settings are in Control Panel -> Features -> HUD; Polar Legend, Grid Legend, and Base Map / Earth appearance are in Control Panel -> Features -> Maps/Overlays.");
      ImGui::PopStyleColor();
      break;
    }

    case PageId::Readout: {
      drawSectionHeader("Cursor Data Mode");
      if (ImGui::RadioButton("Show selected source/product only (single)", ctx.readout.displayMode == 0)) {
        ctx.readout.displayMode = 0;
      }
      if (ImGui::RadioButton("Show selected source all products (multi)", ctx.readout.displayMode == 1)) {
        ctx.readout.displayMode = 1;
      }
      if (ImGui::RadioButton("Show every source/product (multi-pig-mode)", ctx.readout.displayMode == 2)) {
        ctx.readout.displayMode = 2;
      }

      drawSectionHeader("Displayed Cursor Fields");
      ImGui::Checkbox("Raw Product Value", &ctx.readout.showRaw);
      ImGui::Checkbox("Latitude / Longitude", &ctx.readout.showLatLon);
      ImGui::Checkbox("Azimuth / Range", &ctx.readout.showAzRan);
      ImGui::Checkbox("Height above MSL", &ctx.readout.showHtSurface);
      ImGui::Checkbox("Height above Radar", &ctx.readout.showHtRadar);

      drawSectionHeader("Crosshair & Tooltip Appearance");
      static const char* kReadoutPlacements[] = {
        "Follow Cursor", "Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right"
      };
      ctx.readout.placement = std::clamp(ctx.readout.placement, 0, 4);
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.50f));
      ImGui::Combo("Placement", &ctx.readout.placement, kReadoutPlacements, 5);

      ImGui::Checkbox("Show Readout Crosshair", &ctx.readout.showCrosshair);
      ImGui::BeginDisabled(!ctx.readout.showCrosshair);
      ImGui::SetNextItemWidth(150.0f * uiScale);
      inputIntClamped("Crosshair Arm Size (px)", ctx.readout.crosshairSizePx, 3, 16);
      ImGui::SetNextItemWidth(220.0f * uiScale);
      colorEdit3U8("Crosshair Color",
                   ctx.readout.crosshairR, ctx.readout.crosshairG, ctx.readout.crosshairB);
      ImGui::EndDisabled();

      float bgOp = std::clamp(ctx.readout.boxBgOpacity, 0.20f, 1.0f);
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.50f));
      if (ImGui::SliderFloat("Box Opacity##prefs_ro_op", &bgOp, 0.20f, 1.0f, "%.2f")) {
        ctx.readout.boxBgOpacity = std::clamp(bgOp, 0.20f, 1.0f);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Shared background box opacity for Readout and Status Text.");
      }
      break;
    }

    case PageId::StatusText: {
      drawSectionHeader("Within Weather Window(s)");
      if (ImGui::RadioButton("Show single line for selected product only", ctx.statusText.type == 1)) {
        ctx.statusText.type = 1;
      }
      if (ImGui::RadioButton("Show a line for each visible product", ctx.statusText.type == 2)) {
        ctx.statusText.type = 2;
      }
      ImGui::SetNextItemWidth(std::min(340.0f * uiScale, colAvail * 0.72f));
      inputTextString("Window Pattern", ctx.statusText.windowPattern, 256);

      ImGui::Checkbox("Use Custom Pattern for Snapshots", &ctx.statusText.overrideSnapshot);
      ImGui::BeginDisabled(!ctx.statusText.overrideSnapshot);
      ImGui::SetNextItemWidth(std::min(340.0f * uiScale, colAvail * 0.72f));
      inputTextString("Snapshot Pattern", ctx.statusText.snapshotPattern, 256);
      ImGui::EndDisabled();

      float bgOp = std::clamp(ctx.readout.boxBgOpacity, 0.20f, 1.0f);
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.50f));
      if (ImGui::SliderFloat("Box Opacity##prefs_st_op", &bgOp, 0.20f, 1.0f, "%.2f")) {
        ctx.readout.boxBgOpacity = std::clamp(bgOp, 0.20f, 1.0f);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Shared background box opacity for Readout and Status Text.");
      }

      drawFormatTokenHelp(uiScale, false);
      break;
    }

    case PageId::Toolbar: {
      drawSectionHeader("Toolbar Status Text");
      ImGui::SetNextItemWidth(std::min(340.0f * uiScale, colAvail * 0.72f));
      inputTextString("Toolbar Pattern", ctx.statusText.toolbarPattern, 256);

      drawFormatTokenHelp(uiScale, true);
      break;
    }

    case PageId::WindowsNav: {
      drawSectionHeader("New Window Defaults");
      ImGui::Checkbox("Show Window Title Bars by Default", &ctx.display.showTitleViews);
      ImGui::SameLine();
      if (ImGui::Button("Apply to All Open Windows")) {
        if (ctx.onApplyTitleBarsToAllPanes) ctx.onApplyTitleBarsToAllPanes(ctx.display.showTitleViews);
      }

      int projMode = ctx.display.defaultFlatProjection ? 0 : 1;
      static const char* kProjModes[] = { "Flat 2D Projection", "3D Spherical Globe" };
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.50f));
      if (ImGui::Combo("Default Projection", &projMode, kProjModes, 2)) {
        ctx.display.defaultFlatProjection = (projMode == 0);
      }
      ImGui::Checkbox("Show Earth Basemap by Default", &ctx.display.defaultShowEarth);
      ImGui::Checkbox("Show ColorKey Bar by Default", &ctx.display.defaultShowColorKey);
      ImGui::Checkbox("Show Readout by Default", &ctx.display.defaultShowReadout);
      ImGui::Checkbox("Enable Auto-Update by Default", &ctx.display.defaultAutoUpdate);

      drawSectionHeader("Default Home View");
      ImGui::SetNextItemWidth(165.0f * uiScale);
      inputDoubleClamped("Default Latitude (deg)", ctx.display.defaultHomeLat, -89.0, 89.0, 0.5, 5.0);
      ImGui::SetNextItemWidth(165.0f * uiScale);
      inputDoubleClamped("Default Longitude (deg)", ctx.display.defaultHomeLon, -180.0, 180.0, 0.5, 5.0);
      ImGui::SetNextItemWidth(165.0f * uiScale);
      inputDoubleClamped("Default View Height (km)", ctx.display.defaultHomeHeightKm, 10.0, 25000.0, 50.0, 250.0, "%.1f");
      if (ImGui::Button("Use Active Window")) {
        if (ctx.onUseActiveWindowAsHome) ctx.onUseActiveWindowAsHome();
      }
      ImGui::SameLine();
      if (ImGui::Button("Go to Home View")) {
        if (ctx.onApplyHomeToActiveWindow) ctx.onApplyHomeToActiveWindow();
      }

      drawSectionHeader("Navigation & Application");
      ImGui::SetNextItemWidth(std::min(220.0f * uiScale, colAvail * 0.50f));
      ImGui::SliderFloat("Mouse Wheel Zoom Speed", &ctx.display.zoomWheelSpeed, 0.25f, 3.0f, "%.2fx");
      ImGui::Checkbox("Invert Mouse Wheel Zoom", &ctx.display.invertZoomWheel);
      if (!ctx.isWebPlatform) {
        ImGui::Checkbox("Confirm Before Closing Application", &ctx.gui.confirmOnExit);
      }
      break;
    }

    case PageId::WindowSync: {
      drawSectionHeader("Window Synchronization");

      static const char* kCamModes[] = {
        "Off",
        "Full Camera",
        "Lat/Lon",
        "Height",
        "Lat/Lon/Ht"
      };
      static const char* kSubModes[] = {
        "Off",
        "Same Source",
        "All Sources"
      };

      ImGuiTableFlags tf = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
      if (ImGui::BeginTable("##sync_grp_table", 5, tf)) {
        ImGui::TableSetupColumn("Group", ImGuiTableColumnFlags_WidthStretch, 1.35f);
        ImGui::TableSetupColumn("Camera", ImGuiTableColumnFlags_WidthStretch, 1.10f);
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 50.0f * uiScale);
        ImGui::TableSetupColumn("Subtype / Layer", ImGuiTableColumnFlags_WidthStretch, 1.05f);
        ImGui::TableSetupColumn("Cursor", ImGuiTableColumnFlags_WidthFixed, 56.0f * uiScale);
        ImGui::TableHeadersRow();

        for (int g = 0; g < 10; ++g) {
          SyncGroupPrefs& sg = ctx.syncGroups[g];
          ImGui::TableNextRow();
          ImGui::PushID(g);

          std::string members;
          for (const auto& p : ctx.panes) {
            if (p.open && p.syncGroup == g) {
              if (!members.empty()) members += ", ";
              members += p.title;
            }
          }
          char gLabel[96];
          if (members.empty()) {
            std::snprintf(gLabel, sizeof(gLabel), "Group %c", static_cast<char>('A' + g));
          } else {
            std::snprintf(gLabel, sizeof(gLabel), "Group %c [%s]", static_cast<char>('A' + g), members.c_str());
          }

          ImGui::TableSetColumnIndex(0);
          ImGui::AlignTextToFramePadding();
          ImGui::TextUnformatted(gLabel);

          ImGui::TableSetColumnIndex(1);
          sg.howToSyncCamera = std::clamp(sg.howToSyncCamera, 0, 4);
          ImGui::SetNextItemWidth(-FLT_MIN);
          ImGui::Combo("##cam", &sg.howToSyncCamera, kCamModes, 5);
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Off: independent cameras\n"
                              "Full Camera: pan, zoom, tilt, rotation, and projection\n"
                              "Lat/Lon: pan only\n"
                              "Height: zoom only\n"
                              "Lat/Lon/Ht: pan and zoom with independent 3D tilt/rotation");
          }

          ImGui::TableSetColumnIndex(2);
          ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                               std::max(0.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight()) * 0.5f));
          ImGui::Checkbox("##tm", &sg.syncTime);
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Sync displayed product time (and Time-Height subtime) across windows in this group.");
          }

          ImGui::TableSetColumnIndex(3);
          int subMode = sg.syncSources ? 2 : (sg.syncSubtype ? 1 : 0);
          ImGui::SetNextItemWidth(-FLT_MIN);
          if (ImGui::Combo("##sub", &subMode, kSubModes, 3)) {
            sg.syncSubtype = (subMode == 1);
            sg.syncSources = (subMode == 2);
          }
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Sync selected tilt/subtype and 3D LatLonHeightGrid height layer across windows in this group.");
          }

          ImGui::TableSetColumnIndex(4);
          ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                               std::max(0.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight()) * 0.5f));
          ImGui::Checkbox("##cur", &sg.syncCursor);
          if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Share hover readout location and 2D Table Mouse-mode tracking across windows in this group.");
          }

          ImGui::PopID();
        }
        ImGui::EndTable();
      }

      ImGui::Spacing();
      ImGui::PushTextWrapPos(0.0f);
      ImGui::TextDisabled("Assign windows via right-click -> Set Group. Vertical Slice is shared across all windows.");
      ImGui::PopTextWrapPos();
      break;
    }

    case PageId::Looping: {
      drawSectionHeader("Preview");
      drawLoopPreview(ctx.loop);

      drawSectionHeader("Data");
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("Frame Interval (minutes per frame)", ctx.loop.minPerFrame, 1, 100);
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("Number of Frames", ctx.loop.numberOfFrames, 2, 100);

      drawSectionHeader("Speed");
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("Frame display time (milliseconds)", ctx.loop.millisecPerFrame, 50, 3000, 50, 250);
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("First frame dwell (seconds)", ctx.loop.firstDwellSec, 0, 25);
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("Last frame dwell (seconds)", ctx.loop.endDwellSec, 0, 25);

      drawSectionHeader("Options");
      bool rock = (ctx.loop.type != 0);
      if (ImGui::Checkbox("Rock Loop", &rock)) {
        ctx.loop.type = rock ? 1 : 0;
      }
      break;
    }

    case PageId::Snapshots: {
      drawSectionHeader("Output Location");
      if (ctx.isWebPlatform) {
        ImGui::TextDisabled("Web builds trigger a browser PNG download using the filename pattern below.");
      } else {
        ImGui::SetNextItemWidth(std::min(320.0f * uiScale, colAvail * 0.68f));
        inputTextString("Directory", ctx.snapshot.directory, 512);
        if (ImGui::IsItemHovered()) {
          ImGui::SetTooltip("Leave blank to use current working directory (%s)", ctx.currentWorkingDir.c_str());
        }
      }
      ImGui::SetNextItemWidth(std::min(260.0f * uiScale, colAvail * 0.60f));
      inputTextString("Filename", ctx.snapshot.filenamePattern, 256);
      ImGui::SameLine();
      if (ImGui::Button("Help##snap_help")) {
        myShowSnapshotHelp = !myShowSnapshotHelp;
      }
      if (myShowSnapshotHelp) {
        ImGui::Indent();
        ImGui::TextDisabled("Substitution Codes: %%n = Window Name, %%t = Time, %%p = Product, %%s = Subtype, %%c = Counter");
        ImGui::Unindent();
      }

      drawSectionHeader("Dimensions");
      ImGui::Checkbox("Use Custom Size for Snapshots", &ctx.snapshot.customSize);
      ImGui::BeginDisabled(!ctx.snapshot.customSize);
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("Width (pixels)", ctx.snapshot.width, 100, 8192, 10, 100);
      ImGui::SetNextItemWidth(160.0f * uiScale);
      inputIntClamped("Height (pixels)", ctx.snapshot.height, 100, 8192, 10, 100);
      ImGui::EndDisabled();
      break;
    }

    case PageId::DataPerformance: {
      drawSectionHeader("RAM Product & Color Map Cache");
      ImGui::SetNextItemWidth(160.0f * uiScale);
      if (inputIntClamped("Maximum Products to Cache", ctx.cache.productCacheSize, 0, 1000)) {
        if (ctx.onProductCacheSizeChanged) ctx.onProductCacheSizeChanged(ctx.cache.productCacheSize);
      }
      ImGui::SameLine();
      ImGui::TextDisabled("(active: %zu / %zu)", ctx.cacheUsed, ctx.cacheCapacity);

      if (ImGui::Button("Clear Products")) {
        if (ctx.onClearProductCache) ctx.onClearProductCache();
      }
      ImGui::SameLine();
      if (ImGui::Button("Clear Color Maps")) {
        if (ctx.onClearColorMaps) ctx.onClearColorMaps();
      }

      drawSectionHeader("Polling & 2D Slice Resolution");
      ImGui::SetNextItemWidth(std::min(200.0f * uiScale, colAvail * 0.48f));
      float pollTmp = std::clamp(ctx.gui.sourcePollIntervalSec, 0.5f, 300.0f);
      if (ImGui::InputFloat("Source Poll Interval (sec)", &pollTmp, 1.0f, 5.0f, "%.1f")) {
        ctx.gui.sourcePollIntervalSec = std::clamp(pollTmp, 0.5f, 300.0f);
        if (ctx.onPollIntervalChanged) ctx.onPollIntervalChanged(ctx.gui.sourcePollIntervalSec);
      }
      ImGui::SetNextItemWidth(150.0f * uiScale);
      if (inputIntClamped("2D Slice / VSlice Sample Grid (n*n)", ctx.dataRes.sliceMinResolution, 1, 200)) {
        if (ctx.onVSliceResChanged) ctx.onVSliceResChanged();
      }

      drawSectionHeader("Rendering & Performance HUD");
      if (ctx.isWebPlatform) {
        ImGui::BeginDisabled();
        bool browserVsync = true;
        ImGui::Checkbox("Enable VSync (browser-managed)", &browserVsync);
        ImGui::EndDisabled();
      } else {
        if (ImGui::Checkbox("Enable VSync (limit FPS to monitor refresh)", &ctx.display.vsync)) {
          if (ctx.onVsyncChanged) ctx.onVsyncChanged(ctx.display.vsync);
        }
      }
      ImGui::Checkbox("Show FPS / Frame-Time Overlay", &ctx.gui.showFpsOverlay);
      break;
    }

    case PageId::AdvancedLegacy: {
      drawSectionHeader("Diagnostics");
      ImGui::Checkbox("Whine on excessive main loop lag", &ctx.debug.whineOnLag);
      ImGui::BeginDisabled(!ctx.debug.whineOnLag);
      ImGui::SetNextItemWidth(150.0f * uiScale);
      inputIntClamped("Number of seconds before whine", ctx.debug.whineAfterSeconds, 0, 100);
      ImGui::EndDisabled();

      ImGui::Spacing();
      if (filterMatchesLegacy) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
      }
      if (ImGui::CollapsingHeader("Legacy wg Compatibility (preserved in ~/.wgpref)")) {
        ImGui::TextWrapped(
          "These flags are preserved in ~/.wgpref for compatibility with legacy GTK wg/wxDisplay. "
          "rgui always renders via Sokol GFX OpenGL 3.3 Core / WebGL2 shaders.");
        ImGui::Spacing();

        drawSectionHeader("Legacy OpenGL Pipeline Flags");
        ImGui::Checkbox("Use Projection Shaders (OpenGL 2.0+)", &ctx.display.openglUseShaders);
        ImGui::Checkbox("Use Texture Compression (lossy, 4-to-1 memory)", &ctx.display.openglUseCompression);
        ImGui::Checkbox("Use Triangles over Textures (Readout accuracy vs speed)", &ctx.display.openglUseTriangles);
        ImGui::Checkbox("Use Level-of-Detail Culling (Octtree)", &ctx.display.useLodForIcons);

        drawSectionHeader("Legacy 3D, RadialSet & Disk Cache");
        ImGui::SetNextItemWidth(150.0f * uiScale);
        inputIntClamped("3D Vertical Height Scale", ctx.display.heightScale, 1, 20);
        ImGui::SetItemTooltip("Vertical exaggeration factor for 3D layers, VSlice curtains, CAPPI planes, and radar beams (1 = true scale).");
        ImGui::SetNextItemWidth(150.0f * uiScale);
        inputIntClamped("Final 3D Volume GPU Grid (n*n*n)", ctx.dataRes.volumeSampleGridRes, 1, 100);
        ImGui::SetNextItemWidth(150.0f * uiScale);
        inputIntClamped("Volume Drag Downsample To", ctx.dataRes.volumeDragRes, 1, 20);
        ImGui::SetNextItemWidth(150.0f * uiScale);
        inputIntClamped("Radial Set Accuracy (radials/deg)", ctx.dataRes.radialSetRadialsPerDeg, 1, 15);
        ImGui::SetNextItemWidth(160.0f * uiScale);
        inputIntClamped("Max Cross-Sections to Cache", ctx.cache.vsliceCacheSize, 0, 1000);

        ImGui::SetNextItemWidth(std::min(280.0f * uiScale, colAvail * 0.62f));
        inputTextString("Disk Cache Directory", ctx.cache.cacheDirectory, 512);
        ImGui::SameLine();
        if (ImGui::Button("Reset##cache_dir")) {
          ctx.cache.cacheDirectory.clear();
        }
        if (ctx.cache.cacheDirectory.empty()) {
          const char* tmpDir = ctx.defaultTempDir.empty() ? "/tmp" : ctx.defaultTempDir.c_str();
          ImGui::TextDisabled("Using system default: %s", tmpDir);
        }
        ImGui::SetNextItemWidth(160.0f * uiScale);
        inputIntClamped("Disk Space Allowed (MB)", ctx.cache.maxDiskMegs, 1, 10000, 5, 50);

        drawSectionHeader("Legacy Paths, External Viewer & Experimental");
        ImGui::SetNextItemWidth(std::min(340.0f * uiScale, colAvail * 0.72f));
        inputTextString("Remote Source List URL", ctx.paths.remoteSourceListUrl, 512);
        ImGui::Checkbox("Auto-open Snapshot in External Viewer", &ctx.snapshot.autoOpen);
        ImGui::SetNextItemWidth(220.0f * uiScale);
        inputTextString("Viewer Program", ctx.snapshot.viewerProgram, 128);
        ImGui::Checkbox("Enable experimental features (requires restart)", &ctx.debug.experimentalFeatures);
      }
      break;
    }
  }
}

void wg_PrefsDialog::resetCurrentPageDefaults(PrefsDialogContext& ctx)
{
  switch (mySelectedPage) {
    case PageId::ThemeInterface: {
      const bool prevConfirm = ctx.gui.confirmOnExit;
      const bool prevFps = ctx.gui.showFpsOverlay;
      const float prevPoll = ctx.gui.sourcePollIntervalSec;
      ctx.gui = GuiPrefs{};
      ctx.gui.confirmOnExit = prevConfirm;
      ctx.gui.showFpsOverlay = prevFps;
      ctx.gui.sourcePollIntervalSec = prevPoll;
      myEditingDisplayScale = false;
      myPendingDisplayScale = ctx.gui.displayScale;
      if (ctx.onGuiStyleChanged) ctx.onGuiStyleChanged();
      break;
    }
    case PageId::MapViewport: {
      if (!ctx.readout.englishUnits) {
        ctx.readout.englishUnits = true;
        if (ctx.onUnitsChanged) ctx.onUnitsChanged();
      }
      const DisplayPrefs defD;
      ctx.display.fontSize = defD.fontSize;
      ctx.display.defaultProductOpacity = defD.defaultProductOpacity;
      ctx.display.showActivePaneBorder = defD.showActivePaneBorder;
      ctx.display.activeBorderR = defD.activeBorderR;
      ctx.display.activeBorderG = defD.activeBorderG;
      ctx.display.activeBorderB = defD.activeBorderB;
      ctx.display.activePaneBorderWidth = defD.activePaneBorderWidth;
      break;
    }
    case PageId::Readout: {
      const bool prevUnits = ctx.readout.englishUnits;
      ctx.readout = ReadoutPrefs{};
      ctx.readout.englishUnits = prevUnits;
      break;
    }
    case PageId::StatusText: {
      const StatusTextPrefs defS;
      ctx.statusText.type = defS.type;
      ctx.statusText.windowPattern = defS.windowPattern;
      ctx.statusText.overrideSnapshot = defS.overrideSnapshot;
      ctx.statusText.snapshotPattern = defS.snapshotPattern;
      ctx.readout.boxBgOpacity = ReadoutPrefs{}.boxBgOpacity;
      break;
    }
    case PageId::Toolbar:
      ctx.statusText.toolbarPattern = StatusTextPrefs{}.toolbarPattern;
      break;
    case PageId::WindowsNav: {
      const DisplayPrefs defD;
      ctx.display.showTitleViews = defD.showTitleViews;
      ctx.display.defaultFlatProjection = defD.defaultFlatProjection;
      ctx.display.defaultShowEarth = defD.defaultShowEarth;
      ctx.display.defaultShowColorKey = defD.defaultShowColorKey;
      ctx.display.defaultShowReadout = defD.defaultShowReadout;
      ctx.display.defaultAutoUpdate = defD.defaultAutoUpdate;
      ctx.display.defaultHomeLat = defD.defaultHomeLat;
      ctx.display.defaultHomeLon = defD.defaultHomeLon;
      ctx.display.defaultHomeHeightKm = defD.defaultHomeHeightKm;
      ctx.display.zoomWheelSpeed = defD.zoomWheelSpeed;
      ctx.display.invertZoomWheel = defD.invertZoomWheel;
      ctx.gui.confirmOnExit = GuiPrefs{}.confirmOnExit;
      break;
    }
    case PageId::WindowSync:
      for (auto& sg : ctx.syncGroups) sg = SyncGroupPrefs{};
      break;
    case PageId::Looping:
      ctx.loop = LoopPrefs{};
      break;
    case PageId::Snapshots: {
      const bool prevAuto = ctx.snapshot.autoOpen;
      const std::string prevProg = ctx.snapshot.viewerProgram;
      ctx.snapshot = SnapshotPrefs{};
      ctx.snapshot.autoOpen = prevAuto;
      ctx.snapshot.viewerProgram = prevProg;
      break;
    }
    case PageId::DataPerformance: {
      const CachePrefs defC;
      ctx.cache.productCacheSize = defC.productCacheSize;
      if (ctx.onProductCacheSizeChanged) ctx.onProductCacheSizeChanged(ctx.cache.productCacheSize);

      ctx.gui.sourcePollIntervalSec = GuiPrefs{}.sourcePollIntervalSec;
      if (ctx.onPollIntervalChanged) ctx.onPollIntervalChanged(ctx.gui.sourcePollIntervalSec);

      ctx.dataRes.sliceMinResolution = DataResPrefs{}.sliceMinResolution;
      if (ctx.onVSliceResChanged) ctx.onVSliceResChanged();

      ctx.display.vsync = DisplayPrefs{}.vsync;
      if (ctx.onVsyncChanged) ctx.onVsyncChanged(ctx.display.vsync);

      ctx.gui.showFpsOverlay = GuiPrefs{}.showFpsOverlay;
      break;
    }
    case PageId::AdvancedLegacy: {
      ctx.debug = DebugPrefs{};
      const DisplayPrefs defD;
      ctx.display.openglUseShaders = defD.openglUseShaders;
      ctx.display.openglUseCompression = defD.openglUseCompression;
      ctx.display.openglUseTriangles = defD.openglUseTriangles;
      ctx.display.useLodForIcons = defD.useLodForIcons;
      ctx.display.heightScale = defD.heightScale;

      const DataResPrefs defR;
      ctx.dataRes.volumeSampleGridRes = defR.volumeSampleGridRes;
      ctx.dataRes.volumeDragRes = defR.volumeDragRes;
      ctx.dataRes.radialSetRadialsPerDeg = defR.radialSetRadialsPerDeg;

      const CachePrefs defC;
      ctx.cache.vsliceCacheSize = defC.vsliceCacheSize;
      ctx.cache.cacheDirectory = defC.cacheDirectory;
      ctx.cache.maxDiskMegs = defC.maxDiskMegs;

      ctx.paths = PathPrefs{};
      const SnapshotPrefs defS;
      ctx.snapshot.autoOpen = defS.autoOpen;
      ctx.snapshot.viewerProgram = defS.viewerProgram;
      break;
    }
  }
}

} // namespace w2sdl
