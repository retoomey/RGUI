#include "rgThemes.h"

#include "imgui.h"

#include <algorithm>
#include <array>

namespace w2sdl
{

namespace
{

constexpr std::array<const char*, static_cast<size_t>(GuiTheme::Count)> kThemeNames = {
  "Dark",
  "Classic",
  "Light",
  "OU Slate Dark"
};

inline ImVec4 Rgba255(int r, int g, int b, float a = 1.0f)
{
  return ImVec4(
    static_cast<float>(r) / 255.0f,
    static_cast<float>(g) / 255.0f,
    static_cast<float>(b) / 255.0f,
    a
  );
}

void applyOklahomaSlateDark(ImGuiStyle& style)
{
  ImGui::StyleColorsDark(&style);
  ImVec4* c = style.Colors;

  // OU brand anchors + high-legibility dark surfaces
  const ImVec4 crimson        = Rgba255(132, 22, 23);   // #841617 Oklahoma Crimson
  const ImVec4 crimson_dark   = Rgba255(78, 0, 2);      // #4E0002 Dark Crimson
  const ImVec4 crimson_bright = Rgba255(168, 34, 36);   // controlled hover/active lift
  const ImVec4 bg_void        = Rgba255(16, 17, 20);    // main backdrop / docking void
  const ImVec4 bg_panel       = Rgba255(24, 26, 30);    // standard window / panel bg
  const ImVec4 bg_elevated    = Rgba255(34, 37, 42);    // inputs, child regions, popups
  const ImVec4 bg_hover       = Rgba255(46, 50, 57);    // subtle neutral hover
  const ImVec4 border_subtle  = Rgba255(62, 67, 76);    // crisp separation without glare
  const ImVec4 text_primary   = Rgba255(240, 241, 244); // high-contrast reading text
  const ImVec4 text_muted     = Rgba255(152, 158, 168); // secondary labels / captions
  const ImVec4 sky_accent     = Rgba255(188, 220, 235); // #BCDCEB OU Sky highlight

  // Surfaces & text
  c[ImGuiCol_Text]                   = text_primary;
  c[ImGuiCol_TextDisabled]           = text_muted;
  c[ImGuiCol_WindowBg]               = bg_panel;
  c[ImGuiCol_ChildBg]                = bg_void;
  c[ImGuiCol_PopupBg]                = bg_elevated;
  c[ImGuiCol_Border]                 = border_subtle;
  c[ImGuiCol_BorderShadow]           = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

  // Frames & inputs (neutral so data stays readable)
  c[ImGuiCol_FrameBg]                = bg_elevated;
  c[ImGuiCol_FrameBgHovered]         = bg_hover;
  c[ImGuiCol_FrameBgActive]          = crimson_dark;

  // Title bars, menu bar & tabs (where OU identity belongs)
  c[ImGuiCol_TitleBg]                = bg_void;
  c[ImGuiCol_TitleBgActive]          = crimson_dark;
  c[ImGuiCol_TitleBgCollapsed]       = bg_void;
  c[ImGuiCol_MenuBarBg]              = bg_panel;
  c[ImGuiCol_Tab]                    = bg_elevated;
  c[ImGuiCol_TabHovered]             = crimson;
  c[ImGuiCol_TabSelected]            = crimson;
  c[ImGuiCol_TabSelectedOverline]    = crimson_bright;
  c[ImGuiCol_TabDimmed]              = bg_void;
  c[ImGuiCol_TabDimmedSelected]      = crimson_dark;
  c[ImGuiCol_TabDimmedSelectedOverline] = crimson_dark;

  // Docking & separators
  c[ImGuiCol_DockingPreview]         = Rgba255(132, 22, 23, 0.70f);
  c[ImGuiCol_DockingEmptyBg]         = bg_void;
  c[ImGuiCol_Separator]              = border_subtle;
  c[ImGuiCol_SeparatorHovered]       = crimson;
  c[ImGuiCol_SeparatorActive]        = crimson_bright;

  // Interactive controls & selection highlights
  c[ImGuiCol_Button]                 = crimson;
  c[ImGuiCol_ButtonHovered]          = crimson_bright;
  c[ImGuiCol_ButtonActive]           = crimson_dark;
  c[ImGuiCol_Header]                 = Rgba255(132, 22, 23, 0.35f);
  c[ImGuiCol_HeaderHovered]          = Rgba255(132, 22, 23, 0.65f);
  c[ImGuiCol_HeaderActive]           = crimson;
  c[ImGuiCol_CheckMark]              = sky_accent;
  c[ImGuiCol_SliderGrab]             = crimson_bright;
  c[ImGuiCol_SliderGrabActive]       = sky_accent;
  c[ImGuiCol_ResizeGrip]             = Rgba255(132, 22, 23, 0.25f);
  c[ImGuiCol_ResizeGripHovered]      = crimson;
  c[ImGuiCol_ResizeGripActive]       = crimson_bright;
  c[ImGuiCol_NavCursor]              = sky_accent;
  c[ImGuiCol_TextSelectedBg]         = Rgba255(132, 22, 23, 0.55f);

  // Scrollbars & tables
  c[ImGuiCol_ScrollbarBg]            = bg_void;
  c[ImGuiCol_ScrollbarGrab]          = border_subtle;
  c[ImGuiCol_ScrollbarGrabHovered]   = text_muted;
  c[ImGuiCol_ScrollbarGrabActive]    = crimson;
  c[ImGuiCol_TableHeaderBg]          = bg_elevated;
  c[ImGuiCol_TableBorderStrong]      = border_subtle;
  c[ImGuiCol_TableBorderLight]       = Rgba255(62, 67, 76, 0.45f);
  c[ImGuiCol_TableRowBg]             = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
  c[ImGuiCol_TableRowBgAlt]          = Rgba255(255, 255, 255, 0.025f);

  // Tight, utilitarian geometry
  style.WindowRounding               = 4.0f;
  style.ChildRounding                = 3.0f;
  style.FrameRounding                = 3.0f;
  style.PopupRounding                = 4.0f;
  style.ScrollbarRounding            = 3.0f;
  style.GrabRounding                 = 3.0f;
  style.TabRounding                  = 3.0f;

  style.WindowBorderSize             = 1.0f;
  style.ChildBorderSize              = 1.0f;
  style.FrameBorderSize              = 0.0f;
  style.WindowPadding                = ImVec2(10.0f, 8.0f);
  style.FramePadding                 = ImVec2(8.0f, 4.0f);
  style.ItemSpacing                  = ImVec2(8.0f, 5.0f);
  style.ScrollbarSize                = 12.0f;
}

} // namespace

int guiThemeCount()
{
  return static_cast<int>(kThemeNames.size());
}

int clampGuiThemeIndex(int idx)
{
  return std::clamp(idx, 0, guiThemeCount() - 1);
}

const char* guiThemeName(int idx)
{
  return kThemeNames[static_cast<size_t>(clampGuiThemeIndex(idx))];
}

const char* const* guiThemeNames()
{
  return kThemeNames.data();
}

void applyGuiTheme(int idx, ImGuiStyle& style)
{
  switch (static_cast<GuiTheme>(clampGuiThemeIndex(idx))) {
    case GuiTheme::Classic:
      ImGui::StyleColorsClassic(&style);
      break;
    case GuiTheme::Light:
      ImGui::StyleColorsLight(&style);
      break;
    case GuiTheme::OklahomaSlateDark:
      applyOklahomaSlateDark(style);
      break;
    case GuiTheme::Dark:
    default:
      ImGui::StyleColorsDark(&style);
      break;
  }
}

} // namespace w2sdl
