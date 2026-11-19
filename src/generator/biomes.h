#pragma once

#include <array>
#include <string_view>

namespace map_generator {
enum class Biome { Default, Desert, Jungle, Siberia };

struct BiomeInfo {
    const char* name;
    std::string_view id;
    std::string_view mapData;
    const char* stockMap;
};

inline constexpr std::array biomes{
    BiomeInfo{"Default", "default", "wrsr-1.1.1.13-default-20km", "terrainblank"},
    BiomeInfo{"Desert", "desert", "wrsr-1.1.1.13-desert-20km", "dlc2/terrains_new/terrain_desert"},
    BiomeInfo{"Jungle", "jungle", "wrsr-1.1.1.13-jungle-20km", "dlc2/terrains_new/terrain_jungle"},
    BiomeInfo{"Siberia", "siberia", "wrsr-1.1.1.13-siberia-20km", "dlc2/terrains_new/terrain_siberia"},
};

constexpr std::size_t BiomeIndex(Biome biome)
{
    return static_cast<std::size_t>(biome);
}
}
