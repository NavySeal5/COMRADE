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
constexpr float groundHeightOffset = 0.25f;

float FlatLandHeight(const TerrainSetup& setup)
{
    return setup.groundBaseHeight + groundHeightOffset;
}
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

constexpr int edgeSpan = playSide - 1;
constexpr float edgeMiddle = edgeSpan * 0.5f;

Point LandscapeCoordinates(Point point, std::uint64_t seed, bool shapedBorder)
{
    const int x = point.x - first;
    const int y = point.y - first;
    if (!shapedBorder) return (seed & 1U) != 0 ? Point{y, x} : Point{x, y};
    switch (seed & 3U) {
    case 0: return {x, y};
    case 1: return {y, edgeSpan - x};
    case 2: return {edgeSpan - x, edgeSpan - y};
    default: return {edgeSpan - y, x};
    }
}

float DeltaShore(const TerrainSetup& setup, std::uint64_t seed, int u)
{
    const float base = std::clamp(edgeSpan * (100 - setup.waterPercent) / 100.0f + 12.0f, 36.0f, 182.0f);
    const float fan = 1.0f - std::pow((u - edgeMiddle) / edgeMiddle, 2.0f);
    return base + 12.0f * fan + 13.0f * (Noise(seed ^ 0x51d2ULL, u, 0, 73) - 0.5f);
}

float FjordShore(std::uint64_t seed, int v)
{
    return 18.0f + 24.0f * Noise(seed ^ 0xddc3ULL, v, 0, 43);
}

float VariedFjordShore(std::uint64_t seed, int v)
{
    return 11.0f + 29.0f * Noise(seed ^ 0xddc3ULL, v, 0, 61) +
        14.0f * Noise(seed ^ 0xd783ULL, v, 0, 29);
}

struct FjordInlet {
    float mouth, depth, width, period, bend, phase, branch;
};

std::vector<FjordInlet> MakeFjordInlets(std::uint64_t seed)
{
    const int count = 2 + static_cast<int>(Next(seed) % 6);
    std::vector<FjordInlet> inlets;
    const float span = static_cast<float>(edgeSpan - 28) / count;
    for (int i = 0; i < count; ++i) {
        const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
        inlets.push_back({14.0f + (i + std::lerp(0.16f, 0.84f, draw())) * span,
                          std::lerp(68.0f, 158.0f, draw()), std::lerp(4.2f, 12.0f, draw()),
                          std::lerp(17.0f, 55.0f, draw()), std::lerp(7.0f, 27.0f, draw()),
                          6.283185f * draw(), std::lerp(-29.0f, 29.0f, draw())});
    }
    return inlets;
}

struct DeltaArm {
    float mouth, fork, reach, bend, phase, width;
};

std::vector<DeltaArm> MakeDeltaArms(const TerrainSetup& setup, std::uint64_t seed)
{
    const int count = setup.shape.deltaArms;
    const float end = DeltaShore(setup, seed, static_cast<int>(edgeMiddle));
    const float spread = 104.0f + 27.0f * Noise(seed ^ 0xd728ULL, 0, 0, 1);
    const float shift = 41.0f * (Noise(seed ^ 0x745aULL, 0, 0, 1) - 0.5f);
    std::vector<DeltaArm> arms;
    for (int i = 0; i < count; ++i) {
        const float n = Noise(seed ^ 0x121bULL, i, 0, 1);
        const float offset = count == 1 ? 0.0f : (i + 0.56f * n + 0.22f) / count - 0.5f;
        arms.push_back({edgeMiddle + shift + spread * offset,
                        end * std::lerp(0.24f, 0.52f, n),
                        end * std::lerp(0.89f, 1.09f, Noise(seed ^ 0x64b9ULL, i, 0, 1)),
                        std::lerp(2.0f, 13.0f, Noise(seed ^ 0x981aULL, i, 0, 1)),
                        6.283185f * Noise(seed ^ 0x779fULL, i, 0, 1),
                        std::lerp(1.45f, 2.9f, Noise(seed ^ 0x7a13ULL, i, 0, 1))});
    }
    return arms;
}

std::vector<float> DistanceTo(const std::vector<bool>& wet, bool target, std::vector<int>* nearest = nullptr);
float Smooth(float value);

IslandSettings ActiveIslandSettings(const TerrainSetup& setup)
{
    if (setup.landscape != Landscape::Archipelago || setup.generatorVersion < islandControlsVersion) return {};
    auto islands = setup.islands;
    if (setup.generatorVersion >= landscapeShapeControlsVersion) {
        islands.areaKm2 = 0.0f;
        islands.minimumAreaKm2 = 0.0f;
    }
    return islands;
}

float AttachmentCentre(std::uint64_t seed, bool opposite = false)
{
    const float shift = 24.0f * (Noise(seed ^ 0x267dULL, 0, 0, 1) - 0.5f);
    return edgeMiddle + (opposite ? -shift : shift);
}

float PeninsulaCentre(std::uint64_t seed, float depth)
{
    const float phase = 2.0f * std::numbers::pi_v<float> * Noise(seed ^ 0xd11ULL, 0, 0, 1);
    return edgeMiddle + 42.0f * std::sin((depth / edgeSpan - 0.40f) * 2.9f + phase * 0.10f);
}

bool HasVariedPeninsula(const TerrainSetup& setup)
{
    return setup.landscape == Landscape::Peninsula && setup.generatorVersion >= variedPeninsulaVersion;
}

struct PeninsulaSection {
    float centre;
    float width;
    float reach;
};

std::array<PeninsulaSection, playSide> PeninsulaProfile(std::uint64_t seed)
{
    const auto sample = [seed](int slot) { return Noise(seed ^ 0xd5b84aULL, slot, 0, 1); };
    const float root = edgeMiddle + std::lerp(-27.0f, 27.0f, sample(0));
    const float tip = edgeMiddle + std::lerp(-52.0f, 52.0f, sample(1));
    const float bend = std::lerp(-48.0f, 48.0f, sample(2));
    const float rootWidth = std::lerp(45.0f, 97.0f, sample(3));
    const float bodyWidth = std::lerp(69.0f, 105.0f, sample(4));
    const float tipWidth = std::lerp(34.0f, 84.0f, sample(5));
    const float shoulder = std::lerp(0.32f, 0.69f, sample(6));
    const float length = std::lerp(0.66f, 0.92f, sample(7));
    std::array<PeninsulaSection, playSide> profile{};
    for (int depth = 0; depth < playSide; ++depth) {
        const float t = depth / static_cast<float>(edgeSpan);
        const float centre = std::lerp(root, tip, t) + bend * std::sin(std::numbers::pi_v<float> * t) +
            18.0f * (Noise(seed ^ 0x24deULL, depth, 0, 51) - 0.5f);
        const float width = t < shoulder
            ? std::lerp(rootWidth, bodyWidth, Smooth(t / shoulder))
            : std::lerp(bodyWidth, tipWidth, Smooth((t - shoulder) / (1.0f - shoulder)));
        const float reach = std::max(0.0f, t - 0.13f) / length;
        profile[depth] = {centre, width + 23.0f * (Noise(seed ^ 0xab37ULL, depth, 0, 43) - 0.5f), reach};
    }
    return profile;
}

float AtollRadius(float du, float dv, float phase)
{
    const float angle = std::atan2(dv, du);
    return 57.0f + 5.0f * std::sin(angle * 3.0f + phase) + 3.0f * std::sin(angle * 5.0f - phase);
}

struct RiverPath {
    Point start;
    Point end;
    float phase;
    float bend;
};

Point RiverEndpoint(int side, int offset)
{
    switch (side) {
    case 0: return {0, offset};
    case 1: return {offset, edgeSpan};
    case 2: return {edgeSpan, offset};
    default: return {offset, 0};
    }
}

std::vector<RiverPath> MakeRiverPaths(std::uint64_t seed, int count, bool oppositeBanks = false)
{
    std::vector<RiverPath> rivers;
    for (int i = 0; i < count; ++i) {
        Point start{}, end{};
        float bestScore = -1.0f;
        for (int attempt = 0; attempt < 8; ++attempt) {
            const int side = static_cast<int>(Next(seed) % 4);
            const int endSide = (side + (oppositeBanks ? 2 : 1 + static_cast<int>(Next(seed) % 3))) % 4;
            const auto a = RiverEndpoint(side, 20 + static_cast<int>(Next(seed) % 165));
            const auto b = RiverEndpoint(endSide, 20 + static_cast<int>(Next(seed) % 165));
            const float dx = static_cast<float>(b.x - a.x), dy = static_cast<float>(b.y - a.y);
            const float length = std::hypot(dx, dy);
            float mouthSpacing = 50.0f;
            float angleVariation = 1.0f;
            for (const auto& other : rivers) {
                for (Point mouth : {other.start, other.end}) {
                    const auto distance = [mouth](Point point) {
                        return std::hypot(static_cast<float>(point.x - mouth.x), static_cast<float>(point.y - mouth.y));
                    };
                    mouthSpacing = std::min({mouthSpacing, distance(a), distance(b)});
                }
                const float ox = static_cast<float>(other.end.x - other.start.x);
                const float oy = static_cast<float>(other.end.y - other.start.y);
                angleVariation = std::min(angleVariation, std::abs(dx * oy - dy * ox) / (length * std::hypot(ox, oy)));
            }
            const float score = mouthSpacing + 30.0f * angleVariation + 0.22f * std::min(205.0f, length) -
                                0.60f * std::max(0.0f, 115.0f - length);
            if (attempt == 0 || score > bestScore) {
                start = a;
                end = b;
                bestScore = score;
            }
        }
        rivers.push_back({start, end, 0.01f * static_cast<float>(Next(seed) % 629),
                          10.0f + static_cast<float>(Next(seed) % 16)});
    }
    return rivers;
}

float RiverDistance(const RiverPath& river, int u, int v)
{
    const float dx = static_cast<float>(river.end.x - river.start.x);
    const float dy = static_cast<float>(river.end.y - river.start.y);
    const float length = std::hypot(dx, dy);
    const float px = static_cast<float>(u - river.start.x), py = static_cast<float>(v - river.start.y);
    const float t = std::clamp((px * dx + py * dy) / (length * length), 0.0f, 1.0f);
    const float perpendicular = (py * dx - px * dy) / length;
    const float curve = river.bend * std::sin(std::numbers::pi_v<float> * t) *
        std::sin(8.0f * t + river.phase);
    return std::abs(perpendicular - curve);
}

std::vector<bool> PlaceRiverChannels(std::uint64_t seed, int count, bool oppositeBanks = false)
{
    const auto paths = MakeRiverPaths(seed ^ 0x892c34ULL, count, oppositeBanks);
    std::vector<bool> wet(size * size);
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const auto [u, v] = LandscapeCoordinates({x, y}, seed, true);
            for (std::size_t i = 0; i < paths.size(); ++i) {
                const float width = 2.6f + 2.9f * Noise(seed ^ 0xe851ULL, static_cast<int>(i) * 31 + u, v, 61);
                if (RiverDistance(paths[i], u, v) < width) {
                    wet[Index(x, y)] = true;
                    break;
                }
            }
        }
    }
    return wet;
}

std::vector<bool> PlaceRiversAndLakes(const TerrainSetup& setup, TerrainLayout& layout, int riverCount)
{
    const auto seed = Mix(setup.seed ^ 0xe1af3052e79f90b4ULL);
    auto wet = PlaceRiverChannels(seed, riverCount);
    const bool joinLakes = setup.generatorVersion >= roundedCornersVersion;
    const auto toRiver = joinLakes ? std::vector<float>{} : DistanceTo(wet, true);
    struct LakeCell { float rank; int index; };
    std::vector<LakeCell> lakes;
    for (int y = first + 5; y <= last - 5; ++y) {
        for (int x = first + 5; x <= last - 5; ++x) {
            const int index = Index(x, y);
            const float margin = 4.0f + 14.0f * Noise(seed ^ 0x8f141ULL, x, y, 44);
            const int toBorder = std::min({x - first, last - x, y - first, last - y});
            if (wet[index] || (!joinLakes && (toRiver[index] < 3.5f || toBorder < margin))) continue;
            const float rank = 0.66f * Noise(seed ^ 0x889afULL, x, y, 39) +
                               0.24f * Noise(seed ^ 0xba14ULL, x, y, 19) +
                               0.10f * Noise(seed ^ 0xf80dULL, x, y, 8);
            const float borderBias = joinLakes ? 0.27f * Smooth((margin - toBorder) / margin) : 0.0f;
            lakes.push_back({rank + borderBias, index});
        }
    }
    std::ranges::sort(lakes, [](const auto& a, const auto& b) {
        return a.rank == b.rank ? a.index < b.index : a.rank < b.rank;
    });
    const int target = (playSide * playSide * setup.waterPercent + 50) / 100;
    const int lakeCells = std::min(target, static_cast<int>(lakes.size()));
    for (int i = 0; i < lakeCells; ++i) wet[lakes[i].index] = true;
    layout.lakePercent = 100.0f * lakeCells / (playSide * playSide);
    ExtendBorder(wet);
    return wet;
}

void ShapeIsthmusCoast(std::array<float, playSide>& width, std::uint64_t seed)
{
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    const int features = 2 + static_cast<int>(Next(seed) % 3);
    const float spacing = static_cast<float>(edgeSpan) / features;
    float direction = (Next(seed) & 1U) != 0 ? 1.0f : -1.0f;
    for (int i = 0; i < features; ++i) {
        const float centre = (i + std::lerp(0.26f, 0.74f, draw())) * spacing;
        const float radius = std::lerp(9.0f, 30.0f, draw());
        const float strength = direction * std::lerp(0.14f, 0.29f, draw());
        for (int u = 0; u < playSide; ++u) {
            const float taper = Smooth(std::min(u, edgeSpan - u) / 12.0f);
            width[u] += strength * taper * Smooth(1.0f - std::abs(u - centre) / radius);
        }
        direction = -direction;
    }
    for (int u = 0; u < playSide; ++u) {
        const float detail = Noise(seed ^ 0x470eULL, u, 0, 9) - 0.5f;
        const float taper = Smooth(std::min(u, edgeSpan - u) / 12.0f);
        width[u] = std::clamp(width[u] + 0.10f * detail * taper, 0.78f, 1.22f);
    }
}

int PlaceIsthmusIslands(std::vector<bool>& wet, std::uint64_t seed, float mainlandLimit,
                        const std::array<float, playSide>& centres,
                        const std::array<float, playSide>& lowShore,
                        const std::array<float, playSide>& highShore)
{
    const auto inverseRotation = (4 - (seed & 3U)) & 3U;
    int cells = 0;
    for (const int side : {-1, 1}) {
        const auto& shore = side < 0 ? lowShore : highShore;
        const float outerEdge = side < 0 ? 0.0f : static_cast<float>(edgeSpan);
        auto islandSeed = Mix(seed ^ (side < 0 ? 0xad35ULL : 0xc463ULL));
        const auto draw = [&] { return static_cast<float>(Next(islandSeed) >> 40) / 16777216.0f; };
        const int count = 1 + static_cast<int>(Next(islandSeed) % 3);
        constexpr float endMargin = 8.0f;
        const float spacing = (edgeSpan - 2.0f * endMargin) / count;
        for (int i = 0; i < count; ++i) {
            const float middle = endMargin + (i + std::lerp(0.40f, 0.60f, draw())) * spacing;
            const float length = std::lerp(15.0f, 23.0f, draw());
            const float width = std::lerp(4.5f, 8.0f, draw());
            const float offset = std::lerp(0.30f, 0.64f, draw());
            const float taper = std::lerp(-0.24f, 0.24f, draw());
            const float bend = std::lerp(-4.0f, 4.0f, draw());
            for (int u = static_cast<int>(std::ceil(middle - length)); u <= middle + length; ++u) {
                const float along = (u - middle) / length;
                const float shorePosition = centres[u] + side * mainlandLimit * shore[u];
                const float channel = side * (outerEdge - shorePosition);
                const float radius = width * std::sqrt(1.0f - along * along) * (1.0f + taper * along);
                const float clearance = std::min(5.0f, 0.24f * channel);
                const float availableRadius = std::min(channel * 0.5f - clearance, radius);
                if (availableRadius < 1.25f) continue;
                const float distance = std::clamp(channel * offset + bend * along,
                    clearance + availableRadius, channel - clearance - availableRadius);
                const float centre = shorePosition + side * distance;
                for (int v = static_cast<int>(std::ceil(centre - availableRadius)); v <= centre + availableRadius; ++v) {
                    const auto [x, y] = LandscapeCoordinates({first + u, first + v}, inverseRotation, true);
                    wet[Index(first + x, first + y)] = false;
                    ++cells;
                }
            }
        }
    }
    return cells;
}

std::vector<bool> PlaceEvenIsthmus(const TerrainSetup& setup)
{
    const auto seed = Mix(setup.seed ^ 0xe1af3052e79f90b4ULL);
    const float phase = 6.283185f * Noise(seed ^ 0x02adULL, 0, 0, 1);
    const float amplitude = std::min(23.0f, 0.53f * setup.waterPercent);
    std::array<float, playSide> centres{}, lowShore{}, highShore{};
    for (int u = 0; u < playSide; ++u) {
        const float t = static_cast<float>(u) / edgeSpan;
        centres[u] = edgeMiddle + amplitude * (0.70f * std::sin(5.0f * t + phase) +
            0.20f * std::sin(8.4f * t - phase));
        lowShore[u] = highShore[u] = 0.90f + 0.20f * Noise(seed ^ 0x7c2bULL, u, 0, 47);
    }
    if (setup.generatorVersion >= isthmusCoastVersion) {
        ShapeIsthmusCoast(lowShore, Mix(seed ^ 0x6c01ULL));
        ShapeIsthmusCoast(highShore, Mix(seed ^ 0x8a73ULL));
    }
    struct LandRank { float distance; int index; };
    std::vector<LandRank> candidates;
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const auto [u, v] = LandscapeCoordinates({x, y}, seed, true);
            const float distance = v - centres[u];
            const float width = distance < 0.0f ? lowShore[u] : highShore[u];
            candidates.push_back({std::abs(distance) / width, Index(x, y)});
        }
    }
    std::ranges::sort(candidates, [](const auto& a, const auto& b) {
        return a.distance == b.distance ? a.index < b.index : a.distance < b.distance;
    });
    std::vector<bool> wet(size * size, true);
    const int target = (playSide * playSide * (100 - setup.waterPercent) + 50) / 100;
    int land = std::max(4 * playSide, target);
    if (setup.generatorVersion >= isthmusIslandsVersion) {
        // Use the original coast as the inner limit. Making room for islands narrows the strip.
        land -= PlaceIsthmusIslands(wet, seed, candidates[land - 1].distance, centres, lowShore, highShore);
    }
    for (int i = 0; i < land; ++i) wet[candidates[i].index] = false;
    ExtendBorder(wet);
    return wet;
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
    const bool shapedBorder = setup.generatorVersion >= landscapeBorderVersion;
    const bool revisedShape = setup.generatorVersion >= landscapeShapeControlsVersion;
    const bool naturalShore = setup.generatorVersion >= naturalShoreVersion;
    const bool variedPeninsula = HasVariedPeninsula(setup);
    const auto peninsula = variedPeninsula ? PeninsulaProfile(seed) : std::array<PeninsulaSection, playSide>{};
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
    const auto inlets = naturalShore && setup.landscape == Landscape::Fjord ?
        MakeFjordInlets(seed ^ 0x54b71ULL) : std::vector<FjordInlet>{};
    const auto deltaArms = naturalShore && setup.landscape == Landscape::RiverDelta ?
        MakeDeltaArms(setup, seed) : std::vector<DeltaArm>{};
    const auto rivers = revisedShape && setup.landscape == Landscape::Rivers ?
        MakeRiverPaths(seed ^ 0x892c34ULL, setup.shape.rivers) : std::vector<RiverPath>{};
    float riverLength = 0.0f;
    for (const auto& path : rivers) {
        riverLength += std::hypot(static_cast<float>(path.end.x - path.start.x),
                                  static_cast<float>(path.end.y - path.start.y));
    }
    const float riverWidth = std::clamp(0.0047f * setup.waterPercent * playSide * playSide /
                                        std::max(1.0f, riverLength), 1.65f, 22.0f);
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
            const auto [u, v] = LandscapeCoordinates({x, y}, seed, shapedBorder);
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
                const float shoreDepth = static_cast<float>(side ? edgeSpan - u : u);
                const float rank = revisedShape
                    ? std::hypot(shoreDepth * 0.88f, (v - AttachmentCentre(seed, side)) * 0.91f) + 0.48f * detail
                    : std::sqrt(static_cast<float>(distanceSquared(core))) + detail;
                cell = {side, rank,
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
                case Landscape::Mainland:
                    rank = revisedShape
                        ? std::hypot(u * 0.88f, (v - AttachmentCentre(seed)) * 0.78f) + 0.58f * detail
                        : std::hypot(du, dv) + detail;
                    break;
                case Landscape::Peninsula: {
                    if (variedPeninsula) {
                        const auto& section = peninsula[u];
                        const float across = (v - section.centre) / section.width;
                        const float shoreDetail = Smooth(u / 24.0f) * (detail - 16.0f);
                        rank = 56.0f * std::hypot(across, section.reach) + 0.65f * shoreDetail;
                        const float offshore = 5.0f + 8.0f * Noise(seed ^ 0x3029ULL, x, y, 37);
                        if (std::min({edgeSpan - u, v, edgeSpan - v}) < offshore) cell.region = -1;
                        break;
                    }
                    if (shapedBorder) {
                        const float t = u / static_cast<float>(edgeSpan);
                        const float centre = edgeMiddle + 42.0f * std::sin((t - 0.40f) * 2.9f + phase * 0.10f);
                        const float width = std::lerp(101.0f, 15.0f, t);
                        rank = 44.0f * std::hypot((v - centre) / width, (u - 28.0f) / 187.0f) + 0.50f * detail;
                        break;
                    }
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
                    const float outline = AtollRadius(du, dv, phase);
                    rank = std::abs(radius - outline) * 1.75f + 2.0f * detail;
                    if (radius < 28.0f + 2.0f * std::sin(std::atan2(dv, du) * 2.0f)) {
                        cell = {-1, 0.0f, 0.0f}; // Keep the lagoon open.
                    }
                    break;
                }
                case Landscape::Fjord: {
                    if (naturalShore) {
                        const float shore = VariedFjordShore(seed, v);
                        rank = 0.44f * (edgeSpan - u) + 0.75f * detail;
                        if (u < shore) cell.region = -1;
                        for (const auto& inlet : inlets) {
                            if (u >= inlet.depth) continue;
                            const float t = u / inlet.depth;
                            const float centre = inlet.mouth + inlet.bend * t * std::sin(u / inlet.period + inlet.phase) +
                                8.0f * t * std::sin(u / 18.0f - inlet.phase);
                            const float width = inlet.width * std::sqrt(1.0f - t) + 1.4f;
                            reserveChannel(std::abs(v - centre), width);
                            if (std::abs(inlet.branch) > 16.0f && t > 0.42f) {
                                const float offshoot = centre + inlet.branch * Smooth((t - 0.42f) / 0.58f);
                                reserveChannel(std::abs(v - offshoot), 0.58f * width);
                            }
                        }
                        break;
                    }
                    if (shapedBorder) {
                        rank = 0.40f * (edgeSpan - u) + detail;
                        if (u < FjordShore(seed, v)) cell = {-1, 0.0f, 0.0f};
                        for (int inlet = 0; inlet < 4; ++inlet) {
                            const float start = 20.0f + inlet * 53.0f + 16.0f * (Noise(seed, inlet, 7, 1) - 0.5f);
                            const float depth = 100.0f + 52.0f * Noise(seed ^ 0x41d9ULL, inlet, 13, 1);
                            if (u >= depth) continue;
                            const float t = u / depth;
                            const float centre = start + 19.0f * std::sin(u / 38.0f + inlet) * t;
                            const float width = 8.5f * std::sqrt(1.0f - t) + 2.0f;
                            reserveChannel(std::abs(v - centre), width);
                        }
                        break;
                    }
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
                    if (shapedBorder) {
                        const float shore = DeltaShore(setup, seed, u);
                        rank = 0.24f * v + 0.10f * std::abs(du) + 0.42f * detail;
                        if (v >= shore) {
                            cell = {-1, 0.0f, 0.0f};
                        } else if (naturalShore) {
                            const float trunk = edgeMiddle + 39.0f * (Noise(seed ^ 0x61e9ULL, 0, 0, 1) - 0.5f) +
                                13.0f * std::sin(v / 24.0f + phase) + 6.0f * std::sin(v / 12.0f - phase);
                            for (const auto& arm : deltaArms) {
                                const float t = std::clamp((v - arm.fork) / std::max(12.0f, arm.reach - arm.fork), 0.0f, 1.0f);
                                const float progress = Smooth(t);
                                const float meander = arm.bend * std::sin(t * 3.141593f) * std::sin(v / 14.0f + arm.phase);
                                const float centre = std::lerp(trunk, arm.mouth, progress) + meander;
                                reserveChannel(std::abs(u - centre), std::lerp(3.3f, arm.width, progress));
                            }
                        } else if (revisedShape || v >= 22) {
                            const float centre = edgeMiddle + 11.0f * std::sin(v / 35.0f + phase);
                            const int arms = revisedShape ? setup.shape.deltaArms : 3;
                            const float fork = revisedShape ? 0.40f * DeltaShore(setup, seed, static_cast<int>(edgeMiddle)) : 36.0f;
                            const float fanLength = revisedShape ? std::max(14.0f, shore - fork) : 124.0f;
                            const float spread = std::clamp((v - fork) / fanLength, 0.0f, 1.0f);
                            for (int arm = 0; arm < arms; ++arm) {
                                const float branch = arms == 1 ? 0.0f : 2.0f * arm / (arms - 1) - 1.0f;
                                const float curve = branch * spread * (35.0f + 19.0f * spread);
                                const float width = revisedShape ? std::lerp(3.3f, 2.0f, spread) :
                                    branch == 0.0f ? 2.8f : 1.9f;
                                reserveChannel(std::abs(u - centre - curve), width);
                            }
                        }
                        break;
                    }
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
                    if (revisedShape) {
                        rank = 29.0f * Noise(seed ^ 0x8fabULL, x, y, 70) + 0.60f * detail;
                        for (const auto& river : rivers) {
                            reserveChannel(RiverDistance(river, u, v), riverWidth);
                        }
                        break;
                    }
                    if (shapedBorder) {
                        const float width = std::clamp(0.30f * setup.waterPercent, 2.0f, 19.0f);
                        rank = 29.0f * Noise(seed ^ 0x8fabULL, x, y, 70) + 0.60f * detail;
                        for (int river = 0; river < 3; ++river) {
                            const float start = 39.0f + river * 63.0f;
                            const float centre = start + 11.0f * std::sin(u / (29.0f + 4.0f * river) + phase) +
                                7.0f * std::sin(u / 50.0f + river * 1.7f);
                            const float variation = 0.80f + 0.33f * Noise(seed ^ 0xf6c1ULL, u, river * 27, 27);
                            reserveChannel(std::abs(v - centre), width * variation);
                        }
                        break;
                    }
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

struct LandApproach {
    int side;
    float centre;
    float halfWidth;
    float depth;
};

std::vector<LandApproach> LandscapeApproaches(const TerrainSetup& setup, std::uint64_t seed)
{
    const float shift = 24.0f * (Noise(seed ^ 0x267dULL, 0, 0, 1) - 0.5f);
    if (setup.generatorVersion >= landscapeShapeControlsVersion) {
        const float scale = std::clamp(std::sqrt((100 - setup.waterPercent) / 60.0f), 0.23f, 1.16f);
        switch (setup.landscape) {
        case Landscape::Mainland: return {{0, AttachmentCentre(seed), 89.0f * scale, 61.0f * scale}};
        case Landscape::SplitMainland:
            return {{0, AttachmentCentre(seed), 74.0f * scale, 53.0f * scale},
                    {1, AttachmentCentre(seed, true), 74.0f * scale, 53.0f * scale}};
        case Landscape::Peninsula: return {{0, PeninsulaCentre(seed, 0.0f), 90.0f * scale, 65.0f * scale}};
        default: break;
        }
    }
    switch (setup.landscape) {
    case Landscape::Mainland: return {{0, edgeMiddle + shift, 76.0f, 58.0f}};
    case Landscape::SplitMainland: return {{0, edgeMiddle + shift, 73.0f, 47.0f}, {1, edgeMiddle - shift, 70.0f, 47.0f}};
    case Landscape::Peninsula: return {{0, 91.0f + shift, 61.0f, 64.0f}};
    case Landscape::Isthmus: return {{0, edgeMiddle, 58.0f, 50.0f}, {1, edgeMiddle, 56.0f, 50.0f}};
    default: return {};
    }
}

bool InsideApproach(const LandApproach& approach, const std::array<int, 4>& distances, int u, int v,
                    std::uint64_t seed, bool followPeninsula)
{
    const float depth = static_cast<float>(distances[approach.side]);
    if (depth >= approach.depth) return false;
    const int along = approach.side < 2 ? v : u;
    const float curve = 14.0f * (Noise(seed ^ (0x751bULL + approach.side), static_cast<int>(depth), 0, 36) - 0.5f);
    const float offset = followPeninsula ? along - PeninsulaCentre(seed, depth) : along - approach.centre - curve;
    const float t = depth / approach.depth;
    const float taper = std::sqrt(1.0f - t * t);
    return std::abs(offset) < approach.halfWidth * taper;
}

bool AtollApproach(const TerrainSetup& setup, std::uint64_t seed, const std::array<int, 4>& distances, int u, int v)
{
    const int firstSide = static_cast<int>((seed >> 8) & 3U);
    constexpr std::array sides{0, 1, 2, 3};
    for (int i = 0; i < setup.shape.atollBridges; ++i) {
        const int side = sides[(firstSide + i) % sides.size()];
        const float depth = static_cast<float>(distances[side]);
        if (depth >= 61.0f) continue;
        const int along = side < 2 ? v : u;
        const float offset = 30.0f * (Noise(seed ^ 0x233dULL, side, 0, 1) - 0.5f);
        const float centre = edgeMiddle + offset * (1.0f - depth / 75.0f);
        const float width = 5.2f + 2.5f * std::pow(2.0f * depth / 61.0f - 1.0f, 2.0f);
        if (std::abs(along - centre) <= width) return true;
    }
    return false;
}

void ShapePresetBorder(std::vector<LandCell>& cells, std::vector<bool>& dry, const TerrainSetup& setup)
{
    const auto seed = Mix(setup.seed ^ 0xe1af3052e79f90b4ULL);
    const bool variedPeninsula = HasVariedPeninsula(setup);
    const auto approaches = LandscapeApproaches(setup, seed);
    const bool revisedShape = setup.generatorVersion >= landscapeShapeControlsVersion;
    const bool followPeninsula = revisedShape && setup.landscape == Landscape::Peninsula;
    const float atollPhase = 2.0f * std::numbers::pi_v<float> * Noise(seed ^ 0xd11ULL, 0, 0, 1);
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int index = Index(x, y);
            auto& cell = cells[index];
            if (cell.region < 0) continue;
            const auto [u, v] = LandscapeCoordinates({x, y}, seed, true);
            const std::array distances{u, edgeSpan - u, v, edgeSpan - v};
            if (variedPeninsula) {
                // Let land growth set the shoreline on the border and in the interior.
                dry[index] = u == 0 && cell.rank <= 8.0f;
                continue;
            }
            if (setup.landscape == Landscape::RiverDelta) {
                const int flank = std::min(distances[0], distances[1]);
                const float shore = DeltaShore(setup, seed, u);
                const float bankWidth = 17.0f * std::clamp((shore - v) / 28.0f, 0.0f, 1.0f);
                dry[index] = v <= 17 || (v < shore && flank <= bankWidth);
                continue;
            }
            if (setup.landscape == Landscape::Fjord) {
                if (setup.generatorVersion >= fjordFlankVersion) {
                    dry[index] = distances[1] < 16;
                    continue;
                }
                const float shore = setup.generatorVersion >= naturalShoreVersion ?
                    VariedFjordShore(seed, v) : FjordShore(seed, v);
                const float inland = u - shore;
                const float flankWidth = 14.0f * std::clamp(inland / 58.0f, 0.0f, 1.0f);
                dry[index] = inland >= 0.0f &&
                    (distances[1] < 16 || std::min(distances[2], distances[3]) <= flankWidth);
                continue;
            }
            if (setup.landscape == Landscape::Rivers) {
                const float bank = 4.0f + 8.0f * Noise(seed ^ 0x2d2ULL, x, y, 36);
                dry[index] = std::ranges::min(distances) <= bank;
                continue;
            }
            if (revisedShape && setup.landscape == Landscape::Atoll) {
                const float du = u - edgeMiddle, dv = v - edgeMiddle;
                const bool ring = std::abs(std::hypot(du, dv) - AtollRadius(du, dv, atollPhase)) <= 1.9f;
                if (ring || AtollApproach(setup, seed, distances, u, v)) {
                    dry[index] = true;
                } else if (std::ranges::min(distances) < 10) {
                    cell.region = -1;
                }
                continue;
            }
            const bool root = std::ranges::any_of(approaches, [&](const auto& approach) {
                return InsideApproach(approach, distances, u, v, seed, followPeninsula);
            });
            const bool neck = setup.landscape == Landscape::Isthmus && std::abs(v - edgeMiddle) <= 5.0f;
            if (root || neck) {
                dry[index] = true;
            } else {
                const float offshore = 5.0f + 10.0f * Noise(seed ^ 0x3029ULL, x, y, 37);
                if (std::ranges::min(distances) < offshore) cell.region = -1;
            }
        }
    }
}

void SeedDetachedLand(const std::vector<LandCell>& cells, std::vector<bool>& dry)
{
    std::vector<bool> visited(cells.size());
    std::vector<int> bank;
    for (int y = first + 1; y < last; ++y) {
        for (int x = first + 1; x < last; ++x) {
            const int start = Index(x, y);
            if (visited[start] || cells[start].region < 0) continue;
            bank.clear();
            bank.push_back(start);
            visited[start] = true;
            bool attached = false;
            int core = start;
            for (std::size_t i = 0; i < bank.size(); ++i) {
                const int index = bank[i];
                attached |= dry[index];
                if (cells[index].rank < cells[core].rank) core = index;
                for (const int next : {index - size, index - 1, index + 1, index + size}) {
                    if (visited[next] || cells[next].region < 0) continue;
                    visited[next] = true;
                    bank.push_back(next);
                }
            }
            if (!attached && bank.size() >= 40) dry[core] = true;
        }
    }
}

bool HasNaturalMainlandShore(const TerrainSetup& setup)
{
    return setup.generatorVersion >= naturalShoreVersion &&
        (setup.landscape == Landscape::Mainland || setup.landscape == Landscape::SplitMainland);
}

void SeedMainlandShore(std::vector<LandCell>& cells, std::vector<bool>& dry, const TerrainSetup& setup)
{
    const auto seed = Mix(setup.seed ^ 0xe1af3052e79f90b4ULL);
    const bool split = setup.landscape == Landscape::SplitMainland;
    const bool winding = !split && setup.generatorVersion >= windingMainlandShoreVersion;
    std::array<std::array<float, playSide>, 3> shorelineInset{};
    if (winding) {
        // Use the same varying inset for the water reserve and the land beyond it.
        for (int edge = 0; edge < 3; ++edge) {
            const auto edgeSeed = Mix(seed + edge);
            const float phase = 2.0f * std::numbers::pi_v<float> * Noise(edgeSeed, 0, 0, 1);
            for (int i = 0; i < playSide; ++i) {
                shorelineInset[edge][i] = 7.0f + 4.0f * std::sin(i * 0.14f + phase)
                    + 3.0f * Noise(edgeSeed, i, 0, 16);
            }
        }
    }
    std::array<std::array<int, playSide>, 2> shoreline;
    for (auto& side : shoreline) side.fill(-1);
    std::vector<float> ranks;
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int index = Index(x, y);
            auto& cell = cells[index];
            if (cell.region < 0) continue;
            const auto [u, v] = LandscapeCoordinates({x, y}, seed, true);
            const int depth = cell.region == 1 ? edgeSpan - u : u;
            const int toFlank = std::min(v, edgeSpan - v);
            const float toWaterEdge = winding
                ? std::min({v - shorelineInset[0][u], edgeSpan - v - shorelineInset[1][u],
                            edgeSpan - u - shorelineInset[2][v]})
                : static_cast<float>(split ? toFlank : std::min(toFlank, edgeSpan - u));
            if (toWaterEdge <= 1) {
                cell.region = -1;
                continue;
            }
            const float bay = 35.0f * Noise(seed ^ 0xe512ULL, x, y, 52);
            const float coastalBand = 19.0f + bay * 0.45f;
            cell.rank += 52.0f * Smooth((coastalBand - toWaterEdge) / coastalBand) + 0.50f * bay;
            ranks.push_back(cell.rank);
            if (depth == 0) shoreline[cell.region][v] = index;
        }
    }
    if (ranks.empty()) return;
    const auto target = static_cast<std::size_t>(playSide * playSide * (100 - setup.waterPercent) / 100);
    const auto cutoff = ranks.begin() + std::min(target, ranks.size() - 1);
    std::nth_element(ranks.begin(), cutoff, ranks.end());
    for (const auto& side : shoreline) {
        int centre = -1;
        for (int i = 0; i < playSide; ++i) {
            if (side[i] >= 0 && (centre < 0 || cells[side[i]].rank < cells[side[centre]].rank)) centre = i;
        }
        if (centre < 0) continue;
        const auto canExtend = [&](int i) {
            return i >= 0 && i < playSide && side[i] >= 0 &&
                (std::abs(i - centre) <= 3 || cells[side[i]].rank <= *cutoff);
        };
        for (int i = centre; canExtend(i); --i) dry[side[i]] = true;
        for (int i = centre + 1; canExtend(i); ++i) dry[side[i]] = true;
    }
}

void AttachIslandShore(std::vector<LandCell>& cells, std::vector<bool>& dry, int core, int root, float halfWidth,
                       int cornerInset)
{
    const int rootX = root % size, rootY = root / size;
    const bool vertical = rootX == first || rootX == last;
    const int edge = vertical ? rootY : rootX;
    const int region = cells[core].region;
    const auto borderCell = [&](int along) { return vertical ? Index(rootX, along) : Index(along, rootY); };
    for (const int direction : {-1, 1}) {
        for (int along = edge; along >= first + cornerInset && along <= last - cornerInset &&
             std::abs(along - edge) <= halfWidth; along += direction) {
            const int index = borderCell(along);
            if (cells[index].region != region) break;
            dry[index] = true;
        }
    }
    for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
        if (cells[i].region != region) continue;
        const int x = i % size, y = i / size;
        const float depth = static_cast<float>(vertical ? std::abs(x - rootX) : std::abs(y - rootY));
        const float across = static_cast<float>((vertical ? y : x) - edge);
        cells[i].rank = 0.17f * cells[i].rank + 0.88f * std::hypot(depth * 1.15f, across * 0.78f) + 8.0f;
    }
}

void RoundIslandCoasts(std::vector<LandCell>& cells, const std::vector<bool>& dry,
                       const std::array<int, regionLimit>& roots, std::uint64_t seed)
{
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int index = Index(x, y);
            auto& cell = cells[index];
            if (cell.region < 0) continue;
            const int root = roots[cell.region];
            const int rootX = root < 0 ? -1 : root % size;
            const int rootY = root < 0 ? -1 : root / size;
            const int xEdge = std::min(x - first, last - x);
            const int yEdge = std::min(y - first, last - y);
            const float reach = 24.0f + 10.0f * Noise(seed ^ 0x7bc6ULL, x, y, 29);
            if (!dry[index] && std::hypot(std::max(0.0f, reach - xEdge), std::max(0.0f, reach - yEdge)) > reach + 3.0f) {
                cell.region = -1;
                continue;
            }
            const int xOffshore = rootX == first ? last - x : rootX == last ? x - first : xEdge;
            const int yOffshore = rootY == first ? last - y : rootY == last ? y - first : yEdge;
            const float xCoast = Smooth((reach - xOffshore) / reach);
            const float yCoast = Smooth((reach - yOffshore) / reach);
            cell.rank += 32.0f * (xCoast + yCoast);
        }
    }
}

void ConnectIslandBorders(std::vector<LandCell>& cells, std::vector<bool>& dry, const TerrainSetup& setup,
                          int regionLandLimit)
{
    const auto seed = Mix(setup.seed ^ 0x29e52ULL);
    const bool revisedShape = setup.generatorVersion >= landscapeShapeControlsVersion;
    const bool naturalShore = setup.generatorVersion >= naturalShoreVersion;
    const bool roundedCorners = setup.generatorVersion >= roundedCornersVersion;
    std::array<int, regionLimit> cores;
    cores.fill(-1);
    for (int y = first + 5; y <= last - 5; ++y) {
        for (int x = first + 5; x <= last - 5; ++x) {
            const int index = Index(x, y);
            const auto& cell = cells[index];
            if (cell.region < 0) continue;
            auto& core = cores[cell.region];
            if (core < 0 || cell.rank < cells[core].rank) core = index;
        }
    }
    const int islandCount = static_cast<int>(std::ranges::count_if(cores, [](int core) { return core >= 0; }));

    std::vector<int> towardEdge(cells.size(), -1);
    std::vector<int> distance(cells.size());
    std::vector<int> route;
    if (setup.islands.borderConnections > 0) {
        // Start at the middle of each shore segment wide enough for a land approach.
        for (int side = 0; side < 4; ++side) {
            const int end = (side + 1) * edgeSpan - (roundedCorners ? 14 : 2);
            for (int start = side * edgeSpan + (roundedCorners ? 14 : 3); start < end;) {
                const int region = cells[Index(border[start])].region;
                int stop = start + 1;
                while (stop < end && cells[Index(border[stop])].region == region) ++stop;
                if (region >= 0 && stop - start >= 9) {
                    const int index = Index(border[(start + stop) / 2]);
                    towardEdge[index] = index;
                    route.push_back(index);
                }
                start = stop;
            }
        }
    }
    for (std::size_t i = 0; i < route.size(); ++i) {
        const int index = route[i];
        const int x = index % size, y = index / size;
        const int region = cells[index].region;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (x + dx <= first || x + dx >= last || y + dy <= first || y + dy >= last) continue;
                const int next = Index(x + dx, y + dy);
                if (towardEdge[next] >= 0 || cells[next].region != region ||
                    cells[Index(x + dx, y)].region != region || cells[Index(x, y + dy)].region != region) continue;
                towardEdge[next] = index;
                distance[next] = distance[index] + 1;
                route.push_back(next);
            }
        }
    }

    if (revisedShape) {
        cores.fill(-1);
        const auto shoreRank = [&](int index) {
            return cells[index].rank + 1.6f * std::max(0, distance[index] - 12);
        };
        for (int index : route) {
            if (distance[index] < 9) continue;
            auto& core = cores[cells[index].region];
            if (core < 0 || shoreRank(index) < shoreRank(core)) core = index;
        }
    }

    std::vector<int> candidates;
    for (int core : cores) if (core >= 0 && towardEdge[core] >= 0) candidates.push_back(core);
    std::ranges::stable_sort(candidates, std::ranges::less{}, [&](int core) {
        return distance[core] + 5.0f * Noise(seed, core % size, core / size, 19);
    });
    int connected = 0;
    std::array<int, regionLimit> attachedRoots;
    attachedRoots.fill(-1);
    // The bridge should be part of the island shoreline, with a width that follows the land budget.
    const int targetIslands = setup.islands.count > 0 ? setup.islands.count : std::max(1, islandCount);
    const float meanArea = playSide * playSide * (100 - setup.waterPercent) / (100.0f * targetIslands);
    const float shoreWidth = std::clamp(0.91f * std::sqrt(meanArea), 6.0f, 96.0f);
    for (int core : candidates) {
        if (connected == setup.islands.borderConnections) break;
        const int region = cells[core].region;
        int root = core;
        while (towardEdge[root] != root) root = towardEdge[root];
        if (naturalShore) {
            AttachIslandShore(cells, dry, core, root, shoreWidth, roundedCorners ? 14 : 1);
            attachedRoots[region] = root;
            ++connected;
            continue;
        }
        const int rootX = root % size, rootY = root / size;
        const bool verticalEdge = rootX == first || rootX == last;
        std::vector<bool> approach(cells.size());
        int land = 0;
        for (int point = core;; point = towardEdge[point]) {
            const int x = point % size, y = point / size;
            const float t = static_cast<float>(distance[point]) / std::max(1, distance[core]);
            const float baseWidth = revisedShape ? 5.2f : 3.4f;
            const float endWidth = revisedShape ? 2.8f : 2.0f;
            const float width = baseWidth + endWidth * std::pow(2.0f * t - 1.0f, 2.0f) +
                                0.8f * (Noise(seed, x, y, 15) - 0.5f);
            const int reach = static_cast<int>(std::ceil(width));
            for (int row = std::max(first, y - reach); row <= std::min(last, y + reach); ++row) {
                for (int col = std::max(first, x - reach); col <= std::min(last, x + reach); ++col) {
                    const int index = Index(col, row);
                    const bool boundary = col == first || col == last || row == first || row == last;
                    const bool rootEdge = verticalEdge ? col == rootX && row > first && row < last :
                                                        row == rootY && col > first && col < last;
                    if (approach[index] || cells[index].region != region || (boundary && !rootEdge) ||
                        (col - x) * (col - x) + (row - y) * (row - y) > width * width) continue;
                    approach[index] = true;
                    ++land;
                }
            }
            if (point == root) break;
        }
        if (land > regionLandLimit) continue;
        for (int i = 0; i < static_cast<int>(dry.size()); ++i) {
            if (approach[i]) dry[i] = true;
            if (revisedShape && cells[i].region == region) {
                const float fromCore = std::hypot(static_cast<float>(i % size - core % size),
                                                  static_cast<float>(i / size - core / size));
                cells[i].rank = 0.33f * cells[i].rank + 0.88f * fromCore;
            }
        }
        ++connected;
    }
    if (roundedCorners) {
        RoundIslandCoasts(cells, dry, attachedRoots, seed);
        return;
    }
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int index = Index(x, y);
            const float offshore = 4.0f + 5.0f * Noise(seed ^ 0x7bc6ULL, x, y, 31);
            if (naturalShore && cells[index].region >= 0) {
                const int root = attachedRoots[cells[index].region];
                if (root >= 0) {
                    const int rootX = root % size, rootY = root / size;
                    const bool vertical = rootX == first || rootX == last;
                    const int depth = vertical ? std::abs(x - rootX) : std::abs(y - rootY);
                    const int alongSide = vertical ? std::min(y - first, last - y) : std::min(x - first, last - x);
                    if (depth <= offshore && alongSide > offshore) continue;
                }
            }
            if (!dry[index] && std::min({x - first, last - x, y - first, last - y}) < offshore) {
                cells[index].region = -1;
            }
        }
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

void ContinueNaturalShore(std::vector<bool>& wet, bool roundedCorners)
{
    const auto mirror = [](int coordinate) {
        if (coordinate < first) return first + (first - coordinate) / 3;
        if (coordinate > last) return last - (coordinate - last) / 3;
        return coordinate;
    };
    std::vector<bool> dryBorder(wet.size());
    if (!roundedCorners) {
        for (Point point : border) dryBorder[Index(point)] = !wet[Index(point)];
    }
    const auto toDryBorder = roundedCorners ? std::vector<float>{} : DistanceTo(dryBorder, true);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            if (x < first || x > last || y < first || y > last) {
                const int edge = Index(std::clamp(x, first, last), std::clamp(y, first, last));
                if (roundedCorners) {
                    const bool outsideX = x < first || x > last;
                    const bool outsideY = y < first || y > last;
                    const int sample = Index(mirror(x), mirror(y));
                    bool water = outsideX && outsideY;
                    if (!water) {
                        const int delta = outsideX ? 1 : size;
                        const int step = sample < edge ? -delta : delta;
                        for (int i = edge;; i += step) {
                            water |= wet[i];
                            if (water || i == sample) break;
                        }
                    }
                    wet[Index(x, y)] = water;
                } else {
                    wet[Index(x, y)] = toDryBorder[edge] > 4.0f || wet[Index(mirror(x), mirror(y))];
                }
            }
        }
    }
}

void ExtendFjordFlanks(std::vector<bool>& wet, std::uint64_t mapSeed)
{
    const auto seed = Mix(mapSeed ^ 0xe1af3052e79f90b4ULL);
    const auto at = [seed](int u, int v) {
        switch (seed & 3U) {
        case 0: return Index(first + u, first + v);
        case 1: return Index(last - v, first + u);
        case 2: return Index(last - u, last - v);
        default: return Index(first + v, last - u);
        }
    };
    const auto coast = [&](int v) {
        int u = edgeSpan;
        while (u > 0 && !wet[at(u - 1, v)]) --u;
        return u;
    };

    ExtendBorder(wet);
    constexpr int sampleDepth = 12;
    const auto slope = [&](int edge, int inset) {
        return std::clamp((coast(edge) - coast(inset)) / static_cast<float>(sampleDepth), -0.65f, 0.65f);
    };
    const float nearSlope = slope(0, sampleDepth);
    const float farSlope = slope(edgeSpan, edgeSpan - sampleDepth);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto [u, v] = LandscapeCoordinates({x, y}, seed, true);
            if (u < 0 || u > edgeSpan || (v >= 0 && v <= edgeSpan)) continue;
            const int edge = v < 0 ? 0 : edgeSpan;
            const float gradient = v < 0 ? nearSlope : farSlope;
            const int shift = static_cast<int>(std::lround(std::abs(v - edge) * gradient));
            wet[Index(x, y)] = wet[at(std::clamp(u - shift, 0, edgeSpan), edge)];
        }
    }
}

void MeasureIslands(std::vector<bool>& wet, int requiredCells, TerrainLayout& layout);

void PickLegacyBorder(std::vector<LandCell>& cells, std::vector<bool>& dry, std::array<Point, perimeter>& coastOrder,
                      const TerrainSetup& setup, int regionLandLimit)
{
    const int coastTarget = (perimeter * setup.coastPercent + 50) / 100;
    const auto coastalRank = [&](Point p) { return cells[Index(p)].coastRank; };
    if (setup.landscape == Landscape::Mainland) {
        const auto start = Mix(setup.seed ^ 0x55ead96eaa7ab3ecULL) % perimeter;
        std::rotate(coastOrder.begin(), coastOrder.begin() + start, coastOrder.end());
    } else {
        std::ranges::stable_sort(coastOrder, std::ranges::greater{}, coastalRank);
    }
    int coast = static_cast<int>(std::ranges::count_if(border, [&](Point p) { return cells[Index(p)].region < 0; }));
    std::array<int, regionLimit> borderLandByRegion{};
    for (Point p : coastOrder) {
        const int index = Index(p);
        const int region = cells[index].region;
        if (region < 0) continue;
        if (coast < coastTarget || borderLandByRegion[region] >= regionLandLimit) {
            ++coast;
        } else {
            dry[index] = true;
            ++borderLandByRegion[region];
        }
    }
    if (setup.generatorVersion >= 6 && coast > 0 && coast < perimeter) RankCoastalConnections(cells, dry, setup);
}

int PlacePeninsulaIslands(std::vector<bool>& wet, const TerrainSetup& setup)
{
    auto seed = Mix(setup.seed ^ 0xf94c1aa759e05db3ULL);
    int land = 0;
    for (int island = 0; island < setup.shape.peninsulaIslands; ++island) {
        seed = Mix(seed);
        const auto clearance = DistanceTo(wet, false);
        const float targetRadius = 9.0f + 7.0f * Noise(seed, 13, 21, 16);
        float radius = 0.0f;
        Point centre{};
        float best = -1.0f;
        for (int y = first + 9; y <= last - 9; ++y) {
            for (int x = first + 9; x <= last - 9; ++x) {
                const int borderGap = std::min({x - first, last - x, y - first, last - y});
                const float space = std::min(clearance[Index(x, y)], static_cast<float>(borderGap));
                const float fit = std::min(targetRadius, space - 4.0f);
                if (fit < 6.0f) continue;
                const float score = Noise(seed, x, y, 34) + 2.0f * fit / targetRadius +
                    0.008f * std::min(space, targetRadius + 20.0f);
                if (score <= best) continue;
                centre = {x, y};
                radius = fit;
                best = score;
            }
        }
        if (best < 0.0f) break;

        const float angle = 2.0f * std::numbers::pi_v<float> * Noise(seed, 43, 11, 16);
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);
        const float length = radius * 0.86f;
        const float width = length * (0.56f + 0.37f * Noise(seed, 27, 48, 16));
        const float phase = 2.0f * std::numbers::pi_v<float> * Noise(seed, 59, 17, 16);
        const int reach = static_cast<int>(std::ceil(radius));
        for (int dy = -reach; dy <= reach; ++dy) {
            for (int dx = -reach; dx <= reach; ++dx) {
                const float u = (dx * cosine + dy * sine) / length;
                const float v = (dy * cosine - dx * sine) / width;
                const float direction = std::atan2(v, u);
                const float shore = 1.0f + 0.10f * std::cos(3.0f * direction + phase) +
                    0.05f * std::sin(5.0f * direction - phase);
                if (u * u + v * v > shore * shore) continue;
                wet[Index(centre.x + dx, centre.y + dy)] = false;
                ++land;
            }
        }
    }
    return land;
}

std::vector<bool> PlaceLandscapeWater(const TerrainSetup& setup, TerrainLayout& layout)
{
    if (UsesLakeCoverage(setup)) return PlaceRiversAndLakes(setup, layout, setup.shape.rivers);
    const bool roundedCorners = setup.generatorVersion >= roundedCornersVersion;
    if (roundedCorners && setup.landscape == Landscape::Isthmus) return PlaceEvenIsthmus(setup);
    auto cells = RankLandscape(setup);
    const auto islands = ActiveIslandSettings(setup);
    const bool customIslands = islands != IslandSettings{};
    const int regionLandLimit = islands.areaKm2 > 0.0f
        ? static_cast<int>(islands.areaKm2 / squareKmPerCell) : playSide * playSide;
    // When both limits fall in the same grid cell, use the largest area within the cap.
    const int requiredIslandCells = std::min(regionLandLimit,
        static_cast<int>(std::ceil(islands.minimumAreaKm2 / squareKmPerCell)));
    const bool detailed = setup.generatorVersion >= 6;
    const bool shapedBorder = setup.generatorVersion >= landscapeBorderVersion;
    const bool growFjordFlanks = setup.landscape == Landscape::Fjord && setup.generatorVersion >= fjordFlankVersion;
    const bool variedPeninsula = HasVariedPeninsula(setup);
    auto coastOrder = border;
    std::vector<bool> dry(size * size);
    if (!shapedBorder) {
        PickLegacyBorder(cells, dry, coastOrder, setup, regionLandLimit);
    } else if (setup.landscape == Landscape::Archipelago) {
        ConnectIslandBorders(cells, dry, setup, regionLandLimit);
    } else if (HasNaturalMainlandShore(setup)) {
        SeedMainlandShore(cells, dry, setup);
    } else {
        ShapePresetBorder(cells, dry, setup);
        if (setup.landscape == Landscape::RiverDelta || growFjordFlanks) SeedDetachedLand(cells, dry);
    }
    std::vector<bool> wet(size * size, true);
    auto claimed = dry;
    const bool addPeninsulaIslands = variedPeninsula && setup.generatorVersion >= peninsulaIslandsVersion &&
        setup.shape.peninsulaIslands > 0;
    std::vector<int> growth;
    const auto later = [&](int a, int b) {
        return cells[a].rank == cells[b].rank ? a > b : cells[a].rank > cells[b].rank;
    };
    using Frontier = std::priority_queue<int, std::vector<int>, decltype(later)>;
    std::vector<Frontier> frontiers(regionLimit, Frontier(later));
    std::array<int, regionLimit> landByRegion{};
    std::array<int, regionLimit> cores;
    cores.fill(-1);
    int land = 0;
    // Fjord flanks and the peninsula root grow with the interior.
    if (!growFjordFlanks && !variedPeninsula) {
        for (Point p : border) claimed[Index(p)] = true;
    }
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
        if (dry[index]) addLand(index);
    }

    for (int y = first + 1; y < last; ++y) {
        for (int x = first + 1; x < last; ++x) {
            const int index = Index(x, y);
            const int region = cells[index].region;
            if (region < 0) continue;
            if (dry[index]) addLand(index);
            if (cores[region] < 0 || later(cores[region], index)) cores[region] = index;
        }
    }
    const auto grow = [&](int region) {
        auto& frontier = frontiers[region];
        const int next = frontier.top();
        frontier.pop();
        addLand(next);
        if (addPeninsulaIslands) growth.push_back(next);
    };
    const float minimumLandArea = detailed && setup.landscape == Landscape::Archipelago ? 1'000'000.0f : 5'000'000.0f;
    int reservedWater = 0;
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) reservedWater += cells[Index(x, y)].region < 0;
    }
    const int requestedLand = (playSide * playSide * (100 - setup.waterPercent) + 50) / 100;
    const int landTarget = std::max(0, requestedLand -
        (setup.generatorVersion >= landscapeTypesVersion && !shapedBorder ? reservedWater : 0));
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
    if (addPeninsulaIslands) {
        // Remove the last cells in growth order to keep the main peninsula connected.
        const int islandLand = PlacePeninsulaIslands(wet, setup);
        for (int i = 0; i < islandLand; ++i) wet[growth[growth.size() - 1 - i]] = true;
    }
    if (setup.landscape == Landscape::Archipelago && setup.generatorVersion >= islandControlsVersion) {
        MeasureIslands(wet, requiredIslandCells, layout);
    }
    if (growFjordFlanks) {
        ExtendFjordFlanks(wet, setup.seed);
    } else if (variedPeninsula || HasNaturalMainlandShore(setup) ||
        (setup.generatorVersion >= naturalShoreVersion && setup.landscape == Landscape::Archipelago)) {
        ContinueNaturalShore(wet, roundedCorners);
    } else if (detailed && !shapedBorder) ExtendLandscapeBorder(wet);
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
                layout.connectedIslandCount += std::ranges::any_of(island, [](Point point) {
                    return point.x == first || point.x == last || point.y == first || point.y == last;
                });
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

float RuggedLandformProfile(std::uint64_t seed, int x, int y)
{
    const float broad = Noise(seed, x, y, 19) - 0.5f;
    const float peaks = Smooth((Noise(seed ^ 0x2c7454b1ULL, x, y, 8) - 0.54f) / 0.25f);
    const float ravines = Smooth((0.43f - Noise(seed ^ 0x6f12d839ULL, x, y, 11)) / 0.25f);
    const float rock = Noise(seed ^ 0x94e7a2cdULL, x, y, 4) - 0.5f;
    return std::clamp(0.91f + 0.34f * broad + 0.27f * peaks - 0.38f * ravines + 0.20f * rock,
                      0.34f, 1.24f);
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

std::vector<bool> RaiseFjordShore(const TerrainSetup& setup, const std::vector<float>& toWater, TerrainLayout& layout)
{
    std::vector<bool> raised(toWater.size());
    const auto profileSeed = Mix(setup.seed ^ 0x2bc9584d9bf275e1ULL);
    const bool broadHills = setup.generatorVersion >= broadFjordHillsVersion;
    const float minReach = broadHills ? 40.0f : 13.0f;
    const float maxReach = broadHills ? 72.0f : 33.0f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int i = Index(x, y);
            const float distance = toWater[i] - 1.0f;
            // Keep the first bank sample at its original height.
            if (distance <= 0.0f || distance >= maxReach) continue;
            float profile = 0.76f * Noise(profileSeed, x, y, 32) +
                            0.24f * Noise(profileSeed ^ 0x96abULL, x, y, 11);
            if (broadHills && distance > 4.0f) {
                const float inlandProfile = 0.76f * Noise(profileSeed, x, y, 68) +
                                            0.24f * Noise(profileSeed ^ 0x96abULL, x, y, 24);
                profile = std::lerp(profile, std::max(profile, inlandProfile), Smooth((distance - 4.0f) / 20.0f));
            }
            const float height = 310.0f * Smooth((profile - 0.36f) / 0.44f);
            const float reach = std::lerp(minReach, maxReach, Noise(profileSeed ^ 0x71c9ULL, x, y, 43));
            const float rise = height * Smooth(distance / 3.0f) * Smooth(1.0f - distance / reach);
            layout.elevation[i] += rise;
            raised[i] = rise > 4.0f;
        }
    }
    return raised;
}

void PlaceHillFormations(const TerrainSetup& setup, const std::vector<bool>& wet,
                        const std::vector<float>& toWater, const std::vector<bool>& special,
                        TerrainLayout& layout)
{
    if (setup.hillCoverage <= 0) return;

    std::vector<bool> blocked(size * size, true);
    std::vector<Point> candidates;
    int available = 0;
    for (int y = first + 1; y < last; ++y) {
        for (int x = first + 1; x < last; ++x) {
            const int i = Index(x, y);
            const bool water = !wet.empty() && wet[i];
            const bool shore = !toWater.empty() && toWater[i] < 9.0f;
            const bool landform = !special.empty() && special[i];
            blocked[i] = water || shore || landform || x < first + 3 || x > last - 3 ||
                         y < first + 3 || y > last - 3;
            if (!blocked[i]) candidates.push_back({x, y});
            if (!blocked[i]) ++available;
        }
    }
    if (available == 0) return;

    const auto clearance = DistanceTo(blocked, true);
    const int target = static_cast<int>(std::lround(available * setup.hillCoverage / 100.0f));
    if (target == 0) return;
    auto state = Mix(setup.seed ^ 0xb6c51f72130e4a9dULL);
    const auto draw = [&] { return static_cast<float>(Next(state) >> 40) / 16777216.0f; };
    std::vector<bool> covered(size * size);
    std::vector<float> uplift(size * size);
    int coveredCount = 0;
    int formations = 0;
    std::uint64_t shapeSeed = Next(state);
    constexpr float turn = 2.0f * std::numbers::pi_v<float>;

    for (int attempt = 0; attempt < 400 && !candidates.empty() && coveredCount < target; ++attempt) {
        const auto candidate = static_cast<std::size_t>(Next(state) % candidates.size());
        const Point site = candidates[candidate];
        candidates[candidate] = candidates.back();
        candidates.pop_back();
        const int cx = site.x;
        const int cy = site.y;
        const int centre = Index(cx, cy);
        if (covered[centre] || clearance[centre] < 4.0f) continue;

        const float rotation = turn * draw();
        const float cosine = std::cos(rotation), sine = std::sin(rotation);
        const float radiusX = std::lerp(8.0f, 18.0f, draw());
        const float radiusY = radiusX * std::lerp(0.62f, 1.28f, draw());
        const float height = std::lerp(80.0f, 250.0f, draw());
        const float edgePhase = turn * draw();
        const float edgeAmount = std::lerp(0.08f, 0.23f, draw());
        const float localTurn = turn * draw();
        const int radius = static_cast<int>(std::ceil(radiusX * 1.35f));
        const int side = radius * 2 + 1;
        std::vector<float> shape(side * side);
        std::vector<bool> mask(side * side);

        const std::array<RidgePoint, 5> ridge{{
            {-0.78f, std::lerp(-0.18f, 0.18f, draw())},
            {-0.42f, std::lerp(-0.48f, 0.48f, draw())},
            {0.00f, std::lerp(-0.42f, 0.42f, draw())},
            {0.43f, std::lerp(-0.46f, 0.46f, draw())},
            {0.80f, std::lerp(-0.20f, 0.20f, draw())}
        }};
        const float ridgeWidth = std::lerp(0.065f, 0.14f, draw());
        struct Segment { RidgePoint a, b; float strength, width; };
        std::vector<Segment> ridges;
        for (int i = 0; i < 4; ++i) {
            ridges.push_back({ridge[i], ridge[i + 1], std::lerp(0.76f, 1.0f, draw()), ridgeWidth});
        }
        const int branches = 1 + static_cast<int>(Next(state) % 4);
        for (int i = 0; i < branches; ++i) {
            const float x = std::lerp(-0.55f, 0.55f, draw());
            const float y = std::lerp(-0.35f, 0.35f, draw());
            const float angle = localTurn + turn * draw();
            const float length = std::lerp(0.28f, 0.72f, draw());
            ridges.push_back({{x, y}, {x + std::cos(angle) * length, y + std::sin(angle) * length},
                              std::lerp(0.48f, 0.84f, draw()), ridgeWidth * std::lerp(0.56f, 0.90f, draw())});
        }
        const int broadPeaks = 1 + static_cast<int>(Next(state) % 3);
        const int sharpPeaks = 1 + static_cast<int>(Next(state) % 4);
        struct Peak { float x, y, width, height; };
        std::vector<Peak> peaks;
        for (int i = 0; i < broadPeaks; ++i) {
            peaks.push_back({std::lerp(-0.58f, 0.58f, draw()), std::lerp(-0.52f, 0.52f, draw()),
                             std::lerp(0.24f, 0.50f, draw()), std::lerp(0.30f, 0.72f, draw())});
        }
        for (int i = 0; i < sharpPeaks; ++i) {
            peaks.push_back({std::lerp(-0.65f, 0.65f, draw()), std::lerp(-0.60f, 0.60f, draw()),
                             std::lerp(0.055f, 0.14f, draw()), std::lerp(0.64f, 1.0f, draw())});
        }
        const int ravines = 1 + static_cast<int>(Next(state) % 3);
        std::vector<Segment> valleys;
        for (int i = 0; i < ravines; ++i) {
            const float x = std::lerp(-0.52f, 0.52f, draw());
            const float y = std::lerp(-0.45f, 0.45f, draw());
            const float angle = localTurn + turn * draw();
            const float length = std::lerp(0.28f, 0.64f, draw());
            valleys.push_back({{x, y}, {x + std::cos(angle) * length, y + std::sin(angle) * length},
                               std::lerp(0.35f, 0.65f, draw()), std::lerp(0.025f, 0.055f, draw())});
        }

        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const int x = cx + dx, y = cy + dy;
                if (x < first || x > last || y < first || y > last) continue;
                const float rx = (dx * cosine + dy * sine) / radiusX;
                const float ry = (-dx * sine + dy * cosine) / radiusY;
                const float angle = std::atan2(ry, rx);
                const float boundary = 1.0f + edgeAmount * (Noise(shapeSeed, x, y, 11) - 0.5f) * 2.0f +
                    0.06f * std::sin(3.0f * angle + edgePhase) + 0.045f * std::sin(7.0f * angle - edgePhase);
                const float radial = std::hypot(rx, ry);
                const int local = (dy + radius) * side + dx + radius;
                if (radial >= boundary) continue;
                const int i = Index(x, y);
                if (blocked[i]) continue;
                mask[local] = true;
                const float nx = rx / boundary, ny = ry / boundary;
                const float edgeFalloff = Smooth((1.0f - radial / boundary) / 0.30f);
                const float dome = 0.22f * std::pow(std::max(0.0f, 1.0f - radial / boundary), 0.7f);
                float ridgeHeight = 0.0f;
                for (const auto& line : ridges) {
                    ridgeHeight = std::max(ridgeHeight, line.strength * RidgeFalloff(line.a, line.b, nx, ny, line.width));
                }
                float peakHeight = 0.0f;
                for (const auto& peak : peaks) {
                    const float distance = std::hypot(nx - peak.x, ny - peak.y);
                    peakHeight = std::max(peakHeight, peak.height * std::exp(-distance * distance / (peak.width * peak.width)));
                }
                float valleyCut = 0.0f;
                for (const auto& line : valleys) {
                    valleyCut = std::max(valleyCut, line.strength * RidgeFalloff(line.a, line.b, nx, ny, line.width));
                }
                const float detail = 0.82f + 0.36f * Noise(shapeSeed ^ 0x2b87ULL, x, y, 6) +
                                     0.12f * Noise(shapeSeed ^ 0x610dULL, x, y, 2);
                const float relief = std::max(dome, std::max(ridgeHeight, peakHeight)) * edgeFalloff;
                shape[local] = height * std::max(0.0f, relief * detail - valleyCut * edgeFalloff * 0.58f);
            }
        }

        bool added = false;
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const int x = cx + dx, y = cy + dy;
                if (x < first || x > last || y < first || y > last) continue;
                const int local = (dy + radius) * side + dx + radius;
                if (!mask[local]) continue;
                const int i = Index(x, y);
                if (!covered[i]) {
                    covered[i] = true;
                    ++coveredCount;
                    added = true;
                }
                const float fade = Smooth(std::min(1.0f, clearance[i] / 5.0f));
                uplift[i] = std::max(uplift[i], shape[local] * fade);
            }
        }
        if (added) {
            ++formations;
            shapeSeed = Next(state);
        }
    }

    int eligible = 0;
    for (int y = first; y <= last; ++y) {
        for (int x = first; x <= last; ++x) {
            const int i = Index(x, y);
            if (!blocked[i]) ++eligible;
            layout.elevation[i] += uplift[i];
        }
    }
    layout.hillCount = formations;
    layout.hillCoveragePercent = eligible ? 100.0f * coveredCount / eligible : 0.0f;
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

std::vector<float> SmoothShoreDistance(const std::vector<bool>& wet, const std::vector<float>& toWater,
                                       const std::vector<float>& toLand)
{
    std::vector<float> signedDistance(wet.size());
    for (std::size_t i = 0; i < wet.size(); ++i) {
        signedDistance[i] = wet[i] ? 0.5f - toLand[i] : toWater[i] - 0.5f;
    }

    constexpr std::array weights{1, 8, 28, 56, 70, 56, 28, 8, 1};
    constexpr int radius = static_cast<int>(weights.size()) / 2;
    const auto filter = [&](const std::vector<float>& source, bool horizontal) {
        std::vector<float> result(source.size());
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                float sum = 0.0f;
                for (int offset = -radius; offset <= radius; ++offset) {
                    const int sx = horizontal ? std::clamp(x + offset, 0, size - 1) : x;
                    const int sy = horizontal ? y : std::clamp(y + offset, 0, size - 1);
                    sum += weights[offset + radius] * source[Index(sx, sy)];
                }
                result[Index(x, y)] = sum / 256.0f;
            }
        }
        return result;
    };
    auto distance = filter(filter(signedDistance, true), false);
    // Keep every planned land and water cell, including narrow channels.
    for (std::size_t i = 0; i < distance.size(); ++i) {
        constexpr float minimumDistance = 0.025f;
        distance[i] = wet[i] ? std::min(distance[i], -minimumDistance) : std::max(distance[i], minimumDistance);
    }
    return distance;
}

float MonotoneCubic(float a, float b, float c, float d, float t)
{
    const auto slope = [](float left, float right) {
        return left * right > 0.0f ? 2.0f * left * right / (left + right) : 0.0f;
    };
    const float rise = c - b;
    const float startSlope = slope(b - a, rise);
    const float endSlope = slope(rise, d - c);
    const float smoothed = b + t * (startSlope + t * (3.0f * rise - 2.0f * startSlope - endSlope +
                           t * (startSlope + endSlope - 2.0f * rise)));
    return std::clamp(smoothed, std::min(b, c), std::max(b, c));
}

void VaryPlainHeight(const TerrainSetup& setup, TerrainLayout& layout)
{
    if (setup.groundVariation == 0) return;
    const float flatLandHeight = FlatLandHeight(setup);

    if (layout.minimumDepositElevation > flatLandHeight) {
        layout.raisedDepositGround.resize(layout.elevation.size());
        for (std::size_t i = 0; i < layout.elevation.size(); ++i) {
            layout.raisedDepositGround[i] = layout.elevation[i] >= layout.minimumDepositElevation;
        }
    }
    std::vector<bool> features(layout.elevation.size());
    for (std::size_t i = 0; i < features.size(); ++i) {
        features[i] = layout.elevation[i] != flatLandHeight;
    }
    const auto toFeature = DistanceTo(features, true);
    const auto seed = Mix(setup.seed ^ 0x8bec44c80251937dULL);
    for (int y = first + 5; y <= last - 5; ++y) {
        for (int x = first + 5; x <= last - 5; ++x) {
            const int index = Index(x, y);
            if (features[index]) continue;
            // Leave the customs approach flat and blend into nearby landforms and banks.
            const int toBorder = std::min({x - first, last - x, y - first, last - y});
            const float blend = Smooth(std::min((toBorder - 4.0f) / 10.0f, (toFeature[index] - 1.0f) / 10.0f));
            const float broad = Noise(seed, x, y, 38) - 0.5f;
            const float local = Noise(seed ^ 0x68f7ULL, x, y, 17) - 0.5f;
            const float detail = Noise(seed ^ 0x570aULL, x, y, 8) - 0.5f;
            const float variation = std::clamp(1.8f * (0.73f * broad + 0.21f * local + 0.06f * detail), -1.0f, 1.0f);
            layout.elevation[index] = std::max(groundHeightOffset,
                flatLandHeight + setup.groundVariation * blend * variation);
        }
    }
}

void RaiseMesa(Point centre, float radius, float rise, std::uint64_t seed, bool rugged,
               std::vector<float>& relief)
{
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    constexpr float turn = 2.0f * std::numbers::pi_v<float>;
    const float rotation = turn * draw();
    const float sine = std::sin(rotation), cosine = std::cos(rotation);
    const float aspect = std::lerp(0.48f, 0.98f, draw());
    const float wallWidth = std::lerp(0.24f, 0.58f, draw());
    const float shelf = draw() < 0.45f ? std::lerp(0.30f, 0.66f, draw()) : 0.0f;
    const float bendPhase = turn * draw(), lobePhase = turn * draw();
    const float bend = std::lerp(0.025f, 0.10f, draw());
    const float lobes = std::lerp(0.04f, 0.12f, draw());
    const float corners = std::lerp(0.0f, 0.055f, draw());
    const auto detailSeed = Next(seed);
    const int extent = static_cast<int>(std::ceil(radius));
    for (int y = centre.y - extent; y <= centre.y + extent; ++y) {
        for (int x = centre.x - extent; x <= centre.x + extent; ++x) {
            const float dx = (x - centre.x) / radius, dy = (y - centre.y) / radius;
            if (dx * dx + dy * dy >= 1.0f) continue;
            const float along = dx * cosine + dy * sine;
            const float across = (dy * cosine - dx * sine) / aspect;
            const float angle = std::atan2(across, along);
            const float outline = std::min(1.0f, 0.86f + bend * std::sin(angle + bendPhase) +
                lobes * std::sin(3.0f * angle + lobePhase) + corners * std::cos(4.0f * angle) +
                0.045f * (Noise(detailSeed, x, y, 9) - 0.5f));
            float edge = std::hypot(along, across) / outline;
            float effectiveWallWidth = wallWidth;
            if (rugged) {
                const float profile = RuggedLandformProfile(detailSeed, x, y);
                edge += 0.13f * (profile - 0.82f) * Smooth((edge - 0.38f) / 0.50f);
                effectiveWallWidth *= std::lerp(0.70f, 1.34f, Smooth((profile - 0.34f) / 0.90f));
            }
            const float wall = Smooth((1.0f - edge) / effectiveWallWidth);
            const float innerWall = Smooth((1.0f - 0.45f * effectiveWallWidth - edge) / (0.55f * effectiveWallWidth));
            const float height = rise * std::lerp(wall, innerWall, shelf);
            auto& elevation = relief[Index(x, y)];
            elevation = std::max(elevation, height);
        }
    }
}

std::vector<float> ShapeMesaCountry(const TerrainSetup& setup, std::vector<bool>& river, TerrainLayout& layout)
{
    std::vector<float> toRiver;
    if (setup.relief.mesaRivers > 0) {
        river = PlaceRiverChannels(Mix(setup.seed ^ 0xfe7c969dULL), setup.relief.mesaRivers, true);
        ExtendBorder(river);
        toRiver = DistanceTo(river, true);
    }
    struct Site { Point centre; float clearance; float preference; };
    std::vector<Site> sites;
    auto seed = Mix(setup.seed ^ 0x73418ebbULL);
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    for (int y = first + 8; y <= last - 8; y += 3) {
        for (int x = first + 8; x <= last - 8; x += 3) {
            const float borderClearance = static_cast<float>(std::min({x - first, last - x, y - first, last - y})) - 2.0f;
            const float clearance = toRiver.empty() ? borderClearance :
                std::min(borderClearance, 0.92f * toRiver[Index(x, y)] - 10.0f);
            sites.push_back({{x, y}, clearance, draw()});
        }
    }
    const float radiusLimit = std::min(27.0f, 66.0f / std::sqrt(static_cast<float>(setup.relief.plateaus)));
    std::vector<float> relief(size * size);
    const auto detailSeed = Next(seed);
    const bool varied = setup.generatorVersion >= mesaProfilesVersion;
    for (int i = 0; i < setup.relief.plateaus; ++i) {
        const float targetRadius = radiusLimit * std::lerp(varied ? 0.58f : 0.76f, varied ? 1.12f : 1.0f, draw());
        const auto score = [&](const Site& site) {
            return site.clearance >= 6.0f ? std::min(targetRadius, site.clearance) + 5.0f * site.preference : -1.0f;
        };
        const auto best = std::ranges::max_element(sites, {}, score);
        const float radius = std::min(targetRadius, best->clearance);
        if (radius < 6.0f) break;

        const auto [cx, cy] = best->centre;
        const float rise = setup.relief.plateauHeight * (i == 0 ? 1.0f :
            std::lerp(varied ? 0.48f : 0.65f, varied ? 0.97f : 0.95f, draw()));
        if (varied) {
            RaiseMesa({cx, cy}, radius, rise, Next(seed), setup.generatorVersion >= ruggedLandformsVersion, relief);
        } else {
            const int extent = static_cast<int>(std::ceil(radius));
            for (int y = cy - extent; y <= cy + extent; ++y) {
                for (int x = cx - extent; x <= cx + extent; ++x) {
                    const float distance = std::hypot(static_cast<float>(x - cx), 1.17f * (y - cy));
                    const float edge = distance / radius + 0.16f * Noise(detailSeed, x, y, 12);
                    auto& elevation = relief[Index(x, y)];
                    elevation = std::max(elevation, rise * Smooth((1.0f - edge) / 0.42f));
                }
            }
        }
        for (auto& site : sites) {
            const float gap = std::hypot(static_cast<float>(site.centre.x - cx), static_cast<float>(site.centre.y - cy));
            site.clearance = std::min(site.clearance, gap - radius - 4.0f);
        }
        ++layout.plateauCount;
    }
    return relief;
}

struct RangePoint {
    float x, y, radius, rise;
    float tangentX, tangentY, asymmetry;
};

std::vector<RangePoint> MakeRangeRoute(float length, float width, std::uint64_t seed)
{
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    const int sectionCount = 4 + static_cast<int>(Next(seed) % 6);
    std::array<float, 10> turns{};
    std::array<float, 10> widths{};
    std::array<float, 10> heights{};
    const float turnStrength = std::lerp(0.35f, 0.95f, draw());
    for (int i = 0; i <= sectionCount; ++i) {
        turns[i] = std::lerp(-turnStrength, turnStrength, draw());
        widths[i] = std::lerp(0.64f, 1.14f, draw());
        heights[i] = std::lerp(0.58f, 1.0f, draw());
    }
    const float turn = std::lerp(-4.2f, 4.2f, draw());
    const float direction = 2.0f * std::numbers::pi_v<float> * draw();
    const float startTaper = std::lerp(0.10f, 0.24f, draw());
    const float endTaper = std::lerp(0.10f, 0.24f, draw());
    const float asymmetry = std::lerp(-0.30f, 0.30f, draw());
    const auto noiseSeed = Next(seed);
    const auto sample = [sectionCount](const auto& values, float t) {
        const float section = t * sectionCount;
        const int index = std::min(static_cast<int>(section), sectionCount - 1);
        return std::lerp(values[index], values[index + 1], Smooth(section - index));
    };
    const int steps = static_cast<int>(std::ceil(length / 0.8f));
    const float step = length / steps;
    std::vector<RangePoint> route;
    route.reserve(steps);
    float x = 0.0f, y = 0.0f;
    for (int i = 0; i < steps; ++i) {
        const float t = (i + 0.5f) / steps;
        const float heading = direction + turn * (t - 0.5f) + sample(turns, t);
        const float dx = std::cos(heading), dy = std::sin(heading);
        const float taper = Smooth(std::min(t / startTaper, (1.0f - t) / endTaper));
        const float radius = width * 0.5f * sample(widths, t) * (0.62f + 0.38f * taper);
        const float detail = Noise(noiseSeed, i, 0, 8) - 0.5f;
        const float rise = taper * sample(heights, t) * (1.0f + 0.32f * detail);
        route.push_back({x + 0.5f * step * dx, y + 0.5f * step * dy, radius, rise,
                         dx, dy, asymmetry + 0.12f * detail});
        x += step * dx;
        y += step * dy;
    }
    return route;
}

bool PlaceRangeRoute(const std::vector<RangePoint>& route, const std::vector<float>& clearance,
                     int maxClosePercent, std::uint64_t& seed, Point& origin)
{
    constexpr int borderInset = 8;
    float left = route.front().x, right = left, top = route.front().y, bottom = top;
    for (const auto& point : route) {
        left = std::min(left, point.x - point.radius);
        right = std::max(right, point.x + point.radius);
        top = std::min(top, point.y - point.radius);
        bottom = std::max(bottom, point.y + point.radius);
    }
    const int minX = static_cast<int>(std::ceil(first + borderInset - left));
    const int maxX = static_cast<int>(std::floor(last - borderInset - right));
    const int minY = static_cast<int>(std::ceil(first + borderInset - top));
    const int maxY = static_cast<int>(std::floor(last - borderInset - bottom));
    if (minX > maxX || minY > maxY) return false;

    for (int attempt = 0; attempt < 14; ++attempt) {
        const Point candidate{minX + static_cast<int>(Next(seed) % (maxX - minX + 1)),
                              minY + static_cast<int>(Next(seed) % (maxY - minY + 1))};
        const auto closePoints = std::ranges::count_if(route, [&](const RangePoint& point) {
            const int x = candidate.x + static_cast<int>(std::lround(point.x));
            const int y = candidate.y + static_cast<int>(std::lround(point.y));
            return 0.92f * clearance[Index(x, y)] < point.radius + 2.0f;
        });
        // Permit crossings and give new ranges some space of their own.
        if (closePoints <= static_cast<std::ptrdiff_t>(route.size() * maxClosePercent / 100)) {
            origin = candidate;
            return true;
        }
    }
    return false;
}

void RaiseRange(const std::vector<RangePoint>& route, Point origin, float prominence, std::uint64_t seed,
                bool rugged, std::vector<float>& relief)
{
    for (const auto& point : route) {
        const float cx = origin.x + point.x, cy = origin.y + point.y;
        for (int y = static_cast<int>(std::ceil(cy - point.radius)); y <= cy + point.radius; ++y) {
            for (int x = static_cast<int>(std::ceil(cx - point.radius)); x <= cx + point.radius; ++x) {
                const float dx = x - cx, dy = y - cy;
                const float side = dy * point.tangentX - dx * point.tangentY;
                const float narrowSide = side * point.asymmetry > 0.0f ? 1.0f - std::abs(point.asymmetry) : 1.0f;
                float widthScale = 1.0f;
                float heightScale = 1.0f;
                if (rugged) {
                    const float profile = RuggedLandformProfile(seed, x, y);
                    widthScale = 0.80f + 0.35f * profile;
                    heightScale = 0.58f + 0.55f * profile;
                }
                const float distance = std::hypot(dx, dy) / (point.radius * narrowSide * widthScale);
                const float foothills = Smooth(1.0f - distance);
                const float crest = Smooth(1.0f - distance / 0.62f);
                auto& height = relief[Index(x, y)];
                height = std::max(height, prominence * point.rise * heightScale *
                                              (0.48f * foothills + 0.52f * crest));
            }
        }
    }
}

void ScaleRangeHeights(std::vector<float>& relief, int maxHeight)
{
    const float peak = std::ranges::max(relief);
    if (peak <= 0.0f) return;
    const float scale = maxHeight / peak;
    for (auto& height : relief) height = std::min(height * scale, static_cast<float>(maxHeight));
}

std::vector<float> ShapeWindingRanges(const TerrainSetup& setup, TerrainLayout& layout)
{
    auto seed = Mix(setup.seed ^ 0x8fdc12a980d3f31dULL);
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    std::vector<float> relief(size * size);
    std::vector<bool> occupied(size * size);
    for (int i = 0; i < setup.relief.ranges; ++i) {
        const auto clearance = DistanceTo(occupied, true);
        const float prominence = std::lerp(0.74f, 1.0f, draw());
        float lengthKm = setup.relief.rangeLengthKm * (i == 0 ? 1.0f : std::lerp(0.83f, 1.0f, draw()));
        const float widthKm = setup.relief.rangeWidthKm;
        for (int fit = 0; fit < 16; ++fit) {
            const float width = std::max(ReliefSettings::minRangeWidthKm, widthKm * (1.0f - 0.045f * fit));
            const int maxClosePercent = std::min(60, 30 + 3 * fit);
            Point origin{};
            std::vector<RangePoint> route;
            for (int attempt = 0; attempt < 22; ++attempt) {
                auto candidate = MakeRangeRoute(lengthKm * 1000.0f / metresPerCell, width * 1000.0f / metresPerCell, Next(seed));
                if (PlaceRangeRoute(candidate, clearance, maxClosePercent, seed, origin)) {
                    route = std::move(candidate);
                    break;
                }
            }
            if (!route.empty()) {
                const bool rugged = setup.generatorVersion >= ruggedLandformsVersion;
                const auto surfaceSeed = rugged ? Mix(setup.seed ^ 0x2e948ccdULL ^ static_cast<unsigned>(i)) : 0;
                RaiseRange(route, origin, prominence, surfaceSeed, rugged, relief);
                for (std::size_t cell = 0; cell < relief.size(); ++cell) occupied[cell] = relief[cell] > 0.0f;
                ++layout.rangeCount;
                layout.longestRangeKm = std::max(layout.longestRangeKm, lengthKm);
                break;
            }
            lengthKm = std::max(1.65f, lengthKm * 0.82f);
        }
    }
    ScaleRangeHeights(relief, setup.relief.rangeHeight);
    return relief;
}

std::vector<float> ShapeMountainRanges(const TerrainSetup& setup, TerrainLayout& layout)
{
    if (setup.generatorVersion >= windingMountainRangesVersion) return ShapeWindingRanges(setup, layout);
    struct Site { Point centre; float clearance; float preference; };
    auto seed = Mix(setup.seed ^ 0xcd51a9e8fb87a661ULL);
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    std::vector<Site> sites;
    for (int y = first + 16; y <= last - 16; y += 4) {
        for (int x = first + 16; x <= last - 16; x += 4) {
            const int toBorder = std::min({x - first, last - x, y - first, last - y});
            sites.push_back({{x, y}, static_cast<float>(toBorder) - 8.0f, draw()});
        }
    }

    const float radiusLimit = 73.0f / std::sqrt(static_cast<float>(setup.relief.ranges));
    const bool useSizeControls = setup.generatorVersion >= mountainRangeSizeVersion;
    std::vector<float> relief(size * size);
    for (int i = 0; i < setup.relief.ranges; ++i) {
        const float lengthVariation = std::lerp(0.77f, 1.0f, draw());
        const float desiredRadius = radiusLimit * lengthVariation;
        const auto score = [&](const Site& site) {
            return site.clearance >= 14.0f ? std::min(desiredRadius, site.clearance) + 8.0f * site.preference : -1.0f;
        };
        const auto best = std::ranges::max_element(sites, {}, score);
        const float radius = std::min(desiredRadius, best->clearance);
        if (radius < 14.0f) break;

        const auto [cx, cy] = best->centre;
        const float direction = std::numbers::pi_v<float> * draw();
        const float cosine = std::cos(direction);
        const float sine = std::sin(direction);
        const float phase = 2.0f * std::numbers::pi_v<float> * draw();
        const float bend = std::lerp(0.15f, 0.26f, draw());
        const float frequency = std::lerp(3.3f, 5.6f, draw());
        const float baseWidth = std::lerp(0.20f, 0.29f, draw());
        const float rise = std::lerp(0.62f, 1.0f, draw());
        const auto detailSeed = Next(seed);
        const float footprintMetres = radius * metresPerCell;
        const float halfLength = useSizeControls
            ? std::min(0.90f, setup.relief.rangeLengthKm * 500.0f * lengthVariation / footprintMetres) : 0.84f;
        const float halfWidth = useSizeControls
            ? std::min(0.32f, setup.relief.rangeWidthKm * 500.0f * (baseWidth / 0.245f) / footprintMetres) : baseWidth;
        const float bendScale = std::min(1.0f, halfLength / 0.84f);
        const int extent = static_cast<int>(std::ceil(radius));
        for (int y = cy - extent; y <= cy + extent; ++y) {
            for (int x = cx - extent; x <= cx + extent; ++x) {
                const float dx = (x - cx) / radius, dy = (y - cy) / radius;
                if (dx * dx + dy * dy >= 1.0f) continue;
                const float along = (dx * cosine + dy * sine) / halfLength;
                const float taper = Smooth((1.0f - std::abs(along)) / 0.38f);
                if (taper <= 0.0f) continue;
                const float across = dy * cosine - dx * sine;
                const float ridge = (bend * std::sin(frequency * along + phase) + 0.047f * std::sin(10.4f * along - phase)) *
                                    bendScale;
                const float roughness = Noise(detailSeed, x, y, 9) - 0.5f;
                const float width = halfWidth * (0.46f + 0.54f * taper) * (1.0f + 0.25f * roughness);
                const float distance = std::abs(across - ridge);
                const float foothills = Smooth(1.0f - distance / width);
                const float crest = Smooth(1.0f - distance / (0.64f * width));
                const float summits = 0.48f + 0.18f * std::cos(10.2f * along + phase) + 0.12f * roughness;
                const float height = rise * taper * (0.52f * foothills + summits * crest);
                relief[Index(x, y)] = height;
            }
        }
        for (auto& site : sites) {
            const float separation = std::hypot(static_cast<float>(site.centre.x - cx), static_cast<float>(site.centre.y - cy));
            site.clearance = std::min(site.clearance, separation - radius - 5.0f);
        }
        ++layout.rangeCount;
    }
    ScaleRangeHeights(relief, setup.relief.rangeHeight);
    return relief;
}

std::vector<float> ShapeLandform(const TerrainSetup& setup, std::vector<bool>& river, TerrainLayout& layout)
{
    if (setup.landscape == Landscape::MountainRanges) {
        if (setup.relief.rangeRivers > 0 || setup.waterPercent > 0) {
            river = PlaceRiversAndLakes(setup, layout, setup.relief.rangeRivers);
        }
        return ShapeMountainRanges(setup, layout);
    }
    const bool adjustable = setup.generatorVersion >= reliefControlsVersion;
    if (adjustable && setup.landscape == Landscape::MesaCountry) return ShapeMesaCountry(setup, river, layout);
    const bool spine = adjustable && setup.landscape == Landscape::MountainSpine;
    const bool basin = adjustable && setup.landscape == Landscape::HighBasin;
    const auto& ridge = spine ? setup.relief.spine : setup.relief.basin;
    auto seed = Mix(setup.seed ^ 0x410d05ee5dddaae7ULL);
    const auto draw = [&] { return static_cast<float>(Next(seed) >> 40) / 16777216.0f; };
    const float phase = 2.0f * std::numbers::pi_v<float> * draw();
    const float rotation = (spine || basin) && ridge.angle != RidgeSettings::autoAngle ? ridge.angle / degrees : phase;
    const float sine = std::sin(rotation);
    const float cosine = std::cos(rotation);
    const float offset = std::lerp(-0.12f, 0.12f, draw());
    const float crossOffset = std::lerp(-0.12f, 0.12f, draw());
    const float ellipticity = draw();
    const float aspect = basin ? std::lerp(0.66f, 0.78f, ellipticity) : std::lerp(0.81f, 1.0f, ellipticity);

    struct Mesa { float x, y, radius, rise; };
    std::vector<Mesa> mesas;
    if (setup.landscape == Landscape::MesaCountry) {
        const int count = 5 + static_cast<int>(Next(seed) % 2);
        for (int i = 0; i < count; ++i) {
            const float angle = (i + std::lerp(-0.14f, 0.14f, draw())) * 2.0f * std::numbers::pi_v<float> / count;
            const float distance = std::lerp(0.48f, 0.65f, draw());
            mesas.push_back({distance * std::cos(angle), distance * std::sin(angle),
                             std::lerp(0.17f, 0.26f, draw()), std::lerp(140.0f, 295.0f, draw())});
        }
    }

    std::vector<float> relief(size * size);
    const auto detailSeed = Next(seed);
    const bool rift = setup.landscape == Landscape::RiftValley;
    if (rift && setup.shape.riftRiver) river.resize(size * size);
    constexpr float half = edgeSpan * 0.5f;
    constexpr float centre = (first + last) * 0.5f;
    const float halfWidth = ridge.widthKm * 500.0f / (half * metresPerCell);
    struct SpineBranch { std::array<RidgePoint, 3> route; float strength; float width; };
    std::vector<SpineBranch> spineBranches;
    if (spine && setup.generatorVersion >= ruggedLandformsVersion) {
        auto branchSeed = Mix(setup.seed ^ 0xd49be23f712a68c5ULL);
        const auto branchDraw = [&] { return static_cast<float>(Next(branchSeed) >> 40) / 16777216.0f; };
        const int branchCount = 3 + static_cast<int>(Next(branchSeed) % 3);
        spineBranches.reserve(branchCount);
        for (int i = 0; i < branchCount; ++i) {
            const float start = std::lerp(-0.72f, 0.72f, branchDraw());
            const float wiggle = std::min(1.0f, halfWidth / 0.36f);
            const float spineCentre = offset +
                (0.16f * std::sin(2.8f * start + phase) + 0.05f * std::sin(7.0f * start)) * wiggle;
            const float side = branchDraw() < 0.5f ? -1.0f : 1.0f;
            const float reach = std::lerp(0.24f, 0.46f, branchDraw());
            const float drift = std::lerp(-0.24f, 0.24f, branchDraw());
            spineBranches.push_back({{{{start, spineCentre}, {start + 0.42f * drift, spineCentre + 0.52f * side * reach},
                                       {start + drift, spineCentre + side * reach}}},
                                     std::lerp(0.52f, 0.82f, branchDraw()), halfWidth * std::lerp(0.30f, 0.44f, branchDraw())});
        }
    }
    const float valleyWall = adjustable ? 1.5f * setup.relief.valleyHeight /
        (std::tan(setup.relief.valleySlope / degrees) * half * metresPerCell) : 0.25f;
    const float valleyHalfWidth = 0.18f * (setup.relief.valleyWidthKm / ReliefSettings::defaultValleyWidthKm);
    const float valleyWidthVariation = std::min(1.0f, valleyHalfWidth / 0.18f);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float px = (x - centre) / half;
            const float py = (y - centre) / half;
            const float along = px * cosine + py * sine;
            const float across = py * cosine - px * sine;
            const float broad = Noise(detailSeed, x, y, 31) - 0.5f;
            const float fine = Noise(detailSeed ^ 0x531bULL, x, y, 10) - 0.5f;
            const float rugged = setup.generatorVersion >= ruggedLandformsVersion
                ? RuggedLandformProfile(detailSeed ^ 0x41f8ULL, x, y) : 1.0f;
            float rise = 0.0f;
            switch (setup.landscape) {
            case Landscape::MountainSpine: {
                const float wiggle = spine ? std::min(1.0f, halfWidth / 0.36f) : 1.0f;
                float axis = offset + 0.16f * std::sin(2.8f * along + phase) * wiggle +
                             0.05f * std::sin(7.0f * along) * wiggle;
                float crossSection = 0.09f * broad;
                if (setup.generatorVersion >= ruggedLandformsVersion) {
                    axis += 0.075f * (Noise(detailSeed ^ 0x5c9174ULL, x, y, 21) - 0.5f) * wiggle;
                    crossSection += 0.11f * (Noise(detailSeed ^ 0x86731aULL, x, y, 8) - 0.5f);
                }
                const float distance = std::abs(across - axis + crossSection * wiggle);
                const float base = Smooth(1.0f - distance / (spine ? halfWidth * (1.0f + 0.25f * broad) : 0.36f + 0.12f * broad));
                const float crest = Smooth(1.0f - distance / (spine ? halfWidth * 0.47f : 0.17f));
                if (setup.generatorVersion >= ruggedLandformsVersion) {
                    const float ridgePeaks = 0.56f + 0.53f * rugged;
                    const float foothillProfile = 0.78f + 0.28f * rugged;
                    rise = 155.0f * base * foothillProfile + crest * ridgePeaks *
                           (150.0f + 52.0f * std::sin(12.0f * along + phase) + 35.0f * fine);
                    float branchRelief = 0.0f;
                    for (const auto& branch : spineBranches) {
                        branchRelief = std::max(branchRelief,
                            branch.strength * std::max(RidgeFalloff(branch.route[0], branch.route[1], along, across, branch.width),
                                                       RidgeFalloff(branch.route[1], branch.route[2], along, across, branch.width)));
                    }
                    rise = std::max(rise, 240.0f * branchRelief * (0.78f + 0.24f * rugged));
                } else {
                    rise = 155.0f * base + crest * (150.0f + 52.0f * std::sin(12.0f * along + phase) + 35.0f * fine);
                }
                break;
            }
            case Landscape::HighBasin:
            case Landscape::VolcanicCaldera: {
                const float dx = along - offset;
                const float dy = (across - crossOffset) / aspect;
                const float angle = std::atan2(dy, dx);
                const float radius = std::hypot(dx, dy) + 0.05f * std::sin(3.0f * angle + phase) + 0.08f * broad;
                if (setup.landscape == Landscape::HighBasin) {
                    const float rim = basin
                        ? Smooth((radius - (0.77f - halfWidth)) / halfWidth) *
                          Smooth(((0.77f + halfWidth) - radius) / halfWidth)
                        : Smooth((radius - 0.40f) / 0.33f) * Smooth((1.19f - radius) / 0.37f);
                    rise = rim * (205.0f + 45.0f * std::sin(4.0f * angle + phase) + 50.0f * fine);
                } else {
                    const float wall = Smooth((radius - 0.31f) / 0.17f) * Smooth((0.94f - radius) / 0.45f);
                    const float apron = Smooth((radius - 0.39f) / 0.20f) * Smooth((1.03f - radius) / 0.40f);
                    rise = wall * (310.0f + 44.0f * std::sin(5.0f * angle + phase) + 48.0f * fine) + 55.0f * apron;
                }
                break;
            }
            case Landscape::MesaCountry:
                for (const auto& mesa : mesas) {
                    const float radius = std::hypot((along - mesa.x) * 0.86f, (across - mesa.y) * 1.14f);
                    const float edge = radius / mesa.radius + 0.25f * broad + 0.09f * fine;
                    rise = std::max(rise, mesa.rise * Smooth((1.0f - edge) / 0.42f));
                }
                break;
            case Landscape::RiftValley: {
                // Keep the river on the valley floor and carry both to the map edges.
                const auto [u, v] = LandscapeCoordinates({x, y}, detailSeed, true);
                const float length = u / half - 1.0f;
                const float centreline = offset + 0.10f * std::sin(2.7f * length + phase) +
                                         0.055f * std::sin(5.5f * length - phase);
                const float distance = v / half - 1.0f - centreline;
                const float floorEdge = valleyHalfWidth +
                    0.055f * std::sin(3.3f * length + (distance < 0.0f ? phase : -phase)) * valleyWidthVariation;
                const float wall = Smooth((std::abs(distance) - floorEdge + 0.07f * broad * valleyWidthVariation) / valleyWall);
                const float blockRise = distance < 0.0f ? 220.0f : 260.0f;
                if (adjustable) {
                    const float height = (distance < 0.0f ? 0.80f : 0.88f) +
                        0.15f * std::sin(4.7f * length + phase) + 0.12f * broad + 0.04f * fine;
                    const float blockProfile = setup.generatorVersion >= ruggedLandformsVersion
                        ? std::clamp(height * (0.52f + 0.52f * rugged), 0.42f, 1.0f) : std::min(height, 1.0f);
                    rise = wall * setup.relief.valleyHeight * blockProfile;
                } else {
                    rise = wall * (blockRise + 75.0f * broad + 20.0f * fine);
                }
                if (!river.empty()) {
                    const float riverHalfWidth = 0.024f + 0.006f * std::sin(7.0f * length + phase);
                    river[Index(x, y)] = std::abs(distance) <= riverHalfWidth;
                }
                break;
            }
            default: break;
            }
            relief[Index(x, y)] = rise;
        }
    }
    if (spine || basin) {
        float peak = 0.0f;
        for (int y = first; y <= last; ++y) {
            for (int x = first; x <= last; ++x) peak = std::max(peak, relief[Index(x, y)]);
        }
        const float factor = ridge.height / peak;
        for (auto& height : relief) height = std::min(height * factor, static_cast<float>(ridge.height));
        if (ridge.raisedDepositsOnly) {
            layout.minimumDepositElevation = FlatLandHeight(setup) + 0.20f * ridge.height;
            layout.gravelOutsideRaisedGround = spine && setup.generatorVersion >= spineGravelVersion;
        }
    }
    return relief;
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
    const auto& shape = setup.shape;
    const auto& relief = setup.relief;
    const auto validHeight = [](int height) { return height >= ReliefSettings::minHeight && height <= ReliefSettings::maxHeight; };
    const auto validRidge = [&](const RidgeSettings& ridge, float minWidth, float maxWidth) {
        return validHeight(ridge.height) && ridge.widthKm >= minWidth && ridge.widthKm <= maxWidth &&
               ridge.angle >= RidgeSettings::autoAngle && ridge.angle <= RidgeSettings::maxAngle;
    };
    const auto waterRange = WaterLimits(setup);
    return setup.waterPercent >= waterRange.minimum && setup.waterPercent <= waterRange.maximum &&
           setup.coastPercent >= 0 && setup.coastPercent <= 100 &&
           setup.groundBaseHeight >= TerrainSetup::minGroundBaseHeight &&
           setup.groundBaseHeight <= TerrainSetup::maxGroundBaseHeight &&
           setup.groundVariation >= 0 && setup.groundVariation <= TerrainSetup::maxGroundVariation &&
           (setup.generatorVersion >= groundVariationVersion || setup.groundVariation == 0) &&
           setup.hillCount >= 0 && setup.hillCount <= 12 &&
           setup.hillHeight >= 20 && setup.hillHeight <= TerrainSetup::maxHillHeight &&
           setup.hillSlope >= 2 && setup.hillSlope <= 45 &&
           setup.hillCoverage >= 0 && setup.hillCoverage <= 100 &&
           setup.generatorVersion >= 1 && setup.generatorVersion <= latestGeneratorVersion &&
           static_cast<std::size_t>(setup.landscape) < landscapePresets.size() &&
           (static_cast<std::size_t>(setup.landscape) < static_cast<std::size_t>(Landscape::Peninsula) ||
            setup.generatorVersion >= landscapeTypesVersion) &&
           (setup.generatorVersion >= 5 || setup.landscape == Landscape::Classic) &&
           (setup.generatorVersion >= reliefLandformsVersion ||
            (!UsesLandformRelief(setup.landscape) && !shape.riftRiver)) &&
           (setup.generatorVersion >= reliefControlsVersion || relief == ReliefSettings{}) &&
           (setup.generatorVersion >= rangeDepositsVersion || !relief.rangeDepositsOnly) &&
           (setup.generatorVersion >= mountainRangesVersion ||
            (setup.landscape != Landscape::MountainRanges && relief.ranges == ReliefSettings::defaultRanges &&
             relief.rangeHeight == ReliefSettings::defaultRangeHeight)) &&
           (setup.generatorVersion >= mountainRangeSizeVersion ||
            (relief.rangeWidthKm == ReliefSettings::defaultRangeWidthKm &&
             relief.rangeLengthKm == ReliefSettings::defaultRangeLengthKm)) &&
           relief.rangeWidthKm >= ReliefSettings::minRangeWidthKm && relief.rangeWidthKm <= ReliefSettings::maxRangeWidthKm &&
           relief.rangeLengthKm >= ReliefSettings::minRangeLengthKm && relief.rangeLengthKm <= RangeLengthLimit(setup) &&
           validRidge(relief.spine, ReliefSettings::minSpineWidth, ReliefSettings::maxSpineWidth) &&
           validRidge(relief.basin, ReliefSettings::minBasinWidth, ReliefSettings::maxBasinWidth) &&
           validHeight(relief.plateauHeight) && validHeight(relief.valleyHeight) && validHeight(relief.rangeHeight) &&
           relief.ranges >= ReliefSettings::minRanges && relief.ranges <= ReliefSettings::maxRanges &&
           relief.plateaus >= 1 && relief.plateaus <= ReliefSettings::maxPlateaus &&
           relief.mesaRivers >= 0 && relief.mesaRivers <= ReliefSettings::maxMesaRivers &&
           relief.rangeRivers >= 0 && relief.rangeRivers <= ReliefSettings::maxRangeRivers &&
           (setup.generatorVersion >= mountainRiversVersion || relief.rangeRivers == 0) &&
           relief.valleySlope >= ReliefSettings::minValleySlope && relief.valleySlope <= ReliefSettings::maxValleySlope &&
           relief.valleyWidthKm >= ReliefSettings::minValleyWidthKm && relief.valleyWidthKm <= ReliefSettings::maxValleyWidthKm &&
           (setup.generatorVersion >= valleyWidthVersion || relief.valleyWidthKm == ReliefSettings::defaultValleyWidthKm) &&
           beach.fixedAngle >= BeachSettings::minAllowedAngle && beach.fixedAngle <= BeachSettings::maxAllowedAngle &&
           beach.minAngle >= BeachSettings::minAllowedAngle && beach.minAngle <= beach.maxAngle &&
           beach.maxAngle <= BeachSettings::maxAllowedAngle &&
           (setup.generatorVersion >= islandControlsVersion || islands == IslandSettings{}) &&
           (setup.generatorVersion >= minIslandAreaVersion || islands.minimumAreaKm2 == 0.0f) &&
           (setup.generatorVersion >= landscapeBorderVersion || islands.borderConnections == IslandSettings::defaultBorderConnections) &&
           (setup.generatorVersion >= landscapeShapeControlsVersion || shape == LandscapeShapeSettings{}) &&
           shape.atollBridges >= 0 && shape.atollBridges <= LandscapeShapeSettings::maxAtollBridges &&
           shape.deltaArms >= 1 && shape.deltaArms <= LandscapeShapeSettings::maxDeltaArms &&
           shape.peninsulaIslands >= 0 && shape.peninsulaIslands <= LandscapeShapeSettings::maxPeninsulaIslands &&
           (setup.generatorVersion >= peninsulaIslandsVersion || shape.peninsulaIslands == 0) &&
           shape.rivers >= 1 && shape.rivers <= LandscapeShapeSettings::maxRivers &&
           islands.count >= 0 && islands.count <= IslandSettings::maxCount &&
           islands.borderConnections >= 0 && islands.borderConnections <= IslandSettings::maxCount &&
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
    std::vector<bool> wet;
    const float flatLandHeight = FlatLandHeight(setup);
    const bool reliefLandform = UsesLandformRelief(setup.landscape);
    const auto markRangeDepositGround = [&] {
        if (setup.landscape != Landscape::MountainRanges || !setup.relief.rangeDepositsOnly) return;
        // Record the range footprint before hills or plain height variation can change it.
        layout.raisedDepositGround.resize(layout.elevation.size());
        for (std::size_t i = 0; i < layout.elevation.size(); ++i) {
            layout.raisedDepositGround[i] = layout.elevation[i] > flatLandHeight;
        }
    };
    std::vector<bool> specialTerrain;
    if (reliefLandform) {
        layout.elevation = ShapeLandform(setup, wet, layout);
        if (setup.generatorVersion >= hillFormationsVersion) {
            specialTerrain.resize(layout.elevation.size());
            for (std::size_t i = 0; i < specialTerrain.size(); ++i) {
                specialTerrain[i] = layout.elevation[i] > 4.0f;
            }
        }
        if (wet.empty()) {
            for (auto& height : layout.elevation) height += flatLandHeight;
            markRangeDepositGround();
            if (setup.generatorVersion >= hillFormationsVersion) {
                PlaceHillFormations(setup, wet, {}, specialTerrain, layout);
            }
            VaryPlainHeight(setup, layout);
            return layout;
        }
    } else {
        wet = setup.landscape == Landscape::Classic ? PlaceClassicWater(setup) : PlaceLandscapeWater(setup, layout);
    }
    const auto& beach = setup.beach;
    const bool varies = beach.varied && beach.minAngle < beach.maxAngle;
    std::vector<int> nearestWater, nearestLand;
    const auto toWater = DistanceTo(wet, true, varies ? &nearestWater : nullptr);
    const auto toLand = DistanceTo(wet, false, varies ? &nearestLand : nullptr);
    layout.smoothShore = setup.generatorVersion >= smoothShoreVersion &&
        std::ranges::find(wet, true) != wet.end() && std::ranges::find(wet, false) != wet.end();
    const auto shore = layout.smoothShore ? SmoothShoreDistance(wet, toWater, toLand) : std::vector<float>{};
    const float fixedRise = BeachRisePerCell(beach.varied ? beach.minAngle : beach.fixedAngle);
    const auto beachSeed = Mix(setup.seed ^ 0xdd18f5fc5bdd12e7ULL);
    layout.elevation.resize(wet.size());
    for (std::size_t i = 0; i < wet.size(); ++i) {
        const float shoreDistance = layout.smoothShore ? std::abs(shore[i]) : (wet[i] ? toLand[i] : toWater[i]) - 0.5f;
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
        if (!wet[i] && setup.landscape == Landscape::MountainRanges) {
            // Leave room for the bank slope before the surrounding ridge rises.
            layout.elevation[i] *= Smooth((shoreDistance - flatLandHeight / rise) / 7.0f);
        }
        layout.elevation[i] = wet[i] ? -riseFromWaterline : layout.elevation[i] + riseFromWaterline;
    }
    markRangeDepositGround();
    if (setup.landscape == Landscape::Fjord && setup.generatorVersion >= fjordShoreHillsVersion) {
        specialTerrain = RaiseFjordShore(setup, toWater, layout);
    }
    if (setup.generatorVersion == 1) PlaceHills(setup, toWater, layout);
    else if (setup.generatorVersion >= hillFormationsVersion) {
        PlaceHillFormations(setup, wet, toWater, specialTerrain, layout);
    }
    else if (!reliefLandform) PlaceMountains(setup, toWater, layout);
    VaryPlainHeight(setup, layout);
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
            const float a = layout.elevation[Index(ix, iy)];
            const float b = layout.elevation[Index(ix + 1, iy)];
            const float c = layout.elevation[Index(ix, iy + 1)];
            const float d = layout.elevation[Index(ix + 1, iy + 1)];
            float height = a;
            if (!layout.smoothShore) {
                height = std::lerp(std::lerp(a, b, tx), std::lerp(c, d, tx), ty);
            } else if (a != b || a != c || a != d) {
                // Limit interpolation between samples to avoid new peaks or pits.
                const int left = std::max(ix - 1, 0);
                const int right = std::min(ix + 2, size - 1);
                const auto rowHeight = [&](int sampleRow) {
                    const int rowIndex = std::clamp(sampleRow, 0, size - 1) * size;
                    return MonotoneCubic(layout.elevation[rowIndex + left], layout.elevation[rowIndex + ix],
                                         layout.elevation[rowIndex + ix + 1], layout.elevation[rowIndex + right], tx);
                };
                height = MonotoneCubic(rowHeight(iy - 1), rowHeight(iy), rowHeight(iy + 1), rowHeight(iy + 2), ty);
            }
            result[y * outputSize + x] = (height - TerrainLayout::gameHeightOffset) / TerrainLayout::gameHeightScale;
        }
    }
    return result;
}
}
