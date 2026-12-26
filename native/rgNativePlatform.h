#pragma once

#include "rgBackend.h"

namespace w2sdl
{

class RgNativePlatform final : public IPlatform
{
public:
  std::string defaultPrefPath() const override;
  bool loadPrefs(const std::string& customPath, PrefState& outState) override;
  bool savePrefs(const PrefState& state) override;

  bool saveSnapshotRGBA(const std::string& path, int w, int h,
                        const std::vector<uint8_t>& topDownRGBA) override;
  bool saveTextFile(const std::string& path,
                    const std::string& content,
                    const std::string& mimeType = "text/plain;charset=utf-8") override;
  std::string resolveNextSnapshotPath(const std::string& directory,
                                      const std::string& filenamePattern,
                                      const std::string& winToken,
                                      const std::string& timeToken,
                                      const std::string& prodToken,
                                      const std::string& subToken) const override;

  std::string currentWorkingDirectory() const override;
  std::string defaultTempDirectory() const override;
  std::string configLocationDisplay() const override;
  bool isWebPlatform() const override { return false; }
};

} // namespace w2sdl
