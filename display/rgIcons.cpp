#include "rgIcons.h"

#include "util/sokol_imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace w2sdl
{

namespace
{

constexpr int kIconPx = 16;
constexpr int kGutterPx = 1;
constexpr int kCellPx = kIconPx + 2 * kGutterPx; // 18x18 cell with 1px transparent border

// ---------------------------------------------------------------------------
// Legacy wg 16x16 XPM definitions (from wg_XPM.cpp & GTK2 stock icons)
// ---------------------------------------------------------------------------

const char* kColorKeyXpm[] = {
  "16 16 8 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #E66E52",
  "@\tc #F2DF9D",
  "#\tc #71B671",
  "$\tc #DF421E",
  "%\tc #EED680",
  "&\tc #46A046",
  "................",
  ".++++.@@@@.####.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  ".+$$$.@%%%.#&&&.",
  "................"
};

// Clean transparent-alpha magnifying glass matching wg readout_xpm silhouette
const char* kReadoutXpm[] = {
  "16 16 8 1",
  " \tc None",
  ".\tc #1B2848",
  "+\tc #4B6B9E",
  "@\tc #8EB4E0",
  "#\tc #D8ECFF",
  "$\tc #6688B8",
  "%\tc #2D4068",
  "&\tc #B4D0EE",
  "    ......      ",
  "  ..@####@..    ",
  " .@#+$..$+#@.   ",
  " .#+.    .+#.   ",
  ".#+        +#.  ",
  ".#.        .#.  ",
  ".#.        .#.  ",
  ".#+        +#.  ",
  " .#+.    .+#.   ",
  " .@#+$..$+#&%   ",
  "  ..@####@.%&%. ",
  "    ...... .%&%.",
  "            .%&.",
  "             .%.",
  "              ..",
  "                "
};

// Dual shaded blue circular refresh arrows matching GTK2 stock:gtk-refresh in bin/wg
const char* kLoopXpm[] = {
  "16 16 5 1",
  " \tc None",
  ".\tc #1E4678",
  "+\tc #4A82C8",
  "@\tc #88B8F0",
  "#\tc #2F5EA0",
  "     .....      ",
  "   ..@@@@+..  . ",
  "  .@++...++@..+.",
  " .@+.     .+@++.",
  " .+.       .+++.",
  " .#.       .....",
  " .#.            ",
  "                ",
  "            .#. ",
  " .....      .#. ",
  ".+++.      .+.  ",
  ".++@+.    .+@.  ",
  ".+..@++..++@.   ",
  " .  ..+@@@@..   ",
  "      .....     ",
  "                "
};

// Exact update_xpm from wg_XPM.cpp (metallic plug/socket icon)
const char* kUpdateXpm[] = {
  "16 16 32 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #C4C4C4",
  "@\tc #9E9E9E",
  "#\tc #C6C6C6",
  "$\tc #888888",
  "%\tc #A2A2A2",
  "&\tc #CACACA",
  "*\tc #F5F5F5",
  "=\tc #A6A6A6",
  "-\tc #686868",
  ";\tc #CCCCCC",
  ">\tc #F4F4F4",
  ",\tc #8E8E8E",
  "'\tc #787878",
  ")\tc #DCDCDC",
  "!\tc #EFEFEF",
  "~\tc #AAAAAA",
  "{\tc #F9F9F9",
  "]\tc #A9A9A9",
  "^\tc #EAEAEA",
  "/\tc #616161",
  "(\tc #C7C7C7",
  "_\tc #A7A7A7",
  ":\tc #C3C3C3",
  "<\tc #A3A3A3",
  "[\tc #BEBEBE",
  "}\tc #929292",
  "|\tc #9D9D9D",
  "1\tc #B8B8B8",
  "2\tc #D7D7D7",
  "3\tc #959595",
  "                ",
  "    .+...@.     ",
  "    .#.$.%.     ",
  "    .&.*.=.     ",
  "    .-;>,'.     ",
  "     ..)...     ",
  "      .;.       ",
  "     ..;..      ",
  "    .$!~;'.     ",
  "    .{.,.].     ",
  "    .^./.].     ",
  "    .(..._.     ",
  "    .:...<.     ",
  "    .[.}.|.     ",
  "    .1.2.3.     ",
  "                "
};

// Exact planview_xpm geometry from wg_XPM.cpp rendered in light ink for dark UI
const char* kPlanViewXpm[] = {
  "16 16 2 1",
  " \tc None",
  ".\tc #E8EFF8",
  "   .            ",
  "   .            ",
  "   .            ",
  "   .            ",
  "   .            ",
  "   .            ",
  " .....          ",
  "   .  ..        ",
  "   .   ..       ",
  "   . .. .       ",
  "   . ..  .      ",
  "   .     .      ",
  "   ............ ",
  "         .      ",
  "         .      ",
  "                "
};

// Shaded lime-green left arrow matching GTK_STOCK_GO_BACK in bin/wg
const char* kNavBackXpm[] = {
  "16 16 4 1",
  " \tc None",
  ".\tc #2E6E14",
  "+\tc #A8EA68",
  "@\tc #6EC832",
  "                ",
  "       ..       ",
  "      .+.       ",
  "     .+@.       ",
  "    .+@@.       ",
  "   .+@@@......  ",
  "  .+@@@@@@@@@.  ",
  " .+@@@@@@@@@@.  ",
  " .+@@@@@@@@@@.  ",
  "  .+@@@@@@@@@.  ",
  "   .+@@@......  ",
  "    .+@@.       ",
  "     .+@.       ",
  "      .+.       ",
  "       ..       ",
  "                "
};

// Golden-yellow disc + overlapping green right arrow matching GTK_STOCK_JUMP_TO in bin/wg
const char* kNavSyncXpm[] = {
  "16 16 7 1",
  " \tc None",
  ".\tc #2E6E14",
  "+\tc #A8EA68",
  "@\tc #6EC832",
  "#\tc #7C6010",
  "$\tc #FCE668",
  "%\tc #D8AE20",
  "      #####     ",
  "    ##$$$$%##   ",
  "   #$$$%%%%%%#  ",
  "  #$..%%%%%%%#  ",
  "  #.+.%%%%%%%%# ",
  " #.+@.%%%%%%%%# ",
  "......%%%%%%%%# ",
  ".++++@.%%%%%%%# ",
  ".@@@@@.%%%%%%%# ",
  "......%%%%%%%%# ",
  " #.+@.%%%%%%%%# ",
  "  #.+.%%%%%%%%# ",
  "  #$..%%%%%%%#  ",
  "   #$$$%%%%%%#  ",
  "    ##$%%%%##   ",
  "      #####     "
};

// Shaded lime-green right arrow matching GTK_STOCK_GO_FORWARD in bin/wg
const char* kNavNextXpm[] = {
  "16 16 4 1",
  " \tc None",
  ".\tc #2E6E14",
  "+\tc #A8EA68",
  "@\tc #6EC832",
  "                ",
  "       ..       ",
  "       .+.      ",
  "       .@+.     ",
  "       .@@+.    ",
  "  ......@@@+.   ",
  "  .@@@@@@@@@+.  ",
  "  .@@@@@@@@@@+. ",
  "  .@@@@@@@@@@+. ",
  "  .@@@@@@@@@+.  ",
  "  ......@@@+.   ",
  "       .@@+.    ",
  "       .@+.     ",
  "       .+.      ",
  "       ..       ",
  "                "
};

// Shaded lime-green right arrow + vertical bar matching GTK_STOCK_GOTO_LAST in bin/wg
const char* kNavLatestXpm[] = {
  "16 16 4 1",
  " \tc None",
  ".\tc #2E6E14",
  "+\tc #A8EA68",
  "@\tc #6EC832",
  "                ",
  "     ..    ...  ",
  "     .+.   .+.  ",
  "     .@+.  .+@. ",
  "     .@@+. .+@. ",
  " .....@@@+..+@. ",
  " .@@@@@@@@+.+@. ",
  " .@@@@@@@@@.+@. ",
  " .@@@@@@@@@.+@. ",
  " .@@@@@@@@+.+@. ",
  " .....@@@+..+@. ",
  "     .@@+. .+@. ",
  "     .@+.  .+@. ",
  "     .+.   .+@. ",
  "     ..    ...  ",
  "                "
};

// Exact depth_xpm from wg_XPM.cpp
const char* kDepthXpm[] = {
  "16 16 25 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #0D0D0D",
  "@\tc #E77F67",
  "#\tc #E36446",
  "$\tc #CA3B1B",
  "%\tc #E15433",
  "&\tc #DF421E",
  "*\tc #191919",
  "=\tc #CE4D31",
  "-\tc #306D30",
  ";\tc #449B44",
  ">\tc #3C893C",
  ",\tc #7ABA7A",
  "'\tc #46A046",
  ")\tc #3A853A",
  "!\tc #62AE62",
  "~\tc #367D36",
  "{\tc #409140",
  "]\tc #334859",
  "^\tc #4B6983",
  "/\tc #435D75",
  "(\tc #698197",
  "_\tc #70889C",
  ":\tc #566C7E",
  "                ",
  "    ............",
  "   +@#########$.",
  "  +#%&&&&&&&&$. ",
  " *#&&&&&&&&&$.  ",
  ".=$$$$$$$$$$....",
  "............-;>.",
  "  .,'''''''';). ",
  " .,!''''''''~.  ",
  ".{>>>>>>>>>>....",
  "............]^/.",
  "  .(^^^^^^^^^/. ",
  " ._:^^^^^^^^/.  ",
  ".///////////.   ",
  "............    ",
  "                "
};

const char* kNavUpXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "                ",
  "                ",
  "                ",
  "       ..       ",
  "      .++.      ",
  "     .++++.     ",
  "    .++++++.    ",
  "   .++++++++.   ",
  "  ............  ",
  "                ",
  "                ",
  "                ",
  "                ",
  "                "
};

const char* kNavDownXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "                ",
  "                ",
  "                ",
  "  ............  ",
  "   .++++++++.   ",
  "    .++++++.    ",
  "     .++++.     ",
  "      .++.      ",
  "       ..       ",
  "                ",
  "                ",
  "                ",
  "                ",
  "                "
};

const char* kNavBaseXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "                ",
  "                ",
  "                ",
  "  ............  ",
  "   .++++++++.   ",
  "    .++++++.    ",
  "     .++++.     ",
  "      .++.      ",
  "       ..       ",
  "                ",
  "  ............  ",
  "  .++++++++++.  ",
  "  ............  ",
  "                "
};

const char* kProdNavLeftXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "          .     ",
  "         ..     ",
  "        .+.     ",
  "       .++.     ",
  "      .+++.     ",
  "     .++++.     ",
  "     .++++.     ",
  "      .+++.     ",
  "       .++.     ",
  "        .+.     ",
  "         ..     ",
  "          .     ",
  "                ",
  "                "
};

const char* kProdNavSyncXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "                ",
  "                ",
  "    ........    ",
  "    .++++++.    ",
  "    .++++++.    ",
  "    .++++++.    ",
  "    .++++++.    ",
  "    .++++++.    ",
  "    .++++++.    ",
  "    ........    ",
  "                ",
  "                ",
  "                ",
  "                "
};

const char* kProdNavRightXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "     .          ",
  "     ..         ",
  "     .+.        ",
  "     .++.       ",
  "     .+++.      ",
  "     .++++.     ",
  "     .++++.     ",
  "     .+++.      ",
  "     .++.       ",
  "     .+.        ",
  "     ..         ",
  "     .          ",
  "                ",
  "                "
};

const char* kProdNavLatestXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "    .      ...  ",
  "    ..     .+.  ",
  "    .+.    .+.  ",
  "    .++.   .+.  ",
  "    .+++.  .+.  ",
  "    .++++. .+.  ",
  "    .++++. .+.  ",
  "    .+++.  .+.  ",
  "    .++.   .+.  ",
  "    .+.    .+.  ",
  "    ..     .+.  ",
  "    .      ...  ",
  "                ",
  "                "
};

const char* kProdNavLatestOldXpm[] = {
  "16 16 3 1",
  " \tc None",
  ".\tc #000000",
  "+\tc #4E8DF5",
  "                ",
  "                ",
  "         . ...  ",
  "        .. .+.  ",
  "       .+. .+.  ",
  "      .++. .+.  ",
  "     .+++. .+.  ",
  "    .++++. .+.  ",
  "    .++++. .+.  ",
  "     .+++. .+.  ",
  "      .++. .+.  ",
  "       .+. .+.  ",
  "        .. .+.  ",
  "         . ...  ",
  "                ",
  "                "
};

// Vertical cross-section curtain + transect line icon
const char* kVSliceXpm[] = {
  "16 16 7 1",
  " \tc None",
  ".\tc #FFFFFF",
  "+\tc #4FA3E3",
  "@\tc #62C462",
  "#\tc #F2C94C",
  "$\tc #EB5757",
  "%\tc #1A2433",
  "                ",
  "  ............  ",
  "  .++@@@##$$+.  ",
  "  .++@@###$$+.  ",
  "  .+@@@##$$$+.  ",
  "  .+@@####$$+.  ",
  "  .+@@@###$$+.  ",
  "  .++@@##$$$+.  ",
  "  .++++++++++.  ",
  "  ............  ",
  "                ",
  " ..          .. ",
  " .%..........%. ",
  " ..    ..    .. ",
  "                ",
  "                "
};

// 2D tracking grid table with highlighted center tracked cell
const char* kTable2DXpm[] = {
  "16 16 8 1",
  " \tc None",
  ".\tc #FFFFFF",
  "g\tc #8FA8C8",
  "+\tc #4FA3E3",
  "@\tc #62C462",
  "#\tc #F2C94C",
  "$\tc #EB5757",
  "%\tc #1A2433",
  "                ",
  " .............. ",
  " .+++g@@@@g###. ",
  " .+++g@@@@g###. ",
  " .+++g@@@@g###. ",
  " .ggg......ggg. ",
  " .@@@.$$$$.@@@. ",
  " .@@@.$%%$.@@@. ",
  " .@@@.$%%$.@@@. ",
  " .@@@.$$$$.@@@. ",
  " .ggg......ggg. ",
  " .+++g@@@@g###. ",
  " .+++g@@@@g###. ",
  " .+++g@@@@g###. ",
  " .............. ",
  "                "
};

uint32_t parseHexByte(const char* p)
{
  char buf[3] = { p[0], p[1], '\0' };
  return static_cast<uint32_t>(std::strtoul(buf, nullptr, 16));
}

bool decodeXPM16(const char* const* xpm, int dstX, int dstY, int atlasW, std::vector<uint8_t>& rgba)
{
  if (!xpm || !xpm[0]) return false;

  int w = 0, h = 0, ncolors = 0, cpp = 0;
  if (std::sscanf(xpm[0], "%d %d %d %d", &w, &h, &ncolors, &cpp) != 4) {
    return false;
  }
  if (w != kIconPx || h != kIconPx || cpp != 1 || ncolors <= 0) {
    return false;
  }

  std::array<uint32_t, 256> palette;
  palette.fill(0x00000000u);

  for (int i = 0; i < ncolors; ++i) {
    const char* line = xpm[1 + i];
    if (!line || line[0] == '\0') continue;
    unsigned char key = static_cast<unsigned char>(line[0]);
    const char* cPos = std::strstr(line + 1, "c ");
    if (!cPos) cPos = std::strstr(line + 1, "\tc ");
    if (!cPos) continue;
    const char* val = cPos + 2;
    while (*val == ' ' || *val == '\t') ++val;
    if (std::strncmp(val, "None", 4) == 0 || std::strncmp(val, "none", 4) == 0) {
      palette[key] = 0x00000000u;
    } else if (val[0] == '#' && std::strlen(val) >= 7) {
      uint32_t r = parseHexByte(val + 1);
      uint32_t g = parseHexByte(val + 3);
      uint32_t b = parseHexByte(val + 5);
      palette[key] = (0xFFu << 24) | (b << 16) | (g << 8) | r; // little-endian RGBA8
    }
  }

  for (int y = 0; y < h; ++y) {
    const char* row = xpm[1 + ncolors + y];
    if (!row) continue;
    size_t rowLen = std::strlen(row);
    for (int x = 0; x < w; ++x) {
      unsigned char ch = (static_cast<size_t>(x) < rowLen)
                           ? static_cast<unsigned char>(row[x])
                           : static_cast<unsigned char>(' ');
      uint32_t col = palette[ch];
      size_t off = (static_cast<size_t>(dstY + y) * atlasW + static_cast<size_t>(dstX + x)) * 4;
      rgba[off + 0] = static_cast<uint8_t>(col & 0xFFu);
      rgba[off + 1] = static_cast<uint8_t>((col >> 8) & 0xFFu);
      rgba[off + 2] = static_cast<uint8_t>((col >> 16) & 0xFFu);
      rgba[off + 3] = static_cast<uint8_t>((col >> 24) & 0xFFu);
    }
  }
  return true;
}

const char* const* iconXpmFor(IconId id)
{
  switch (id) {
    case IconId::ColorKey:   return kColorKeyXpm;
    case IconId::Readout:    return kReadoutXpm;
    case IconId::Loop:       return kLoopXpm;
    case IconId::AutoUpdate: return kUpdateXpm;
    case IconId::PlanView:   return kPlanViewXpm;
    case IconId::NavBack:    return kNavBackXpm;
    case IconId::NavSync:    return kNavSyncXpm;
    case IconId::NavNext:    return kNavNextXpm;
    case IconId::NavLatest:  return kNavLatestXpm;
    case IconId::Depth:      return kDepthXpm;
    case IconId::NavUp:            return kNavUpXpm;
    case IconId::NavDown:          return kNavDownXpm;
    case IconId::NavBase:          return kNavBaseXpm;
    case IconId::VSlice:           return kVSliceXpm;
    case IconId::Table2D:          return kTable2DXpm;
    case IconId::ProdNavLeft:      return kProdNavLeftXpm;
    case IconId::ProdNavSync:      return kProdNavSyncXpm;
    case IconId::ProdNavRight:     return kProdNavRightXpm;
    case IconId::ProdNavLatest:    return kProdNavLatestXpm;
    case IconId::ProdNavLatestOld: return kProdNavLatestOldXpm;
    case IconId::Count:            break;
  }
  return nullptr;
}

} // namespace

wg_IconAtlas::~wg_IconAtlas()
{
  shutdown();
}

bool wg_IconAtlas::init()
{
  if (isValid()) return true;

  constexpr int count = static_cast<int>(IconId::Count);
  myAtlasW = count * kCellPx;
  myAtlasH = kCellPx;

  std::vector<uint8_t> rgba(static_cast<size_t>(myAtlasW) * myAtlasH * 4, 0);
  for (int i = 0; i < count; ++i) {
    const char* const* xpm = iconXpmFor(static_cast<IconId>(i));
    if (xpm) {
      decodeXPM16(xpm, i * kCellPx + kGutterPx, kGutterPx, myAtlasW, rgba);
    }
  }

  sg_image_desc idesc = {};
  idesc.width = myAtlasW;
  idesc.height = myAtlasH;
  idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
  idesc.data = sg_range{rgba.data(), rgba.size()};
  idesc.label = "wg_icon_atlas_img";
  myImg = sg_make_image(&idesc);

  sg_view_desc tv = {};
  tv.texture.image = myImg;
  tv.label = "wg_icon_atlas_view";
  myTexView = sg_make_view(&tv);

  sg_sampler_desc sdesc = {};
  sdesc.min_filter = SG_FILTER_NEAREST;
  sdesc.mag_filter = SG_FILTER_NEAREST;
  sdesc.wrap_u = SG_WRAP_CLAMP_TO_EDGE;
  sdesc.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
  sdesc.label = "wg_icon_atlas_smp";
  mySampler = sg_make_sampler(&sdesc);

  return isValid();
}

void wg_IconAtlas::shutdown()
{
  if (mySampler.id != SG_INVALID_ID) {
    sg_destroy_sampler(mySampler);
    mySampler.id = SG_INVALID_ID;
  }
  if (myTexView.id != SG_INVALID_ID) {
    sg_destroy_view(myTexView);
    myTexView.id = SG_INVALID_ID;
  }
  if (myImg.id != SG_INVALID_ID) {
    sg_destroy_image(myImg);
    myImg.id = SG_INVALID_ID;
  }
  myAtlasW = 0;
  myAtlasH = 0;
}

ImTextureID wg_IconAtlas::imguiTexId() const
{
  if (!isValid()) return (ImTextureID)0;
  return static_cast<ImTextureID>(simgui_imtextureid_with_sampler(myTexView, mySampler));
}

void wg_IconAtlas::getUV(IconId id, ImVec2& uv0, ImVec2& uv1) const
{
  int idx = static_cast<int>(id);
  if (idx < 0 || idx >= static_cast<int>(IconId::Count) || myAtlasW <= 0 || myAtlasH <= 0) {
    uv0 = ImVec2(0.0f, 0.0f);
    uv1 = ImVec2(0.0f, 0.0f);
    return;
  }
  const float x0 = static_cast<float>(idx * kCellPx + kGutterPx);
  const float x1 = x0 + static_cast<float>(kIconPx);
  const float y0 = static_cast<float>(kGutterPx);
  const float y1 = y0 + static_cast<float>(kIconPx);
  uv0 = ImVec2(x0 / static_cast<float>(myAtlasW), y0 / static_cast<float>(myAtlasH));
  uv1 = ImVec2(x1 / static_cast<float>(myAtlasW), y1 / static_cast<float>(myAtlasH));
}

bool drawToolbarIconButton(const char* id,
                           const wg_IconAtlas& atlas,
                           IconId icon,
                           const char* tooltip,
                           bool toggled,
                           bool enabled,
                           float btnSize,
                           float iconSize)
{
  bool pressed = ImGui::InvisibleButton(id, ImVec2(btnSize, btnSize));
  if (!enabled) pressed = false;

  const bool hovered = enabled && ImGui::IsItemHovered();
  const bool held = enabled && ImGui::IsItemActive();

  const ImVec2 pMin = ImGui::GetItemRectMin();
  const ImVec2 pMax = ImGui::GetItemRectMax();
  ImDrawList* dl = ImGui::GetWindowDrawList();

  if (enabled) {
    const float rounding = ImGui::GetStyle().FrameRounding;
    if (held) {
      dl->AddRectFilled(pMin, pMax, ImGui::GetColorU32(ImGuiCol_ButtonActive), rounding);
      dl->AddRect(pMin, pMax, ImGui::GetColorU32(ImGuiCol_CheckMark), rounding);
    } else if (toggled) {
      ImU32 bgCol = ImGui::GetColorU32(hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
      dl->AddRectFilled(pMin, pMax, bgCol, rounding);
      dl->AddRect(pMin, pMax, ImGui::GetColorU32(ImGuiCol_CheckMark), rounding);
      // Subtle top inner shadow to convey depressed toggle state
      dl->AddLine(ImVec2(pMin.x + 2.0f, pMin.y + 1.5f),
                  ImVec2(pMax.x - 2.0f, pMin.y + 1.5f),
                  IM_COL32(0, 0, 0, 90), 1.0f);
    } else if (hovered) {
      dl->AddRectFilled(pMin, pMax, ImGui::GetColorU32(ImGuiCol_FrameBgHovered), rounding);
      dl->AddRect(pMin, pMax, ImGui::GetColorU32(ImGuiCol_Border), rounding);
    }
  }

  float ix = std::floor(pMin.x + (btnSize - iconSize) * 0.5f);
  float iy = std::floor(pMin.y + (btnSize - iconSize) * 0.5f);
  if (held) {
    ix += 1.0f;
    iy += 1.0f;
  }

  if (atlas.isValid()) {
    ImVec2 uv0, uv1;
    atlas.getUV(icon, uv0, uv1);
    ImU32 tint = enabled ? IM_COL32(255, 255, 255, 255) : IM_COL32(165, 165, 165, 95);
    dl->AddImage(atlas.imguiTexId(),
                 ImVec2(ix, iy),
                 ImVec2(ix + iconSize, iy + iconSize),
                 uv0, uv1, tint);
  }

  if (tooltip && tooltip[0] != '\0' && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("%s", tooltip);
  }

  return pressed;
}

bool drawNavIconButton(const char* id,
                       const wg_IconAtlas& atlas,
                       IconId icon,
                       const char* label,
                       const ImVec2& size,
                       bool enabled,
                       float iconSize,
                       const char* tooltip,
                       bool iconOnRight)
{
  ImGui::BeginDisabled(!enabled);
  bool pressed = ImGui::Button(id, size);

  const ImVec2 pMin = ImGui::GetItemRectMin();
  const ImVec2 pMax = ImGui::GetItemRectMax();
  const float btnW = pMax.x - pMin.x;
  const float btnH = pMax.y - pMin.y;
  float drawIconSz = std::min(iconSize, std::max(8.0f, std::floor(btnH - 4.0f)));

  const ImGuiStyle& st = ImGui::GetStyle();
  float padX = std::max(4.0f, std::round(st.FramePadding.x * 0.75f));
  float gap = std::max(3.0f, std::round(st.ItemInnerSpacing.x));
  const bool hasLabel = (label != nullptr && label[0] != '\0');
  const ImVec2 textSz = hasLabel ? ImGui::CalcTextSize(label) : ImVec2(0.0f, 0.0f);
  if (drawIconSz > 16.0f &&
      btnW < padX * 2.0f + drawIconSz + (hasLabel ? (gap + textSz.x) : 0.0f)) {
    drawIconSz = 16.0f;
  }
  if (btnW < padX * 2.0f + drawIconSz + (hasLabel ? (gap + textSz.x) : 0.0f)) {
    padX = 3.0f;
    gap = 3.0f;
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->PushClipRect(pMin, pMax, true);

  const float ix = iconOnRight
    ? std::floor(pMax.x - padX - drawIconSz)
    : std::floor(pMin.x + padX);
  const float iy = std::floor(pMin.y + (btnH - drawIconSz) * 0.5f);
  if (atlas.isValid()) {
    ImVec2 uv0, uv1;
    atlas.getUV(icon, uv0, uv1);
    const ImU32 tint = enabled ? IM_COL32(255, 255, 255, 255) : IM_COL32(180, 180, 180, 110);
    dl->AddImage(atlas.imguiTexId(),
                 ImVec2(ix, iy),
                 ImVec2(ix + drawIconSz, iy + drawIconSz),
                 uv0, uv1, tint);
  }

  if (hasLabel) {
    const float textMinX = iconOnRight ? (pMin.x + padX) : (ix + drawIconSz + gap);
    const float textMaxX = iconOnRight
      ? std::max(textMinX, ix - gap)
      : std::max(textMinX, pMax.x - padX);
    const float availTextW = textMaxX - textMinX;
    const float tx = (availTextW > textSz.x)
      ? std::floor(textMinX + (availTextW - textSz.x) * 0.5f)
      : std::floor(textMinX);
    const float ty = std::floor(pMin.y + (btnH - textSz.y) * 0.5f);
    dl->PushClipRect(ImVec2(textMinX, pMin.y), ImVec2(textMaxX, pMax.y), true);
    dl->AddText(ImVec2(tx, ty), ImGui::GetColorU32(ImGuiCol_Text), label);
    dl->PopClipRect();
  }

  dl->PopClipRect();
  ImGui::EndDisabled();

  if (tooltip && tooltip[0] != '\0' && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("%s", tooltip);
  }

  return enabled && pressed;
}

void drawToolbarSeparator(float btnHeight, float lineHeight)
{
  const float sepW = 7.0f;
  ImGui::Dummy(ImVec2(sepW, btnHeight));
  const ImVec2 pMin = ImGui::GetItemRectMin();
  const ImVec2 pMax = ImGui::GetItemRectMax();
  const float x = std::floor((pMin.x + pMax.x) * 0.5f) + 0.5f;
  const float yPad = (btnHeight - lineHeight) * 0.5f;
  ImGui::GetWindowDrawList()->AddLine(ImVec2(x, pMin.y + yPad),
                                      ImVec2(x, pMax.y - yPad),
                                      ImGui::GetColorU32(ImGuiCol_Separator),
                                      1.0f);
}

} // namespace w2sdl
