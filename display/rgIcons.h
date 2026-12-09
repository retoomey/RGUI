#pragma once

#include "sokol_gfx.h"
#include "imgui.h"

namespace w2sdl
{

enum class IconId : int
{
  ColorKey = 0,
  Readout,
  Loop,
  AutoUpdate,
  PlanView,
  NavBack,
  NavSync,
  NavNext,
  NavLatest,
  Depth,
  NavUp,
  NavDown,
  NavBase,
  VSlice,
  Table2D,
  ProdNavLeft,
  ProdNavSync,
  ProdNavRight,
  ProdNavLatest,
  ProdNavLatestOld,
  Count
};

class wg_IconAtlas
{
public:
  wg_IconAtlas() = default;
  ~wg_IconAtlas();

  bool init();
  void shutdown();

  bool isValid() const { return myTexView.id != SG_INVALID_ID; }
  ImTextureID imguiTexId() const;
  void getUV(IconId id, ImVec2& uv0, ImVec2& uv1) const;

private:
  sg_image myImg = {0};
  sg_view myTexView = {0};
  sg_sampler mySampler = {0};
  int myAtlasW = 0;
  int myAtlasH = 0;
};

/**
 * Custom Dear ImGui toolbar button rendering a crisp 1:1 pixel-art icon from wg_IconAtlas
 * with GTK-style relief-none rest state, rounded hover/pressed feedback, accented toggle
 * state, disabled dimming, and hover tooltips (including when disabled).
 */
bool drawToolbarIconButton(const char* id,
                           const wg_IconAtlas& atlas,
                           IconId icon,
                           const char* tooltip,
                           bool toggled = false,
                           bool enabled = true,
                           float btnSize = 24.0f,
                           float iconSize = 16.0f);

/**
 * Standard ImGui button (respecting current theme / pushed button colors and
 * negative width sizing like ImVec2(-1, h)) with a left-aligned 16x16 pixel-art
 * icon from wg_IconAtlas and centered text label, matching legacy wg gtk_IconButton.
 * `id` must be a hidden ImGui ID (e.g. "##pt").
 */
bool drawNavIconButton(const char* id,
                       const wg_IconAtlas& atlas,
                       IconId icon,
                       const char* label,
                       const ImVec2& size,
                       bool enabled = true,
                       float iconSize = 16.0f,
                       const char* tooltip = nullptr,
                       bool iconOnRight = false);

/**
 * Draws a centered vertical toolbar separator matching legacy GTK toolbar separators.
 */
void drawToolbarSeparator(float btnHeight = 24.0f, float lineHeight = 18.0f);

} // namespace w2sdl
