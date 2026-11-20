#include "default_terrain.h"
#include "heightmap_dds.h"

#include <charconv>
#include <iostream>
#include <string>

int wmain(int argc, wchar_t* argv[])
{
    if (argc != 6) {
        std::cerr << "Usage: generate_terrain <output.dds> <seed> <water %> <coast %> <hill coverage %>\n";
        return 1;
    }
    const auto digits = [](const wchar_t* arg) {
        std::wstring_view wide(arg);
        std::string text(wide.size(), '?');
        for (std::size_t i = 0; i < wide.size(); ++i) {
            if (wide[i] >= L'0' && wide[i] <= L'9') text[i] = static_cast<char>(wide[i]);
        }
        return text;
    };
    map_generator::TerrainSetup setup;
    if (!map_generator::ParseSeed(digits(argv[2]), setup.seed)) {
        std::cerr << "Enter a decimal seed from 0 to 18446744073709551615.\n";
        return 1;
    }
    int* fields[] = {&setup.waterPercent, &setup.coastPercent, &setup.hillCoverage};
    for (int i = 0; i < 3; ++i) {
        const auto text = digits(argv[i + 3]);
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *fields[i]);
        if (error != std::errc{} || end != text.data() + text.size()) {
            std::cerr << "Enter integers for the terrain settings.\n";
            return 1;
        }
    }
    if (!map_generator::IsValid(setup)) {
        const auto range = map_generator::WaterLimits(setup);
        std::cerr << "Check the terrain settings. Water " << range.minimum << '-' << range.maximum
                  << ", coast 0-100, hill coverage 0-100.\n";
        return 1;
    }
    const auto layout = map_generator::GenerateDefaultTerrain(setup);
    const auto heightmap = map_generator::MakeGameHeightmap(layout);
    if (!map_generator::WriteHeightmapDds(argv[1], heightmap)) {
        std::cerr << "Could not write the DDS. Use a new output path.\n";
        return 1;
    }
    std::cout << "Water estimate " << layout.waterPercent << "%\n"
              << "Coastal border estimate " << layout.coastPercent << "%\n"
              << "Hill coverage " << layout.hillCoveragePercent << "% of ordinary land\n";
}
