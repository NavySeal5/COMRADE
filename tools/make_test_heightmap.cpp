#include "heightmap_dds.h"
#include "terrain.h"

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>

int wmain(int argc, wchar_t* argv[])
{
    if (argc != 3) {
        std::cerr << "Usage: make_test_heightmap <blank heightmap.dds> <new heightmap.dds>\n";
        return 1;
    }

    map_generator::HeightmapDds heightmap;
    if (!map_generator::ReadHeightmapDds(argv[1], heightmap)) {
        std::cerr << "Use a stock 2048 x 2048 R32F heightmap as input.\n";
        return 1;
    }

    // The installed blank map has one NaN between two equal flat samples.
    constexpr std::size_t blankAnomaly = 208 * map_generator::HeightmapDds::size + 1280;
    auto& samples = heightmap.samples;
    if (std::bit_cast<std::uint32_t>(samples[blankAnomaly]) == 0xFFC00000 &&
        samples[blankAnomaly - 1] == samples[blankAnomaly + 1]) {
        samples[blankAnomaly] = samples[blankAnomaly - 1];
    }
    if (!map_generator::HasNormalizedSamples(heightmap)) {
        std::cerr << "The heightmap contains a sample outside the range 0 to 1.\n";
        return 1;
    }
    map_generator::AddRadialHill(heightmap.samples, heightmap.size, 640, 896, 320.0f, 0.32f);

    const std::filesystem::path outputPath{argv[2]};
    if (std::filesystem::exists(outputPath)) {
        std::cerr << "The output file already exists. Select a new file.\n";
        return 1;
    }
    std::ofstream output(outputPath, std::ios::binary);
    output.write(heightmap.header.data(), heightmap.header.size());
    const auto sampleBytes = static_cast<std::streamsize>(heightmap.samples.size() * sizeof(float));
    output.write(reinterpret_cast<const char*>(heightmap.samples.data()), sampleBytes);
    output.close();
    if (!output) {
        std::cerr << "Could not write the test heightmap.\n";
        return 1;
    }
    std::cout << "Wrote a heightmap with one hill centered at sample (640, 896).\n";
}
