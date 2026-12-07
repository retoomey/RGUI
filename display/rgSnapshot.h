#pragma once

#include <cstdint>
#include <vector>

namespace w2sdl
{

bool captureFramebufferRect(int x0, int yTop, int x1, int yBot,
                            int fbW, int fbH,
                            int targetW, int targetH,
                            int& outW, int& outH,
                            std::vector<uint8_t>& outTopDownRGBA);

} // namespace w2sdl
