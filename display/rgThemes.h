#pragma once

struct ImGuiStyle;

namespace w2sdl
{

enum class GuiTheme : int
{
  Dark = 0,
  Classic = 1,
  Light = 2,
  OklahomaSlateDark = 3,
  Count
};

int guiThemeCount();
int clampGuiThemeIndex(int idx);
const char* guiThemeName(int idx);
const char* const* guiThemeNames();
void applyGuiTheme(int idx, ImGuiStyle& style);

} // namespace w2sdl
