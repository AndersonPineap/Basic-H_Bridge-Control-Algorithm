#pragma once
#include "control.hpp"
#include <array>

namespace bridge {
constexpr int oledWidth = 128, oledHeight = 64;
using OledFrame = std::array<uint8_t, oledWidth*oledHeight/8>;
inline void setOledPixel(OledFrame& f, int x, int y)
{
    if (unsigned(x)<oledWidth && unsigned(y)<oledHeight)
        f[(y/8)*oledWidth+x] |= 1u<<(y%8);
}
void render(OledFrame& frame, const View& v);
void display(const View& v);
} // namespace bridge
