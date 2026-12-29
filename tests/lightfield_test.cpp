#include "lightfield.h"
#include <iostream>
#include <limits>
#include <random>

bool check(bool value, const char *label)
{
    if (!value) std::cerr << label << '\n';
    return value;
}

/** Evaluates every source in every cell: slow, but independent of the bounds used by sample(). */
std::vector<uint32_t> referenceField(int width, int height, double originX, double originY, uint32_t ambient,
    const std::vector<LightField::Source> &sources, const std::vector<size_t> &firstSource)
{
    std::vector<uint32_t> output;
    for (int cell = 0; cell < width * height; ++cell) {
        int channels[3] = {int(ambient & 255), int(ambient >> 8 & 255), int(ambient >> 16 & 255)};
        for (size_t index = firstSource[cell]; index < sources.size(); ++index) {
            const auto &source = sources[index];
            const double distance
                = std::hypot(originX + cell % width - source.x, originY + cell / width - source.y);
            const double strength = std::clamp((source.level - distance) / 5.0, 0.0, 1.0);
            if (source.level <= 0 || strength < 0.01) continue;
            const int levels[3] = {source.color / 36 % 6, source.color / 6 % 6, source.color % 6};
            for (int channel = 0; channel < 3; ++channel)
                channels[channel] = std::max(channels[channel], int(levels[channel] * 51 * strength));
        }
        output.push_back(
            0xff000000u | uint32_t(channels[0]) | uint32_t(channels[1]) << 8 | uint32_t(channels[2]) << 16);
    }
    return output;
}

/** Random fields, including fractional sources, floor cuts and lights outside the grid. */
bool matchesReference()
{
    std::mt19937 random(7);
    const auto below = [&random](int limit) { return int(random() % unsigned(limit)); };
    for (int round = 0; round < 200; ++round) {
        const int width = 1 + below(40);
        const int height = 1 + below(30);
        const double originX = below(60) - 30;
        const double originY = below(60) - 30;
        std::vector<LightField::Source> sources(size_t(below(40)));
        for (auto &source : sources) {
            source = {originX + (below(width * 32 + 640) - 320) / 32.0,
                originY + (below(height * 32 + 640) - 320) / 32.0, below(256), below(14)};
        }
        std::vector<size_t> firstSource(size_t(width) * height);
        for (auto &first : firstSource) first = size_t(below(int(sources.size()) + 1));
        const uint32_t ambient = 0xff000000u | (random() & 0x3f3f3fu);
        if (LightField::sample(width, height, originX, originY, ambient, sources, &firstSource)
            != referenceField(width, height, originX, originY, ambient, sources, firstSource))
            return false;
    }
    return true;
}

int main()
{
    using LightField::Source;
    const uint32_t ambient = 0xff21160bu;
    if (!check(LightField::sample(0, 4, 0, 0, ambient, {}).empty(), "empty field")) return 1;
    if (!check(LightField::sample(2, 2, 0, 0, ambient, {}) == std::vector<uint32_t>(4, ambient), "ambient")) return 1;
    auto radial = LightField::sample(7, 1, 0, 0, 0xff000000, {{0, 0, 215, 6}});
    if (!check(radial == std::vector<uint32_t>({0xffffffff, 0xffffffff, 0xffcccccc,
                   0xff999999, 0xff666666, 0xff333333, 0xff000000}), "white linear radial profile")) return 1;
    if (!check(LightField::sample(1, 1, 0, 0, ambient, {{0, 0, 180, 5}, {0, 0, 5, 5}})[0]
                  == 0xffff16ff, "channel maximum, not additive blending")) return 1;
    std::vector<size_t> cut{1};
    if (!check(LightField::sample(1, 1, 0, 0, 0xff000000, {{0, 0, 180, 5}, {0, 0, 5, 5}}, &cut)[0]
                  == 0xffff0000, "per-cell floor cut")) return 1;
    if (!check(LightField::sample(1, 1, 0, 0, 0xff000000, {{0.5, 0, 215, 5}})[0]
                  == 0xffe5e5e5, "fractional player position")) return 1;
    const std::vector<Source> sources{{-3, -2, 180, 7}, {2.5, 1.5, 215, 8}, {8, -1, 30, 6}};
    const auto entire = LightField::sample(12, 8, -5, -4, ambient, sources);
    const auto left = LightField::sample(6, 8, -5, -4, ambient, sources);
    const auto right = LightField::sample(6, 8, 1, -4, ambient, sources);
    for (int row = 0; row < 8; ++row)
        for (int col = 0; col < 12; ++col)
            if (!check(entire[row * 12 + col] == (col < 6 ? left[row * 6 + col] : right[row * 6 + col - 6]),
                       "chunk boundary invariance")) return 1;
    if (!check(matchesReference(), "bounded sources match the full evaluation")) return 1;
    cut.clear();
    if (!check(LightField::sample(1, 1, 0, 0, ambient, {}, &cut).empty(), "invalid cut dimensions")) return 1;
    if (!check(LightField::sample(1, 1, 0, 0, ambient, {{0, 0, 215, 0},
                    {0, std::numeric_limits<double>::quiet_NaN(), 215, 8}})[0] == ambient, "invalid emitter")) return 1;
    return 0;
}
