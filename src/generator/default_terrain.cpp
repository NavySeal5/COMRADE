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
#include <stdexcept>

namespace map_generator {
namespace {
constexpr int size = TerrainLayout::size;
constexpr int first = TerrainLayout::playableMin;
constexpr int last = TerrainLayout::playableMax;
constexpr int playSide = last - first + 1;
constexpr int perimeter = (last - first) * 4;
constexpr float metresPerCell = TerrainLayout::worldSizeMetres / (size - 1);
constexpr float diagonal = 1.41421356f;
constexpr float degrees = 180.0f / std::numbers::pi_v<float>;
// The stock Topography shader draws contours at half-metre intervals.
// Put the flat land halfway between two contours.
constexpr float flatLandHeight = 32.25f;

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

std::vector<bool> PlaceWater(const TerrainSetup& setup)
{
    std::vector<bool> wet(size * size);
    std::uint64_t state = Mix(setup.seed ^ 0xa23fe4d4628419bcULL);
    const auto coastStart = static_cast<int>(Next(state) % perimeter);
    const auto coastCount = (perimeter * setup.coastPercent + 50) / 100;
    for (int step = 0; step < coastCount; ++step) {
        wet[Index(border[(coastStart + step) % perimeter])] = true;
    }

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            if (x < first || x > last || y < first || y > last) {
                wet[Index(x, y)] = wet[Index(std::clamp(x, first, last), std::clamp(y, first, last))];
            }
        }
    }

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

std::vector<float> DistanceTo(const std::vector<bool>& wet, bool target)
{
    std::vector<float> result(wet.size(), static_cast<float>(size * 2));
    for (std::size_t i = 0; i < wet.size(); ++i) {
        if (wet[i] == target) result[i] = 0;
    }
    for (int y = 1; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            auto& value = result[Index(x, y)];
            value = std::min(value, result[Index(x, y - 1)] + 1.0f);
            if (x > 0) value = std::min({value, result[Index(x - 1, y)] + 1.0f,
                                        result[Index(x - 1, y - 1)] + diagonal});
            if (x + 1 < size) value = std::min(value, result[Index(x + 1, y - 1)] + diagonal);
        }
    }
    for (int y = size - 2; y >= 0; --y) {
        for (int x = size - 1; x >= 0; --x) {
            auto& value = result[Index(x, y)];
            value = std::min(value, result[Index(x, y + 1)] + 1.0f);
            if (x + 1 < size) value = std::min({value, result[Index(x + 1, y)] + 1.0f,
                                               result[Index(x + 1, y + 1)] + diagonal});
            if (x > 0) value = std::min(value, result[Index(x - 1, y + 1)] + diagonal);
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
    return setup.waterPercent >= 0 && setup.waterPercent <= 100 &&
           setup.coastPercent >= 0 && setup.coastPercent <= 100 &&
           setup.hillCount >= 0 && setup.hillCount <= 12 &&
           setup.hillHeight >= 20 && setup.hillHeight <= TerrainSetup::maxHillHeight &&
           setup.hillSlope >= 2 && setup.hillSlope <= 45 &&
           setup.generatorVersion >= 1 && setup.generatorVersion <= latestGeneratorVersion;
}

TerrainLayout GenerateDefaultTerrain(const TerrainSetup& setup)
{
    if (!IsValid(setup)) throw std::invalid_argument("Terrain settings are out of range.");
    const auto wet = PlaceWater(setup);
    const auto toWater = DistanceTo(wet, true);
    const auto toLand = DistanceTo(wet, false);
    TerrainLayout layout;
    layout.elevation.resize(wet.size());
    for (std::size_t i = 0; i < wet.size(); ++i) {
        layout.elevation[i] = wet[i] ? -std::min(42.0f, 4.0f * (toLand[i] - 0.5f)) :
                                      std::min(flatLandHeight, 4.0f * (toWater[i] - 0.5f));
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
