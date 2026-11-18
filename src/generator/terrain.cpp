#include "terrain.h"

namespace map_generator {
void AddRadialHill(std::span<float> samples, std::size_t width, std::size_t centerX,
                   std::size_t centerY, float radius, float rise)
{
    const float radiusSquared = radius * radius;
    for (std::size_t index = 0; index < samples.size(); ++index) {
        const float x = static_cast<float>(index % width) - static_cast<float>(centerX);
        const float y = static_cast<float>(index / width) - static_cast<float>(centerY);
        const float distanceSquared = x * x + y * y;
        if (distanceSquared < radiusSquared) {
            const float falloff = 1.0f - distanceSquared / radiusSquared;
            samples[index] += rise * falloff * falloff;
        }
    }
}
}
