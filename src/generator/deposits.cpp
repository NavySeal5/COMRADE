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
constexpr float angleStep = 2.0f * std::numbers::pi_v<float> / depositOutlineSize;

auto MakeOutline(std::uint64_t seed)
{
    const auto phase = [&seed] { return angleStep * depositOutlineSize *
        (static_cast<float>(Next(seed) >> 40) / 16777216.0f); };
    const std::array phases{phase(), phase(), phase(), phase()};
    std::array<float, depositOutlineSize> outline{};
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const float angle = static_cast<float>(i) * angleStep;
        outline[i] = 1.0f + 0.25f * std::cos(angle * 2.0f + phases[0]) +
                     0.14f * std::sin(angle * 3.0f + phases[1]) +
                     0.12f * std::cos(angle * 5.0f + phases[2]) +
                     0.06f * std::sin(angle * 9.0f + phases[3]);
    }
    float area = 0.0f;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        area += outline[i] * outline[(i + 1) % outline.size()];
    }
    const float scale = std::sqrt(std::numbers::pi_v<float> / (0.5f * std::sin(angleStep) * area));
    for (auto& radius : outline) radius *= scale;
    return outline;
}

float BoundingRadius(const DepositPatch& patch)
{
    return patch.radius * (patch.outline.front() == 0.0f ? 1.0f : std::ranges::max(patch.outline));
}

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
    const auto extent = static_cast<int>(std::ceil(BoundingRadius(patch) * scale));
    for (int row = centerY - extent; row <= centerY + extent; ++row) {
        for (int column = centerX - extent; column <= centerX + extent; ++column) {
            const int dx = column - centerX;
            const int dy = row - centerY;
            const float distance = std::sqrt(static_cast<float>(dx * dx + dy * dy));
            const float radius = DepositRadiusAt(patch, static_cast<float>(dx), static_cast<float>(dy)) * scale;
            if (distance > radius) continue;
            const auto richness = DepositRichnessAt(patch.richness, distance / radius);
            write(row * size + column, richness);
        }
    }
}
}

std::array<float, 2> DepositOutlineOffset(const DepositPatch& patch, std::size_t vertex)
{
    const float angle = static_cast<float>(vertex) * angleStep;
    const float radius = patch.radius * (patch.outline.front() == 0.0f ? 1.0f : patch.outline[vertex]);
    return {std::cos(angle) * radius, std::sin(angle) * radius};
}

float DepositRadiusAt(const DepositPatch& patch, float dx, float dy)
{
    if (patch.outline.front() == 0.0f) return patch.radius;
    float angle = std::atan2(dy, dx);
    if (angle < 0.0f) angle += 2.0f * std::numbers::pi_v<float>;
    const float sector = angle / angleStep;
    const auto start = static_cast<std::size_t>(sector);
    const float local = (sector - static_cast<float>(start)) * angleStep;
    const float a = patch.outline[start % patch.outline.size()];
    const float b = patch.outline[(start + 1) % patch.outline.size()];
    return patch.radius * (a * b * std::sin(angleStep)) /
        (b * std::sin(angleStep - local) + a * std::sin(local));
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

DepositPlan PlanDeposits(std::uint64_t seed, const TerrainLayout& terrain, const DepositSetup& setup,
                         int generatorVersion)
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
        const auto richness = static_cast<std::uint8_t>((settings.richness * 255 + 50) / 100);
        auto state = Mix(seed ^ (0xc465c7e1da2c57d1ULL + 0x9e3779b97f4a7c15ULL * type));
        auto shapeState = Mix(state ^ 0x50c89909a3a95297ULL);
        auto& patches = plan[type];
        DepositPatch patch{0, 0, radius, richness};
        if (generatorVersion != 1) patch.outline = MakeOutline(Next(shapeState));
        for (int attempt = 0; attempt < 4096 && static_cast<int>(patches.size()) < depositCounts[type]; ++attempt) {
            const float bound = BoundingRadius(patch);
            const auto margin = static_cast<int>(std::ceil((bound + accessMarginMetres / texelMetres) / texelsPerCell));
            const int first = TerrainLayout::playableMin + margin;
            const int last = TerrainLayout::playableMax - margin;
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
            const bool tooClose = std::any_of(patches.begin(), patches.end(), [&](const DepositPatch& other) {
                const int dx = x - other.column;
                const int dy = y - other.row;
                const float spacing = std::max(bound + BoundingRadius(other) + 2.0f,
                                               settings.spacingKm * 1000.0f / texelMetres);
                return dx * dx + dy * dy < spacing * spacing;
            });
            if (tooClose) continue;
            patch.column = x;
            patch.row = y;
            patches.push_back(patch);
            if (generatorVersion != 1) patch.outline = MakeOutline(Next(shapeState));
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
