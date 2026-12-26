#include "rgNativePlatform.h"
#include "rgPrefsNative.h"

#include <png.h>
#include <rOS.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace w2sdl
{

namespace
{

bool endsWithIgnoreCase(const std::string& str, const std::string& suffix)
{
  if (str.size() < suffix.size()) return false;
  const size_t off = str.size() - suffix.size();
  for (size_t i = 0; i < suffix.size(); ++i) {
    const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(str[off + i])));
    const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(suffix[i])));
    if (a != b) return false;
  }
  return true;
}

void replaceAllTokens(std::string& s, const std::string& from, const std::string& to)
{
  if (from.empty()) return;
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
}

bool writeRGBAasPNG(const std::string& path, int w, int h, const std::vector<uint8_t>& topDownRGBA)
{
  FILE* fp = std::fopen(path.c_str(), "wb");
  if (!fp) return false;

  png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
  if (!png) {
    std::fclose(fp);
    return false;
  }
  png_infop info = png_create_info_struct(png);
  if (!info) {
    png_destroy_write_struct(&png, nullptr);
    std::fclose(fp);
    return false;
  }
  if (setjmp(png_jmpbuf(png))) {
    png_destroy_write_struct(&png, &info);
    std::fclose(fp);
    return false;
  }

  png_init_io(png, fp);
  png_set_IHDR(png, info, static_cast<png_uint_32>(w), static_cast<png_uint_32>(h),
               8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  png_write_info(png, info);

  std::vector<png_bytep> rowPtrs(static_cast<size_t>(h));
  for (int y = 0; y < h; ++y) {
    rowPtrs[static_cast<size_t>(y)] =
      const_cast<png_bytep>(&topDownRGBA[static_cast<size_t>(y) * static_cast<size_t>(w) * 4]);
  }
  png_write_image(png, rowPtrs.data());
  png_write_end(png, nullptr);
  png_destroy_write_struct(&png, &info);
  std::fclose(fp);
  return true;
}

bool writeRGBAasPPM(const std::string& path, int w, int h, const std::vector<uint8_t>& topDownRGBA)
{
  std::ofstream ofs(path, std::ios::out | std::ios::binary);
  if (!ofs.good()) return false;
  ofs << "P6\n" << w << " " << h << "\n255\n";
  const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
  std::vector<uint8_t> rgb(n * 3);
  for (size_t i = 0; i < n; ++i) {
    rgb[i * 3 + 0] = topDownRGBA[i * 4 + 0];
    rgb[i * 3 + 1] = topDownRGBA[i * 4 + 1];
    rgb[i * 3 + 2] = topDownRGBA[i * 4 + 2];
  }
  ofs.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
  return ofs.good();
}

} // namespace

std::string RgNativePlatform::defaultPrefPath() const
{
  return wg_Prefs::defaultPrefPath();
}

bool RgNativePlatform::loadPrefs(const std::string& customPath, PrefState& outState)
{
  return wg_Prefs::load(customPath, outState);
}

bool RgNativePlatform::savePrefs(const PrefState& state)
{
  return wg_Prefs::save(state);
}

bool RgNativePlatform::saveSnapshotRGBA(const std::string& path, int w, int h,
                                        const std::vector<uint8_t>& topDownRGBA)
{
  if (path.empty() || w <= 0 || h <= 0) return false;
  if (endsWithIgnoreCase(path, ".ppm")) {
    return writeRGBAasPPM(path, w, h, topDownRGBA);
  }
  return writeRGBAasPNG(path, w, h, topDownRGBA);
}

bool RgNativePlatform::saveTextFile(const std::string& path,
                                    const std::string& content,
                                    const std::string& /*mimeType*/)
{
  if (path.empty()) return false;
  std::ofstream ofs(path, std::ios::out | std::ios::binary);
  if (!ofs.good()) return false;
  ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
  return ofs.good();
}

std::string RgNativePlatform::resolveNextSnapshotPath(const std::string& directory,
                                                    const std::string& filenamePattern,
                                                    const std::string& winToken,
                                                    const std::string& timeToken,
                                                    const std::string& prodToken,
                                                    const std::string& subToken) const
{
  const std::string pat = filenamePattern.empty()
                            ? std::string("w2image-%p-%t-%c.png")
                            : filenamePattern;
  const std::string dir = directory.empty()
                            ? std::filesystem::current_path().string()
                            : directory;
  for (int count = 1; count < 10000; ++count) {
    std::string fname = pat;
    replaceAllTokens(fname, "%n", winToken);
    replaceAllTokens(fname, "%t", timeToken);
    replaceAllTokens(fname, "%p", prodToken);
    replaceAllTokens(fname, "%s", subToken);
    replaceAllTokens(fname, "%c", std::to_string(count));
    if (fname.find('.') == std::string::npos) fname += ".png";
    std::string full = dir.empty() ? fname : (std::filesystem::path(dir) / fname).string();
    if (!std::filesystem::exists(full)) {
      return full;
    }
  }
  return "w2image-snapshot.png";
}

std::string RgNativePlatform::currentWorkingDirectory() const
{
  return rapio::OS::getCurrentDirectory();
}

std::string RgNativePlatform::defaultTempDirectory() const
{
  const char* tmpEnv = std::getenv("TMPDIR");
  return (tmpEnv && *tmpEnv) ? std::string(tmpEnv) : std::string("/tmp");
}

std::string RgNativePlatform::configLocationDisplay() const
{
  const char* cfg = std::getenv("W2_CONFIG_LOCATION");
  return (cfg && cfg[0] != '\0') ? std::string(cfg) : std::string("(unset)");
}

} // namespace w2sdl
