#include "deposits.h"

#include "heightmap_dds.h"
#include "seed_random.h"

#include <algorithm>
#include <cmath>
#include <limits>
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
constexpr float legacyMaxGradient = 0.14054f; // tan(8 degrees)
constexpr float angleStep = 2.0f * std::numbers::pi_v<float> / depositOutlineSize;

struct SteelSite { float x, y; std::size_t type; };
using SteelSites = std::array<SteelSite, 64>;

SteelSites MakeSteelSites(std::uint64_t seed, float pitch, float axisX, float axisY)
{
    constexpr float midpoint = resourceMapSize * 0.5f;
    auto state = Mix(seed ^ 0x07895a3b4280cfd6ULL);
    const auto jitter = [&] {
        return (static_cast<float>(Next(state) >> 40) / 16777216.0f - 0.5f) * 0.28f;
    };
    SteelSites sites{};
    for (int row = 0; row < 8; ++row) {
        for (int column = 0; column < 8; ++column) {
            const float u = (column - 3.5f + jitter()) * pitch;
            const float v = (row - 3.5f + jitter()) * pitch;
            sites[row * 8 + column] = {midpoint + u * axisX - v * axisY, midpoint + u * axisY + v * axisX,
                                       (row + column) % 2 == 0 ? coalIndex : ironIndex};
        }
    }
    return sites;
}

bool FitsSteelGap(const SteelSites& sites, std::size_t type, float x, float y, float clearance)
{
    const SteelSite* own = nullptr;
    float nearest = 0.0f;
    for (const auto& site : sites) {
        if (site.type != type) continue;
        const float dx = x - site.x;
        const float dy = y - site.y;
        const float squared = dx * dx + dy * dy;
        if (!own || squared < nearest) {
            own = &site;
            nearest = squared;
        }
    }
    // Keep the whole patch and half the gap on its side of each opposite-type bisector.
    // Two buffered patches of different types cannot cross the same bisector.
    for (const auto& other : sites) {
        if (other.type == type) continue;
        const float dx = own->x - other.x;
        const float dy = own->y - other.y;
        const float projection = (x - (own->x + other.x) * 0.5f) * dx +
                                 (y - (own->y + other.y) * 0.5f) * dy;
        if (projection < clearance * std::sqrt(dx * dx + dy * dy)) return false;
    }
    return true;
}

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

auto UnsuitableCells(const TerrainLayout& terrain, bool checkSlope, bool restrictToRaisedGround = true)
{
    constexpr int size = TerrainLayout::size;
    std::vector<int> sums(size * size);
    const auto& raisedGround = terrain.raisedDepositGround;
    const float minElevation = restrictToRaisedGround ? terrain.minimumDepositElevation : TerrainLayout::dryDepositElevation;
    for (int row = 0; row < terrainCells; ++row) {
        for (int column = 0; column < terrainCells; ++column) {
            const auto i = row * size + column;
            const float a = terrain.elevation[i];
            const float b = terrain.elevation[i + 1];
            const float c = terrain.elevation[i + size];
            const float d = terrain.elevation[i + size + 1];
            bool unsuitable = std::min({a, b, c, d}) < minElevation;
            if (restrictToRaisedGround && !raisedGround.empty()) {
                unsuitable = unsuitable || !raisedGround[i] || !raisedGround[i + 1] ||
                    !raisedGround[i + size] || !raisedGround[i + size + 1];
            }
            if (checkSlope && !unsuitable) {
                const float dx = std::max(std::abs(b - a), std::abs(d - c));
                const float dy = std::max(std::abs(c - a), std::abs(d - b));
                unsuitable = dx * dx + dy * dy > cellMetres * cellMetres * legacyMaxGradient * legacyMaxGradient;
            }
            sums[i + size + 1] = unsuitable + sums[i + 1] + sums[i + size] - sums[i];
        }
    }
    return sums;
}

float RadiusForArea(float area)
{
    return 1000.0f * std::sqrt(area / std::numbers::pi_v<float>) / texelMetres;
}

int AccessMargin(float bound)
{
    return static_cast<int>(std::ceil((bound + accessMarginMetres / texelMetres) / texelsPerCell));
}

int PlacementMargin(float bound, int accessMargin, float borderDistanceKm)
{
    constexpr float mapInset = worldMetres * 0.5f - TerrainLayout::playableBorderMetres;
    const float fromMapEdge = mapInset + borderDistanceKm * 1000.0f + bound * texelMetres;
    const int first = static_cast<int>(std::ceil(fromMapEdge / cellMetres));
    return std::max(accessMargin, first - TerrainLayout::playableMin);
}

bool SuitableGround(const std::vector<int>& unsuitable, int column, int row, int margin)
{
    constexpr int size = TerrainLayout::size;
    const int left = column - margin;
    const int right = column + margin;
    const int bottom = row - margin;
    const int top = row + margin;
    return unsuitable[top * size + right] - unsuitable[top * size + left] -
        unsuitable[bottom * size + right] + unsuitable[bottom * size + left] == 0;
}

SteelSites ChooseSteelSites(std::uint64_t seed, float angle, const DepositSetup& setup,
                            const std::vector<int>& unsuitable, float halfGap)
{
    // Score dry ground for both resources without consulting either reroll seed.
    std::array<std::vector<std::array<float, 2>>, 2> candidates;
    std::array<float, 2> clearance{};
    for (const auto type : {coalIndex, ironIndex}) {
        const auto& settings = setup.resources[type];
        const float typicalArea = (settings.minAreaKm2 + settings.maxAreaKm2) * 0.5f;
        const float bound = 1.35f * RadiusForArea(typicalArea);
        clearance[type] = halfGap + bound;
        const int margin = AccessMargin(bound);
        const int inset = PlacementMargin(bound, margin, settings.borderDistanceKm);
        for (int row = TerrainLayout::playableMin + inset; row <= TerrainLayout::playableMax - inset; row += 4) {
            for (int column = TerrainLayout::playableMin + inset; column <= TerrainLayout::playableMax - inset;
                 column += 4) {
                if (SuitableGround(unsuitable, column, row, margin)) {
                    candidates[type].push_back({column * texelsPerCell, row * texelsPerCell});
                }
            }
        }
    }
    const float gap = setup.steelSpacingKm;
    const float pitch = std::max(4.0f + 2.0f * std::min(gap, 4.0f), gap + 5.0f) * 1000.0f / texelMetres;
    SteelSites best{};
    float bestScore = -1.0f;
    for (int proposal = 0; proposal < 12; ++proposal) {
        const float direction = angle + proposal * 0.219f;
        const float scale = 1.0f + static_cast<float>(proposal % 3) * 0.18f;
        const auto sites = MakeSteelSites(seed + proposal, pitch * scale, std::cos(direction), std::sin(direction));
        std::array<float, 2> supply{};
        std::array<std::array<float, 4>, 2> supplyByQuarter{};
        for (const auto type : {coalIndex, ironIndex}) {
            const float weight = 1.0f / setup.resources[type].RequestedCount();
            for (const auto& [x, y] : candidates[type]) {
                if (!FitsSteelGap(sites, type, x, y, clearance[type])) continue;
                constexpr float middle = resourceMapSize * 0.5f;
                const int quarter = (x >= middle) + 2 * (y >= middle);
                supplyByQuarter[type][quarter] += weight;
                supply[type] += weight;
            }
        }
        float mixedSupply = 0.0f;
        for (std::size_t quarter = 0; quarter < supplyByQuarter[coalIndex].size(); ++quarter) {
            const float shared = std::min(supplyByQuarter[coalIndex][quarter], supplyByQuarter[ironIndex][quarter]);
            mixedSupply += std::sqrt(shared);
        }
        const float mixWeight = std::max(0.0f, 3.0f - gap);
        const float score = std::min(supply[coalIndex], supply[ironIndex]) +
                            0.15f * (supply[coalIndex] + supply[ironIndex]) + mixWeight * mixedSupply;
        if (score > bestScore) {
            best = sites;
            bestScore = score;
        }
    }
    return best;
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
            const float dx = static_cast<float>(column - centerX) / scale;
            const float dy = static_cast<float>(row - centerY) / scale;
            const auto richness = DepositRichnessAt(patch, dx, dy);
            if (richness > 0) write(row * size + column, richness);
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

namespace {
float DepositNoise(std::uint64_t seed, float x, float y)
{
    const int column = static_cast<int>(std::floor(x));
    const int row = static_cast<int>(std::floor(y));
    const auto lattice = [seed](int u, int v) {
        const auto bits = Mix(seed ^ (static_cast<std::uint64_t>(static_cast<std::uint32_t>(v)) << 32) ^
                              static_cast<std::uint32_t>(u));
        return static_cast<float>(bits >> 40) / 16777216.0f;
    };
    const auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float fx = smooth(x - column);
    const float fy = smooth(y - row);
    return std::lerp(std::lerp(lattice(column, row), lattice(column + 1, row), fx),
                     std::lerp(lattice(column, row + 1), lattice(column + 1, row + 1), fx), fy);
}
}

unsigned DepositRichnessAt(const DepositPatch& patch, float dx, float dy)
{
    const float radius = DepositRadiusAt(patch, dx, dy);
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (distance > radius || patch.richness == 0) return 0;
    if (patch.density == DepositSettings::legacyDensity) {
        return DepositRichnessAt(patch.richness, distance / radius);
    }
    if (patch.density == 100) return patch.richness;

    const float x = dx / patch.radius, y = dy / patch.radius;
    const float broad = DepositNoise(patch.patternSeed, 2.5f * x, 2.5f * y);
    const float detail = DepositNoise(patch.patternSeed ^ 0x8c1307edULL, 5.0f * x, 5.0f * y);
    const float noise = std::clamp((0.75f * broad + 0.25f * detail - 0.18f) / 0.55f, 0.0f, 1.0f);
    const float patterned = std::max(noise, 1.0f - 8.0f * (x * x + y * y));
    const float floor = patch.density / 100.0f;
    const float richness = patch.richness * std::lerp(floor, 1.0f, patterned);
    return std::clamp(static_cast<unsigned>(richness + 0.5f), 1U, static_cast<unsigned>(patch.richness));
}

float DepositAreaKm2(const DepositPatch& patch)
{
    const float radiusKm = patch.radius * texelMetres / 1000.0f;
    return std::numbers::pi_v<float> * radiusKm * radiusKm;
}

bool IsValid(const DepositSetup& setup)
{
    return setup.steelSpacingKm >= 0.0f && setup.steelSpacingKm <= DepositSetup::maxSteelSpacingKm &&
        std::ranges::all_of(setup.resources, [](const DepositSettings& settings) {
            return settings.richness >= 0 && settings.richness <= 100 &&
                   settings.density >= DepositSettings::legacyDensity && settings.density <= 100 &&
                   settings.minAreaKm2 >= DepositSettings::minAllowedArea &&
                   settings.minAreaKm2 <= settings.maxAreaKm2 &&
                   settings.maxAreaKm2 <= DepositSettings::maxAllowedArea &&
                   settings.spacingKm >= 0.0f && settings.spacingKm <= DepositSettings::maxSpacingKm &&
                   settings.borderDistanceKm >= 0.0f && settings.borderDistanceKm <= DepositSettings::maxBorderDistanceKm &&
                   settings.count >= DepositSettings::minCount && settings.count <= DepositSettings::maxCount;
        });
}

DepositPlan PlanDeposits(std::uint64_t seed, const TerrainLayout& terrain, const DepositSetup& setup,
                         int generatorVersion)
{
    constexpr int size = TerrainLayout::size;
    if (!IsValid(setup) || terrain.elevation.size() != size * size ||
        (!terrain.raisedDepositGround.empty() && terrain.raisedDepositGround.size() != size * size)) {
        throw std::invalid_argument("The deposit settings or terrain grid are invalid.");
    }
    const auto unsuitable = UnsuitableCells(terrain, generatorVersion < 4);
    const auto gravelGround = terrain.gravelOutsideRaisedGround && setup.resources[gravelIndex].RequestedCount() > 0
        ? UnsuitableCells(terrain, generatorVersion < 4, false) : std::vector<int>{};
    // Keep placement areas independent of the resource seeds so each type can reroll independently.
    const auto steelBits = Mix(seed ^ 0x8c504cafca81d80fULL);
    const float angle = static_cast<float>(steelBits >> 40) / 16777216.0f * 2.0f * std::numbers::pi_v<float>;
    const float steelX = std::cos(angle);
    const float steelY = std::sin(angle);
    const float halfSteelGap = setup.steelSpacingKm * 500.0f / texelMetres;
    const bool separateSteel = setup.hardSteel && setup.resources[coalIndex].RequestedCount() > 0 &&
        setup.resources[ironIndex].RequestedCount() > 0;
    // Score the shared areas for mine access. Individual patches can still use slopes.
    const auto gentleGround = separateSteel && generatorVersion >= 4
        ? UnsuitableCells(terrain, true) : std::vector<int>{};
    const auto steelSites = separateSteel && generatorVersion >= 3
        ? ChooseSteelSites(seed, angle, setup, gentleGround.empty() ? unsuitable : gentleGround, halfSteelGap)
        : SteelSites{};
    DepositPlan plan;
    for (std::size_t type = 0; type < setup.resources.size(); ++type) {
        const auto& settings = setup.resources[type];
        const int count = settings.RequestedCount();
        if (count == 0) continue;

        const auto richness = static_cast<std::uint8_t>((settings.richness * 255 + 50) / 100);
        auto state = Mix(seed ^ (0xc465c7e1da2c57d1ULL + 0x9e3779b97f4a7c15ULL * type));
        if (settings.seed != 0) state = Mix(state ^ Mix(settings.seed));
        auto shapeState = Mix(state ^ 0x50c89909a3a95297ULL);
        auto sizeState = Mix(state ^ 0x63bf7a4cb2894401ULL);
        const auto nextPatch = [&] {
            const float fraction = static_cast<float>(Next(sizeState) >> 40) / 16777216.0f;
            const float area = std::lerp(settings.minAreaKm2, settings.maxAreaKm2, fraction);
            const float radius = RadiusForArea(area);
            DepositPatch patch{0, 0, radius, richness};
            patch.density = settings.density;
            patch.patternSeed = Mix(sizeState ^ 0xe35a96e6efe17f91ULL);
            if (generatorVersion != 1) patch.outline = MakeOutline(Next(shapeState));
            return patch;
        };
        auto& patches = plan[type];
        const auto& unsuitableGround = type == gravelIndex && !gravelGround.empty() ? gravelGround : unsuitable;
        auto patch = nextPatch();
        for (int attempt = 0; attempt < 4096 && static_cast<int>(patches.size()) < count; ++attempt) {
            const float bound = BoundingRadius(patch);
            const int margin = AccessMargin(bound);
            const int inset = PlacementMargin(bound, margin, settings.borderDistanceKm);
            const int first = TerrainLayout::playableMin + inset;
            const int last = TerrainLayout::playableMax - inset;
            if (first > last) break;
            const int column = first + static_cast<int>(Next(state) % (last - first + 1));
            const int row = first + static_cast<int>(Next(state) % (last - first + 1));
            if (!SuitableGround(unsuitableGround, column, row, margin)) continue;

            const int x = static_cast<int>(column * texelsPerCell);
            const int y = static_cast<int>(row * texelsPerCell);
            if (separateSteel && (type == coalIndex || type == ironIndex)) {
                const float clearance = halfSteelGap + bound;
                if (generatorVersion >= 3) {
                    if (!FitsSteelGap(steelSites, type, static_cast<float>(x), static_cast<float>(y), clearance)) continue;
                } else {
                    constexpr float midpoint = resourceMapSize * 0.5f;
                    const float signedDistance = (x - midpoint) * steelX + (y - midpoint) * steelY;
                    const float distanceOnSide = type == coalIndex ? signedDistance : -signedDistance;
                    if (distanceOnSide < clearance) continue;
                }
            }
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
            patch = nextPatch();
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

GravelMask MakeGravelMask(const DepositPlan& plan, const TerrainLayout& terrain, std::uint64_t seed,
                          int generatorVersion, std::span<const float> gameHeights)
{
    auto mask = MakeGravelMask(plan);
    if (generatorVersion < rockySlopesVersion) return mask;
    constexpr int sourceSize = TerrainLayout::size;
    constexpr int outputSize = gravelMaskSize;
    constexpr float textureCellMetres = worldMetres / (sourceSize - 1);
    constexpr float maximumSlope = 32.0f;
    if (terrain.elevation.size() != sourceSize * sourceSize) {
        throw std::invalid_argument("The gravel texture requires a complete terrain grid.");
    }

    const bool fullerFaces = generatorVersion >= fullerRockFacesVersion;
    std::vector<float> generatedHeights;
    if (fullerFaces && gameHeights.empty()) {
        generatedHeights = MakeGameHeightmap(terrain);
        gameHeights = generatedHeights;
    }
    static_assert(outputSize == HeightmapDds::size);
    if (fullerFaces && gameHeights.size() != outputSize * outputSize) {
        throw std::invalid_argument("The gravel texture requires a complete game heightmap.");
    }
    const auto steepGameFace = [gameHeights](int row, int column) {
        // The heightmap export leaves two unpopulated samples at each edge.
        if (row < 2 || column < 2 || row >= outputSize - 2 || column >= outputSize - 2) return false;
        const int index = row * outputSize + column;
        const float height = gameHeights[index];
        if (height * TerrainLayout::gameHeightScale + TerrainLayout::gameHeightOffset <
            TerrainLayout::dryDepositElevation) return false;
        const auto difference = [&](int a, int b) {
            return std::max(std::abs(gameHeights[a] - height), std::abs(gameHeights[b] - height));
        };
        // Opposite gradients can cancel at a crest. Use the steeper adjacent face.
        const float dx = difference(index - (column > 2), index + (column < outputSize - 3));
        const float dy = difference(index - (row > 2 ? outputSize : 0),
                                    index + (row < outputSize - 3 ? outputSize : 0));
        constexpr float rise = 0.445229f * worldMetres / (outputSize - 1) /
            TerrainLayout::gameHeightScale; // tan(24 degrees)
        return dx * dx + dy * dy >= rise * rise;
    };

    std::vector<float> gradientX(fullerFaces ? 0 : sourceSize * sourceSize);
    std::vector<float> gradientY(gradientX.size());
    for (int y = 0; !fullerFaces && y < sourceSize; ++y) {
        const int y0 = std::max(y - 1, 0), y1 = std::min(y + 1, sourceSize - 1);
        for (int x = 0; x < sourceSize; ++x) {
            const int x0 = std::max(x - 1, 0), x1 = std::min(x + 1, sourceSize - 1);
            const int index = y * sourceSize + x;
            gradientX[index] = (terrain.elevation[y * sourceSize + x1] - terrain.elevation[y * sourceSize + x0]) /
                               ((x1 - x0) * textureCellMetres);
            gradientY[index] = (terrain.elevation[y1 * sourceSize + x] - terrain.elevation[y0 * sourceSize + x]) /
                               ((y1 - y0) * textureCellMetres);
        }
    }

    constexpr std::uint16_t noSlope = std::numeric_limits<std::uint16_t>::max();
    std::vector<std::uint16_t> roughness(outputSize * outputSize, noSlope);
    std::array<std::uint32_t, noSlope> distribution{};
    std::uint32_t steepCells = 0;
    const auto coarseSeed = Mix(seed ^ 0xe53c762a90f14b87ULL);
    const auto detailSeed = Mix(seed ^ 0x3bc52057ae816946ULL);
    for (int row = 0; row < outputSize; ++row) {
        const float gridY = static_cast<float>(row) * (sourceSize - 1) / (outputSize - 1);
        const int y0 = static_cast<int>(gridY), y1 = std::min(y0 + 1, sourceSize - 1);
        const float fy = gridY - y0;
        for (int column = 0; column < outputSize; ++column) {
            if (fullerFaces) {
                if (!steepGameFace(row, column)) continue;
            } else {
                const float gridX = static_cast<float>(column) * (sourceSize - 1) / (outputSize - 1);
                const int x0 = static_cast<int>(gridX), x1 = std::min(x0 + 1, sourceSize - 1);
                const float fx = gridX - x0;
                const int a = y0 * sourceSize + x0, b = y0 * sourceSize + x1;
                const int c = y1 * sourceSize + x0, d = y1 * sourceSize + x1;
                const auto sample = [fx, fy](const std::vector<float>& values, int a, int b, int c, int d) {
                    return std::lerp(std::lerp(values[a], values[b], fx), std::lerp(values[c], values[d], fx), fy);
                };
                const float elevation = sample(terrain.elevation, a, b, c, d);
                if (elevation < TerrainLayout::dryDepositElevation) continue;
                const float gx = sample(gradientX, a, b, c, d);
                const float gy = sample(gradientY, a, b, c, d);
                if (std::atan(std::hypot(gx, gy)) * 180.0f / std::numbers::pi_v<float> < maximumSlope) continue;
            }

            const float coarsePeriod = fullerFaces ? 8.0f : 17.0f;
            const float detailPeriod = fullerFaces ? 3.0f : 5.0f;
            const float coarse = DepositNoise(coarseSeed, column / coarsePeriod, row / coarsePeriod);
            const float detail = DepositNoise(detailSeed, column / detailPeriod, row / detailPeriod);
            const auto value = static_cast<std::uint16_t>(std::clamp(
                static_cast<int>((0.72f * coarse + 0.28f * detail) * (noSlope - 1)), 0,
                static_cast<int>(noSlope) - 1));
            roughness[row * outputSize + column] = value;
            ++distribution[value];
            ++steepCells;
        }
    }

    if (steepCells == 0) return mask;
    const float roll = static_cast<float>(Mix(seed ^ 0xe3358398f59e117bULL) >> 40) / 16777216.0f;
    const auto target = static_cast<std::uint32_t>(std::lround(
        steepCells * std::lerp(fullerFaces ? 0.92f : 0.80f, 0.95f, roll)));
    std::uint32_t aboveCut = 0;
    std::uint16_t cut = 0;
    for (int bin = static_cast<int>(noSlope) - 2; bin >= 0; --bin) {
        if (aboveCut + distribution[bin] >= target) {
            cut = static_cast<std::uint16_t>(bin);
            break;
        }
        aboveCut += distribution[bin];
    }
    const auto cutCount = distribution[cut];
    const auto cutNeeded = target - aboveCut;
    for (int row = 0; row < outputSize; ++row) {
        for (int column = 0; column < outputSize; ++column) {
            const int index = row * outputSize + column;
            const auto value = roughness[index];
            if (value == noSlope || value < cut) continue;
            if (value == cut && Mix(seed ^ (static_cast<std::uint64_t>(row) << 32) ^
                                    static_cast<std::uint32_t>(column)) % cutCount >= cutNeeded) continue;
            mask[index] = 255;
        }
    }
    return mask;
}
}
