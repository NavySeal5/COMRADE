#pragma once

#include <vector>

struct TsmHost;

namespace test_map_handoff {
void Install(const TsmHost& host);
bool Available();
bool Armed();
bool Arm(std::vector<float> heightmap);
void Cancel();
}
