#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace map_generator {
inline constexpr int latestGeneratorVersion = 7;

enum class Landscape { Classic, Mainland, SplitMainland, Archipelago };

struct LandscapePreset {
    const char* id;
    const char* name;
    int waterPercent;
    int coastPercent;
};

inline constexpr std::array landscapePresets{
    LandscapePreset{"classic", "Classic", 18, 0},
    LandscapePreset{"mainland", "Mainland", 25, 25},
    LandscapePreset{"split-mainland", "Split mainland", 40, 25},
    LandscapePreset{"archipelago", "Archipelago", 65, 75},
};

struct BeachSettings {
    static constexpr float minAllowedAngle = 0.5f;
    static constexpr float maxAllowedAngle = 40.0f;
    static constexpr float defaultAngle = 2.93f;
    bool varied = false;
    float fixedAngle = defaultAngle;
    float minAngle = 1.0f;
    float maxAngle = 37.0f;

    bool operator==(const BeachSettings&) const = default;
};

struct TerrainSetup {
    static constexpr int maxHillHeight = 440;
    std::uint64_t seed = 1;
    int waterPercent = 18;
    int coastPercent = 0;
    int hillCount = 5;
    int hillHeight = 160;
    int hillSlope = 15;
    int generatorVersion = latestGeneratorVersion;
    Landscape landscape = Landscape::Classic;
    BeachSettings beach{};

    bool operator==(const TerrainSetup&) const = default;
};

struct TerrainLayout {
    static constexpr int size = 257;
    static constexpr int playableMin = 26;
    static constexpr int playableMax = 230;
    static constexpr float worldSizeMetres = 20000.0f;
    static constexpr float playableBorderMetres = 8000.0f;
    static constexpr float gameHeightScale = 600.0f;
    static constexpr float gameHeightOffset = -120.0f;
    std::vector<float> elevation;
    float waterPercent = 0;
    float coastPercent = 0;
    int hillCount = 0;
    float maxHillSlope = 0;
    float maxHillRise = 0;
};

bool ParseSeed(std::string_view text, std::uint64_t& value);
bool IsValid(const TerrainSetup& setup);
TerrainLayout GenerateDefaultTerrain(const TerrainSetup& setup);
std::vector<float> MakeGameHeightmap(const TerrainLayout& layout);
}
