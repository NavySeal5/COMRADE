#pragma once

#include "deposits.h"

namespace map_generator {
struct PreviewPoint {
    float x, y;
};

// Preview coordinates increase to the right and down from the upper left.
constexpr PreviewPoint WorldToPreview(float x, float z)
{
    return {0.5f + x / TerrainLayout::worldSizeMetres, 0.5f - z / TerrainLayout::worldSizeMetres};
}

constexpr PreviewPoint DepositToPreview(const DepositPatch& patch)
{
    return {static_cast<float>(patch.column) / resourceMapSize, 1.0f - static_cast<float>(patch.row) / resourceMapSize};
}

constexpr float DepositRadiusInPreview(const DepositPatch& patch)
{
    return patch.radius / resourceMapSize;
}
}
