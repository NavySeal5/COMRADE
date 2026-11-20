#pragma once

#include <array>
#include <cstddef>
#include "default_terrain.h"

namespace map_generator {
inline constexpr std::array customsFactions{"West (dollars)", "Soviet (rubles)"};
inline constexpr std::array customsTypes{"Road", "Road and rail", "Large road and rail"};
inline constexpr std::array customsAssets{"zoll_sahy", "zoll_siatre", "zoll_milhost"};
inline constexpr char customsPowerAsset[] = "eletric_transformator_customin";
inline constexpr std::array customsFactionCodes{3, 4};
using CustomsCounts = std::array<std::array<int, customsTypes.size()>, customsFactions.size()>;

struct CustomsSetup {
    static constexpr int maxCount = 8;
    bool enabled = false;
    CustomsCounts counts{{{1, 1, 0}, {1, 1, 0}}};
    float spacingKm = 2.0f;
    bool operator==(const CustomsSetup&) const = default;
};

struct CustomsPowerSite {
    float x, z, angle;
    bool operator==(const CustomsPowerSite&) const = default;
};

struct CustomsSite {
    std::size_t faction, type;
    float x, height, z, angle;
    CustomsPowerSite power;
    bool operator==(const CustomsSite&) const = default;
};

struct CustomsPlan {
    CustomsSetup setup;
    CustomsCounts planned{};
    std::vector<CustomsSite> sites;
    bool Shortage() const { return setup.enabled && planned != setup.counts; }
    bool HasRoadAccess(std::size_t faction) const;
    bool NeedsApproval() const;
};

CustomsPlan PlanCustoms(std::uint64_t seed, const TerrainLayout& terrain, const CustomsSetup& setup,
                       int generatorVersion = latestGeneratorVersion);
}
