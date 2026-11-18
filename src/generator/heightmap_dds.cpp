#include "heightmap_dds.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <utility>

namespace map_generator {
namespace {
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(float) == 4);

std::uint32_t ReadWord(const std::array<char, 128>& header, std::size_t offset)
{
    std::uint32_t value;
    std::memcpy(&value, header.data() + offset, sizeof(value));
    return value;
}

bool HasStockFormat(const std::array<char, 128>& header)
{
    constexpr auto size = HeightmapDds::size;
    return ReadWord(header, 0) == 0x20534444 && ReadWord(header, 4) == 124 &&
           ReadWord(header, 12) == size && ReadWord(header, 16) == size &&
           ReadWord(header, 20) == size * sizeof(float) && ReadWord(header, 28) == 1 &&
           ReadWord(header, 76) == 32 && ReadWord(header, 80) == 4 && ReadWord(header, 84) == 114;
}
}

bool ReadHeightmapDds(const std::filesystem::path& path, HeightmapDds& heightmap)
{
    HeightmapDds loaded;
    std::ifstream input(path, std::ios::binary);
    if (!input.read(loaded.header.data(), loaded.header.size()) || !HasStockFormat(loaded.header)) {
        return false;
    }
    loaded.samples.resize(static_cast<std::size_t>(HeightmapDds::size) * HeightmapDds::size);
    const auto sampleBytes = static_cast<std::streamsize>(loaded.samples.size() * sizeof(float));
    if (!input.read(reinterpret_cast<char*>(loaded.samples.data()), sampleBytes) ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) {
        return false;
    }
    heightmap = std::move(loaded);
    return true;
}

bool HasNormalizedSamples(const HeightmapDds& heightmap)
{
    return std::ranges::all_of(heightmap.samples, [](float sample) { return sample >= 0.0f && sample <= 1.0f; });
}

bool WriteHeightmapDds(const std::filesystem::path& path, std::span<const float> samples)
{
    constexpr int size = HeightmapDds::size;
    if (samples.size() != size * size || std::filesystem::exists(path)) return false;

    // Legacy DDS with D3DFMT_R32F and one level.
    constexpr std::array<std::uint32_t, 32> header{
        0x20534444, 124, 0x2100F, size, size, size * sizeof(float), 0, 1,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        32, 4, 114, 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0
    };
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
    output.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size_bytes()));
    output.close();
    return static_cast<bool>(output);
}
}
