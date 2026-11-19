#pragma once

#include "default_terrain.h"

#include <array>
#include <cstdint>
#include <vector>

namespace map_generator {
inline constexpr std::array depositNames{"Coal", "Iron", "Oil", "Uranium", "Bauxite"};
inline constexpr std::array depositCounts{5, 5, 4, 3, 3};
inline constexpr int resourceMapSize = 1024;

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

    bool operator==(const DepositPatch&) const = default;
};

using DepositPlan = std::array<std::vector<DepositPatch>, depositNames.size()>;
using ResourceMaps = std::array<std::vector<std::uint32_t>, 2>;
// The native texture getter returns oil, iron and coal in bytes 2, 1 and 0.
// The second map uses bytes 2 and 1 for uranium and bauxite.
inline constexpr std::array<std::uint32_t, 2> depositMasks{0x00FFFFFF, 0x00FFFF00};

bool IsValid(const DepositSetup& setup);
DepositPlan PlanDeposits(std::uint64_t seed, const TerrainLayout& terrain, const DepositSetup& setup);
ResourceMaps MakeResourceMaps(const DepositPlan& plan);
}
