#include "map_setup.h"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace map_generator {
namespace {
constexpr std::string_view format = "comrade-map";
constexpr int formatVersion = 22;
constexpr std::string_view whitespace = " \t\r\n";
constexpr std::array customsKeys{"road", "roadRail", "largeRoadRail"};
constexpr std::array factionKeys{"west", "soviet"};

std::string_view Trim(std::string_view text)
{
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

using Members = std::vector<std::pair<std::string, std::string_view>>;

class JsonReader {
public:
    explicit JsonReader(std::string_view text) : rest(Trim(text)) {}

    bool Object(Members* members, int depth = 0)
    {
        if (!Take('{')) return false;
        if (Take('}')) return true;
        do {
            std::string key;
            if (!String(members ? &key : nullptr) || !Take(':')) return false;
            SkipSpace();
            const auto start = rest;
            if (!Value(depth + 1)) return false;
            if (members) {
                if (std::any_of(members->begin(), members->end(), [&key](const auto& entry) {
                    return entry.first == key;
                })) return false;
                members->emplace_back(std::move(key), start.substr(0, start.size() - rest.size()));
            }
        } while (Take(','));
        return Take('}');
    }

    bool String(std::string* result)
    {
        if (!Take('"')) return false;
        while (!rest.empty()) {
            const char ch = rest.front();
            rest.remove_prefix(1);
            if (ch == '"') return true;
            if (static_cast<unsigned char>(ch) < 32) return false;
            if (ch != '\\') {
                if (result) result->push_back(ch);
                continue;
            }
            if (rest.empty()) return false;
            const char escape = rest.front();
            rest.remove_prefix(1);
            constexpr std::string_view escapes = "\"\\/bfnrt";
            constexpr std::string_view values = "\"\\/\b\f\n\r\t";
            if (escape != 'u') {
                const auto index = escapes.find(escape);
                if (index == std::string_view::npos) return false;
                if (result) result->push_back(values[index]);
                continue;
            }
            if (rest.size() < 4) return false;
            unsigned code = 0;
            const auto end = rest.data() + 4;
            const auto [parsed, error] = std::from_chars(rest.data(), end, code, 16);
            if (parsed != end || error != std::errc{}) return false;
            if (result) {
                // This format uses ASCII field names, identifiers, and seed digits.
                if (code <= 127) result->push_back(static_cast<char>(code));
                else result->append("\\u").append(rest.substr(0, 4));
            }
            rest.remove_prefix(4);
        }
        return false;
    }

    bool Done() { SkipSpace(); return rest.empty(); }

private:
    std::string_view rest;

    void SkipSpace()
    {
        rest.remove_prefix(std::min(rest.find_first_not_of(whitespace), rest.size()));
    }

    bool Take(char token)
    {
        SkipSpace();
        if (rest.empty() || rest.front() != token) return false;
        rest.remove_prefix(1);
        return true;
    }

    bool Digits()
    {
        const auto count = std::min(rest.find_first_not_of("0123456789"), rest.size());
        rest.remove_prefix(count);
        return count != 0;
    }

    bool Value(int depth)
    {
        SkipSpace();
        if (depth > 8 || rest.empty()) return false;
        switch (rest.front()) {
        case '{':
            return Object(nullptr, depth);
        case '[':
            rest.remove_prefix(1);
            if (Take(']')) return true;
            do {
                if (!Value(depth + 1)) return false;
            } while (Take(','));
            return Take(']');
        case '"':
            return String(nullptr);
        default:
            for (const std::string_view literal : {"true", "false", "null"}) {
                if (rest.starts_with(literal)) {
                    rest.remove_prefix(literal.size());
                    return true;
                }
            }
            return Number();
        }
    }

    bool Number()
    {
        if (rest.starts_with('-')) rest.remove_prefix(1);
        if (rest.starts_with('0')) rest.remove_prefix(1);
        else if (!Digits()) return false;
        if (rest.starts_with('.')) {
            rest.remove_prefix(1);
            if (!Digits()) return false;
        }
        if (rest.starts_with('e') || rest.starts_with('E')) {
            rest.remove_prefix(1);
            if (rest.starts_with('+') || rest.starts_with('-')) rest.remove_prefix(1);
            return Digits();
        }
        return true;
    }
};

std::string_view Find(const Members& members, std::string_view name)
{
    const auto match = std::find_if(members.begin(), members.end(), [name](const auto& entry) {
        return entry.first == name;
    });
    return match == members.end() ? std::string_view{} : Trim(match->second);
}

bool Read(std::string_view text, Members& members)
{
    JsonReader reader(text);
    return reader.Object(&members) && reader.Done();
}

bool Read(std::string_view text, std::string& value)
{
    JsonReader reader(text);
    return reader.String(&value) && reader.Done();
}

bool Read(std::string_view text, bool& value)
{
    if (text == "true") value = true;
    else if (text == "false") value = false;
    else return false;
    return true;
}

template<class Number>
bool Read(std::string_view text, Number& value)
{
    if (text.empty()) return false;
    const auto last = text.data() + text.size();
    const auto [end, error] = std::from_chars(text.data(), last, value);
    return end == last && error == std::errc{};
}

template<class Value>
bool Field(const Members& members, std::string_view name, Value& value)
{
    return Read(Find(members, name), value);
}

bool ReadRelief(const Members& terrain, ReliefSettings& relief, int version)
{
    const auto readRidge = [](const Members& settings, std::string_view name, RidgeSettings& ridge) {
        Members fields;
        return Field(settings, name, fields) && fields.size() == 4 &&
               Field(fields, "height", ridge.height) && Field(fields, "widthKm", ridge.widthKm) &&
               Field(fields, "angle", ridge.angle) && Field(fields, "raisedDepositsOnly", ridge.raisedDepositsOnly);
    };
    Members fields;
    const std::size_t fieldCount = version >= 21 ? 14U : version >= 18 ? 13U : version >= 17 ? 12U : version >= 15 ? 11U : version >= 14 ? 9U : 7U;
    return Field(terrain, "relief", fields) && fields.size() == fieldCount &&
           readRidge(fields, "spine", relief.spine) && readRidge(fields, "basin", relief.basin) &&
           Field(fields, "plateaus", relief.plateaus) && Field(fields, "plateauHeight", relief.plateauHeight) &&
           Field(fields, "mesaRivers", relief.mesaRivers) && Field(fields, "valleyHeight", relief.valleyHeight) &&
           Field(fields, "valleySlope", relief.valleySlope) &&
           (version < 14 || (Field(fields, "ranges", relief.ranges) && Field(fields, "rangeHeight", relief.rangeHeight))) &&
           (version < 15 || (Field(fields, "rangeWidthKm", relief.rangeWidthKm) &&
                             Field(fields, "rangeLengthKm", relief.rangeLengthKm))) &&
           (version < 17 || Field(fields, "valleyWidthKm", relief.valleyWidthKm)) &&
           (version < 18 || Field(fields, "rangeRivers", relief.rangeRivers)) &&
           (version < 21 || Field(fields, "rangeDepositsOnly", relief.rangeDepositsOnly));
}

bool ReadTerrain(const Members& root, TerrainSetup& terrain, int version, int generatorVersion)
{
    Members fields;
    const std::size_t fieldCount = version >= 22 ? 12U : version >= 16 ? 11U : version >= 13 ? 10U : version >= 11 ? 9U : version >= 8 ? 8U :
                                   version >= 6 ? 7U : version >= 5 ? 6U : 5U;
    if (!Field(root, "terrain", fields) || fields.size() != fieldCount ||
        !Field(fields, "waterPercent", terrain.waterPercent) || !Field(fields, "coastPercent", terrain.coastPercent) ||
        (version >= 19 && generatorVersion >= hillFormationsVersion
             ? !Field(fields, "hillCoverage", terrain.hillCoverage)
             : !Field(fields, "hillCount", terrain.hillCount)) ||
        !Field(fields, "hillHeight", terrain.hillHeight) ||
        !Field(fields, "hillSlope", terrain.hillSlope) ||
        (version >= 16 && !Field(fields, "groundVariation", terrain.groundVariation)) ||
        (version >= 22 && !Field(fields, "groundBaseHeight", terrain.groundBaseHeight))) return false;
    if (version < 22) terrain.groundBaseHeight = 32;
    if (version < 6) terrain.beach.fixedAngle = 5.0f;
    if (version < 5) return true;

    std::string id;
    if (!Field(fields, "landscape", id)) return false;
    const auto preset = std::ranges::find(landscapePresets, id, &LandscapePreset::id);
    if (preset == landscapePresets.end()) return false;
    terrain.landscape = static_cast<Landscape>(preset - landscapePresets.begin());
    Members beach;
    if (version >= 6 &&
        (!Field(fields, "beach", beach) || beach.size() != 4 ||
         !Field(beach, "varied", terrain.beach.varied) || !Field(beach, "fixedAngle", terrain.beach.fixedAngle) ||
         !Field(beach, "minAngle", terrain.beach.minAngle) || !Field(beach, "maxAngle", terrain.beach.maxAngle))) {
        return false;
    }
    Members islands;
    if (version >= 8 &&
        !(Field(fields, "islands", islands) && islands.size() == (version >= 10 ? 5U : version >= 9 ? 4U : 3U) &&
         Field(islands, "count", terrain.islands.count) && Field(islands, "areaKm2", terrain.islands.areaKm2) &&
         Field(islands, "gapKm", terrain.islands.gapKm) &&
         (version < 9 || Field(islands, "minimumAreaKm2", terrain.islands.minimumAreaKm2)) &&
         (version < 10 || Field(islands, "borderConnections", terrain.islands.borderConnections)))) return false;
    Members shape;
    return (version < 13 || ReadRelief(fields, terrain.relief, version)) && (version < 11 ||
        (Field(fields, "shape", shape) && shape.size() == (version >= 20 ? 5U : version >= 12 ? 4U : 3U) &&
         Field(shape, "atollBridges", terrain.shape.atollBridges) && Field(shape, "deltaArms", terrain.shape.deltaArms) &&
         Field(shape, "rivers", terrain.shape.rivers) &&
         (version < 12 || Field(shape, "riftRiver", terrain.shape.riftRiver)) &&
         (version < 20 || Field(shape, "peninsulaIslands", terrain.shape.peninsulaIslands))));
}

bool ReadDeposits(const Members& root, DepositSetup& deposits, int version)
{
    const bool extended = version >= 2;
    const bool areaRange = version >= 3;
    const bool borderDistance = version >= 4;
    const bool hasDensity = version >= 7;
    const std::size_t fieldCount = (areaRange ? 7U : extended ? 6U : 4U) +
                                   (borderDistance ? 1U : 0U) + (hasDensity ? 1U : 0U);
    Members resources;
    if (!Field(root, "deposits", resources) || resources.size() != deposits.resources.size()) return false;
    for (std::size_t type = 0; type < deposits.resources.size(); ++type) {
        auto& deposit = deposits.resources[type];
        Members fields;
        if (!Field(resources, depositNames[type], fields) || fields.size() != fieldCount ||
            !Field(fields, "enabled", deposit.enabled) || !Field(fields, "richness", deposit.richness) ||
            !Field(fields, "spacingKm", deposit.spacingKm)) return false;
        if (areaRange) {
            if (!Field(fields, "minAreaKm2", deposit.minAreaKm2) ||
                !Field(fields, "maxAreaKm2", deposit.maxAreaKm2)) return false;
        } else {
            if (!Field(fields, "areaKm2", deposit.minAreaKm2)) return false;
            deposit.maxAreaKm2 = deposit.minAreaKm2;
        }
        if (extended) {
            std::string seed;
            if (!Field(fields, "count", deposit.count) || !Field(fields, "seed", seed) ||
                !ParseSeed(seed, deposit.seed)) return false;
        }
        if (borderDistance && !Field(fields, "borderDistanceKm", deposit.borderDistanceKm)) return false;
        if (hasDensity) {
            if (!Field(fields, "density", deposit.density)) return false;
        } else {
            deposit.density = DepositSettings::legacyDensity;
        }
    }
    Members steel;
    return !extended || (Field(root, "hardSteel", steel) && steel.size() == 2 &&
        Field(steel, "enabled", deposits.hardSteel) && Field(steel, "spacingKm", deposits.steelSpacingKm));
}

bool ReadCustoms(const Members& root, CustomsSetup& customs)
{
    Members fields;
    if (!Field(root, "customs", fields) || fields.size() != 4 || !Field(fields, "enabled", customs.enabled) ||
        !Field(fields, "spacingKm", customs.spacingKm)) return false;
    for (std::size_t faction = 0; faction < customs.counts.size(); ++faction) {
        Members counts;
        if (!Field(fields, factionKeys[faction], counts) || counts.size() != customsKeys.size()) return false;
        for (std::size_t type = 0; type < customsKeys.size(); ++type) {
            if (!Field(counts, customsKeys[type], customs.counts[faction][type])) return false;
        }
    }
    return true;
}

template<class Number>
std::string NumberText(Number value)
{
    char buffer[64];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (error != std::errc{}) throw std::runtime_error("The setup number could not be written.");
    return {buffer, end};
}

std::string Quoted(std::string_view value)
{
    // The writer supplies only fixed ASCII names or decimal digits.
    return std::string{"\""}.append(value).append("\"");
}

void AppendField(std::string& output, std::string_view name, std::string_view value)
{
    if (output.back() != '{') output.push_back(',');
    output.append(Quoted(name)).append(":").append(value);
}

std::string Object(std::initializer_list<std::pair<std::string_view, std::string_view>> fields)
{
    std::string result{"{"};
    for (const auto& [name, value] : fields) AppendField(result, name, value);
    result.push_back('}');
    return result;
}

std::string EncodeDeposits(const DepositSetup& deposits)
{
    std::string result{"{"};
    for (std::size_t type = 0; type < deposits.resources.size(); ++type) {
        const auto& deposit = deposits.resources[type];
        AppendField(result, depositNames[type], Object({{"enabled", deposit.enabled ? "true" : "false"},
            {"richness", NumberText(deposit.richness)}, {"minAreaKm2", NumberText(deposit.minAreaKm2)},
            {"maxAreaKm2", NumberText(deposit.maxAreaKm2)},
            {"spacingKm", NumberText(deposit.spacingKm)}, {"count", NumberText(deposit.count)},
            {"seed", Quoted(NumberText(deposit.seed))}, {"borderDistanceKm", NumberText(deposit.borderDistanceKm)},
            {"density", NumberText(deposit.density)}}));
    }
    result.push_back('}');
    return result;
}

std::string EncodeCounts(const CustomsCounts::value_type& counts)
{
    std::string result{"{"};
    for (std::size_t type = 0; type < counts.size(); ++type) {
        AppendField(result, customsKeys[type], NumberText(counts[type]));
    }
    result.push_back('}');
    return result;
}

std::string EncodeTerrain(const TerrainSetup& terrain)
{
    std::string result{"{"};
    AppendField(result, "waterPercent", NumberText(terrain.waterPercent));
    AppendField(result, "coastPercent", NumberText(terrain.coastPercent));
    if (terrain.generatorVersion >= hillFormationsVersion) {
        AppendField(result, "hillCoverage", NumberText(terrain.hillCoverage));
    } else {
        AppendField(result, "hillCount", NumberText(terrain.hillCount));
    }
    AppendField(result, "hillHeight", NumberText(terrain.hillHeight));
    AppendField(result, "hillSlope", NumberText(terrain.hillSlope));
    AppendField(result, "groundVariation", NumberText(terrain.groundVariation));
    AppendField(result, "groundBaseHeight", NumberText(terrain.groundBaseHeight));
    AppendField(result, "landscape", Quoted(landscapePresets[static_cast<std::size_t>(terrain.landscape)].id));
    AppendField(result, "beach", Object({{"varied", terrain.beach.varied ? "true" : "false"},
        {"fixedAngle", NumberText(terrain.beach.fixedAngle)}, {"minAngle", NumberText(terrain.beach.minAngle)},
        {"maxAngle", NumberText(terrain.beach.maxAngle)}}));
    AppendField(result, "islands", Object({{"count", NumberText(terrain.islands.count)},
        {"areaKm2", NumberText(terrain.islands.areaKm2)}, {"gapKm", NumberText(terrain.islands.gapKm)},
        {"minimumAreaKm2", NumberText(terrain.islands.minimumAreaKm2)},
        {"borderConnections", NumberText(terrain.islands.borderConnections)}}));
    AppendField(result, "shape", Object({{"atollBridges", NumberText(terrain.shape.atollBridges)},
        {"deltaArms", NumberText(terrain.shape.deltaArms)}, {"rivers", NumberText(terrain.shape.rivers)},
        {"riftRiver", terrain.shape.riftRiver ? "true" : "false"},
        {"peninsulaIslands", NumberText(terrain.shape.peninsulaIslands)}}));
    const auto& relief = terrain.relief;
    const auto encodeRidge = [](const RidgeSettings& ridge) {
        return Object({{"height", NumberText(ridge.height)}, {"widthKm", NumberText(ridge.widthKm)},
            {"angle", NumberText(ridge.angle)}, {"raisedDepositsOnly", ridge.raisedDepositsOnly ? "true" : "false"}});
    };
    AppendField(result, "relief", Object({{"spine", encodeRidge(relief.spine)}, {"basin", encodeRidge(relief.basin)},
        {"plateaus", NumberText(relief.plateaus)}, {"plateauHeight", NumberText(relief.plateauHeight)},
        {"mesaRivers", NumberText(relief.mesaRivers)}, {"valleyHeight", NumberText(relief.valleyHeight)},
        {"valleySlope", NumberText(relief.valleySlope)}, {"ranges", NumberText(relief.ranges)},
        {"rangeHeight", NumberText(relief.rangeHeight)}, {"rangeWidthKm", NumberText(relief.rangeWidthKm)},
        {"rangeLengthKm", NumberText(relief.rangeLengthKm)}, {"valleyWidthKm", NumberText(relief.valleyWidthKm)},
        {"rangeRivers", NumberText(relief.rangeRivers)},
        {"rangeDepositsOnly", relief.rangeDepositsOnly ? "true" : "false"}}));
    result.push_back('}');
    return result;
}
}

bool IsValid(const MapSettings& settings)
{
    return BiomeIndex(settings.biome) < biomes.size() && IsValid(settings.setup) && IsValid(settings.deposits) &&
        settings.customs.spacingKm >= 0.0f && settings.customs.spacingKm <= 6.0f &&
        std::all_of(settings.customs.counts.begin(), settings.customs.counts.end(), [](const auto& counts) {
            return std::all_of(counts.begin(), counts.end(), [](int count) {
                return count >= 0 && count <= CustomsSetup::maxCount;
            });
        });
}

bool ParseSharedSeed(std::string_view text, std::uint64_t& seed)
{
    return ParseSeed(Trim(text), seed);
}

std::string EncodeSetup(const MapSettings& settings)
{
    if (!IsValid(settings)) throw std::invalid_argument("The map setup is invalid.");
    const auto& terrain = settings.setup;
    const auto& customs = settings.customs;
    const auto& biome = biomes[BiomeIndex(settings.biome)];
    return Object({
        {"format", Quoted(format)}, {"formatVersion", NumberText(formatVersion)},
        {"generatorVersion", NumberText(terrain.generatorVersion)}, {"mapData", Quoted(biome.mapData)},
        {"biome", Quoted(biome.id)},
        {"seed", Quoted(NumberText(terrain.seed))},
        {"terrain", EncodeTerrain(terrain)},
        {"deposits", EncodeDeposits(settings.deposits)},
        {"hardSteel", Object({{"enabled", settings.deposits.hardSteel ? "true" : "false"},
            {"spacingKm", NumberText(settings.deposits.steelSpacingKm)}})},
        {"customs", Object({{"enabled", customs.enabled ? "true" : "false"}, {"spacingKm", NumberText(customs.spacingKm)},
            {factionKeys[0], EncodeCounts(customs.counts[0])}, {factionKeys[1], EncodeCounts(customs.counts[1])}})}
    });
}

SetupError DecodeSetup(std::string_view text, MapSettings& settings, bool* limitsAdjusted)
{
    Members root;
    if (text.size() > maxSetupSize || !Read(text, root)) return SetupError::Malformed;
    std::string identifier;
    int version = 0;
    if (!Field(root, "format", identifier)) return SetupError::Malformed;
    if (identifier != format) return SetupError::Format;
    int versionOfFormat = 0;
    if (!Field(root, "formatVersion", versionOfFormat)) return SetupError::Malformed;
    if (versionOfFormat < 1 || versionOfFormat > formatVersion) return SetupError::FormatVersion;
    if (!Field(root, "generatorVersion", version)) return SetupError::Malformed;
    if (version < 1 || version > latestGeneratorVersion) return SetupError::GeneratorVersion;
    identifier.clear();
    if (!Field(root, "biome", identifier)) return SetupError::Malformed;
    const auto biome = std::find_if(biomes.begin(), biomes.end(), [&identifier](const auto& info) {
        return info.id == identifier;
    });
    if (biome == biomes.end()) return SetupError::Biome;
    identifier.clear();
    if (!Field(root, "mapData", identifier)) return SetupError::Malformed;
    if (identifier != biome->mapData) return SetupError::MapData;

    MapSettings decoded;
    decoded.setup.generatorVersion = version;
    decoded.biome = static_cast<Biome>(biome - biomes.begin());
    std::string seed;
    if (!Field(root, "seed", seed) || !ParseSeed(seed, decoded.setup.seed)) return SetupError::Seed;
    const bool extended = versionOfFormat >= 2;
    if (root.size() != (extended ? 10U : 9U) || !ReadTerrain(root, decoded.setup, versionOfFormat, version) ||
        !ReadDeposits(root, decoded.deposits, versionOfFormat) ||
        !ReadCustoms(root, decoded.customs)) return SetupError::Malformed;

    constexpr float previousMinBeachAngle = 0.5f;
    constexpr float previousMaxArea = 4.0f;
    constexpr float previousMaxIslandArea = 64.0f;
    constexpr int previousMaxCount = 32;
    auto& beach = decoded.setup.beach;
    if (beach.fixedAngle < previousMinBeachAngle || beach.minAngle < previousMinBeachAngle ||
        beach.minAngle > beach.maxAngle) return SetupError::Settings;
    const auto originalBeach = beach;
    beach.fixedAngle = std::max(beach.fixedAngle, BeachSettings::minAllowedAngle);
    beach.minAngle = std::max(beach.minAngle, BeachSettings::minAllowedAngle);
    beach.maxAngle = std::max(beach.maxAngle, BeachSettings::minAllowedAngle);
    bool adjusted = beach != originalBeach;

    auto& islands = decoded.setup.islands;
    if (islands.areaKm2 > previousMaxIslandArea || islands.minimumAreaKm2 > previousMaxIslandArea ||
        (islands.areaKm2 > 0.0f && islands.minimumAreaKm2 > islands.areaKm2)) {
        return SetupError::Settings;
    }
    if (islands.areaKm2 > IslandSettings::maxAreaKm2 || islands.minimumAreaKm2 > IslandSettings::maxAreaKm2) {
        islands.areaKm2 = std::min(islands.areaKm2, IslandSettings::maxAreaKm2);
        islands.minimumAreaKm2 = std::min(islands.minimumAreaKm2, IslandSettings::maxAreaKm2);
        adjusted = true;
    }

    for (auto& resource : decoded.deposits.resources) {
        if (resource.count < 0 || resource.count > previousMaxCount) return SetupError::Settings;
        if (resource.count < DepositSettings::minCount || resource.count > DepositSettings::maxCount) {
            if (resource.count == 0) resource.enabled = false;
            resource.count = std::clamp(resource.count, DepositSettings::minCount, DepositSettings::maxCount);
            adjusted = true;
        }
        if (resource.maxAreaKm2 <= DepositSettings::maxAllowedArea) continue;
        if (resource.maxAreaKm2 > previousMaxArea || resource.minAreaKm2 > resource.maxAreaKm2) {
            return SetupError::Settings;
        }
        resource.minAreaKm2 = std::min(resource.minAreaKm2, DepositSettings::maxAllowedArea);
        resource.maxAreaKm2 = DepositSettings::maxAllowedArea;
        adjusted = true;
    }
    if (!IsValid(decoded)) return SetupError::Settings;
    settings = decoded;
    if (limitsAdjusted) *limitsAdjusted = adjusted;
    return SetupError::None;
}
}
