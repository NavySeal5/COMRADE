#pragma once

#include "default_terrain.h"

#include <array>
#include <cstdint>
#include <vector>

namespace map_generator {
inline constexpr std::array depositNames{"Coal", "Iron", "Oil", "Uranium", "Bauxite", "Gravel"};
inline constexpr std::array depositCounts{5, 5, 4, 3, 3, 5};
inline constexpr std::size_t gravelIndex = depositNames.size() - 1;
inline constexpr int resourceMapSize = 1024;
inline constexpr int gravelMaskSize = 2048;
inline constexpr std::size_t depositOutlineSize = 32;

struct DepositSettings {
    bool enabled = true;
    int richness = 75;
    float areaKm2 = 1.0f;
    float spacingKm = 2.0f;

    bool operator==(const DepositSettings&) const = default;
};

using DepositSetup = std::array<DepositSettings, depositNames.size()>;

struct DepositPatch {
    int column;
    int row;
    float radius;
    std::uint8_t richness;
    std::array<float, depositOutlineSize> outline{};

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
unsigned DepositRichnessAt(unsigned peak, float radiusFraction);
ResourceMaps MakeResourceMaps(const DepositPlan& plan);
GravelMask MakeGravelMask(const DepositPlan& plan);
}
