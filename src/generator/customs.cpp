#include "customs.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include "seed_random.h"

namespace map_generator {
namespace {
constexpr int size = TerrainLayout::size;
constexpr float halfWorld = 10000.0f;
constexpr float border = 8000.0f;
constexpr float cell = 2.0f * halfWorld / (size - 1);
// Each square includes the building and space beyond its road and rail connections.
constexpr std::array clearance{100.0f, 140.0f, 210.0f};
constexpr float minHeight = 2.0f;
constexpr float maxGrade = 0.07f;

struct BorderSide {
    std::size_t faction;
    float x, z;
    int angle, largeAngle;
};
constexpr std::array sides{
    BorderSide{0, border, 0, 270, 180}, BorderSide{1, -border, 0, 90, 0},
    BorderSide{1, 0, -border, 360, 270}, BorderSide{0, 0, border, 180, 90}
};

bool CheckGround(const TerrainLayout& terrain, float x, float z, float radius, float& height)
{
    const auto sample = [&terrain](int column, int row) { return terrain.elevation[row * size + column]; };
    const auto column = (x + halfWorld) / cell;
    const auto row = (z + halfWorld) / cell;
    const auto reach = radius / cell;
    for (int j = static_cast<int>(row - reach); j < static_cast<int>(std::ceil(row + reach)); ++j) {
        for (int i = static_cast<int>(column - reach); i < static_cast<int>(std::ceil(column + reach)); ++i) {
            const float a = sample(i, j);
            const float b = sample(i + 1, j);
            const float c = sample(i, j + 1);
            const float d = sample(i + 1, j + 1);
            const float dx = std::max(std::abs(b - a), std::abs(d - c));
            const float dz = std::max(std::abs(c - a), std::abs(d - b));
            if (std::min({a, b, c, d}) < minHeight || std::hypot(dx, dz) > maxGrade * cell) return false;
        }
    }
    const auto i = static_cast<int>(column);
    const auto j = static_cast<int>(row);
    const float tx = column - static_cast<float>(i);
    const float tz = row - static_cast<float>(j);
    height = std::lerp(std::lerp(sample(i, j), sample(i + 1, j), tx),
                       std::lerp(sample(i, j + 1), sample(i + 1, j + 1), tx), tz);
    return true;
}

bool HasClearance(const CustomsSite& site, const CustomsPlan& plan)
{
    for (const auto& other : plan.sites) {
        const float dx = std::abs(site.x - other.x);
        const float dz = std::abs(site.z - other.z);
        const float extent = clearance[site.type] + clearance[other.type];
        if (dx < extent && dz < extent) return false;
        if (site.faction == other.faction && std::hypot(dx, dz) < plan.setup.spacingKm * 1000.0f) return false;
    }
    return true;
}
}

bool CustomsPlan::HasRoadAccess(std::size_t faction) const
{
    const auto& counts = planned[faction];
    return std::any_of(counts.begin(), counts.end(), [](int count) { return count > 0; });
}

bool CustomsPlan::NeedsApproval() const
{
    return setup.enabled && (Shortage() || !HasRoadAccess(0) || !HasRoadAccess(1));
}

CustomsPlan PlanCustoms(std::uint64_t seed, const TerrainLayout& terrain, const CustomsSetup& setup)
{
    CustomsPlan plan;
    plan.setup = setup;
    if (!setup.enabled) return plan;
    if (terrain.elevation.size() != size * size) throw std::invalid_argument("The terrain grid has the wrong size.");
    auto state = Mix(seed ^ 0x658df287a619b0c4ULL);
    for (std::size_t faction = 0; faction < customsFactions.size(); ++faction) {
        for (std::size_t type = customsTypes.size(); type-- > 0;) {
            const int requested = setup.counts[faction][type];
            if (requested == 0) continue;
            std::vector<CustomsSite> candidates;
            for (const auto& side : sides) {
                if (side.faction != faction) continue;
                const float angle = static_cast<float>(type == 2 ? side.largeAngle : side.angle) *
                    (std::numbers::pi_v<float> / 180.0f);
                for (float along = -7600.0f; along <= 7600.0f; along += 40.0f) {
                    CustomsSite site{faction, type, side.x ? side.x : along, 0, side.z ? side.z : along, angle};
                    if (CheckGround(terrain, site.x, site.z, clearance[type], site.height)) candidates.push_back(site);
                }
            }
            for (auto remaining = candidates.size(); remaining > 1; --remaining) {
                std::swap(candidates[remaining - 1], candidates[Next(state) % remaining]);
            }
            auto& count = plan.planned[faction][type];
            for (const auto& candidate : candidates) {
                if (count == requested) break;
                if (!HasClearance(candidate, plan)) continue;
                plan.sites.push_back(candidate);
                ++count;
            }
        }
    }
    return plan;
}
}
