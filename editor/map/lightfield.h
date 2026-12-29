#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

// DME's grid sampler: every source writes only the cells inside its radius, so
// the cost follows the lit area instead of cells times sources. The field has
// no dependency on map storage or Qt.
namespace LightField {
struct Source {
    double x, y;
    int color, level;
};

inline std::vector<uint32_t> sample(int width, int height, double originX, double originY,
                                    uint32_t ambient, const std::vector<Source> &sources,
                                    const std::vector<size_t> *firstSource = nullptr)
{
    if (width <= 0 || height <= 0 || !std::isfinite(originX) || !std::isfinite(originY)) return {};
    const size_t cells = size_t(width) * size_t(height);
    if (firstSource && firstSource->size() != cells) return {};
    using Rgb = std::array<int, 3>;
    std::vector<Rgb> field(cells, Rgb{int(ambient & 255), int(ambient >> 8 & 255), int(ambient >> 16 & 255)});
    for (size_t index = 0; index < sources.size(); ++index) {
        const auto &source = sources[index];
        if (source.level <= 0 || !std::isfinite(source.x) || !std::isfinite(source.y)) continue;
        const double top = std::max(0.0, std::ceil(source.y - source.level - originY));
        const double bottom = std::min(double(height - 1), std::floor(source.y + source.level - originY));
        const double left = std::max(0.0, std::ceil(source.x - source.level - originX));
        const double right = std::min(double(width - 1), std::floor(source.x + source.level - originX));
        if (top > bottom || left > right) continue;
        const unsigned color = unsigned(source.color) & 255u;
        const Rgb rgb{int(color / 36 % 6) * 51, int(color / 6 % 6) * 51, int(color % 6) * 51};
        for (int row = int(top); row <= int(bottom); ++row) {
            for (int column = int(left); column <= int(right); ++column) {
                const size_t cell = size_t(row) * width + column;
                if (firstSource && index < (*firstSource)[cell]) continue;
                const double distance = std::hypot(originX + column - source.x, originY + row - source.y);
                const double strength = std::clamp((source.level - distance) / 5.0, 0.0, 1.0);
                if (strength < 0.01) continue;
                Rgb &channels = field[cell];
                for (size_t channel = 0; channel < channels.size(); ++channel)
                    channels[channel] = std::max(channels[channel], int(rgb[channel] * strength));
            }
        }
    }
    std::vector<uint32_t> output(cells);
    for (size_t cell = 0; cell < cells; ++cell) {
        output[cell] = 0xff000000u | uint32_t(field[cell][0]) | uint32_t(field[cell][1]) << 8
            | uint32_t(field[cell][2]) << 16;
    }
    return output;
}
}
