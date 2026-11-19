#include "default_terrain.h"

#include "heightmap_dds.h"
#include "seed_random.h"
#include "terrain.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <numbers>
#include <numeric>
#include <queue>
#include <stdexcept>

namespace map_generator {
namespace {
constexpr int size = TerrainLayout::size;
constexpr int first = TerrainLayout::playableMin;
constexpr int last = TerrainLayout::playableMax;
constexpr int playSide = last - first + 1;
constexpr int perimeter = (last - first) * 4;
constexpr float metresPerCell = TerrainLayout::worldSizeMetres / (size - 1);
constexpr float squareKmPerCell = metresPerCell * metresPerCell / 1'000'000.0f;
constexpr float diagonal = 1.41421356f;
constexpr float degrees = 180.0f / std::numbers::pi_v<float>;
// The stock Topography shader draws contours at half-metre intervals.
// Put the flat land halfway between two contours.
constexpr float flatLandHeight = 32.25f;
constexpr float seaFloorHeight = -42.0f;

struct Point { int x; int y; };

constexpr int Index(int x, int y) { return y * size + x; }
constexpr int Index(Point p) { return Index(p.x, p.y); }

constexpr std::array<Point, perimeter> MakePerimeter()
{
    std::array<Point, perimeter> result{};
    int i = 0;
    for (int x = first; x < last; ++x) result[i++] = {x, first};
    for (int y = first; y < last; ++y) result[i++] = {last, y};
    for (int x = last; x > first; --x) result[i++] = {x, last};
    for (int y = last; y > first; --y) result[i++] = {first, y};
    return result;
}

constexpr auto border = MakePerimeter();

float Noise(std::uint64_t seed, int x, int y, int period)
{
    const auto lattice = [seed](int i, int j) {
        const auto bits = Mix(seed ^ (static_cast<std::uint64_t>(j) << 32) ^ static_cast<unsigned>(i));
        return static_cast<float>(bits >> 40) / 16777216.0f;
    };
    const auto smooth = [period](int v) {
        const auto t = static_cast<float>(v % period) / static_cast<float>(period);
        return t * t * (3.0f - 2.0f * t);
    };
    const int i = x / period;
    const int j = y / period;
    return std::lerp(std::lerp(lattice(i, j), lattice(i + 1, j), smooth(x)),
                     std::lerp(lattice(i, j + 1), lattice(i + 1, j + 1), smooth(x)), smooth(y));
}

void ExtendBorder(std::vector<bool>& wet)
{
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            if (x < first || x > last || y < first || y > last) {
                wet[Index(x, y)] = wet[Index(std::clamp(x, first, last), std::clamp(y, first, last))];
            }
        }
    }
}

std::vector<bool> PlaceClassicWater(const TerrainSetup& setup)
{
    std::vector<bool> wet(size * size);
    std::uint64_t state = Mix(setup.seed ^ 0xa23fe4d4628419bcULL);
    const auto coastStart = static_cast<int>(Next(state) % perimeter);
    const auto coastCount = (perimeter * setup.coastPercent + 50) / 100;
    for (int step = 0; step < coastCount; ++step) {
        wet[Index(border[(coastStart + step) % perimeter])] = true;
    }

    ExtendBorder(wet);

    struct Candidate { float score; int index; };
    std::vector<Candidate> candidates;
    const auto noiseSeed = Next(state);
    for (int y = first + 1; y < last; ++y) {
        for (int x = first + 1; x < last; ++x) {
            const std::array<int, 4> distances{x - first, last - x, y - first, last - y};
            const auto nearest = std::min_element(distances.begin(), distances.end());
            const std::array<Point, 4> projections{{{first, y}, {last, y}, {x, first}, {x, last}}};
            const bool nearCoast = wet[Index(projections[nearest - distances.begin()])];
            const float edge = std::max(0.0f, 1.0f - static_cast<float>(*nearest) / 65.0f);
            const float bias = edge * (nearCoast ? -0.55f : 0.6f);
            const float basins = 0.67f * Noise(noiseSeed, x, y, 48) +
                                 0.23f * Noise(noiseSeed ^ 0x725eULL, x, y, 23) +
                                 0.10f * Noise(noiseSeed ^ 0x2381ULL, x, y, 11);
            candidates.push_back({basins + bias, Index(x, y)});
        }
    }
    std::ranges::sort(candidates, [](const Candidate& a, const Candidate& b) {
        return a.score == b.score ? a.index < b.index : a.score < b.score;
    });
    const int target = (playSide * playSide * setup.waterPercent + 50) / 100;
    const int interiorWet = std::clamp(target - coastCount, 0, static_cast<int>(candidates.size()));
    for (int i = 0; i < interiorWet; ++i) wet[candidates[i].index] = true;
    return wet;
}

constexpr std::array islandAnchors{Point{48, 49}, Point{155, 47}, Point{100, 103},
                                   Point{43, 151}, Point{156, 157}};
constexpr int minIslandRegions = 7;
constexpr int maxAutoIslandRegions = 20;
constexpr int regionLimit = IslandSettings::maxCount;

std::vector<Point> MakeIslandAnchors(std::uint64_t& state, bool detailed, bool varied, int requestedCount)
{
    if (!detailed) {
        std::vector<Point> anchors(islandAnchors.begin(), islandAnchors.end());
        for (auto& anchor : anchors) {
            anchor.x += static_cast<int>(Next(state) % 23) - 11;
            anchor.y += static_cast<int>(Next(state) % 23) - 11;
        }
        return anchors;
    }

    constexpr int inset = 20;
    constexpr int span = playSide - 2 * inset;
    const auto draw = Next(state);
    const auto count = requestedCount > 0 ? static_cast<std::uint64_t>(requestedCount)
        : varied ? minIslandRegions + draw % (maxAutoIslandRegions - minIslandRegions + 1) : 10 + draw % 5;
    std::vector<Point> anchors;
    while (anchors.size() < count) {
        Point best{};
        int bestScore = -1;
        const int attempts = varied ? 10 + static_cast<int>(Next(state) % 23) : 32;
        for (int attempt = 0; attempt < attempts; ++attempt) {
            const Point point{inset + static_cast<int>(Next(state) % span), inset + static_cast<int>(Next(state) % span)};
            int score = playSide * playSide;
            for (const Point anchor : anchors) {
                const int dx = point.x - anchor.x, dy = point.y - anchor.y;
                score = std::min(score, dx * dx + dy * dy);
            }
            if (score > bestScore) {
                best = point;
                bestScore = score;
            }
        }
        anchors.push_back(best);
    }
    return anchors;
}

struct LandCell {
    int region = -1;
    float rank = 0.0f;
    float coastRank = 0.0f;
};

std::vector<float> DistanceTo(const std::vector<bool>& wet, bool target, std::vector<int>* nearest = nullptr);

IslandSettings ActiveIslandSettings(const TerrainSetup& setup)
{
    return setup.landscape == Landscape::Archipelago && setup.generatorVersion >= islandControlsVersion
        ? setup.islands : IslandSettings{};
}

void ReserveIslandGaps(std::vector<LandCell>& cells, const std::vector<int>& regions, float gapKm)
{
    std::vector<bool> boundary(size * size);
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int index = Index(x, y);
            for (int next : {x < last ? index + 1 : index, y < last ? index + size : index}) {
                if (regions[index] != regions[next]) boundary[index] = boundary[next] = true;
            }
        }
    }
    const auto distance = DistanceTo(boundary, true);
    // Allow for diagonal distance error and for the boundary between grid samples.
    const float clearance = 1.083f * gapKm * 500.0f / metresPerCell + 1.0f;
    for (int i = 0; i < size * size; ++i) {
        if (distance[i] < clearance) cells[i].region = -1;
    }
}

struct IslandProfile {
    float axisX, axisY, stretch, phase, lobes;
};

IslandProfile MakeIslandProfile(std::uint64_t seed, Point anchor)
{
    constexpr float turn = 2.0f * std::numbers::pi_v<float>;
    const float angle = turn * Noise(seed ^ 0x2ce7ULL, anchor.x, anchor.y, 9);
    return {std::cos(angle), std::sin(angle),
            1.0f + 0.42f * Noise(seed ^ 0xc49fULL, anchor.x, anchor.y, 9),
            turn * Noise(seed ^ 0x30c7ULL, anchor.x, anchor.y, 9),
            0.09f + 0.14f * Noise(seed ^ 0xc8fbULL, anchor.x, anchor.y, 9)};
}

float IslandRadiusRank(const IslandProfile& profile, float dx, float dy)
{
    const float x = (dx * profile.axisX + dy * profile.axisY) * profile.stretch;
    const float y = (-dx * profile.axisY + dy * profile.axisX) / profile.stretch;
    const float angle = std::atan2(y, x);
    const float outline = 1.0f + profile.lobes * std::cos(3.0f * angle + profile.phase) +
                          0.10f * std::sin(2.0f * angle - profile.phase);
    return std::hypot(x, y) / outline;
}

std::vector<LandCell> RankLandscape(const TerrainSetup& setup)
{
    const auto seed = Mix(setup.seed ^ 0xe1af3052e79f90b4ULL);
    const bool split = setup.landscape == Landscape::SplitMainland;
    const bool islands = setup.landscape == Landscape::Archipelago;
    const bool detailed = setup.generatorVersion >= 6;
    const bool variedIslands = islands && setup.generatorVersion >= 7;
    const bool roundedIslands = islands && setup.generatorVersion >= 8;
    const auto islandSettings = ActiveIslandSettings(setup);
    const bool customGap = islandSettings.gapKm > 0.0f;
    const bool rotate = (seed & 1U) != 0;
    auto state = seed;
    const auto anchors = MakeIslandAnchors(state, detailed && islands, variedIslands, islandSettings.count);
    const int anchorCount = static_cast<int>(anchors.size());
    std::array<std::array<float, regionLimit>, regionLimit> channelThresholds{};
    std::array<std::array<float, regionLimit>, regionLimit> channelDistanceScale{};
    std::array<float, regionLimit> islandScale{};
    std::array<IslandProfile, regionLimit> islandProfiles{};
    const float density = std::clamp(static_cast<float>(anchorCount - minIslandRegions) /
                                    (maxAutoIslandRegions - minIslandRegions), 0.0f, 1.0f);
    const float channelScaleMax = std::lerp(1.75f, 1.35f, density);
    const float channelScale = std::lerp(0.85f, channelScaleMax, Noise(seed ^ 0x1ef43ULL, 0, 0, 1));
    for (int a = 0; a < anchorCount; ++a) {
        for (int b = a + 1; b < anchorCount; ++b) {
            const float dx = static_cast<float>(anchors[a].x - anchors[b].x);
            const float dy = static_cast<float>(anchors[a].y - anchors[b].y);
            const float halfWidth = customGap ? 0.0f : variedIslands
                ? channelScale * (4.0f + 5.0f * Noise(seed ^ 0x6d2c9ULL, a * 17, b * 17, 17))
                : detailed ? 3.0f : 4.0f;
            const float distance = std::hypot(dx, dy);
            channelThresholds[a][b] = channelThresholds[b][a] = 2.0f * halfWidth * distance;
            if (roundedIslands && distance > 0.0f) {
                channelDistanceScale[a][b] = channelDistanceScale[b][a] = 0.5f / distance;
            }
        }
        islandScale[a] = detailed ? 0.8f + 0.6f * Noise(seed, anchors[a].x, anchors[a].y, 31) : 1.0f;
        if (roundedIslands) islandProfiles[a] = MakeIslandProfile(seed, anchors[a]);
    }
    const Point mainland{92 + static_cast<int>(Next(state) % 25), 92 + static_cast<int>(Next(state) % 25)};
    const std::array splitCores{Point{35 + static_cast<int>(Next(state) % 33), 48 + static_cast<int>(Next(state) % 108)},
                                Point{136 + static_cast<int>(Next(state) % 33), 48 + static_cast<int>(Next(state) % 108)}};
    const float phase = 2.0f * std::numbers::pi_v<float> * Noise(seed ^ 0xd11ULL, 0, 0, 1);
    const float turns = 0.65f + Noise(seed ^ 0x931fULL, 0, 0, 1) * 0.65f;
    const float offset = 88.0f + 28.0f * Noise(seed ^ 0xa52ULL, 0, 0, 1);
    std::array<int, playSide> straitCentre{}, straitHalfWidth{};
    for (int v = 0; v < playSide; ++v) {
        straitCentre[v] = detailed
            ? static_cast<int>(offset + 31.0f * std::sin(phase + turns * 2.0f * std::numbers::pi_v<float> * v / (playSide - 1))
                                     + 10.0f * (Noise(seed ^ 0x91e5ULL, v, 21, 45) - 0.5f))
            : 81 + static_cast<int>(42.0f * Noise(seed ^ 0x91e5ULL, v, 21, 64));
        straitHalfWidth[v] = detailed ? 10 + static_cast<int>(11.0f * Noise(seed ^ 0xb15ULL, v, 30, 55)) : 4;
    }
    std::vector<LandCell> cells(size * size);
    std::vector<int> regions(customGap ? cells.size() : 0);
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int u = (rotate ? y : x) - first;
            const int v = (rotate ? x : y) - first;
            const auto distanceSquared = [u, v](Point point) {
                const int dx = u - point.x, dy = v - point.y;
                return dx * dx + dy * dy;
            };
            const float detail = detailed
                ? 19.0f * Noise(seed, x, y, 26) + 9.0f * Noise(seed ^ 0x971fULL, x, y, 11)
                    + 4.0f * Noise(seed ^ 0x3e02ULL, x, y, 5)
                : 17.0f * Noise(seed, x, y, 29) + 8.0f * Noise(seed ^ 0x971fULL, x, y, 12);
            auto& cell = cells[Index(x, y)];
            if (split) {
                // Reserve a continuous strait before allocating water to the rest of the map.
                const int across = u - straitCentre[v];
                if (std::abs(across) <= straitHalfWidth[v]) continue;
                const int side = across > 0;
                const Point core = detailed ? splitCores[side] : Point{side ? 155 : 49, 100};
                cell = {side, std::sqrt(static_cast<float>(distanceSquared(core))) + detail,
                        -static_cast<float>(std::abs(across) - (detailed ? straitHalfWidth[v] : 0))};
            } else if (islands) {
                const auto warp = [&](std::uint64_t salt) {
                    if (roundedIslands) {
                        return 29.0f * (Noise(seed ^ salt, x, y, 58) - 0.5f) +
                                7.0f * (Noise(seed ^ salt ^ 0xe98bULL, x, y, 29) - 0.5f);
                    }
                    return detailed ? 12.0f * (Noise(seed ^ salt, x, y, 32) - 0.5f) : 0.0f;
                };
                const float warpedU = u + warp(0x98dULL);
                const float warpedV = v + warp(0xa91ULL);
                std::array<float, regionLimit> distances{};
                for (int i = 0; i < anchorCount; ++i) {
                    const float dx = warpedU - anchors[i].x, dy = warpedV - anchors[i].y;
                    distances[i] = dx * dx + dy * dy;
                }
                const int nearest = static_cast<int>(std::min_element(distances.begin(), distances.begin() + anchorCount) - distances.begin());
                if (customGap) regions[Index(x, y)] = nearest;
                bool channel = false;
                float corner = 0.0f;
                for (int other = 0; other < anchorCount && !channel; ++other) {
                    if (other == nearest) continue;
                    // The squared-distance difference gives the distance to the line between the two regions.
                    const float clearance = distances[other] - distances[nearest] - channelThresholds[nearest][other];
                    channel = clearance <= 0.0f;
                    if (roundedIslands && !channel) {
                        const float cellsToChannel = clearance * channelDistanceScale[nearest][other];
                        const float overlap = std::max(0.0f, 1.0f - cellsToChannel / 10.0f);
                        corner += overlap * overlap;
                    }
                }
                if (channel || corner > 1.0f) continue;
                const float distance = std::sqrt(static_cast<float>(distances[nearest]));
                const float shape = roundedIslands
                    ? IslandRadiusRank(islandProfiles[nearest], warpedU - anchors[nearest].x, warpedV - anchors[nearest].y)
                    : distance;
                const float rank = shape * islandScale[nearest] +
                    (roundedIslands ? 0.50f * detail + 9.0f * corner : detail);
                cell = {nearest, rank, roundedIslands ? shape : distance};
            } else if (setup.generatorVersion >= landscapeTypesVersion) {
                cell = {0, 0.0f, 0.0f};
                constexpr float middle = (playSide - 1) * 0.5f;
                const float du = static_cast<float>(u) - middle;
                const float dv = static_cast<float>(v) - middle;
                const auto segmentDistance = [](float px, float py, float ax, float ay, float bx, float by) {
                    const float dx = bx - ax, dy = by - ay;
                    const float length = dx * dx + dy * dy;
                    const float t = length > 0.0f ? std::clamp(((px - ax) * dx + (py - ay) * dy) / length, 0.0f, 1.0f) : 0.0f;
                    return std::hypot(px - ax - t * dx, py - ay - t * dy);
                };
                const auto reserveChannel = [&cell](float distance, float width) {
                    if (distance <= width) cell = {-1, 0.0f, 0.0f};
                };
                float rank = 0.0f;
                switch (setup.landscape) {
                case Landscape::Peninsula: {
                    const float mainlandRank = std::hypot(du / 77.0f, dv / 67.0f);
                    const float armT = std::clamp((static_cast<float>(u) - 92.0f) / 100.0f, 0.0f, 1.0f);
                    const float armCentre = 91.0f + 7.0f * std::sin(armT * 2.8f);
                    const float armWidth = std::lerp(38.0f, 13.0f, armT);
                    const float arm = std::hypot((static_cast<float>(v) - armCentre) / armWidth,
                                                 (static_cast<float>(u) - 139.0f) / 79.0f);
                    rank = std::min(mainlandRank, arm) * 49.0f;
                    break;
                }
                case Landscape::Atoll: {
                    const float radius = std::hypot(du, dv);
                    const float outline = 57.0f + 5.0f * std::sin(std::atan2(dv, du) * 3.0f + phase) +
                                          3.0f * std::sin(std::atan2(dv, du) * 5.0f - phase);
                    rank = std::abs(radius - outline) * 1.75f + 2.0f * detail;
                    if (radius < 28.0f + 2.0f * std::sin(std::atan2(dv, du) * 2.0f)) {
                        cell = {-1, 0.0f, 0.0f}; // Keep the lagoon open.
                    }
                    break;
                }
                case Landscape::Fjord: {
                    rank = std::hypot(du / 89.0f, dv / 83.0f) * 52.0f + detail;
                    // Cut deep, narrow inlets from both sides of the mainland.
                    for (int inlet = 0; inlet < 4; ++inlet) {
                        const float start = 24.0f + inlet * 51.0f + 5.0f * (Noise(seed, inlet, 7, 1) - 0.5f);
                        const float depth = 63.0f + 15.0f * Noise(seed ^ 0x41d9ULL, inlet, 13, 1);
                        if (u < depth) reserveChannel(std::abs(static_cast<float>(v) -
                            (start + 7.0f * std::sin(static_cast<float>(u) / 24.0f + inlet))), 2.6f);
                        const float fromRight = static_cast<float>(playSide - 1 - u);
                        if (fromRight < depth) reserveChannel(std::abs(static_cast<float>(v) -
                            (start + 7.0f * std::sin(fromRight / 24.0f + inlet + 0.8f))), 2.6f);
                    }
                    break;
                }
                case Landscape::Isthmus: {
                    const float west = std::hypot((static_cast<float>(u) - 48.0f) / 49.0f,
                                                  (static_cast<float>(v) - middle) / 62.0f);
                    const float east = std::hypot((static_cast<float>(u) - 156.0f) / 49.0f,
                                                  (static_cast<float>(v) - middle) / 62.0f);
                    const float bridge = segmentDistance(static_cast<float>(u), static_cast<float>(v), 78.0f, middle,
                                                         126.0f, middle) / 14.0f;
                    rank = std::min({west, east, bridge}) * 47.0f + detail;
                    break;
                }
                case Landscape::RiverDelta: {
                    rank = std::hypot(du / 91.0f, dv / 84.0f) * 52.0f + detail;
                    const float mainCentre = 96.0f + 9.0f * std::sin(static_cast<float>(v) / 24.0f + phase);
                    reserveChannel(std::abs(static_cast<float>(u) - mainCentre), 2.1f);
                    if (v > 120.0f) {
                        const float spread = (static_cast<float>(v) - 120.0f) / 84.0f;
                        for (const float branch : {-1.0f, 0.0f, 1.0f}) {
                            const float centre = mainCentre + branch * spread * 44.0f;
                            reserveChannel(std::abs(static_cast<float>(u) - centre), 1.8f);
                        }
                    }
                    break;
                }
                case Landscape::Rivers: {
                    rank = std::hypot(du / 92.0f, dv / 82.0f) * 52.0f + detail;
                    for (int river = 0; river < 3; ++river) {
                        const float centre = 39.0f + river * 63.0f +
                            11.0f * std::sin(static_cast<float>(u) / (26.0f + 3.0f * river) + phase + river);
                        reserveChannel(std::abs(static_cast<float>(v) - centre), river == 1 ? 2.0f : 1.5f);
                    }
                    break;
                }
                default:
                    rank = std::hypot(du, dv) + detail;
                    break;
                }
                if (cell.region >= 0) cell = {0, rank, std::hypot(du, dv)};
            } else {
                cell = {0, std::sqrt(static_cast<float>(distanceSquared(mainland))) + 2.1f * detail, 0.0f};
            }
        }
    }
    if (customGap) ReserveIslandGaps(cells, regions, islandSettings.gapKm);
    return cells;
}

void RankCoastalConnections(std::vector<LandCell>& cells, const std::vector<bool>& dryBorder, const TerrainSetup& setup)
{
    std::vector<bool> wetBorder(size * size);
    for (const Point point : border) wetBorder[Index(point)] = !dryBorder[Index(point)];
    const auto toDry = DistanceTo(dryBorder, true);
    const auto toWet = DistanceTo(wetBorder, true);
    const float influence = setup.landscape == Landscape::Mainland ? 0.70f : 0.35f;
    const auto seed = Mix(setup.seed ^ 0x41f5d73eULL);
    for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
        if (cells[i].region < 0) continue;
        const float dry = toDry[i];
        const float wet = toWet[i];
        // Extend dry and wet spans into the map before the broader shape takes over.
        const float shore = std::clamp(wet - dry, -12.0f, 12.0f) / 12.0f;
        const float nearBorder = std::max(0.0f, 1.0f - std::min(dry, wet) / 22.0f);
        const float bend = 26.0f * (Noise(seed, i % size, i / size, 23) - 0.5f);
        cells[i].rank += influence * (dry - wet) + (bend - 85.0f * shore) * nearBorder;
    }
}

void ExtendLandscapeBorder(std::vector<bool>& wet)
{
    constexpr int centre = (first + last) / 2;
    constexpr float halfSide = (last - first) * 0.5f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int dx = x - centre, dy = y - centre;
            const int reach = std::max(std::abs(dx), std::abs(dy));
            if (reach <= halfSide) continue;
            const auto projection = [reach](int offset) {
                return centre + static_cast<int>(std::lround(offset * halfSide / reach));
            };
            wet[Index(x, y)] = wet[Index(projection(dx), projection(dy))];
        }
    }
}

void MeasureIslands(std::vector<bool>& wet, int requiredCells, TerrainLayout& layout);

std::vector<bool> PlaceLandscapeWater(const TerrainSetup& setup, TerrainLayout& layout)
{
    auto cells = RankLandscape(setup);
    const auto islands = ActiveIslandSettings(setup);
    const bool customIslands = islands != IslandSettings{};
    const int regionLandLimit = islands.areaKm2 > 0.0f
        ? static_cast<int>(islands.areaKm2 / squareKmPerCell) : playSide * playSide;
    // When both limits fall in the same grid cell, use the largest area within the cap.
    const int requiredIslandCells = std::min(regionLandLimit,
        static_cast<int>(std::ceil(islands.minimumAreaKm2 / squareKmPerCell)));
    const bool detailed = setup.generatorVersion >= 6;
    const int coastTarget = (perimeter * setup.coastPercent + 50) / 100;
    std::vector<bool> wet(size * size, true);
    std::vector<bool> claimed(size * size);
    const auto coastalRank = [&](Point p) { return cells[Index(p)].coastRank; };
    auto coastOrder = border;
    if (setup.landscape == Landscape::Mainland) {
        const auto start = Mix(setup.seed ^ 0x55ead96eaa7ab3ecULL) % perimeter;
        std::rotate(coastOrder.begin(), coastOrder.begin() + start, coastOrder.end());
    } else {
        std::ranges::stable_sort(coastOrder, std::ranges::greater{}, coastalRank);
    }
    int coast = static_cast<int>(std::ranges::count_if(border, [&](Point p) { return cells[Index(p)].region < 0; }));
    std::vector<bool> dryBorder(size * size);
    std::array<int, regionLimit> borderLandByRegion{};
    for (Point p : coastOrder) {
        const int index = Index(p);
        const int region = cells[index].region;
        if (region < 0) continue;
        if (coast < coastTarget || borderLandByRegion[region] >= regionLandLimit) {
            ++coast;
        } else {
            dryBorder[index] = true;
            ++borderLandByRegion[region];
        }
    }
    if (detailed && coast > 0 && coast < perimeter) RankCoastalConnections(cells, dryBorder, setup);

    const auto later = [&](int a, int b) {
        return cells[a].rank == cells[b].rank ? a > b : cells[a].rank > cells[b].rank;
    };
    using Frontier = std::priority_queue<int, std::vector<int>, decltype(later)>;
    std::vector<Frontier> frontiers(regionLimit, Frontier(later));
    std::array<int, regionLimit> landByRegion{};
    std::array<int, regionLimit> cores;
    cores.fill(-1);
    int land = 0;
    for (Point p : border) claimed[Index(p)] = true;
    const auto addLand = [&](int index) {
        const int region = cells[index].region;
        claimed[index] = true;
        wet[index] = false;
        ++land;
        ++landByRegion[region];
        for (const int step : {-size, -1, 1, size}) {
            const int next = index + step;
            if (claimed[next] || cells[next].region != region) continue;
            claimed[next] = true;
            frontiers[region].push(next);
        }
    };
    for (Point p : coastOrder) {
        const int index = Index(p);
        if (dryBorder[index]) addLand(index);
    }

    for (int y = first + 1; y < last; ++y) {
        for (int x = first + 1; x < last; ++x) {
            const int index = Index(x, y);
            const int region = cells[index].region;
            if (region < 0) continue;
            if (cores[region] < 0 || later(cores[region], index)) cores[region] = index;
        }
    }
    const auto grow = [&](int region) {
        auto& frontier = frontiers[region];
        const int next = frontier.top();
        frontier.pop();
        addLand(next);
    };
    const float minimumLandArea = detailed && setup.landscape == Landscape::Archipelago ? 1'000'000.0f : 5'000'000.0f;
    int reservedWater = 0;
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) reservedWater += cells[Index(x, y)].region < 0;
    }
    const int requestedLand = (playSide * playSide * (100 - setup.waterPercent) + 50) / 100;
    const int landTarget = std::max(0, requestedLand -
        (setup.generatorVersion >= landscapeTypesVersion ? reservedWater : 0));
    int minimumLand = std::min(regionLandLimit, static_cast<int>(minimumLandArea / (metresPerCell * metresPerCell)) + 1);
    if (customIslands) {
        const auto regions = static_cast<int>(std::ranges::count_if(cores, [](int core) { return core >= 0; }));
        minimumLand = std::min(minimumLand, landTarget / std::max(1, regions));
    }
    if (requiredIslandCells > 0) minimumLand = requiredIslandCells;
    const auto canGrow = [&] {
        return requiredIslandCells > 0 || !customIslands || land < landTarget;
    };
    for (int region = 0; region < regionLimit; ++region) {
        if (cores[region] < 0) continue;
        if (!canGrow()) break;
        if (landByRegion[region] == 0) addLand(cores[region]);
        while (landByRegion[region] < minimumLand && !frontiers[region].empty() && canGrow()) {
            grow(region);
        }
    }
    while (land < landTarget) {
        int next = -1;
        for (int region = 0; region < regionLimit; ++region) {
            if (frontiers[region].empty() || landByRegion[region] >= regionLandLimit) continue;
            if (next < 0 || later(frontiers[next].top(), frontiers[region].top())) next = region;
        }
        if (next < 0) break;
        grow(next);
    }
    if (setup.landscape == Landscape::Archipelago && setup.generatorVersion >= islandControlsVersion) {
        MeasureIslands(wet, requiredIslandCells, layout);
    }
    if (detailed) ExtendLandscapeBorder(wet);
    else ExtendBorder(wet);
    return wet;
}

void MeasureIslands(std::vector<bool>& wet, int requiredCells, TerrainLayout& layout)
{
    constexpr int minimumCells = 4;
    auto visited = wet;
    std::vector<Point> island;
    const auto add = [&](Point point) {
        const int index = Index(point);
        if (!visited[index]) {
            visited[index] = true;
            island.push_back(point);
        }
    };
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            if (visited[Index(x, y)]) continue;
            island.clear();
            add({x, y});
            for (std::size_t i = 0; i < island.size(); ++i) {
                const auto [column, row] = island[i];
                if (column > first) add({column - 1, row});
                if (column < last) add({column + 1, row});
                if (row > first) add({column, row - 1});
                if (row < last) add({column, row + 1});
            }
            const int cells = static_cast<int>(island.size());
            if (cells < requiredCells) {
                layout.undersizedIslandCount += cells >= minimumCells;
                for (Point point : island) wet[Index(point)] = true;
            } else if (cells >= minimumCells) {
                ++layout.islandCount;
            }
        }
    }
}

std::vector<float> DistanceTo(const std::vector<bool>& wet, bool target, std::vector<int>* nearest)
{
    std::vector<float> result(wet.size(), static_cast<float>(size * 2));
    if (nearest) nearest->assign(wet.size(), -1);
    for (std::size_t i = 0; i < wet.size(); ++i) {
        if (wet[i] != target) continue;
        result[i] = 0;
        if (nearest) (*nearest)[i] = static_cast<int>(i);
    }
    const auto relax = [&](int index, int from, float step) {
        const float distance = result[from] + step;
        if (distance >= result[index]) return;
        result[index] = distance;
        if (nearest) (*nearest)[index] = (*nearest)[from];
    };
    for (int y = 1; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int index = Index(x, y);
            relax(index, index - size, 1.0f);
            if (x > 0) {
                relax(index, index - 1, 1.0f);
                relax(index, index - size - 1, diagonal);
            }
            if (x + 1 < size) relax(index, index - size + 1, diagonal);
        }
    }
    for (int y = size - 2; y >= 0; --y) {
        for (int x = size - 1; x >= 0; --x) {
            const int index = Index(x, y);
            relax(index, index + size, 1.0f);
            if (x + 1 < size) {
                relax(index, index + 1, 1.0f);
                relax(index, index + size + 1, diagonal);
            }
            if (x > 0) relax(index, index + size - 1, diagonal);
        }
    }
    return result;
}

void MeasureWater(const std::vector<bool>& wet, TerrainLayout& layout)
{
    std::vector<bool> ocean(wet.size());
    std::vector<int> flood;
    const auto add = [&](int i) {
        if (wet[i] && !ocean[i]) {
            ocean[i] = true;
            flood.push_back(i);
        }
    };
    for (int i = 0; i < size; ++i) {
        add(Index(i, 0)); add(Index(i, size - 1));
        add(Index(0, i)); add(Index(size - 1, i));
    }
    for (std::size_t i = 0; i < flood.size(); ++i) {
        const int x = flood[i] % size;
        const int y = flood[i] / size;
        if (x > 0) add(Index(x - 1, y));
        if (y > 0) add(Index(x, y - 1));
        if (x + 1 < size) add(Index(x + 1, y));
        if (y + 1 < size) add(Index(x, y + 1));
    }
    int water = 0;
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            water += wet[Index(x, y)];
        }
    }
    const auto coast = std::ranges::count_if(border, [&](Point p) { return ocean[Index(p)]; });
    layout.waterPercent = 100.0f * static_cast<float>(water) / (playSide * playSide);
    layout.coastPercent = 100.0f * static_cast<float>(coast) / perimeter;
}

void PlaceHills(const TerrainSetup& setup, const std::vector<float>& toWater, TerrainLayout& layout)
{
    if (!setup.hillCount) return;

    const float rise = static_cast<float>(setup.hillHeight);
    const float radius = std::max(6.0f, 1.66f * rise /
        (metresPerCell * std::tan(static_cast<float>(setup.hillSlope) / degrees)));
    const int extent = static_cast<int>(std::ceil(radius));
    std::vector<Point> candidates;
    for (int y = first + extent + 1; y < last - extent; ++y) {
        for (int x = first + extent + 1; x < last - extent; ++x) {
            if (toWater[Index(x, y)] > radius + 12.0f) candidates.push_back({x, y});
        }
    }
    std::uint64_t state = Mix(setup.seed ^ 0xea954345c382cdefULL);
    std::vector<Point> centres;
    while (!candidates.empty() && static_cast<int>(centres.size()) < setup.hillCount) {
        const auto i = static_cast<std::size_t>(Next(state) % candidates.size());
        const auto point = candidates[i];
        candidates[i] = candidates.back();
        candidates.pop_back();
        const auto separate = [&](Point other) {
            return std::hypot(static_cast<float>(other.x - point.x), static_cast<float>(other.y - point.y)) >
                   2.0f * radius + 2.0f;
        };
        if (std::ranges::all_of(centres, separate)) {
            AddRadialHill(layout.elevation, size, point.x, point.y, radius, rise);
            centres.push_back(point);
        }
    }
    layout.hillCount = static_cast<int>(centres.size());
    float maximumGradient = 0;
    for (Point centre : centres) {
        for (int y = centre.y - extent; y < centre.y + extent; ++y) {
            for (int x = centre.x - extent; x < centre.x + extent; ++x) {
                const int offsetX = centre.x - std::clamp(centre.x, x, x + 1);
                const int offsetY = centre.y - std::clamp(centre.y, y, y + 1);
                if (offsetX * offsetX + offsetY * offsetY >= radius * radius) continue;
                const float a = layout.elevation[Index(x, y)];
                const float b = layout.elevation[Index(x + 1, y)];
                const float c = layout.elevation[Index(x, y + 1)];
                const float d = layout.elevation[Index(x + 1, y + 1)];
                const float dx = std::max(std::abs(b - a), std::abs(d - c));
                const float dy = std::max(std::abs(c - a), std::abs(d - b));
                maximumGradient = std::max(maximumGradient, std::hypot(dx, dy) / metresPerCell);
            }
        }
    }
    layout.maxHillSlope = std::atan(maximumGradient) * degrees;
}

struct RidgePoint { float x, y; };

float Smooth(float value)
{
    const float t = std::clamp(value, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float RidgeFalloff(RidgePoint a, RidgePoint b, float x, float y, float width)
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return Smooth(1.0f - std::hypot(x - a.x - t * dx, y - a.y - t * dy) / width);
}

void AddRidges(std::vector<float>& uplift, Point centre, int extent, float rise, std::uint64_t seed)
{
    const auto unit = [&seed] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    const float angle = unit() * 2.0f * std::numbers::pi_v<float>;
    const float cosAngle = std::cos(angle);
    const float sinAngle = std::sin(angle);
    const std::array spine{RidgePoint{-0.68f, unit() * 0.24f - 0.12f}, RidgePoint{-0.22f, -0.24f + unit() * 0.17f},
                          RidgePoint{0.22f, 0.07f + unit() * 0.17f}, RidgePoint{0.68f, unit() * 0.24f - 0.12f}};
    const RidgePoint north{-0.46f + unit() * 0.44f, 0.40f + unit() * 0.22f};
    const RidgePoint south{0.46f - unit() * 0.44f, -0.62f + unit() * 0.22f};
    const float northRise = 0.60f + unit() * 0.20f;
    const float southRise = 0.60f + unit() * 0.20f;
    const float width = 0.49f + unit() * 0.12f;
    const int side = extent * 2 + 1;
    std::vector<float> shape(side * side);
    float peak = 0.0f;
    for (int dy = -extent; dy <= extent; ++dy) {
        for (int dx = -extent; dx <= extent; ++dx) {
            const float x = (dx * cosAngle + dy * sinAngle) / extent;
            const float y = (-dx * sinAngle + dy * cosAngle) / extent;
            const float edge = 0.91f + 0.09f * Noise(seed ^ 0x386bbc1ULL, centre.x + dx, centre.y + dy, 12);
            const float radius = std::hypot(x, y * (1.19f + 0.14f * x)) / edge;
            if (radius >= 1.0f) continue;
            const float ridge = std::max({
                0.73f * RidgeFalloff(spine[0], spine[1], x, y, width),
                RidgeFalloff(spine[1], spine[2], x, y, width),
                0.87f * RidgeFalloff(spine[2], spine[3], x, y, width),
                northRise * RidgeFalloff(spine[1], north, x, y, width * 0.8f),
                southRise * RidgeFalloff(spine[2], south, x, y, width * 0.8f)
            });
            const float detail = 0.90f + 0.20f * Noise(seed, centre.x + dx, centre.y + dy, 7);
            auto& elevation = shape[(dy + extent) * side + dx + extent];
            elevation = 0.25f * Smooth(1.0f - radius) + ridge * detail * Smooth((1.0f - radius) / 0.35f);
            peak = std::max(peak, elevation);
        }
    }
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            auto& target = uplift[Index(centre.x + x - extent, centre.y + y - extent)];
            target = std::max(target, rise * shape[y * side + x] / peak);
        }
    }
}

void PlaceMountains(const TerrainSetup& setup, const std::vector<float>& toWater, TerrainLayout& layout)
{
    if (!setup.hillCount) return;
    const float rise = static_cast<float>(setup.hillHeight);
    const float limit = std::tan(setup.hillSlope / degrees);
    const int extent = static_cast<int>(std::ceil(std::max(10.0f, 3.4f * rise / (metresPerCell * limit))));
    std::vector<Point> candidates;
    for (int y = first + extent; y <= last - extent; ++y) {
        for (int x = first + extent; x <= last - extent; ++x) {
            // Eight-direction distances can be 8.3% greater than straight-line distances.
            if (toWater[Index(x, y)] >= 1.083f * extent + 10.0f) candidates.push_back({x, y});
        }
    }
    auto state = Mix(setup.seed ^ 0x7c198542ed6a03b1ULL);
    std::vector<Point> centres;
    std::vector<float> uplift(size * size);
    while (!candidates.empty() && static_cast<int>(centres.size()) < setup.hillCount) {
        const auto index = Next(state) % candidates.size();
        const auto centre = candidates[index];
        candidates[index] = candidates.back();
        candidates.pop_back();
        const auto separated = [centre, extent](Point other) {
            return std::hypot(static_cast<float>(other.x - centre.x), static_cast<float>(other.y - centre.y)) >=
                   1.35f * extent;
        };
        if (!std::ranges::all_of(centres, separated)) continue;
        AddRidges(uplift, centre, extent, rise, Next(state));
        centres.push_back(centre);
    }
    float gradient = 0.0f;
    for (int y = first; y < last; ++y) {
        for (int x = first; x < last; ++x) {
            const float a = uplift[Index(x, y)], b = uplift[Index(x + 1, y)];
            const float c = uplift[Index(x, y + 1)], d = uplift[Index(x + 1, y + 1)];
            const float dx = std::max(std::abs(b - a), std::abs(d - c));
            const float dy = std::max(std::abs(c - a), std::abs(d - b));
            gradient = std::max(gradient, std::hypot(dx, dy) / metresPerCell);
        }
    }
    const float scale = gradient > limit ? limit / gradient : 1.0f;
    for (std::size_t i = 0; i < uplift.size(); ++i) layout.elevation[i] += scale * uplift[i];
    layout.hillCount = static_cast<int>(centres.size());
    layout.maxHillRise = centres.empty() ? 0.0f : scale * rise;
    layout.maxHillSlope = std::atan(scale * gradient) * degrees;
}

float BeachRisePerCell(float angle)
{
    return std::tan(angle / degrees) * metresPerCell;
}

float VariedBeachRise(const BeachSettings& beach, std::uint64_t seed, int shoreA, int shoreB)
{
    // Coordinates are doubled so the sample lies halfway between the dry and wet cells.
    const int x = shoreA % size + shoreB % size;
    const int y = shoreA / size + shoreB / size;
    const float broad = Noise(seed, x, y, 44);
    const float detail = Noise(seed ^ 0x174feaULL, x, y, 18);
    const float variation = Smooth((0.84f * broad + 0.16f * detail - 0.15f) / 0.70f);
    return BeachRisePerCell(std::lerp(beach.minAngle, beach.maxAngle, variation));
}
}

bool ParseSeed(std::string_view text, std::uint64_t& value)
{
    if (text.empty()) return false;
    std::uint64_t parsed{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc{} || end != text.data() + text.size()) return false;
    value = parsed;
    return true;
}

bool IsValid(const TerrainSetup& setup)
{
    const auto& beach = setup.beach;
    const auto& islands = setup.islands;
    return setup.waterPercent >= 0 && setup.waterPercent <= 100 &&
           setup.coastPercent >= 0 && setup.coastPercent <= 100 &&
           setup.hillCount >= 0 && setup.hillCount <= 12 &&
           setup.hillHeight >= 20 && setup.hillHeight <= TerrainSetup::maxHillHeight &&
           setup.hillSlope >= 2 && setup.hillSlope <= 45 &&
           setup.generatorVersion >= 1 && setup.generatorVersion <= latestGeneratorVersion &&
           static_cast<std::size_t>(setup.landscape) < landscapePresets.size() &&
           (static_cast<std::size_t>(setup.landscape) < static_cast<std::size_t>(Landscape::Peninsula) ||
            setup.generatorVersion >= landscapeTypesVersion) &&
           (setup.generatorVersion >= 5 || setup.landscape == Landscape::Classic) &&
           beach.fixedAngle >= BeachSettings::minAllowedAngle && beach.fixedAngle <= BeachSettings::maxAllowedAngle &&
           beach.minAngle >= BeachSettings::minAllowedAngle && beach.minAngle <= beach.maxAngle &&
           beach.maxAngle <= BeachSettings::maxAllowedAngle &&
           (setup.generatorVersion >= islandControlsVersion || islands == IslandSettings{}) &&
           (setup.generatorVersion >= minIslandAreaVersion || islands.minimumAreaKm2 == 0.0f) &&
           islands.count >= 0 && islands.count <= IslandSettings::maxCount &&
           (islands.areaKm2 == 0.0f || islands.areaKm2 >= IslandSettings::minAreaKm2) &&
           islands.areaKm2 <= IslandSettings::maxAreaKm2 &&
           (islands.minimumAreaKm2 == 0.0f || islands.minimumAreaKm2 >= IslandSettings::minAreaKm2) &&
           islands.minimumAreaKm2 <= IslandSettings::maxAreaKm2 &&
           (islands.areaKm2 == 0.0f || islands.minimumAreaKm2 <= islands.areaKm2) &&
           islands.gapKm >= 0.0f && islands.gapKm <= IslandSettings::maxGapKm;
}

TerrainLayout GenerateDefaultTerrain(const TerrainSetup& setup)
{
    if (!IsValid(setup)) throw std::invalid_argument("Terrain settings are out of range.");
    TerrainLayout layout;
    const auto wet = setup.landscape == Landscape::Classic ? PlaceClassicWater(setup) : PlaceLandscapeWater(setup, layout);
    const auto& beach = setup.beach;
    const bool varies = beach.varied && beach.minAngle < beach.maxAngle;
    std::vector<int> nearestWater, nearestLand;
    const auto toWater = DistanceTo(wet, true, varies ? &nearestWater : nullptr);
    const auto toLand = DistanceTo(wet, false, varies ? &nearestLand : nullptr);
    const float fixedRise = BeachRisePerCell(beach.varied ? beach.minAngle : beach.fixedAngle);
    const auto beachSeed = Mix(setup.seed ^ 0xdd18f5fc5bdd12e7ULL);
    layout.elevation.resize(wet.size());
    for (std::size_t i = 0; i < wet.size(); ++i) {
        const float shoreDistance = (wet[i] ? toLand[i] : toWater[i]) - 0.5f;
        const float heightLimit = wet[i] ? -seaFloorHeight : flatLandHeight;
        float rise = fixedRise;
        if (varies && rise * shoreDistance < heightLimit) {
            const int other = wet[i] ? nearestLand[i] : nearestWater[i];
            if (other >= 0) {
                const int own = wet[i] ? nearestWater[other] : nearestLand[other];
                if (own >= 0) rise = VariedBeachRise(beach, beachSeed, other, own);
            }
        }
        const float riseFromWaterline = std::min(heightLimit, rise * shoreDistance);
        layout.elevation[i] = wet[i] ? -riseFromWaterline : riseFromWaterline;
    }
    if (setup.generatorVersion == 1) PlaceHills(setup, toWater, layout);
    else PlaceMountains(setup, toWater, layout);
    MeasureWater(wet, layout);
    return layout;
}

std::vector<float> MakeGameHeightmap(const TerrainLayout& layout)
{
    constexpr int outputSize = HeightmapDds::size;
    if (layout.elevation.size() != size * size) throw std::invalid_argument("The terrain grid has the wrong size.");
    std::vector<float> result(outputSize * outputSize);
    constexpr float scale = static_cast<float>(size - 1) / (outputSize - 1);
    for (int y = 2; y < outputSize - 2; ++y) {
        const auto row = static_cast<float>(y) * scale;
        const auto iy = static_cast<int>(row);
        for (int x = 2; x < outputSize - 2; ++x) {
            const auto column = static_cast<float>(x) * scale;
            const auto ix = static_cast<int>(column);
            const auto tx = column - static_cast<float>(ix);
            const auto ty = row - static_cast<float>(iy);
            const auto top = std::lerp(layout.elevation[Index(ix, iy)], layout.elevation[Index(ix + 1, iy)], tx);
            const auto bottom = std::lerp(layout.elevation[Index(ix, iy + 1)], layout.elevation[Index(ix + 1, iy + 1)], tx);
            const auto height = std::lerp(top, bottom, ty);
            result[y * outputSize + x] = (height - TerrainLayout::gameHeightOffset) / TerrainLayout::gameHeightScale;
        }
    }
    return result;
}
}
