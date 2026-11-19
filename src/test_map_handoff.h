#pragma once

#include <vector>
#include "deposits.h"

struct TsmHost;

namespace test_map_handoff {
void Install(const TsmHost& host);
bool Available();
bool Armed();
bool Arm(std::vector<float> heightmap, map_generator::ResourceMaps resourceMaps, map_generator::GravelMask gravel);
void Cancel();
}
