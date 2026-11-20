#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace map_generator {
inline constexpr int islandControlsVersion = 9;
inline constexpr int landscapeTypesVersion = 10;
inline constexpr int minIslandAreaVersion = 11;
inline constexpr int landscapeBorderVersion = 12;
inline constexpr int landscapeShapeControlsVersion = 13;
inline constexpr int naturalShoreVersion = 14;
inline constexpr int roundedCornersVersion = 15;
inline constexpr int landscapeWaterRangeVersion = 16;
inline constexpr int fjordFlankVersion = 17;
inline constexpr int isthmusCoastVersion = 18;
inline constexpr int reliefLandformsVersion = 19;
inline constexpr int fjordWaterMinimumVersion = 20;
inline constexpr int smoothShoreVersion = 21;
inline constexpr int reliefControlsVersion = 22;
inline constexpr int mountainRangesVersion = 23;
inline constexpr int mountainRangeSizeVersion = 24;
inline constexpr int windingMountainRangesVersion = 25;
inline constexpr int groundVariationVersion = 26;
inline constexpr int valleyWidthVersion = 27;
inline constexpr int mountainRiversVersion = 28;
inline constexpr int mesaProfilesVersion = 29;
inline constexpr int spineGravelVersion = 30;
inline constexpr int hillFormationsVersion = 31;
inline constexpr int rockySlopesVersion = 32;
inline constexpr int ruggedLandformsVersion = 33;
inline constexpr int fullerRockFacesVersion = 34;
inline constexpr int variedPeninsulaVersion = 35;
inline constexpr int fjordShoreHillsVersion = 36;
inline constexpr int broadFjordHillsVersion = 37;
inline constexpr int isthmusIslandsVersion = 38;
inline constexpr int windingMainlandShoreVersion = 39;
inline constexpr int peninsulaIslandsVersion = 40;
inline constexpr int rangeDepositsVersion = 41;
inline constexpr int customsFoundationVersion = 42;
inline constexpr int latestGeneratorVersion = customsFoundationVersion;

enum class Landscape {
    Classic, Mainland, SplitMainland, Archipelago, Peninsula, Atoll, Fjord, Isthmus, RiverDelta, Rivers,
    MountainSpine, HighBasin, MesaCountry, VolcanicCaldera, RiftValley, MountainRanges
};

struct WaterCoverageRange {
    int minimum = 0;
    int maximum = 100;
};

struct LandscapePreset {
    const char* id;
    const char* name;
    int waterPercent;
    int coastPercent;
    WaterCoverageRange waterRange;
};

inline constexpr std::array landscapePresets{
    LandscapePreset{"classic", "Lake", 18, 0, {0, 65}},
    LandscapePreset{"mainland", "Mainland", 25, 25, {20, 88}},
    LandscapePreset{"split-mainland", "Split mainland", 40, 25, {19, 80}},
    LandscapePreset{"archipelago", "Archipelago", 65, 75, {57, 90}},
    LandscapePreset{"peninsula", "Peninsula", 38, 55, {30, 72}},
    LandscapePreset{"atoll", "Atoll", 65, 100, {45, 85}},
    LandscapePreset{"fjord", "Fjord", 42, 45, {35, 52}},
    LandscapePreset{"isthmus", "Isthmus", 55, 25, {45, 88}},
    LandscapePreset{"river-delta", "River delta", 24, 30, {16, 45}},
    LandscapePreset{"rivers", "Rivers", 18, 20, {0, 38}},
    LandscapePreset{"mountain-spine", "Mountain spine", 0, 0, {0, 0}},
    LandscapePreset{"high-basin", "High basin", 0, 0, {0, 0}},
    LandscapePreset{"mesa-country", "Mesa country", 0, 0, {0, 0}},
    LandscapePreset{"volcanic-caldera", "Volcanic caldera", 0, 0, {0, 0}},
    LandscapePreset{"rift-valley", "Rift valley", 0, 0, {0, 0}},
    LandscapePreset{"mountain-ranges", "Mountain ranges", 0, 0, {0, 0}},
};

struct BeachSettings {
    static constexpr float minAllowedAngle = 5.0f;
    static constexpr float maxAllowedAngle = 45.0f;
    bool varied = false;
    float fixedAngle = 13.0f;
    float minAngle = minAllowedAngle;
    float maxAngle = 37.0f;

    bool operator==(const BeachSettings&) const = default;
};

struct IslandSettings {
    static constexpr int maxCount = 32;
    static constexpr int defaultBorderConnections = 2;
    static constexpr float minAreaKm2 = 0.1f;
    static constexpr float maxAreaKm2 = 6.0f;
    static constexpr float maxGapKm = 3.0f;
    // Zero uses the seed and water target to select the value.
    int count = 0;
    float areaKm2 = 0.0f;
    float gapKm = 0.0f;
    float minimumAreaKm2 = 0.0f;
    int borderConnections = defaultBorderConnections;

    bool operator==(const IslandSettings&) const = default;
};

struct LandscapeShapeSettings {
    static constexpr int maxPeninsulaIslands = 4;
    int peninsulaIslands = 0;
    static constexpr int maxAtollBridges = 4;
    static constexpr int maxDeltaArms = 6;
    static constexpr int maxRivers = 8;
    int atollBridges = 0;
    int deltaArms = 3;
    int rivers = 3;
    bool riftRiver = false;

    bool operator==(const LandscapeShapeSettings&) const = default;
};

struct RidgeSettings {
    static constexpr int autoAngle = -1;
    static constexpr int maxAngle = 179;
    int height = 350;
    float widthKm = 5.75f;
    int angle = autoAngle;
    bool raisedDepositsOnly = false;

    bool operator==(const RidgeSettings&) const = default;
};

struct ReliefSettings {
    static constexpr int minHeight = 40;
    static constexpr int maxHeight = 440;
    static constexpr int maxPlateaus = 12;
    static constexpr int maxMesaRivers = 3;
    static constexpr int maxRangeRivers = 3;
    static constexpr int minRanges = 2;
    static constexpr int maxRanges = 8;
    static constexpr int defaultRanges = 4;
    static constexpr int defaultRangeHeight = 350;
    static constexpr float minRangeWidthKm = 0.5f;
    static constexpr float maxRangeWidthKm = 2.5f;
    static constexpr float defaultRangeWidthKm = 1.3f;
    static constexpr float minRangeLengthKm = 2.0f;
    static constexpr float previousMaxRangeLengthKm = 8.0f;
    static constexpr float maxRangeLengthKm = 25.0f;
    static constexpr float defaultRangeLengthKm = 5.0f;
    static constexpr int minValleySlope = 5;
    static constexpr int maxValleySlope = 45;
    static constexpr float minValleyWidthKm = 1.0f;
    static constexpr float maxValleyWidthKm = 8.0f;
    static constexpr float defaultValleyWidthKm = 2.87f;
    static constexpr float minSpineWidth = 2.0f;
    static constexpr float maxSpineWidth = 10.0f;
    static constexpr float minBasinWidth = 0.8f;
    static constexpr float maxBasinWidth = 5.5f;
    RidgeSettings spine{};
    RidgeSettings basin{245, 5.0f};
    int plateaus = 6;
    int plateauHeight = 290;
    int mesaRivers = 1;
    int valleyHeight = 290;
    int valleySlope = 12;
    int ranges = defaultRanges;
    int rangeHeight = defaultRangeHeight;
    float rangeWidthKm = defaultRangeWidthKm;
    float rangeLengthKm = defaultRangeLengthKm;
    float valleyWidthKm = defaultValleyWidthKm;
    int rangeRivers = 0;
    bool rangeDepositsOnly = false;

    bool operator==(const ReliefSettings&) const = default;
};

struct TerrainSetup {
    static constexpr int maxHillHeight = 440;
    static constexpr int maxGroundVariation = 30;
    static constexpr int minGroundBaseHeight = 2;
    static constexpr int maxGroundBaseHeight = 100;
    std::uint64_t seed = 1;
    int waterPercent = 18;
    int coastPercent = 0;
    int hillCount = 5;
    int hillHeight = 160;
    int hillSlope = 15;
    int hillCoverage = 30;
    int generatorVersion = latestGeneratorVersion;
    Landscape landscape = Landscape::Classic;
    BeachSettings beach{};
    IslandSettings islands{};
    LandscapeShapeSettings shape{};
    ReliefSettings relief{};
    int groundVariation = 0;
    int groundBaseHeight = 10;

    bool operator==(const TerrainSetup&) const = default;
};

inline bool UsesLandformRelief(Landscape landscape)
{
    return landscape >= Landscape::MountainSpine && landscape <= Landscape::MountainRanges;
}

inline float RangeLengthLimit(const TerrainSetup& setup)
{
    return setup.generatorVersion >= windingMountainRangesVersion ? ReliefSettings::maxRangeLengthKm :
        ReliefSettings::previousMaxRangeLengthKm;
}

inline bool UsesLakeCoverage(const TerrainSetup& setup)
{
    return (setup.landscape == Landscape::Rivers && setup.generatorVersion >= naturalShoreVersion) ||
        (setup.landscape == Landscape::MountainRanges && setup.generatorVersion >= mountainRiversVersion);
}

inline WaterCoverageRange WaterLimits(const TerrainSetup& setup)
{
    const auto index = static_cast<std::size_t>(setup.landscape);
    if (setup.generatorVersion < landscapeWaterRangeVersion || index >= landscapePresets.size()) return {};
    if (setup.landscape == Landscape::MountainRanges && UsesLakeCoverage(setup)) {
        return landscapePresets[static_cast<std::size_t>(Landscape::Rivers)].waterRange;
    }
    auto range = landscapePresets[index].waterRange;
    if (setup.landscape == Landscape::Fjord && setup.generatorVersion < fjordWaterMinimumVersion) range.minimum = 20;
    return range;
}

struct TerrainLayout {
    static constexpr int size = 257;
    static constexpr int playableMin = 26;
    static constexpr int playableMax = 230;
    static constexpr float worldSizeMetres = 20000.0f;
    static constexpr float playableBorderMetres = 8000.0f;
    static constexpr float gameHeightScale = 600.0f;
    static constexpr float gameHeightOffset = -120.0f;
    static constexpr float dryDepositElevation = 2.0f;
    std::vector<float> elevation;
    float waterPercent = 0;
    float coastPercent = 0;
    float lakePercent = 0;
    int hillCount = 0;
    float hillCoveragePercent = 0;
    int islandCount = 0;
    int connectedIslandCount = 0;
    int undersizedIslandCount = 0;
    float maxHillSlope = 0;
    float maxHillRise = 0;
    bool smoothShore = false;
    float minimumDepositElevation = dryDepositElevation;
    std::vector<bool> raisedDepositGround;
    bool gravelOutsideRaisedGround = false;
    int plateauCount = 0;
    int rangeCount = 0;
    float longestRangeKm = 0.0f;
};

bool ParseSeed(std::string_view text, std::uint64_t& value);
bool IsValid(const TerrainSetup& setup);
TerrainLayout GenerateDefaultTerrain(const TerrainSetup& setup);
std::vector<float> MakeGameHeightmap(const TerrainLayout& layout);
}
