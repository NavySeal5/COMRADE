#pragma once

#include <string>
#include "biomes.h"
#include "customs.h"
#include "deposits.h"

namespace map_generator {
inline constexpr std::size_t maxSetupSize = 8192;

struct MapSettings {
    TerrainSetup setup;
    DepositSetup deposits;
    CustomsSetup customs;
    Biome biome = Biome::Default;
    bool operator==(const MapSettings&) const = default;
};

enum class SetupError { None, Malformed, Format, FormatVersion, GeneratorVersion, MapData, Biome, Seed, Settings };

bool IsValid(const MapSettings& settings);
bool ParseSharedSeed(std::string_view text, std::uint64_t& seed);
std::string EncodeSetup(const MapSettings& settings);
SetupError DecodeSetup(std::string_view text, MapSettings& settings, bool* limitsAdjusted = nullptr);
}
