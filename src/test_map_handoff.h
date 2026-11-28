#pragma once

#include <vector>
#include "biomes.h"
#include "customs.h"
#include "deposits.h"
#include "game_version.h"

struct TsmHost;

namespace test_map_handoff {
void Install(const TsmHost& host, GameVersion version);
bool Available();
bool BiomeAvailable(map_generator::Biome biome);
bool CustomsAvailable();
bool EmptyMapSelected();
bool Armed();
map_generator::Biome ArmedBiome();
const char* LaunchError();
void StartFailed();
bool Arm(std::vector<float> heightmap, map_generator::ResourceMaps resourceMaps,
         map_generator::GravelMask gravel, map_generator::CustomsPlan customs, map_generator::Biome biome);
void Cancel();
}
