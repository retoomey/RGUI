#include "rgAboutDialog.h"

#include "imgui.h"
#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#else
#include <GL/gl.h>
#endif
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace w2sdl
{

namespace
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

double wrapAngle2Pi(double a)
{
  a = std::fmod(a, kTwoPi);
  if (a < 0.0) a += kTwoPi;
  return a;
}

bool anglePassedCW(double prevA, double curA, double targetA)
{
  prevA = wrapAngle2Pi(prevA);
  curA = wrapAngle2Pi(curA);
  targetA = wrapAngle2Pi(targetA);
  if (prevA <= curA) {
    return targetA >= prevA && targetA <= curA;
  }
  return targetA >= prevA || targetA <= curA;
}

std::string safeGlString(GLenum name)
{
  const GLubyte* s = glGetString(name);
  return s ? reinterpret_cast<const char*>(s) : "Unknown";
}

ImU32 dbzColor(float dbz, float glow)
{
  const float alphaScale = std::clamp(0.45f + 0.55f * glow, 0.30f, 1.0f);
  int r = 60, g = 220, b = 90;
  if (dbz >= 62.0f) {
    r = 245; g = 75; b = 235;
  } else if (dbz >= 52.0f) {
    r = 240; g = 45; b = 45;
  } else if (dbz >= 44.0f) {
    r = 250; g = 145; b = 30;
  } else if (dbz >= 35.0f) {
    r = 245; g = 230; b = 45;
  } else {
    r = 45; g = 205; b = 75;
  }
  const int a = static_cast<int>(std::round(220.0f * alphaScale));
  return IM_COL32(r, g, b, a);
}

struct CreditLine
{
  const char* text;
  bool heading;
  bool accent;
};

#ifdef __EMSCRIPTEN__
constexpr const char* kAboutBadgeLabel = "rgui  WebGL2";
constexpr const char* kAboutGlChipLabel = "WebGL2 / GLES3";
constexpr const char* kAboutSokolStackLabel = "Sokol GFX (WebGL2 / GLES3)";
#else
constexpr const char* kAboutBadgeLabel = "rgui  GL3.3";
constexpr const char* kAboutGlChipLabel = "GL 3.3 Core";
constexpr const char* kAboutSokolStackLabel = "Sokol GFX (OpenGL 3.3 Core)";
#endif

constexpr CreditLine kCredits[] = {
  { "--- The RGUI Project ---", true, true },
  { "", false, false },
  { "RAPIO Graphical User Interface (RGUI)", true, false },
  { "", false, false },
  { "Developed by", false, true },
  { "NOAA / National Severe Storms Laboratory (NSSL)", false, false },
  { "Cooperative Institute for Severe and High-Impact Weather (CIWRO)", false, false },
  { "Applied Computing for the Meteorological Enterprise (ACME)", false, false },
  { "University of Oklahoma", false, false },
  { "", false, false },
  { "Modern C++17 Graphics & UI Stack", false, true },
  { "SDL2 Windowing & Input", false, false },
  { kAboutSokolStackLabel, false, false },
  { "Dear ImGui (Docking Branch)", false, false },
  { "RAPIO/MRMS Data & Radar Libraries", false, false },
  { "", false, false },
  { "Legacy Inspiration: WG, FSI and WG2 WDSSII Displays", false, false },
  { "Tip: Click anywhere on the radar scope to spawn a storm cell!", false, true },
};

void aboutScaleAndWidth(float& outS, float& outW)
{
  const float rawS = std::clamp(ImGui::GetFontSize() / 14.0f, 0.85f, 1.55f);
  const float maxW = std::max(360.0f, ImGui::GetMainViewport()->WorkSize.x * 0.88f);
  outW = std::min(630.0f * rawS, maxW);
  outS = outW / 630.0f;
}

} // namespace

wg_AboutDialog::wg_AboutDialog()
{
  resetAnimation();
}

void wg_AboutDialog::open()
{
  myRequestOpen = true;
  myIsOpen = true;
  querySysInfoIfNeeded();
}

void wg_AboutDialog::resetAnimation()
{
  myAnimTimeSec = 0.0;
  mySweepAngleRad = 0.72;
  myPrevSweepAngleRad = mySweepAngleRad;
  myCreditsScrollPx = 0.0f;
  myPings.clear();
  seedDefaultStorms();
}

void wg_AboutDialog::seedDefaultStorms()
{
  myCells.clear();
  // Primary supercell inspired by May 3, 1999 KTLX tornado outbreak (southwest quadrant)
  RadarCell mainCell;
  mainCell.x = -0.28f;
  mainCell.y = 0.24f;
  mainCell.radiusNorm = 0.23f;
  mainCell.peakDbz = 66.0f;
  mainCell.vx = 0.018f;
  mainCell.vy = -0.015f;
  mainCell.phosphorGlow = 0.92f;
  mainCell.hasHook = true;
  mainCell.userSpawned = false;
  myCells.push_back(mainCell);

  // Flanking convective cells
  RadarCell northCell;
  northCell.x = 0.16f;
  northCell.y = -0.36f;
  northCell.radiusNorm = 0.17f;
  northCell.peakDbz = 56.0f;
  northCell.vx = 0.015f;
  northCell.vy = -0.011f;
  northCell.phosphorGlow = 0.75f;
  myCells.push_back(northCell);

  RadarCell eastCell;
  eastCell.x = 0.44f;
  eastCell.y = 0.08f;
  eastCell.radiusNorm = 0.14f;
  eastCell.peakDbz = 48.0f;
  eastCell.vx = 0.012f;
  eastCell.vy = -0.014f;
  eastCell.phosphorGlow = 0.65f;
  myCells.push_back(eastCell);

  RadarCell trailCell;
  trailCell.x = -0.52f;
  trailCell.y = 0.46f;
  trailCell.radiusNorm = 0.13f;
  trailCell.peakDbz = 42.0f;
  trailCell.vx = 0.020f;
  trailCell.vy = -0.016f;
  trailCell.phosphorGlow = 0.55f;
  myCells.push_back(trailCell);
}

void wg_AboutDialog::spawnStormNorm(float nx, float ny, float peakDbz, bool userSpawned)
{
  const float dist = std::sqrt(nx * nx + ny * ny);
  if (dist > 0.85f) {
    const float s = 0.85f / dist;
    nx *= s;
    ny *= s;
  }

  if (myCells.size() >= kMaxRadarCells) {
    auto it = std::find_if(myCells.begin(), myCells.end(), [](const RadarCell& c) {
      return c.userSpawned;
    });
    if (it != myCells.end()) {
      myCells.erase(it);
    } else {
      myCells.erase(myCells.begin());
    }
  }

  RadarCell cell;
  cell.x = nx;
  cell.y = ny;
  cell.radiusNorm = (peakDbz >= 58.0f) ? 0.18f : 0.14f;
  cell.peakDbz = peakDbz;
  cell.vx = 0.016f;
  cell.vy = -0.013f;
  cell.phosphorGlow = 1.0f;
  cell.hasHook = (peakDbz >= 60.0f);
  cell.userSpawned = userSpawned;
  myCells.push_back(cell);

  PingRing ping;
  ping.x = nx;
  ping.y = ny;
  ping.radiusPx = 4.0f;
  ping.alpha = 1.0f;
  myPings.push_back(ping);
}

void wg_AboutDialog::querySysInfoIfNeeded()
{
  if (mySysInfo.queried) return;
  mySysInfo.queried = true;

  mySysInfo.glVendor = safeGlString(GL_VENDOR);
  mySysInfo.glRenderer = safeGlString(GL_RENDERER);
  mySysInfo.glVersion = safeGlString(GL_VERSION);
  mySysInfo.glslVersion = safeGlString(GL_SHADING_LANGUAGE_VERSION);

  SDL_version compiled{};
  SDL_version linked{};
  SDL_VERSION(&compiled);
  SDL_GetVersion(&linked);
  char sdlBuf[96];
  std::snprintf(sdlBuf, sizeof(sdlBuf), "%d.%d.%d (compiled %d.%d.%d)",
                linked.major, linked.minor, linked.patch,
                compiled.major, compiled.minor, compiled.patch);
  mySysInfo.sdlVersion = sdlBuf;
}

void wg_AboutDialog::recordFrame(double dtSec)
{
  if (dtSec <= 0.0) dtSec = 1.0 / 60.0;
  ++myTotalFrames;
  myAppUptimeSec += dtSec;

  const float ms = static_cast<float>(dtSec * 1000.0);
  myFrameMsHistory[myFrameHistoryCursor] = ms;
  myFrameHistoryCursor = (myFrameHistoryCursor + 1) % kFrameHistorySize;
  if (myFrameHistoryCount < kFrameHistorySize) {
    ++myFrameHistoryCount;
  }

  const float instFps = static_cast<float>(1.0 / std::max(dtSec, 0.0001));
  mySmoothedFps = (myTotalFrames == 1) ? instFps : (0.90f * mySmoothedFps + 0.10f * instFps);

  if (myCopyFeedbackSec > 0.0f) {
    myCopyFeedbackSec = std::max(0.0f, myCopyFeedbackSec - static_cast<float>(dtSec));
  }

  if (!myIsOpen || myPaused) return;

  const double simDt = dtSec * static_cast<double>(mySpeedScale);
  myAnimTimeSec += simDt;

  myPrevSweepAngleRad = mySweepAngleRad;
  // Clockwise azimuth sweep where 0 rad = North (up)
  mySweepAngleRad = wrapAngle2Pi(mySweepAngleRad + simDt * 0.95);

  for (auto& cell : myCells) {
    cell.x += cell.vx * static_cast<float>(simDt);
    cell.y += cell.vy * static_cast<float>(simDt);
    if (cell.x > 0.88f) cell.x = -0.82f;
    if (cell.x < -0.88f) cell.x = 0.82f;
    if (cell.y < -0.88f) cell.y = 0.82f;
    if (cell.y > 0.88f) cell.y = -0.82f;

    // Azimuth angle in same CW-from-North convention: atan2(x, -y)
    const double cellAz = wrapAngle2Pi(std::atan2(static_cast<double>(cell.x),
                                                  static_cast<double>(-cell.y)));
    if (anglePassedCW(myPrevSweepAngleRad, mySweepAngleRad, cellAz)) {
      cell.phosphorGlow = 1.0f;
    } else {
      cell.phosphorGlow = std::max(0.32f, cell.phosphorGlow * std::exp(-0.55f * static_cast<float>(simDt)));
    }
  }

  for (auto& ping : myPings) {
    ping.radiusPx += 54.0f * static_cast<float>(simDt);
    ping.alpha -= 1.15f * static_cast<float>(simDt);
  }
  myPings.erase(std::remove_if(myPings.begin(), myPings.end(), [](const PingRing& p) {
    return p.alpha <= 0.02f;
  }), myPings.end());

  if (!myHoveringCredits) {
    myCreditsScrollPx += 24.0f * static_cast<float>(simDt);
  }
}

void wg_AboutDialog::drawRadarBanner()
{
  float s = 1.0f;
  float bannerW = 630.0f;
  aboutScaleAndWidth(s, bannerW);
  const ImVec2 canvasSize(bannerW, std::round(215.0f * s));
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 endPt(origin.x + canvasSize.x, origin.y + canvasSize.y);

  ImGui::InvisibleButton("##about_radar_canvas", canvasSize);
  const bool hovered = ImGui::IsItemHovered();
  const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->PushClipRect(origin, endPt, true);

  // Midnight radar console background gradient (homage to legacy wg_AboutGLBox.cpp black->blue gradient)
  dl->AddRectFilledMultiColor(
    origin, endPt,
    IM_COL32(6, 12, 24, 255),
    IM_COL32(8, 18, 38, 255),
    IM_COL32(14, 34, 68, 255),
    IM_COL32(10, 25, 52, 255));

  // Subtle tactical grid across banner
  const float gridStep = 24.0f * s;
  for (float gx = gridStep; gx < canvasSize.x; gx += gridStep) {
    dl->AddLine(ImVec2(origin.x + gx, origin.y), ImVec2(origin.x + gx, endPt.y),
                IM_COL32(45, 95, 150, 22));
  }
  for (float gy = gridStep; gy < canvasSize.y; gy += gridStep) {
    dl->AddLine(ImVec2(origin.x, origin.y + gy), ImVec2(endPt.x, origin.y + gy),
                IM_COL32(45, 95, 150, 22));
  }

  // Left side: WSR-88D PPI Radar Scope
  const ImVec2 center(origin.x + 112.0f * s, origin.y + 108.0f * s);
  const float scopeR = 86.0f * s;

  // Scope disc & outer bezel
  dl->AddCircleFilled(center, scopeR + 3.0f * s, IM_COL32(12, 28, 46, 255), 64);
  dl->AddCircleFilled(center, scopeR, IM_COL32(4, 11, 18, 255), 64);

  // Concentric range rings (50 / 100 / 150 / 200 km)
  for (int rIdx = 1; rIdx <= 4; ++rIdx) {
    const float ringR = scopeR * (static_cast<float>(rIdx) / 4.0f);
    dl->AddCircle(center, ringR, IM_COL32(42, 135, 110, rIdx == 4 ? 140 : 75), 64, 1.0f);
  }

  // 30-degree azimuth spokes
  for (int deg = 0; deg < 360; deg += 30) {
    const float rad = static_cast<float>(deg) * static_cast<float>(kPi / 180.0);
    const ImVec2 spokeEnd(center.x + std::sin(rad) * scopeR, center.y - std::cos(rad) * scopeR);
    const bool cardinal = (deg % 90 == 0);
    dl->AddLine(center, spokeEnd, IM_COL32(42, 135, 110, cardinal ? 105 : 48), 1.0f);
  }

  // Cardinal labels
  ImFont* font = ImGui::GetFont();
  const float cardFs = 12.0f * s;
  dl->AddText(font, cardFs, ImVec2(center.x - 3.5f * s, center.y - scopeR - 15.0f * s),
              IM_COL32(120, 220, 190, 210), "N");
  dl->AddText(font, cardFs, ImVec2(center.x + scopeR + 5.0f * s, center.y - 6.0f * s),
              IM_COL32(120, 220, 190, 190), "E");
  dl->AddText(font, cardFs, ImVec2(center.x - 3.5f * s, center.y + scopeR + 2.0f * s),
              IM_COL32(120, 220, 190, 190), "S");
  dl->AddText(font, cardFs, ImVec2(center.x - scopeR - 14.0f * s, center.y - 6.0f * s),
              IM_COL32(120, 220, 190, 190), "W");

  // Clip storm echoes to inside the scope disc
  // (Render cells as multi-tiered convective reflectivity cores)
  for (const auto& cell : myCells) {
    const float distNorm = std::sqrt(cell.x * cell.x + cell.y * cell.y);
    if (distNorm > 0.96f) continue;

    const ImVec2 cPos(center.x + cell.x * scopeR, center.y + cell.y * scopeR);
    const float baseR = std::min(cell.radiusNorm * scopeR, std::max(4.0f, scopeR - distNorm * scopeR));
    if (baseR <= 3.0f) continue;

    // Outer green anvil / light precip
    dl->AddCircleFilled(cPos, baseR, dbzColor(30.0f, cell.phosphorGlow), 20);
    // Mid yellow/orange core
    if (cell.peakDbz >= 40.0f) {
      dl->AddCircleFilled(ImVec2(cPos.x + 1.5f, cPos.y - 1.0f), baseR * 0.68f,
                          dbzColor(44.0f, cell.phosphorGlow), 18);
    }
    // Red heavy core
    if (cell.peakDbz >= 52.0f) {
      dl->AddCircleFilled(ImVec2(cPos.x + 2.0f, cPos.y - 1.5f), baseR * 0.42f,
                          dbzColor(55.0f, cell.phosphorGlow), 16);
    }
    // Magenta hail/debris ball core
    if (cell.peakDbz >= 62.0f) {
      dl->AddCircleFilled(ImVec2(cPos.x + 2.5f, cPos.y - 1.5f), baseR * 0.22f,
                          dbzColor(65.0f, cell.phosphorGlow), 12);
    }
    // Classic supercell hook appendage
    if (cell.hasHook) {
      const ImVec2 h1(cPos.x - baseR * 0.45f, cPos.y + baseR * 0.35f);
      const ImVec2 h2(cPos.x - baseR * 0.65f, cPos.y + baseR * 0.72f);
      const ImVec2 h3(cPos.x - baseR * 0.28f, cPos.y + baseR * 0.84f);
      dl->AddCircleFilled(h1, baseR * 0.34f, dbzColor(50.0f, cell.phosphorGlow), 14);
      dl->AddCircleFilled(h2, baseR * 0.24f, dbzColor(56.0f, cell.phosphorGlow), 12);
      dl->AddCircleFilled(h3, baseR * 0.16f, dbzColor(46.0f, cell.phosphorGlow), 12);
    }
  }

  // Click-spawned expanding ping rings
  for (const auto& ping : myPings) {
    const ImVec2 pPos(center.x + ping.x * scopeR, center.y + ping.y * scopeR);
    const int a = static_cast<int>(std::clamp(ping.alpha, 0.0f, 1.0f) * 230.0f);
    dl->AddCircle(pPos, ping.radiusPx, IM_COL32(110, 245, 255, a), 28, 1.8f);
  }

  // Rotating WSR-88D phosphor sweep cone (28 trailing translucent wedges)
  constexpr int kTrailWedges = 28;
  constexpr double kTrailSpanRad = 0.78;
  for (int i = 0; i < kTrailWedges; ++i) {
    const double t0 = static_cast<double>(i) / kTrailWedges;
    const double t1 = static_cast<double>(i + 1) / kTrailWedges;
    const double a0 = mySweepAngleRad - kTrailSpanRad * (1.0 - t0);
    const double a1 = mySweepAngleRad - kTrailSpanRad * (1.0 - t1);
    const ImVec2 p0(center.x + static_cast<float>(std::sin(a0)) * scopeR,
                    center.y - static_cast<float>(std::cos(a0)) * scopeR);
    const ImVec2 p1(center.x + static_cast<float>(std::sin(a1)) * scopeR,
                    center.y - static_cast<float>(std::cos(a1)) * scopeR);
    const int alpha = static_cast<int>(115.0 * t1 * t1);
    dl->AddTriangleFilled(center, p0, p1, IM_COL32(60, 245, 175, alpha));
  }
  const ImVec2 beamTip(center.x + static_cast<float>(std::sin(mySweepAngleRad)) * scopeR,
                       center.y - static_cast<float>(std::cos(mySweepAngleRad)) * scopeR);
  dl->AddLine(center, beamTip, IM_COL32(155, 255, 220, 235), 2.0f);
  dl->AddCircle(center, scopeR, IM_COL32(75, 195, 165, 180), 64, 1.5f);

  // Pulsing radar center marker
  const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(myAnimTimeSec * 4.2));
  dl->AddCircleFilled(center, 3.0f + 1.2f * pulse, IM_COL32(140, 255, 210, 240));

  // Interactive hover reticle + click-to-spawn inside scope
  const ImVec2 mouse = ImGui::GetMousePos();
  const float dx = mouse.x - center.x;
  const float dy = mouse.y - center.y;
  const float mouseR = std::sqrt(dx * dx + dy * dy);
  if (hovered && mouseR <= scopeR) {
    dl->AddCircle(mouse, 6.0f, IM_COL32(180, 250, 255, 190), 16, 1.2f);
    dl->AddLine(ImVec2(mouse.x - 9.0f, mouse.y), ImVec2(mouse.x + 9.0f, mouse.y),
                IM_COL32(180, 250, 255, 160), 1.0f);
    dl->AddLine(ImVec2(mouse.x, mouse.y - 9.0f), ImVec2(mouse.x, mouse.y + 9.0f),
                IM_COL32(180, 250, 255, 160), 1.0f);
    if (clicked) {
      const float dbzChoices[] = { 48.0f, 56.0f, 64.0f };
      const float dbz = dbzChoices[mySpawnSeq % 3];
      ++mySpawnSeq;
      spawnStormNorm(dx / scopeR, dy / scopeR, dbz, true);
    }
  }

  // Right side of banner: Title, Live Telemetry HUD, Doppler Waveform, Stack Badges
  const float rx = origin.x + 224.0f * s;
  const float rightEdge = endPt.x - 14.0f * s;

  // Live HUD strip
  const double azDeg = wrapAngle2Pi(mySweepAngleRad) * (180.0 / kPi);
  const int liveAlpha = myPaused ? 120 : static_cast<int>(155.0f + 100.0f * pulse);
  const ImU32 liveCol = myPaused ? IM_COL32(235, 185, 65, 230) : IM_COL32(80, 245, 135, liveAlpha);
  dl->AddCircleFilled(ImVec2(rx + 5.0f * s, origin.y + 18.0f * s), 4.0f * s, liveCol);

  char hudBuf[128];
  std::snprintf(hudBuf, sizeof(hudBuf), "%s  |  AZ %05.1f deg  |  Frame #%llu  |  %.1f FPS",
                myPaused ? "PAUSED" : "LIVE",
                azDeg,
                static_cast<unsigned long long>(myTotalFrames),
                mySmoothedFps);
  dl->AddText(font, 12.5f * s, ImVec2(rx + 14.0f * s, origin.y + 11.5f * s),
              IM_COL32(175, 225, 240, 235), hudBuf);

  // Large glowing RGUI -II title
  const float titleFs = 28.0f * s;
  const ImVec2 titlePos(rx, origin.y + 34.0f * s);
  dl->AddText(font, titleFs, ImVec2(titlePos.x + 1.5f * s, titlePos.y + 1.5f * s),
              IM_COL32(15, 120, 180, 160), "RGUI");
  dl->AddText(font, titleFs, titlePos, IM_COL32(235, 248, 255, 255), "RGUI");

  // Pill badge next to title
  const float titleW = font->CalcTextSizeA(titleFs, 400.0f, 0.0f, "RGUI").x;
  const float badgeFs = 13.0f * s;
  const ImVec2 badgeTxtSz = font->CalcTextSizeA(badgeFs, 300.0f, 0.0f, kAboutBadgeLabel);
  const ImVec2 badgeMin(rx + titleW + 14.0f * s, origin.y + 39.0f * s);
  const ImVec2 badgeMax(badgeMin.x + badgeTxtSz.x + 20.0f * s, badgeMin.y + badgeTxtSz.y + 7.0f * s);
  dl->AddRectFilled(badgeMin, badgeMax, IM_COL32(24, 92, 148, 210), 10.0f * s);
  dl->AddRect(badgeMin, badgeMax, IM_COL32(95, 200, 245, 200), 10.0f * s, 0, 1.0f);
  dl->AddText(font, badgeFs, ImVec2(badgeMin.x + 10.0f * s, badgeMin.y + 3.5f * s),
              IM_COL32(225, 248, 255, 255), kAboutBadgeLabel);

  // Subtitle
  dl->AddText(font, 12.5f * s, ImVec2(rx, origin.y + 69.0f * s),
              IM_COL32(175, 210, 238, 230),
              "RAPIO Display (RGUI) - Realtime Algorithm Parameter and IO");

  // Animated Doppler waveform box
  const float waveTop = origin.y + 94.0f * s;
  const float waveBot = origin.y + 146.0f * s;
  const float waveMidY = 0.5f * (waveTop + waveBot);
  dl->AddRectFilled(ImVec2(rx, waveTop), ImVec2(rightEdge, waveBot),
                    IM_COL32(5, 13, 25, 195), 4.0f);
  dl->AddRect(ImVec2(rx, waveTop), ImVec2(rightEdge, waveBot),
              IM_COL32(45, 110, 165, 120), 4.0f);
  dl->AddLine(ImVec2(rx + 4.0f * s, waveMidY), ImVec2(rightEdge - 4.0f * s, waveMidY),
              IM_COL32(45, 115, 145, 80), 1.0f);

  constexpr int kWavePts = 80;
  ImVec2 prevPt;
  const float waveW = (rightEdge - 8.0f * s) - (rx + 4.0f * s);
  for (int i = 0; i <= kWavePts; ++i) {
    const float u = static_cast<float>(i) / kWavePts;
    const float x = rx + 4.0f * s + u * waveW;
    const double env = std::exp(-std::pow((u - 0.5) * 2.5, 2.0));
    const double phase = u * 16.0 - myAnimTimeSec * 4.5;
    const double carrier = std::sin(phase) * 0.65 +
                           std::sin(phase * 2.3 + mySweepAngleRad) * 0.35;
    const float y = waveMidY - static_cast<float>(env * carrier * 19.0 * s);
    const ImVec2 curPt(x, y);
    if (i > 0) {
      dl->AddLine(prevPt, curPt, IM_COL32(65, 235, 200, 120), 3.0f);
      dl->AddLine(prevPt, curPt, IM_COL32(175, 255, 240, 240), 1.4f);
    }
    prevPt = curPt;
  }
  dl->AddText(font, 11.0f * s, ImVec2(rx + 8.0f * s, waveTop + 3.0f * s),
              IM_COL32(120, 200, 220, 175), "DOPPLER PULSE ENVELOPE");

  // Tech stack chips
  static const char* kChips[] = { "SDL2", "Sokol GFX", kAboutGlChipLabel, "Dear ImGui" };
  float chipX = rx;
  const float chipY = origin.y + 156.0f * s;
  const float chipFs = 12.5f * s;
  for (const char* chip : kChips) {
    const ImVec2 tSz = font->CalcTextSizeA(chipFs, 300.0f, 0.0f, chip);
    const float w = tSz.x + 14.0f * s;
    const float h = tSz.y + 7.0f * s;
    dl->AddRectFilled(ImVec2(chipX, chipY), ImVec2(chipX + w, chipY + h),
                      IM_COL32(20, 56, 94, 220), 4.0f);
    dl->AddRect(ImVec2(chipX, chipY), ImVec2(chipX + w, chipY + h),
                IM_COL32(75, 160, 220, 170), 4.0f);
    dl->AddText(font, chipFs, ImVec2(chipX + 7.0f * s, chipY + 3.5f * s),
                IM_COL32(215, 240, 255, 245), chip);
    chipX += w + 8.0f * s;
  }

  // Classic legacy wg homage caption
  dl->AddText(font, 12.5f * s, ImVec2(rx, origin.y + 186.0f * s),
              IM_COL32(130, 235, 155, 225), "This executable will not expire.");

  // Banner frame border
  dl->AddRect(origin, endPt, IM_COL32(60, 125, 190, 190), 4.0f, 0, 1.5f);
  dl->PopClipRect();
}

void wg_AboutDialog::drawOverviewTab()
{
  float s = 1.0f;
  float panelW = 630.0f;
  aboutScaleAndWidth(s, panelW);

  ImGui::Spacing();
  ImGui::Text("RAPIO Display (RGUI) - Modern SDL2 + Sokol GFX + Dear ImGui Port");
  ImGui::TextDisabled("2004-2026, University of Oklahoma. Developed by NSSL / CIMMS (CIWRO) and MDL.");
  ImGui::TextDisabled("Built on %s at %s", __DATE__, __TIME__);
  ImGui::Spacing();

  const ImVec2 boxSize(panelW, std::max(130.0f * s, ImGui::GetTextLineHeightWithSpacing() * 6.5f));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(10, 16, 28, 255));
  if (ImGui::BeginChild("##about_credits", boxSize, true,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
    myHoveringCredits = ImGui::IsWindowHovered();

    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();

    constexpr int kNumCredits = static_cast<int>(sizeof(kCredits) / sizeof(kCredits[0]));
    const float kLineStep = 20.0f * s;
    const float blockHeight = static_cast<float>(kNumCredits) * kLineStep;
    const float loopSpan = blockHeight + winSize.y;

    const float wrappedOffset = std::fmod(myCreditsScrollPx, loopSpan);
    const float startY = winPos.y + winSize.y - wrappedOffset;

    for (int i = 0; i < kNumCredits; ++i) {
      const float y = startY + static_cast<float>(i) * kLineStep;
      if (y < winPos.y - kLineStep || y > winPos.y + winSize.y + kLineStep) continue;
      const CreditLine& line = kCredits[i];
      if (line.text[0] == '\0') continue;

      const float fontSize = (line.heading ? 15.0f : 13.5f) * s;
      const ImVec2 tSz = font->CalcTextSizeA(fontSize, winSize.x - 16.0f, 0.0f, line.text);
      const float x = winPos.x + 0.5f * (winSize.x - tSz.x);

      ImU32 col = IM_COL32(210, 224, 240, 240);
      if (line.heading && line.accent) {
        col = IM_COL32(120, 235, 255, 255);
      } else if (line.heading) {
        col = IM_COL32(245, 248, 255, 255);
      } else if (line.accent) {
        col = IM_COL32(130, 215, 175, 245);
      }
      dl->AddText(font, fontSize, ImVec2(x, y), col, line.text);
    }

    // Smooth top and bottom alpha fade masks
    const float fadeH = 22.0f * s;
    dl->AddRectFilledMultiColor(
      winPos, ImVec2(winPos.x + winSize.x, winPos.y + fadeH),
      IM_COL32(10, 16, 28, 255), IM_COL32(10, 16, 28, 255),
      IM_COL32(10, 16, 28, 0), IM_COL32(10, 16, 28, 0));
    dl->AddRectFilledMultiColor(
      ImVec2(winPos.x, winPos.y + winSize.y - fadeH), ImVec2(winPos.x + winSize.x, winPos.y + winSize.y),
      IM_COL32(10, 16, 28, 0), IM_COL32(10, 16, 28, 0),
      IM_COL32(10, 16, 28, 255), IM_COL32(10, 16, 28, 255));

    if (myHoveringCredits) {
      const float pFs = 11.5f * s;
      const ImVec2 pSz = font->CalcTextSizeA(pFs, winSize.x, 0.0f, "Paused (hover)");
      dl->AddText(font, pFs, ImVec2(winPos.x + winSize.x - pSz.x - 10.0f, winPos.y + winSize.y - pSz.y - 6.0f),
                  IM_COL32(235, 200, 100, 220), "Paused (hover)");
    }
  } else {
    myHoveringCredits = false;
  }
  ImGui::EndChild();
  ImGui::PopStyleColor();
}

void wg_AboutDialog::drawPerformanceTab(const AboutRuntimeStats& stats)
{
  float s = 1.0f;
  float panelW = 630.0f;
  aboutScaleAndWidth(s, panelW);

  ImGui::Spacing();
  std::array<float, kFrameHistorySize> ordered{};
  float minMs = 9999.0f;
  float maxMs = 0.0f;
  double sumMs = 0.0;

  const size_t n = myFrameHistoryCount;
  const size_t start = (myFrameHistoryCursor + kFrameHistorySize - n) % kFrameHistorySize;
  for (size_t i = 0; i < n; ++i) {
    const float v = myFrameMsHistory[(start + i) % kFrameHistorySize];
    ordered[i] = v;
    minMs = std::min(minMs, v);
    maxMs = std::max(maxMs, v);
    sumMs += v;
  }
  const float avgMs = (n > 0) ? static_cast<float>(sumMs / static_cast<double>(n)) : 0.0f;
  if (n == 0) minMs = 0.0f;

  ImGui::Text("Total Frames: %llu   |   Uptime: %.1fs   |   FPS: %.1f",
              static_cast<unsigned long long>(myTotalFrames),
              myAppUptimeSec,
              mySmoothedFps);
  ImGui::TextDisabled("Frame Time (last %zu frames): Avg %.2f ms   |   Min %.2f ms   |   Max %.2f ms",
                      n, avgMs, minMs, maxMs);

  char overlay[64];
  std::snprintf(overlay, sizeof(overlay), "%.2f ms (%.1f FPS)", avgMs, mySmoothedFps);
  const float scaleMax = std::max(33.3f, maxMs * 1.25f);
  ImGui::PlotLines("##about_frametime_sparkline",
                   ordered.data(),
                   static_cast<int>(n),
                   0,
                   overlay,
                   0.0f,
                   scaleMax,
                   ImVec2(panelW, 78.0f * s));

  ImGui::Spacing();
  if (ImGui::BeginTable("##about_perf_table", 2,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
    const float metricColW = std::max(
      220.0f * s,
      ImGui::CalcTextSize("Active Product Layers").x + ImGui::GetStyle().CellPadding.x * 2.0f + 16.0f);
    ImGui::TableSetupColumn("Metric", ImGuiTableColumnFlags_WidthFixed, metricColW);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);

    auto row = [](const char* label, const char* fmt, ...) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(label);
      ImGui::TableNextColumn();
      va_list args;
      va_start(args, fmt);
      ImGui::TextV(fmt, args);
      va_end(args);
    };

    row("Open Display Panes", "%zu", stats.paneCount);
    row("Data Sources", "%zu connected / %zu total", stats.connectedSourceCount, stats.sourceCount);
    row("Active Product Layers", "%zu", stats.activeProductLayers);
    row("Product LRU Cache", "%zu / %zu entries", stats.cachedProducts, stats.cacheCapacity);
    row("Current Layout Mode", "%s", stats.layoutName ? stats.layoutName : "Unknown");

    ImGui::EndTable();
  }
}

void wg_AboutDialog::drawSystemTab()
{
  float s = 1.0f;
  float panelW = 630.0f;
  aboutScaleAndWidth(s, panelW);

  ImGui::Spacing();
  const float sysTblH = std::max(168.0f * s, ImGui::GetTextLineHeightWithSpacing() * 8.0f);
  if (ImGui::BeginTable("##about_sys_table", 2,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                        ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                        ImVec2(panelW, sysTblH))) {
    const float propColW = std::max(
      175.0f * s,
      ImGui::CalcTextSize("W2_CONFIG_LOCATION").x + ImGui::GetStyle().CellPadding.x * 2.0f + 16.0f);
    ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthFixed, propColW);
    ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch);

    auto row = [](const char* k, const std::string& v) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(k);
      ImGui::TableNextColumn();
      ImGui::TextWrapped("%s", v.c_str());
    };

    char buildBuf[96];
    std::snprintf(buildBuf, sizeof(buildBuf), "%s %s", __DATE__, __TIME__);
    char imguiBuf[64];
    std::snprintf(imguiBuf, sizeof(imguiBuf), "%s (Docking)", IMGUI_VERSION);

    row("Application", "rgui (RAPIO Modern Display)");
    row("Build Timestamp", buildBuf);
#ifdef __VERSION__
    row("Compiler", __VERSION__);
#else
    row("Compiler", "C++17");
#endif
    row("OpenGL Renderer", mySysInfo.glRenderer);
    row("OpenGL Vendor", mySysInfo.glVendor);
    row("OpenGL Version", mySysInfo.glVersion);
    row("GLSL Version", mySysInfo.glslVersion);
    row("Graphics Backend", kAboutSokolStackLabel);
    row("SDL2 Version", mySysInfo.sdlVersion);
    row("Dear ImGui Version", imguiBuf);
    row("W2_CONFIG_LOCATION", mySysInfo.configLocation);

    ImGui::EndTable();
  }

  ImGui::Spacing();
  const float copyBtnW = std::max(
    145.0f * s,
    ImGui::CalcTextSize("Copy System Info").x + ImGui::GetStyle().FramePadding.x * 2.0f + 12.0f);
  if (ImGui::Button("Copy System Info", ImVec2(copyBtnW, 0.0f))) {
    std::ostringstream oss;
    oss << "Application: rgui (RAPIO Modern Display)\n"
        << "Build: " << __DATE__ << " " << __TIME__ << "\n"
#ifdef __VERSION__
        << "Compiler: " << __VERSION__ << "\n"
#endif
        << "OpenGL Renderer: " << mySysInfo.glRenderer << "\n"
        << "OpenGL Vendor: " << mySysInfo.glVendor << "\n"
        << "OpenGL Version: " << mySysInfo.glVersion << "\n"
        << "GLSL Version: " << mySysInfo.glslVersion << "\n"
        << "Graphics Backend: " << kAboutSokolStackLabel << "\n"
        << "SDL2 Version: " << mySysInfo.sdlVersion << "\n"
        << "Dear ImGui: " << IMGUI_VERSION << " (Docking)\n"
        << "W2_CONFIG_LOCATION: " << mySysInfo.configLocation << "\n";
    ImGui::SetClipboardText(oss.str().c_str());
    myCopyFeedbackSec = 2.0f;
  }
  if (myCopyFeedbackSec > 0.0f) {
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.35f, 0.92f, 0.50f, 1.0f), "Copied!");
  }
}

void wg_AboutDialog::draw(const AboutRuntimeStats& stats)
{
  mySysInfo.configLocation = stats.configLocation;
  if (myRequestOpen) {
    ImGui::OpenPopup("About RGUI");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    myRequestOpen = false;
  }

  bool modalOpen = true;
  if (ImGui::BeginPopupModal("About RGUI", &modalOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
    myIsOpen = true;
    querySysInfoIfNeeded();

    drawRadarBanner();
    ImGui::Spacing();

    if (ImGui::BeginTabBar("##about_tabs")) {
      if (ImGui::BeginTabItem("Overview")) {
        drawOverviewTab();
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Performance")) {
        drawPerformanceTab(stats);
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("System & Build")) {
        drawSystemTab();
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float s = 1.0f;
    float panelW = 630.0f;
    aboutScaleAndWidth(s, panelW);
    const ImGuiStyle& st = ImGui::GetStyle();
    auto btnW = [&](const char* lbl, float minBase) -> float {
      return std::max(minBase * s, ImGui::CalcTextSize(lbl).x + st.FramePadding.x * 2.0f + 10.0f);
    };

    const char* pauseLbl = myPaused ? "Resume" : "Pause";
    if (ImGui::Button(pauseLbl, ImVec2(btnW(pauseLbl, 76.0f), 0.0f))) {
      myPaused = !myPaused;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f * s);
    ImGui::SliderFloat("Speed", &mySpeedScale, 0.25f, 3.00f, "%.2fx");
    ImGui::SameLine();
    if (ImGui::Button("+ Storm", ImVec2(btnW("+ Storm", 76.0f), 0.0f))) {
      const float angle = static_cast<float>(mySpawnSeq) * 2.39996f + 0.4f;
      const float rad = 0.28f + 0.42f * static_cast<float>((mySpawnSeq % 4)) / 3.0f;
      const float dbzChoices[] = { 48.0f, 58.0f, 65.0f };
      ++mySpawnSeq;
      spawnStormNorm(std::cos(angle) * rad, std::sin(angle) * rad, dbzChoices[mySpawnSeq % 3], true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset", ImVec2(btnW("Reset", 68.0f), 0.0f))) {
      myPaused = false;
      mySpeedScale = 1.0f;
      resetAnimation();
    }

    const float closeW = btnW("Close", 90.0f);
    const float rightX = ImGui::GetWindowContentRegionMax().x - closeW;
    if (rightX > ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + st.ItemSpacing.x) {
      ImGui::SameLine(rightX);
    } else {
      ImGui::SameLine();
    }
    if (ImGui::Button("Close", ImVec2(closeW, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      ImGui::CloseCurrentPopup();
      myIsOpen = false;
    }

    if (!modalOpen) {
      ImGui::CloseCurrentPopup();
      myIsOpen = false;
    }

    ImGui::EndPopup();
  } else {
    myIsOpen = false;
    myHoveringCredits = false;
  }
}

void aboutScaleAndWidth(float& outS, float& outW)
{
  const float rawS = std::clamp(ImGui::GetFontSize() / 14.0f, 0.85f, 1.55f);
  const float maxW = std::max(360.0f, ImGui::GetMainViewport()->WorkSize.x * 0.88f);
  outW = std::min(630.0f * rawS, maxW);
  outS = outW / 630.0f;
}

} // namespace w2sdl
