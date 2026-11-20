#pragma once

#include "default_terrain.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace map_generator {
inline constexpr std::array depositNames{"Coal", "Iron", "Oil", "Uranium", "Bauxite", "Gravel"};
inline constexpr std::array depositCounts{5, 5, 4, 3, 3, 5};
inline constexpr std::size_t coalIndex = 0;
inline constexpr std::size_t ironIndex = 1;
inline constexpr std::size_t uraniumIndex = 3;
inline constexpr std::size_t gravelIndex = depositNames.size() - 1;
inline constexpr int resourceMapSize = 1024;
inline constexpr int gravelMaskSize = 2048;
inline constexpr std::size_t depositOutlineSize = 32;

struct DepositSettings {
    static constexpr int legacyDensity = -1;
    static constexpr int minCount = 1;
    static constexpr int maxCount = 20;
    static constexpr float minAllowedArea = 0.05f;
    static constexpr float maxAllowedArea = 2.0f;
    static constexpr float maxSpacingKm = 6.0f;
    static constexpr float maxBorderDistanceKm = TerrainLayout::playableBorderMetres / 1000.0f;
    bool enabled = true;
    int richness = 75;
    float minAreaKm2 = 0.10f;
    float maxAreaKm2 = 0.25f;
    float spacingKm = 0.50f;
    int count = 5;
    std::uint64_t seed = 0;
    float borderDistanceKm = 0.0f;
    int density = 100;

    int RequestedCount() const { return enabled && richness > 0 ? count : 0; }

    bool operator==(const DepositSettings&) const = default;
};

struct DepositSetup {
    static constexpr float maxSteelSpacingKm = 12.0f;
    std::array<DepositSettings, depositNames.size()> resources = [] {
        std::array<DepositSettings, depositNames.size()> defaults{};
        for (std::size_t type = 0; type < defaults.size(); ++type) defaults[type].count = depositCounts[type];
        defaults[uraniumIndex].spacingKm = 2.0f;
        return defaults;
    }();
    bool hardSteel = false;
    float steelSpacingKm = 3.0f;

    bool operator==(const DepositSetup&) const = default;
};

struct DepositPatch {
    int column;
    int row;
    float radius;
    std::uint8_t richness;
    std::array<float, depositOutlineSize> outline{};
    int density = DepositSettings::legacyDensity;
    std::uint64_t patternSeed = 0;

    bool operator==(const DepositPatch&) const = default;
};

using DepositPlan = std::array<std::vector<DepositPatch>, depositNames.size()>;
using ResourceMaps = std::array<std::vector<std::uint32_t>, 2>;
using GravelMask = std::vector<std::uint8_t>;
// The native texture getter returns oil, iron and coal in bytes 2, 1 and 0.
// The second map uses bytes 2 and 1 for uranium and bauxite.
inline constexpr std::array<std::uint32_t, 2> depositMasks{0x00FFFFFF, 0x00FFFF00};

bool IsValid(const DepositSetup& setup);
DepositPlan PlanDeposits(std::uint64_t seed, const TerrainLayout& terrain, const DepositSetup& setup,
                         int generatorVersion = latestGeneratorVersion);
std::array<float, 2> DepositOutlineOffset(const DepositPatch& patch, std::size_t vertex);
float DepositRadiusAt(const DepositPatch& patch, float dx, float dy);
float DepositAreaKm2(const DepositPatch& patch);
unsigned DepositRichnessAt(unsigned peak, float radiusFraction);
unsigned DepositRichnessAt(const DepositPatch& patch, float dx, float dy);
ResourceMaps MakeResourceMaps(const DepositPlan& plan);
GravelMask MakeGravelMask(const DepositPlan& plan);
GravelMask MakeGravelMask(const DepositPlan& plan, const TerrainLayout& terrain, std::uint64_t seed,
                          int generatorVersion = latestGeneratorVersion, std::span<const float> gameHeights = {});
}
