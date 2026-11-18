#pragma once

#include <array>
#include <filesystem>
#include <span>
#include <vector>

namespace map_generator {
struct HeightmapDds {
    static constexpr int size = 2048;
    std::array<char, 128> header{};
    std::vector<float> samples;
};

bool ReadHeightmapDds(const std::filesystem::path& path, HeightmapDds& heightmap);
bool HasNormalizedSamples(const HeightmapDds& heightmap);
bool WriteHeightmapDds(const std::filesystem::path& path, std::span<const float> samples);
}
