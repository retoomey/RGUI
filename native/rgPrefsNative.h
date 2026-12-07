#pragma once

#include "rgPrefs.h"

#include <string>
#include <vector>

namespace w2sdl
{

class wg_Prefs
{
public:
  static std::string defaultPrefPath();
  static bool load(const std::string& customPath, PrefState& outState);
  static bool save(const PrefState& state);
  static std::vector<MapCatalogEntry> loadMapsCatalog();
};

} // namespace w2sdl
