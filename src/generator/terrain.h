#pragma once

#include <cstddef>
#include <span>

namespace map_generator {
// Use sample coordinates for the center and radius, and height field units for the rise.
void AddRadialHill(std::span<float> samples, std::size_t width, std::size_t centerX,
                   std::size_t centerY, float radius, float rise);
}
