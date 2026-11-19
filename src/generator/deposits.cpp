#include "deposits.h"

#include "seed_random.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace map_generator {
namespace {
constexpr int terrainCells = TerrainLayout::size - 1;
constexpr float worldMetres = TerrainLayout::worldSizeMetres;
constexpr float texelMetres = worldMetres / resourceMapSize;
constexpr float cellMetres = worldMetres / terrainCells;
constexpr float texelsPerCell = resourceMapSize / terrainCells;
constexpr float accessMarginMetres = 120.0f;
constexpr float maxGradient = 0.14054f; // tan(8 degrees)

auto UnsuitableCells(const TerrainLayout& terrain)
{
    constexpr int size = TerrainLayout::size;
    std::vector<int> sums(size * size);
    for (int row = 0; row < terrainCells; ++row) {
        for (int column = 0; column < terrainCells; ++column) {
            const auto i = row * size + column;
            const float a = terrain.elevation[i];
            const float b = terrain.elevation[i + 1];
            const float c = terrain.elevation[i + size];
            const float d = terrain.elevation[i + size + 1];
            const float dx = std::max(std::abs(b - a), std::abs(d - c));
            const float dy = std::max(std::abs(c - a), std::abs(d - b));
            const bool unsuitable = std::min({a, b, c, d}) < 2.0f ||
                dx * dx + dy * dy > cellMetres * cellMetres * maxGradient * maxGradient;
            sums[i + size + 1] = unsuitable + sums[i + 1] + sums[i + size] - sums[i];
        }
    }
    return sums;
}

template<class Write>
void RasterizePatch(const DepositPatch& patch, int size, Write write)
{
    const int scale = size / resourceMapSize;
    const int centerX = patch.column * scale;
    const int centerY = patch.row * scale;
    const float radius = patch.radius * scale;
    const auto extent = static_cast<int>(std::ceil(radius));
    for (int row = centerY - extent; row <= centerY + extent; ++row) {
        for (int column = centerX - extent; column <= centerX + extent; ++column) {
            const int dx = column - centerX;
            const int dy = row - centerY;
            const float distance = std::sqrt(static_cast<float>(dx * dx + dy * dy));
            if (distance > radius) continue;
            const auto richness = DepositRichnessAt(patch.richness, distance / radius);
            write(row * size + column, richness);
        }
    }
}
}

unsigned DepositRichnessAt(unsigned peak, float radiusFraction)
{
    if (peak == 0 || radiusFraction > 1.0f) return 0;
    const auto falloff = std::clamp((1.0f - radiusFraction) * 4.0f, 0.0f, 1.0f);
    return std::max(1U, static_cast<unsigned>(peak * (0.25f + 0.75f * falloff) + 0.5f));
}

bool IsValid(const DepositSetup& setup)
{
    return std::all_of(setup.begin(), setup.end(), [](const DepositSettings& settings) {
        return settings.richness >= 0 && settings.richness <= 100 &&
               settings.areaKm2 >= 0.25f && settings.areaKm2 <= 4.0f &&
               settings.spacingKm >= 0.0f && settings.spacingKm <= 6.0f;
    });
}

DepositPlan PlanDeposits(std::uint64_t seed, const TerrainLayout& terrain, const DepositSetup& setup)
{
    constexpr int size = TerrainLayout::size;
    if (!IsValid(setup) || terrain.elevation.size() != size * size) {
        throw std::invalid_argument("The deposit settings or terrain grid are invalid.");
    }
    const auto unsuitable = UnsuitableCells(terrain);
    DepositPlan plan;
    for (std::size_t type = 0; type < setup.size(); ++type) {
        const auto& settings = setup[type];
        if (!settings.enabled || settings.richness == 0) continue;

        const float radius = 1000.0f * std::sqrt(settings.areaKm2 / std::numbers::pi_v<float>) / texelMetres;
        const auto margin = static_cast<int>(std::ceil((radius + accessMarginMetres / texelMetres) / texelsPerCell));
        const int first = TerrainLayout::playableMin + margin;
        const int last = TerrainLayout::playableMax - margin;
        const auto richness = static_cast<std::uint8_t>((settings.richness * 255 + 50) / 100);
        const float spacing = std::max(2.0f * radius + 2.0f, settings.spacingKm * 1000.0f / texelMetres);
        auto state = Mix(seed ^ (0xc465c7e1da2c57d1ULL + 0x9e3779b97f4a7c15ULL * type));
        auto& patches = plan[type];
        for (int attempt = 0; attempt < 4096 && static_cast<int>(patches.size()) < depositCounts[type]; ++attempt) {
            const int column = first + static_cast<int>(Next(state) % (last - first + 1));
            const int row = first + static_cast<int>(Next(state) % (last - first + 1));
            const int left = column - margin;
            const int right = column + margin;
            const int bottom = row - margin;
            const int top = row + margin;
            if (unsuitable[top * size + right] - unsuitable[top * size + left] -
                unsuitable[bottom * size + right] + unsuitable[bottom * size + left] != 0) continue;

            const int x = static_cast<int>(column * texelsPerCell);
            const int y = static_cast<int>(row * texelsPerCell);
            const bool tooClose = std::any_of(patches.begin(), patches.end(), [&](const DepositPatch& patch) {
                const int dx = x - patch.column;
                const int dy = y - patch.row;
                return dx * dx + dy * dy < spacing * spacing;
            });
            if (!tooClose) patches.push_back({x, y, radius, richness});
        }
    }
    return plan;
}

ResourceMaps MakeResourceMaps(const DepositPlan& plan)
{
    constexpr int size = resourceMapSize;
    constexpr std::array shifts{0, 8, 16, 16, 8};
    ResourceMaps maps;
    for (auto& map : maps) map.resize(size * size);
    for (std::size_t type = 0; type < shifts.size(); ++type) {
        auto& map = maps[type >= 3];
        const auto shift = shifts[type];
        for (const auto& patch : plan[type]) {
            RasterizePatch(patch, size, [&map, shift](int index, unsigned richness) {
                map[index] |= richness << shift;
            });
        }
    }
    return maps;
}

GravelMask MakeGravelMask(const DepositPlan& plan)
{
    GravelMask mask(gravelMaskSize * gravelMaskSize);
    for (const auto& patch : plan[gravelIndex]) {
        RasterizePatch(patch, gravelMaskSize, [&mask](int index, unsigned richness) {
            mask[index] = static_cast<std::uint8_t>(richness);
        });
    }
    return mask;
}
}
