#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>

#include "default_terrain.h"
#include "deposits.h"
#include "heightmap_dds.h"
#include "tesmio_api.h"
#include "test_map_handoff.h"

namespace test_map_handoff {
namespace {
using Action = void (*)(void*);
using Pause = decltype(&Sleep);
using GetTexture = void* (*)(void*);
using GetInt = int (*)(void*);
using GetFloat = float (*)(void*);
using SetSample = void (*)(void*, int, int, float);
using GetColor = unsigned long (*)(void*, int, int);
using SetColor = void (*)(void*, int, int, unsigned long);
using PlaceBuilding = void (*)(void*, const void*, bool, bool, std::uintptr_t, int, bool, bool);
using FindTool = const void* (*)(void*, const char*);
using map_generator::CustomsPlan;
using map_generator::Biome;
using map_generator::BiomeIndex;
using map_generator::biomes;
using map_generator::HeightmapDds;
using map_generator::ResourceMaps;
using map_generator::GravelMask;
enum class LaunchIssue { None, Start, WrongBiome, InitialBuildings, Terrain, Deposits, Gravel, Customs };

struct GeneratedMap {
    Biome biome;
    HeightmapDds heightmap;
    ResourceMaps resources;
    GravelMask gravel;
    CustomsPlan customs;
};

constexpr char engineName[] = "C3DDLL64.dll";
constexpr char kernelName[] = "KERNEL32.dll";
constexpr char clockLibrary[] = "api-ms-win-crt-time-l1-1-0.dll";
constexpr char collisionSymbol[] = "?RegenerateCollisionDataSoviet@C3D_TERRAIN@@QEAAXXZ";

template <std::size_t Size>
struct CodeSite {
    std::size_t rva;
    unsigned char bytes[Size];

    bool Matches(const TsmHost& services) const
    {
        return std::memcmp(services.exeBase + rva, bytes, Size) == 0;
    }

    const unsigned char* After(const TsmHost& services) const
    {
        return services.exeBase + rva + Size;
    }
};

struct HandoffTargets {
    CodeSite<5> newGame;
    CodeSite<6> terrainPause;
    CodeSite<6> resourcesPause;
    CodeSite<5> resourceGeneration;
    CodeSite<6> treesPause;
    CodeSite<6> citiesPause;
    CodeSite<6> buildingsPause;
    CodeSite<6> collision;
    CodeSite<13> dlcBiomeGate;
    // The stock menu reads this flag after the game checks DLC availability through Steam.
    std::size_t dlcBiomeEnabledRva;
    std::size_t mapNameRva;
    std::size_t defaultHeightScaleRva;
    std::size_t defaultHeightOffsetRva;
    std::size_t getTerrainHeightRva;
    std::size_t getTerrainPositionRva;
    std::size_t getWaterHeightRva;
    std::size_t textureVtableRva;
    std::size_t gameObjectRva;
    std::size_t terrainOffset;
    std::size_t waterOffset;
    std::size_t resourceMapOffset;
    std::size_t resourceMap2Offset;
    CodeSite<6> borderPlacementEnd;
    std::size_t clockSlotRva;
    CodeSite<21> placeBuilding;
    CodeSite<15> findTool;
    CodeSite<14> prepareTool;
    CodeSite<13> placePower;
    CodeSite<5> borderCalls[4];
    std::size_t worldRva;
    std::size_t initialBuildingsRva;
    std::size_t cityGenerationModeOffset;
    std::size_t placementOriginOffset;
    std::size_t placementAngleOffset;
    std::size_t selectedToolOffset;
    std::size_t placementStatusOffset;
    std::size_t buildingsRva;
    std::size_t categoryOffset;
};

constexpr HandoffTargets handoff11113{
    .newGame = {0x437CB7, {0xE8, 0x64, 0xFC, 0xE0, 0xFF}},
    .terrainPause = {0x437C9C, {0xFF, 0x15, 0x3E, 0x5B, 0x43, 0x00}},
    .resourcesPause = {0x437CD2, {0xFF, 0x15, 0x08, 0x5B, 0x43, 0x00}},
    .resourceGeneration = {0x437CD8, {0xE8, 0xB3, 0x4C, 0xE1, 0xFF}},
    .treesPause = {0x437CF3, {0xFF, 0x15, 0xE7, 0x5A, 0x43, 0x00}},
    .citiesPause = {0x437D2E, {0xFF, 0x15, 0xAC, 0x5A, 0x43, 0x00}},
    .buildingsPause = {0x437D61, {0xFF, 0x15, 0x79, 0x5A, 0x43, 0x00}},
    .collision = {0x24C4FD, {0xFF, 0x15, 0xC5, 0x0B, 0x62, 0x00}},
    .dlcBiomeGate = {0x28127F, {0x80, 0x3D, 0xAB, 0x55, 0x71, 0x00, 0x00, 0x75, 0x41, 0x45, 0x85, 0xFF, 0x74}},
    .dlcBiomeEnabledRva = 0x996831,
    .mapNameRva = 0x9962B0,
    .defaultHeightScaleRva = 0x90AFAC,
    .defaultHeightOffsetRva = 0x90B61C,
    .getTerrainHeightRva = 0xF8E30,
    .getTerrainPositionRva = 0xF8D00,
    .getWaterHeightRva = 0xC3CF0,
    .textureVtableRva = 0x187BF0,
    .gameObjectRva = 0x9941F0,
    .terrainOffset = 0xED8,
    .waterOffset = 0xF38,
    .resourceMapOffset = 0xF00,
    .resourceMap2Offset = 0xF08,
    .borderPlacementEnd = {0x4E9036, {0xFF, 0x15, 0x4C, 0x50, 0x38, 0x00}},
    .clockSlotRva = 0x86E088,
    .placeBuilding = {0x2BAD60, {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
                               0x48, 0x8D, 0xAC, 0x24, 0xD8, 0x53, 0xFF, 0xFF}},
    .findTool = {0x3AAA0, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89, 0x7C, 0x24, 0x18}},
    .prepareTool = {0x2B9360, {0x40, 0x55, 0x41, 0x55, 0x41, 0x56, 0x48, 0x8D, 0xAC, 0x24, 0x40, 0xFA, 0xFF, 0xFF}},
    .placePower = {0x4E4C40, {0x48, 0x89, 0x5C, 0x24, 0x18, 0x56, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00}},
    .borderCalls = {
        {0x4E7EC6, {0xE8, 0x95, 0x2E, 0xDD, 0xFF}},
        {0x4E84B6, {0xE8, 0xA5, 0x28, 0xDD, 0xFF}},
        {0x4E89C6, {0xE8, 0x95, 0x23, 0xDD, 0xFF}},
        {0x4E8E98, {0xE8, 0xC3, 0x1E, 0xDD, 0xFF}},
    },
    .worldRva = 0x9D4F10,
    .initialBuildingsRva = 0x9E8E68,
    .cityGenerationModeOffset = 0xB00,
    .placementOriginOffset = 0xF6C,
    .placementAngleOffset = 0xF94,
    .selectedToolOffset = 0xD428,
    .placementStatusOffset = 0x11A10,
    .buildingsRva = 0x9E6A18,
    .categoryOffset = 0x360,
};

constexpr HandoffTargets handoff1209{
    .newGame = {0x45C383, {0xE8, 0x08, 0x67, 0xE0, 0xFF}},
    .terrainPause = {0x45C368, {0xFF, 0x15, 0xAA, 0x64, 0x45, 0x00}},
    .resourcesPause = {0x45C39E, {0xFF, 0x15, 0x74, 0x64, 0x45, 0x00}},
    .resourceGeneration = {0x45C3A4, {0xE8, 0x57, 0xB7, 0xE0, 0xFF}},
    .treesPause = {0x45C3BF, {0xFF, 0x15, 0x53, 0x64, 0x45, 0x00}},
    .citiesPause = {0x45C3FA, {0xFF, 0x15, 0x18, 0x64, 0x45, 0x00}},
    .buildingsPause = {0x45C42D, {0xFF, 0x15, 0xE5, 0x63, 0x45, 0x00}},
    .collision = {0x26766D, {0xFF, 0x15, 0x9D, 0xAA, 0x64, 0x00}},
    .dlcBiomeGate = {0x29C99F, {0x80, 0x3D, 0x93, 0x3E, 0x74, 0x00, 0x00, 0x75, 0x41, 0x45, 0x85, 0xFF, 0x74}},
    .dlcBiomeEnabledRva = 0x9E0839,
    .mapNameRva = 0x9DECA0,
    .defaultHeightScaleRva = 0x95259C,
    .defaultHeightOffsetRva = 0x952C54,
    .getTerrainHeightRva = 0xF9960,
    .getTerrainPositionRva = 0xF9830,
    .getWaterHeightRva = 0xC4260,
    .textureVtableRva = 0x188C58,
    .gameObjectRva = 0x9DDC88,
    .terrainOffset = 0xF78,
    .waterOffset = 0xFD8,
    .resourceMapOffset = 0xFA0,
    .resourceMap2Offset = 0xFA8,
    .borderPlacementEnd = {0x50F696, {0xFF, 0x15, 0x34, 0x3A, 0x3A, 0x00}},
    .clockSlotRva = 0x8B30D0,
    .placeBuilding = {0x2D77C0, {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
                               0x48, 0x8D, 0xAC, 0x24, 0x88, 0x53, 0xFF, 0xFF}},
    .findTool = {0x3D8D0, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89, 0x7C, 0x24, 0x18}},
    .prepareTool = {0x2D5CC0, {0x40, 0x55, 0x56, 0x41, 0x55, 0x48, 0x8D, 0xAC, 0x24, 0x40, 0xFA, 0xFF, 0xFF, 0x48}},
    .placePower = {0x50B290, {0x48, 0x89, 0x5C, 0x24, 0x18, 0x56, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00}},
    .borderCalls = {
        {0x50E526, {0xE8, 0x95, 0x92, 0xDC, 0xFF}},
        {0x50EB16, {0xE8, 0xA5, 0x8C, 0xDC, 0xFF}},
        {0x50F026, {0xE8, 0x95, 0x87, 0xDC, 0xFF}},
        {0x50F4F8, {0xE8, 0xC3, 0x82, 0xDC, 0xFF}},
    },
    .worldRva = 0xA1EF20,
    .initialBuildingsRva = 0xA32F30,
    .cityGenerationModeOffset = 0xB28,
    .placementOriginOffset = 0xF9C,
    .placementAngleOffset = 0xFC4,
    .selectedToolOffset = 0xD4C8,
    .placementStatusOffset = 0x11AB0,
    .buildingsRva = 0xA30AD8,
    .categoryOffset = 0x368,
};

const HandoffTargets* targets = &handoff11113;

struct Position { float x, y, z; };
using GetTerrainPosition = Position* (*)(void*, Position*);
using PlacePowerConnection = bool (*)(void*, const Position*, float, const char*, bool, bool);
struct BuildingRange { std::uintptr_t begin, end; };
constexpr int resourceMapSize = map_generator::resourceMapSize;
constexpr int gravelMaskSize = map_generator::gravelMaskSize;
constexpr int referenceColumn = 256;
constexpr int referenceRow = 675;
constexpr int referenceOuter = 24;
constexpr int referenceInner = 12;
constexpr unsigned long referenceOuterRichness = 96;
constexpr unsigned long referenceInnerRichness = 192;
constexpr unsigned long coalMask = 0x000000FF;

const TsmHost* host = nullptr;
bool customsProbeAvailable = false;
bool customPlacementAvailable = false;
thread_local bool customsProbeActive = false;
thread_local bool replaceLandCustoms = false;
thread_local bool builtCustomsBeforeLinks = false;
thread_local unsigned skippedLandCustoms = 0;
thread_local CustomsPlan pendingCustoms;
thread_local std::array<const void*, map_generator::customsTypes.size()> customsTools{};
thread_local unsigned placementCalls = 0;
thread_local unsigned customsCalls = 0;
thread_local unsigned unreadablePlacementTypes = 0;
Pause originalPause = nullptr;
decltype(&std::clock) originalClock = nullptr;
Action originalCollision = nullptr;
PlaceBuilding originalPlaceBuilding = nullptr;
GetColor getColor = nullptr;
SetColor setColor = nullptr;
bool referenceDepositAvailable = false;
bool generatedDepositsAvailable = false;
std::array<bool, biomes.size()> biomeFiles{};
GetTexture getTexture = nullptr;
GetTexture getMaskTexture = nullptr;
GetInt getWidth = nullptr;
GetInt getHeight = nullptr;
GetInt getFormat = nullptr;
GetInt getTerrainType = nullptr;
GetFloat getTerrainHeight = nullptr;
GetFloat getWaterHeight = nullptr;
GetTerrainPosition getTerrainPosition = nullptr;
Action openTexture = nullptr;
Action closeTexture = nullptr;
SetSample setSample = nullptr;
std::mutex requestMutex;
std::unique_ptr<GeneratedMap> request;
std::atomic<bool> armed = false;
std::atomic<Biome> armedBiome = Biome::Default;
std::atomic<LaunchIssue> launchIssue = LaunchIssue::None;
bool installed = false;
thread_local std::unique_ptr<GeneratedMap> activeMap;
thread_local GravelMask pendingGravel;
thread_local bool applied = false;

template <typename Function>
bool Bind(Function& target, const char* symbol, std::size_t rva)
{
    const auto engine = static_cast<HMODULE>(host->engineModule);
    target = reinterpret_cast<Function>(reinterpret_cast<std::uintptr_t>(GetProcAddress(engine, symbol)));
    return reinterpret_cast<std::uintptr_t>(target) == reinterpret_cast<std::uintptr_t>(engine) + rva;
}

void RecordLaunchIssue(LaunchIssue issue)
{
    auto previous = LaunchIssue::None;
    launchIssue.compare_exchange_strong(previous, issue);
}

template<class T>
bool ReadGameData(std::uintptr_t address, T& value)
{
    const auto* bytes = reinterpret_cast<const void*>(address);
    if (!address || !host->readablePtr(bytes, sizeof(value))) return false;
    std::memcpy(&value, bytes, sizeof(value));
    return true;
}

bool CheckTerrain(void* terrain, Biome biome)
{
    std::uintptr_t game = 0;
    void* water = nullptr;
    if (!terrain || !host->readablePtr(terrain, 0x8F0) ||
        !ReadGameData(reinterpret_cast<std::uintptr_t>(host->exeBase + targets->gameObjectRva), game) || !game ||
        !ReadGameData(game + targets->waterOffset, water) || !water || !host->readablePtr(water, 0x600)) return false;

    Position origin{};
    getTerrainPosition(terrain, &origin);
    const int type = getTerrainType(terrain);
    const float scale = getTerrainHeight(terrain);
    const float level = getWaterHeight(water);
    host->log("advanced-map-generator stock biome %s: terrain type %d, height scale %.2f m, offset %.2f m, water level %.2f m.",
              biomes[BiomeIndex(biome)].name, type, scale, origin.y, level);
    return type == static_cast<int>(biome) &&
        std::abs(scale - map_generator::TerrainLayout::gameHeightScale) < 0.01f &&
        std::abs(origin.y - map_generator::TerrainLayout::gameHeightOffset) < 0.01f &&
        std::abs(level) < 0.05f;
}

void FindBiomeFiles()
{
    if (!targets->dlcBiomeGate.Matches(*host)) return;
    wchar_t executable[MAX_PATH];
    const auto length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    if (!length || length >= MAX_PATH) return;
    const auto media = std::filesystem::path(executable).parent_path() / "media_soviet";
    for (std::size_t index = 1; index < biomes.size(); ++index) {
        const auto folder = media / biomes[index].stockMap;
        std::error_code error;
        biomeFiles[index] = std::filesystem::is_regular_file(folder / "script.ini", error) &&
            std::filesystem::is_regular_file(folder / "material.mtl", error) &&
            std::filesystem::is_regular_file(folder / "heightmap.dds", error);
    }
}

bool CopyHeightmap(void* terrain, const HeightmapDds& image)
{
    constexpr int r32fTerrainFormat = 0x79;
    constexpr int size = HeightmapDds::size;
    constexpr std::size_t openSlot = 0x80 / sizeof(void*);
    constexpr std::size_t closeSlot = 0x90 / sizeof(void*);
    constexpr std::size_t setSlot = 0xC0 / sizeof(void*);
    constexpr std::size_t mappedDataOffset = 0x158;
    constexpr std::size_t rowPitchOffset = 0x160;

    if (!terrain || !host->readablePtr(terrain, 0x218) || getWidth(terrain) != size || getHeight(terrain) != size) {
        host->log("advanced-map-generator expected a 2048 x 2048 terrain.");
        return false;
    }
    auto* texture = static_cast<unsigned char*>(getTexture(terrain));
    if (!texture || !host->readablePtr(texture, rowPitchOffset + sizeof(unsigned)) ||
        getFormat(texture) != r32fTerrainFormat) {
        host->log("advanced-map-generator expected an R32F terrain texture.");
        return false;
    }
    auto** table = *reinterpret_cast<void***>(texture);
    if (!host->readablePtr(table, (setSlot + 1) * sizeof(void*)) ||
        table[openSlot] != reinterpret_cast<void*>(openTexture) ||
        table[closeSlot] != reinterpret_cast<void*>(closeTexture) ||
        table[setSlot] != reinterpret_cast<void*>(setSample)) {
        host->log("advanced-map-generator terrain texture function check failed.");
        return false;
    }

    openTexture(texture);
    const auto* pixels = *reinterpret_cast<void* const*>(texture + mappedDataOffset);
    const auto pitch = *reinterpret_cast<const unsigned*>(texture + rowPitchOffset);
    const bool mapped = pixels && pitch >= size * sizeof(float) && pitch % sizeof(float) == 0 &&
        pitch <= 65536 && host->readablePtr(pixels, static_cast<std::size_t>(pitch) * (size - 1) + size * sizeof(float));
    if (mapped) {
        for (int row = 0; row < size; ++row) {
            for (int column = 0; column < size; ++column) {
                setSample(texture, column, row, image.samples[static_cast<std::size_t>(row) * size + column]);
            }
        }
    }
    if (pixels) {
        closeTexture(texture);
    }
    if (!mapped) {
        host->log("advanced-map-generator could not map the terrain texture. Row pitch %u bytes.", pitch);
    }
    return mapped;
}

void RebuildCollision(void* terrain)
{
    if (activeMap && !applied && _ReturnAddress() == targets->collision.After(*host)) {
        applied = CheckTerrain(terrain, activeMap->biome) && CopyHeightmap(terrain, activeMap->heightmap);
        if (applied) {
            host->log("advanced-map-generator applied the test heightmap before the stock collision rebuild.");
        }
    }
    originalCollision(terrain);
}


bool ReferenceSiteIsFlat(const HeightmapDds& image)
{
    // Check one additional resource texel around the patch for interpolation.
    constexpr int scale = HeightmapDds::size / resourceMapSize;
    constexpr int extent = referenceOuter + 1;
    const float level = image.samples[referenceRow * scale * HeightmapDds::size + referenceColumn * scale];
    const float elevation = level * map_generator::TerrainLayout::gameHeightScale +
                            map_generator::TerrainLayout::gameHeightOffset;
    if (!std::isfinite(elevation) || elevation < 1.0f) return false;
    for (int row = (referenceRow - extent) * scale; row <= (referenceRow + extent) * scale; ++row) {
        for (int column = (referenceColumn - extent) * scale; column <= (referenceColumn + extent) * scale; ++column) {
            const float difference = image.samples[row * HeightmapDds::size + column] - level;
            if (!std::isfinite(difference) || std::abs(difference) > 0.001f) return false;
        }
    }
    return true;
}

bool CheckColorTexture(void* texture, int size)
{
    constexpr std::size_t textureWidthOffset = 0x14;
    constexpr std::size_t textureHeightOffset = 0x18;
    constexpr std::size_t openSlot = 0x80 / sizeof(void*);
    constexpr std::size_t closeSlot = 0x90 / sizeof(void*);
    constexpr std::size_t setSlot = 0xB8 / sizeof(void*);
    const auto resource = reinterpret_cast<std::uintptr_t>(texture);
    const auto* expectedTable = static_cast<const unsigned char*>(host->engineModule) + targets->textureVtableRva;
    void** table = nullptr;
    int width = 0;
    int height = 0;
    // TesmioLoader's texel probe replaces the virtual getter. Readback calls the verified engine export directly.
    return resource && ReadGameData(resource + textureWidthOffset, width) && width == size &&
        ReadGameData(resource + textureHeightOffset, height) && height == size &&
        ReadGameData(resource, table) && table == static_cast<const void*>(expectedTable) &&
        host->readablePtr(table, (setSlot + 1) * sizeof(void*)) &&
        table[openSlot] == reinterpret_cast<void*>(openTexture) &&
        table[closeSlot] == reinterpret_cast<void*>(closeTexture) &&
        table[setSlot] == reinterpret_cast<void*>(setColor);
}

bool OpenColorTexture(void* texture, int size)
{
    constexpr std::size_t mappedDataOffset = 0x158;
    constexpr std::size_t rowPitchOffset = 0x160;
    const auto rowSize = static_cast<unsigned>(size * sizeof(unsigned long));

    const auto resource = reinterpret_cast<std::uintptr_t>(texture);
    openTexture(texture);
    void* pixels = nullptr;
    unsigned pitch = 0;
    if (!ReadGameData(resource + mappedDataOffset, pixels) || !pixels) return false;
    if (!ReadGameData(resource + rowPitchOffset, pitch) || pitch < rowSize ||
        pitch > 65536 || pitch % sizeof(unsigned long) ||
        !host->readablePtr(pixels, static_cast<std::size_t>(pitch) * (size - 1) + rowSize)) {
        closeTexture(texture);
        return false;
    }
    return true;
}

bool WriteReferenceDeposit(void* texture)
{
    for (int row = 0; row < resourceMapSize; ++row) {
        for (int column = 0; column < resourceMapSize; ++column) {
            const int distance = std::max(std::abs(row - referenceRow), std::abs(column - referenceColumn));
            unsigned long richness = 0;
            if (distance <= referenceOuter) {
                richness = distance <= referenceInner ? referenceInnerRichness : referenceOuterRichness;
            }
            const auto previous = getColor(texture, column, row);
            const auto color = (previous & ~coalMask) | richness;
            if (color != previous) setColor(texture, column, row, color);
        }
    }
    const auto center = getColor(texture, referenceColumn, referenceRow) & coalMask;
    const auto band = getColor(texture, referenceColumn + referenceOuter, referenceRow) & coalMask;
    const auto outside = getColor(texture, referenceColumn + referenceOuter + 1, referenceRow) & coalMask;
    host->log("advanced-map-generator reference coal at texel (%d, %d): center=%lu, band=%lu, outside=%lu.",
              referenceColumn, referenceRow, center, band, outside);
    return center == referenceInnerRichness && band == referenceOuterRichness && outside == 0;
}

template<class Pixel>
bool WriteDepositTexture(void* texture, const std::vector<Pixel>& values, int size,
                         unsigned long mask, std::uint64_t& checksum)
{
    bool verified = true;
    checksum = 14695981039346656037ULL;
    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column) {
            const auto expected = static_cast<unsigned long>(values[row * size + column]);
            const auto previous = getColor(texture, column, row);
            const auto color = (previous & ~mask) | expected;
            if (color != previous) setColor(texture, column, row, color);
            const auto actual = getColor(texture, column, row);
            verified &= actual == color;
            checksum = (checksum ^ (actual & mask)) * 1099511628211ULL;
        }
    }
    closeTexture(texture);
    return verified;
}

bool WriteDeposits(const ResourceMaps& maps)
{
    std::uintptr_t game = 0;
    if (!ReadGameData(reinterpret_cast<std::uintptr_t>(host->exeBase + targets->gameObjectRva), game) || !game) return false;

    void* first = nullptr;
    void* second = nullptr;
    if (!ReadGameData(game + targets->resourceMapOffset, first) || !CheckColorTexture(first, resourceMapSize)) return false;
    if (!referenceDepositAvailable && (!ReadGameData(game + targets->resourceMap2Offset, second) ||
        second == first || !CheckColorTexture(second, resourceMapSize))) return false;
    if (!OpenColorTexture(first, resourceMapSize)) return false;
    if (referenceDepositAvailable) {
        const auto written = WriteReferenceDeposit(first);
        closeTexture(first);
        return written;
    }
    // Validate both writable maps before updating either one.
    if (!OpenColorTexture(second, resourceMapSize)) {
        closeTexture(first);
        return false;
    }

    void* textures[] = {first, second};
    bool verified = true;
    for (std::size_t index = 0; index < maps.size(); ++index) {
        auto* texture = textures[index];
        const auto mask = static_cast<unsigned long>(map_generator::depositMasks[index]);
        std::uint64_t checksum = 0;
        verified &= WriteDepositTexture(texture, maps[index], resourceMapSize, mask, checksum);
        host->log("advanced-map-generator deposit texture %zu checksum %016llx.", index + 1,
                  static_cast<unsigned long long>(checksum));
    }
    return verified;
}

bool WriteGravel(const GravelMask& mask)
{
    constexpr std::size_t maskTextureOffset = 0x158;
    constexpr unsigned long gravelComponentMask = 0xFF;
    std::uintptr_t game = 0;
    std::uintptr_t terrain = 0;
    if (!ReadGameData(reinterpret_cast<std::uintptr_t>(host->exeBase + targets->gameObjectRva), game) || !game ||
        !ReadGameData(game + targets->terrainOffset, terrain) || !terrain ||
        !host->readablePtr(reinterpret_cast<void*>(terrain), maskTextureOffset + sizeof(void*))) return false;

    auto* texture = getMaskTexture(reinterpret_cast<void*>(terrain));
    if (!CheckColorTexture(texture, gravelMaskSize) || !OpenColorTexture(texture, gravelMaskSize)) return false;
    std::uint64_t checksum = 0;
    const bool verified = WriteDepositTexture(texture, mask, gravelMaskSize, gravelComponentMask, checksum);
    host->log("advanced-map-generator gravel mask checksum %016llx.", static_cast<unsigned long long>(checksum));
    return verified;
}

std::string_view AssetName(std::string_view asset)
{
    const auto separator = asset.find_last_of("/\\");
    if (separator != std::string_view::npos) asset.remove_prefix(separator + 1);
    if (asset.starts_with("MIRRORZ_")) asset.remove_prefix(sizeof("MIRRORZ_") - 1);
    return asset;
}

bool IsStockCustomsAsset(std::string_view asset)
{
    asset = AssetName(asset);
    return asset.starts_with("zoll_") || asset.starts_with("DLC3_customs_");
}

bool IsLandCustomsAsset(std::string_view asset)
{
    constexpr std::array earlyStartAssets{"DLC3_customs_small", "DLC3_customs_medium", "DLC3_customs_big"};
    asset = AssetName(asset);
    return std::ranges::find(map_generator::customsAssets, asset) != map_generator::customsAssets.end() ||
        std::ranges::find(earlyStartAssets, asset) != earlyStartAssets.end();
}

template <typename T>
void WriteWorld(std::size_t offset, const T& value)
{
    auto* world = const_cast<unsigned char*>(host->exeBase + targets->worldRva);
    std::memcpy(world + offset, &value, sizeof(value));
}

void ObserveBuildingPlacement(void* world, const void* type, bool third, bool fourth,
                              std::uintptr_t fifth, int sixth, bool seventh, bool eighth)
{
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const auto base = reinterpret_cast<std::uintptr_t>(host->exeBase);
    const auto worldAddress = reinterpret_cast<std::uintptr_t>(world);
    const auto typeAddress = reinterpret_cast<std::uintptr_t>(type);
    constexpr unsigned maxLoggedCalls = 256;
    Position position{};
    float angle = 0.0f;
    char name[64]{};
    BuildingRange before{};
    BuildingRange after{};
    const bool traceCall = customsProbeActive && caller >= base && caller - base < host->exeSize;
    if (traceCall) {
        ++placementCalls;
        const bool nameReadable = ReadGameData(typeAddress, name) && std::memchr(name, '\0', sizeof(name));
        if (!nameReadable) {
            ++unreadablePlacementTypes;
            std::memcpy(name, "<unavailable>", sizeof("<unavailable>"));
        } else if (IsStockCustomsAsset(name)) {
            ++customsCalls;
        }
    }
    if (replaceLandCustoms && worldAddress == base + targets->worldRva && IsLandCustomsAsset(name) &&
        std::any_of(std::begin(targets->borderCalls), std::end(targets->borderCalls), [caller](const auto& call) {
            return caller == reinterpret_cast<std::uintptr_t>(call.After(*host));
        })) {
        // A failure other than 10 advances the stock loop to the next candidate.
        WriteWorld(targets->placementStatusOffset, 1);
        ++skippedLandCustoms;
        return;
    }
    const bool sample = traceCall && placementCalls <= maxLoggedCalls;
    const bool observed = sample && world &&
        ReadGameData(worldAddress + targets->placementOriginOffset, position) &&
        ReadGameData(worldAddress + targets->placementAngleOffset, angle) &&
        ReadGameData(base + targets->buildingsRva, before) && before.begin <= before.end;

    originalPlaceBuilding(world, type, third, fourth, fifth, sixth, seventh, eighth);

    int status = 0;
    if (observed && ReadGameData(worldAddress + targets->placementStatusOffset, status) &&
        ReadGameData(base + targets->buildingsRva, after) && after.begin <= after.end) {
        const auto beforeSlots = static_cast<long long>((before.end - before.begin) / sizeof(std::uintptr_t));
        const auto afterSlots = static_cast<long long>((after.end - after.begin) / sizeof(std::uintptr_t));
        host->log("advanced-map-generator placement return RVA %06llX: %s, x=%.2f y=%.2f z=%.2f, angle=%.4f, status=%d, slots=%lld to %lld.",
                  static_cast<unsigned long long>(caller - base), name, position.x, position.y,
                  position.z, angle, status, beforeSlots, afterSlots);
    }
}

void LogCustomsHouses(const char* phase, const CustomsPlan* plan = nullptr)
{
    constexpr std::size_t typeOffset = 0x318;
    constexpr std::size_t transformZOffset = 0x340;
    constexpr std::size_t originOffset = 0x350;
    constexpr std::size_t factionOffset = 0x9EC;
    constexpr std::size_t maxBuildings = 262144;
    constexpr unsigned maxLoggedHouses = 128;

    BuildingRange buildings{};
    const auto list = reinterpret_cast<std::uintptr_t>(host->exeBase + targets->buildingsRva);
    if (!ReadGameData(list, buildings) || buildings.end < buildings.begin ||
        buildings.begin % alignof(std::uintptr_t) || buildings.end % alignof(std::uintptr_t) ||
        (buildings.end - buildings.begin) / sizeof(std::uintptr_t) > maxBuildings ||
        (!buildings.begin && buildings.end)) {
        host->log("advanced-map-generator customs %s: building list unavailable.", phase);
        if (plan) RecordLaunchIssue(LaunchIssue::Customs);
        return;
    }

    unsigned houses = 0;
    unsigned unreadable = 0;
    std::array<bool, map_generator::customsFactions.size() * map_generator::customsTypes.size() *
        map_generator::CustomsSetup::maxCount> matched{};
    auto matchedPower = matched;
    unsigned extra = 0;
    unsigned extraPower = 0;
    for (auto slot = buildings.begin; slot < buildings.end; slot += sizeof(std::uintptr_t)) {
        std::uintptr_t building = 0;
        std::uintptr_t type = 0;
        char name[64]{};
        if (!ReadGameData(slot, building) ||
            (building && !ReadGameData(building + typeOffset, type)) ||
            (type && (!ReadGameData(type, name) || !std::memchr(name, '\0', sizeof(name))))) {
            ++unreadable;
            continue;
        }
        const bool power = plan && AssetName(name) == map_generator::customsPowerAsset;
        if (!power && !IsStockCustomsAsset(name)) {
            continue;
        }
        if (!power && ++houses > maxLoggedHouses) {
            continue;
        }

        Position origin{};
        Position transformZ{};
        int category = 0;
        int faction = 0;
        if (!ReadGameData(building + originOffset, origin) ||
            !ReadGameData(building + transformZOffset, transformZ) ||
            !ReadGameData(building + factionOffset, faction) ||
            !ReadGameData(type + targets->categoryOffset, category) ||
            !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
            ++unreadable;
            continue;
        }
        host->log("advanced-map-generator customs %s: %s at x=%.2f y=%.2f z=%.2f (category %d, faction code %d, local Z=(%.3f, %.3f, %.3f)).",
                  phase, name, origin.x, origin.y, origin.z, category, faction,
                  transformZ.x, transformZ.y, transformZ.z);
        if (power) {
            const auto site = std::find_if(plan->sites.begin(), plan->sites.end(), [&origin](const auto& entry) {
                return std::hypot(origin.x - entry.power.x, origin.z - entry.power.z) <= 2.0f;
            });
            const auto index = static_cast<std::size_t>(site - plan->sites.begin());
            if (site == plan->sites.end() || std::exchange(matchedPower[index], true)) ++extraPower;
            continue;
        }
        if (!plan || !IsLandCustomsAsset(name)) continue;
        bool found = false;
        for (std::size_t index = 0; index < plan->sites.size(); ++index) {
            const auto& site = plan->sites[index];
            if (!matched[index] && AssetName(name) == map_generator::customsAssets[site.type] &&
                faction == map_generator::customsFactionCodes[site.faction] &&
                std::hypot(origin.x - site.x, origin.z - site.z) <= 2.0f) {
                matched[index] = true;
                found = true;
                break;
            }
        }
        if (!found) ++extra;
    }
    const auto slots = static_cast<unsigned>((buildings.end - buildings.begin) / sizeof(std::uintptr_t));
    host->log("advanced-map-generator customs %s: %u houses in %u building slots, %u unreadable entries.",
              phase, houses, slots, unreadable);
    if (!plan) return;
    map_generator::CustomsCounts placed{};
    std::size_t powerPlaced = 0;
    for (std::size_t index = 0; index < plan->sites.size(); ++index) {
        const auto& site = plan->sites[index];
        if (matched[index]) {
            ++placed[site.faction][site.type];
        } else {
            host->log("advanced-map-generator missing customs house: %s, %s at x=%.0f z=%.0f.",
                      map_generator::customsFactions[site.faction], map_generator::customsTypes[site.type],
                      site.x, site.z);
        }
        if (matchedPower[index] && matched[index]) {
            ++powerPlaced;
        } else {
            host->log("advanced-map-generator missing customs power pair: %s, %s at x=%.0f z=%.0f.",
                      map_generator::customsFactions[site.faction], map_generator::customsTypes[site.type],
                      site.power.x, site.power.z);
        }
    }
    for (std::size_t faction = 0; faction < placed.size(); ++faction) {
        for (std::size_t type = 0; type < placed[faction].size(); ++type) {
            host->log("advanced-map-generator customs %s, %s: requested %d, planned %d, placed %d.",
                      map_generator::customsFactions[faction], map_generator::customsTypes[type],
                      plan->setup.counts[faction][type], plan->planned[faction][type], placed[faction][type]);
        }
    }
    const bool housesMatch = placed == plan->planned && extra == 0 && unreadable == 0;
    const bool powerMatches = powerPlaced == plan->sites.size() && extraPower == 0 && unreadable == 0;
    host->log("advanced-map-generator customs placement check %s. Skipped %u stock calls. Found %u extra land houses.",
              housesMatch ? "passed" : "failed", skippedLandCustoms, extra);
    host->log("advanced-map-generator customs power check %s. Paired %zu of %zu houses. Found %u extra power connections.",
              powerMatches ? "passed" : "failed", powerPlaced, plan->sites.size(), extraPower);
    if (!housesMatch || !powerMatches) RecordLaunchIssue(LaunchIssue::Customs);
}

bool PrepareCustoms()
{
    if (!EmptyMapSelected()) return false;
    const auto findTool = reinterpret_cast<FindTool>(host->exeBase + targets->findTool.rva);
    auto* world = const_cast<unsigned char*>(host->exeBase + targets->worldRva);
    if (!pendingCustoms.sites.empty() && !findTool(world, map_generator::customsPowerAsset)) {
        host->log("advanced-map-generator customs power tool unavailable.");
        return false;
    }
    for (const auto& site : pendingCustoms.sites) {
        auto& tool = customsTools[site.type];
        if (!tool) tool = findTool(world, map_generator::customsAssets[site.type]);
        char name[64]{};
        if (!tool || !ReadGameData(reinterpret_cast<std::uintptr_t>(tool), name) ||
            !std::memchr(name, '\0', sizeof(name)) || AssetName(name) != map_generator::customsAssets[site.type]) {
            host->log("advanced-map-generator customs tool unavailable: %s.", map_generator::customsAssets[site.type]);
            return false;
        }
    }
    return true;
}

void BuildCustoms()
{
    auto* world = const_cast<unsigned char*>(host->exeBase + targets->worldRva);
    const auto address = reinterpret_cast<std::uintptr_t>(world);
    const auto prepareTool = reinterpret_cast<Action>(host->exeBase + targets->prepareTool.rva);
    const auto placePower = reinterpret_cast<PlacePowerConnection>(host->exeBase + targets->placePower.rva);
    Position savedOrigin{};
    float savedAngle = 0;
    const void* savedTool = nullptr;
    std::array<int, 3> savedStatus{};
    int savedMode = 0;
    if (!ReadGameData(address + targets->placementOriginOffset, savedOrigin) ||
        !ReadGameData(address + targets->placementAngleOffset, savedAngle) ||
        !ReadGameData(address + targets->selectedToolOffset, savedTool) ||
        !ReadGameData(address + targets->placementStatusOffset, savedStatus) ||
        !ReadGameData(address + targets->cityGenerationModeOffset, savedMode)) {
        host->log("advanced-map-generator customs placement state unavailable.");
        return;
    }
    // The game sets this field to zero around its city generation call.
    WriteWorld(targets->cityGenerationModeOffset, 0);
    for (const auto& site : pendingCustoms.sites) {
        const auto* tool = customsTools[site.type];
        WriteWorld(targets->placementOriginOffset, Position{site.x, site.height, site.z});
        WriteWorld(targets->placementAngleOffset, site.angle);
        WriteWorld(targets->selectedToolOffset, tool);
        WriteWorld(targets->placementStatusOffset, -1);
        prepareTool(world);
        int status = 10;
        for (int attempt = 0; attempt < 15 && status == 10; ++attempt) {
            originalPlaceBuilding(world, tool, false, true, 0, -1, false, true);
            if (!ReadGameData(address + targets->placementStatusOffset, status)) break;
        }
        host->log("advanced-map-generator customs attempt: %s, %s at x=%.0f y=%.2f z=%.0f, status %d.",
                  map_generator::customsFactions[site.faction], map_generator::customsTypes[site.type],
                  site.x, site.height, site.z, status);
        if (status == -1) {
            const Position origin{site.power.x, site.height, site.power.z};
            const bool placed = placePower(world, &origin, site.power.angle, map_generator::customsPowerAsset,
                                           false, false);
            host->log("advanced-map-generator customs power attempt: %s, %s at x=%.0f z=%.0f, %s.",
                      map_generator::customsFactions[site.faction], map_generator::customsTypes[site.type],
                      site.power.x, site.power.z, placed ? "placed" : "failed");
        }
    }
    WriteWorld(targets->placementOriginOffset, savedOrigin);
    WriteWorld(targets->placementAngleOffset, savedAngle);
    WriteWorld(targets->selectedToolOffset, savedTool);
    WriteWorld(targets->placementStatusOffset, savedStatus);
    WriteWorld(targets->cityGenerationModeOffset, savedMode);
}

std::clock_t PlaceCustomsBeforeBorderLinks()
{
    if (replaceLandCustoms &&
        _ReturnAddress() == targets->borderPlacementEnd.After(*host)) {
        // The stock city generator has finished placing border buildings.
        // Its later link pass scans the building list for road, rail, and power connectors.
        replaceLandCustoms = false;
        builtCustomsBeforeLinks = true;
        BuildCustoms();
        host->log("advanced-map-generator ran customs placement before the stock border link pass.");
    }
    return originalClock();
}

void BeginTerrainPass()
{
    std::unique_ptr<GeneratedMap> input;
    {
        std::lock_guard lock(requestMutex);
        input = std::move(request);
        armed = false;
    }
    if (!input) {
        return;
    }
    const auto& biome = biomes[BiomeIndex(input->biome)];
    const auto* mapName = host->exeBase + targets->mapNameRva;
    const auto length = std::strlen(biome.stockMap) + 1;
    if (!host->readablePtr(mapName, length) || std::memcmp(mapName, biome.stockMap, length) != 0) {
        RecordLaunchIssue(LaunchIssue::WrongBiome);
        host->log("advanced-map-generator kept the stock map. The prepared biome was %s.", biome.name);
        return;
    }
    if (!EmptyMapSelected()) {
        RecordLaunchIssue(LaunchIssue::InitialBuildings);
        host->log("advanced-map-generator kept the stock map. Initial buildings were enabled.");
        return;
    }
    activeMap = std::move(input);
    applied = false;
    host->log("advanced-map-generator loading the generated %s map.", biome.name);
    if (customsProbeAvailable) {
        placementCalls = 0;
        customsCalls = 0;
        unreadablePlacementTypes = 0;
        customsProbeActive = true;
        LogCustomsHouses("before terrain");
    }
}

void WINAPI ObserveLoadingPause(DWORD duration)
{
    const auto* caller = _ReturnAddress();
    // The game calls Sleep on this thread between the stock generation stages.
    if (caller == targets->terrainPause.After(*host)) {
        customsProbeActive = false;
        activeMap.reset();
        pendingGravel = {};
        pendingCustoms = {};
        customsTools = {};
        replaceLandCustoms = false;
        builtCustomsBeforeLinks = false;
        skippedLandCustoms = 0;
        if (armed) BeginTerrainPass();
    } else if (activeMap && caller == targets->resourcesPause.After(*host)) {
        if (referenceDepositAvailable && applied && !ReferenceSiteIsFlat(activeMap->heightmap)) {
            host->log("advanced-map-generator reference coal site is not flat land.");
            RecordLaunchIssue(LaunchIssue::Deposits);
            activeMap.reset();
        }
        if (!applied) RecordLaunchIssue(LaunchIssue::Terrain);
        host->log("advanced-map-generator %s.", applied ? "finished the test terrain pass" :
                  "test heightmap skipped. The game kept the stock terrain");
    } else if (activeMap && caller == targets->treesPause.After(*host)) {
        if (applied) {
            const bool written = WriteDeposits(activeMap->resources);
            host->log("advanced-map-generator deposit write check %s.", written ? "passed" : "failed");
            if (!written) RecordLaunchIssue(LaunchIssue::Deposits);
            if (!referenceDepositAvailable) {
                pendingGravel = std::move(activeMap->gravel);
            }
            pendingCustoms = std::move(activeMap->customs);
        }
        activeMap.reset();
    } else if (customsProbeActive && caller == targets->citiesPause.After(*host)) {
        LogCustomsHouses("before city generation");
        if (pendingCustoms.setup.enabled) {
            replaceLandCustoms = customPlacementAvailable && PrepareCustoms();
            if (!replaceLandCustoms) {
                RecordLaunchIssue(LaunchIssue::Customs);
                host->log("advanced-map-generator custom customs unavailable. The game kept stock placement.");
            }
        }
    } else if (caller == targets->buildingsPause.After(*host)) {
        if (!pendingGravel.empty()) {
            // The tree generator writes the stock rock layer after the resource pass.
            const auto gravel = std::exchange(pendingGravel, GravelMask{});
            const bool written = WriteGravel(gravel);
            host->log("advanced-map-generator post-generation gravel write check %s.", written ? "passed" : "failed");
            if (!written) RecordLaunchIssue(LaunchIssue::Gravel);
        }
        if (customsProbeActive) {
            customsProbeActive = false;
            if (std::exchange(replaceLandCustoms, false)) {
                RecordLaunchIssue(LaunchIssue::Customs);
                host->log("advanced-map-generator missed customs placement before the stock border link pass.");
            }
            host->log("advanced-map-generator placement trace totals: %u calls, %u customs calls, %u unreadable types.",
                      placementCalls, customsCalls, unreadablePlacementTypes);
            LogCustomsHouses("after city generation",
                             std::exchange(builtCustomsBeforeLinks, false) ? &pendingCustoms : nullptr);
            pendingCustoms = {};
            customsTools = {};
        }
    }
    originalPause(duration);
}
}

void Install(const TsmHost& services, GameVersion version)
{
    host = &services;
    targets = version == GameVersion::V1_2_0_9 ? &handoff1209 : &handoff11113;
    const auto& target = *targets;
    auto** collisionSlot = host->findIatSlot(host->exeModule, engineName, collisionSymbol);
    auto** pauseSlot = host->findIatSlot(host->exeModule, kernelName, "Sleep");
    const auto engine = static_cast<HMODULE>(host->engineModule);
    constexpr auto heightScale = map_generator::TerrainLayout::gameHeightScale;
    constexpr auto heightOffset = map_generator::TerrainLayout::gameHeightOffset;
    if (!target.terrainPause.Matches(services) || !target.newGame.Matches(services) ||
        !target.resourcesPause.Matches(services) || !target.collision.Matches(services) ||
        std::memcmp(host->exeBase + target.defaultHeightScaleRva, &heightScale, sizeof(heightScale)) != 0 ||
        std::memcmp(host->exeBase + target.defaultHeightOffsetRva, &heightOffset, sizeof(heightOffset)) != 0 ||
        !pauseSlot || !*pauseSlot || *pauseSlot != reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA(kernelName), "Sleep")) ||
        !collisionSlot || *collisionSlot != reinterpret_cast<void*>(GetProcAddress(engine, collisionSymbol)) ||
        !Bind(getTexture, "?GetHeightmapTexture@C3D_TERRAIN@@QEAAPEAVC3DAPI_TEXTURE@@XZ", 0x29590) ||
        !Bind(getWidth, "?GetHeightmapSizeX@C3D_TERRAIN@@QEAAHXZ", 0x29570) ||
        !Bind(getHeight, "?GetHeightmapSizeZ@C3D_TERRAIN@@QEAAHXZ", 0x29580) ||
        !Bind(getFormat, "?GetFormat@C3DAPI_TEXTURE@@QEAA?AW4_C3DFORMAT@@XZ", 0x14240) ||
        !Bind(getTerrainType, "?GetTerrainType@C3D_TERRAIN@@QEAAHXZ", 0x29800) ||
        !Bind(getTerrainHeight, "?GetTerrainHeight@C3D_TERRAIN@@QEAAMXZ", target.getTerrainHeightRva) ||
        !Bind(getTerrainPosition, "?GetPosition@C3D_TERRAIN@@QEAA?AVC3DVECTOR3@@XZ", target.getTerrainPositionRva) ||
        !Bind(getWaterHeight, "?GetHeight@C3D_WATER@@QEAAMXZ", target.getWaterHeightRva) ||
        !Bind(openTexture, "?TextureAccessOpen@C3DAPI_D3D11_TEXTURE@@UEAAXXZ", 0x18D40) ||
        !Bind(closeTexture, "?TextureAccessClose@C3DAPI_D3D11_TEXTURE@@UEAAXXZ", 0x18FC0) ||
        !Bind(setSample, "?TextureAccesSetTexelFloat@C3DAPI_D3D11_TEXTURE@@UEAAXHHM@Z", 0x19140)) {
        host->log("advanced-map-generator test map handoff target check failed.");
        return;
    }
    installed = host->patchIat(host->exeModule, engineName, collisionSymbol, reinterpret_cast<void*>(RebuildCollision),
                               reinterpret_cast<void**>(&originalCollision), "Advanced Map Generator collision") &&
                host->patchIat(host->exeModule, kernelName, "Sleep", reinterpret_cast<void*>(ObserveLoadingPause),
                               reinterpret_cast<void**>(&originalPause), "Advanced Map Generator loading phase");
    host->log("advanced-map-generator test map handoff %s.", installed ? "available" : "disabled");
    generatedDepositsAvailable = installed &&
        target.resourceGeneration.Matches(services) && target.treesPause.Matches(services) &&
        target.buildingsPause.Matches(services) &&
        Bind(getMaskTexture, "?GetMaskTexture@C3D_TERRAIN@@QEAAPEAVC3DAPI_TEXTURE@@XZ", 0x295A0) &&
        Bind(getColor, "?TextureAccesGetTexel@C3DAPI_D3D11_TEXTURE@@UEAAKHH@Z", 0x19080) &&
        Bind(setColor, "?TextureAccesSetTexel@C3DAPI_D3D11_TEXTURE@@UEAAXHHK@Z", 0x19100);
    host->log("advanced-map-generator generated deposits %s.", generatedDepositsAvailable ? "available" : "disabled");
    if (generatedDepositsAvailable) FindBiomeFiles();
    constexpr auto configFieldEnd = offsetof(TsmHost, configInt) + sizeof(TsmHost::configInt);
    if (generatedDepositsAvailable && host->structSize >= configFieldEnd && host->configInt &&
        host->configInt("advanced-map-generator.ini", "test", "reference_coal", 0) == 1) {
        referenceDepositAvailable = true;
        host->log("advanced-map-generator reference coal check available.");
    }
    customsProbeAvailable = installed && target.citiesPause.Matches(services) && target.buildingsPause.Matches(services);
    host->log("advanced-map-generator customs placement check %s.", customsProbeAvailable ? "available" : "disabled");
    if (customsProbeAvailable) {
        const bool traceReady = host->installInlineHook(host->exeBase + target.placeBuilding.rva,
            reinterpret_cast<void*>(ObserveBuildingPlacement), reinterpret_cast<void**>(&originalPlaceBuilding),
            target.placeBuilding.bytes, sizeof(target.placeBuilding.bytes), "Advanced Map Generator customs placement trace");
        host->log("advanced-map-generator customs placement trace %s.", traceReady ? "available" : "disabled");
        customPlacementAvailable = traceReady &&
            target.findTool.Matches(services) && target.prepareTool.Matches(services) &&
            target.placePower.Matches(services) &&
            std::all_of(std::begin(target.borderCalls), std::end(target.borderCalls), [&services](const auto& call) {
                return call.Matches(services);
            }) &&
            target.borderPlacementEnd.Matches(services) &&
            reinterpret_cast<const void*>(host->findIatSlot(host->exeModule, clockLibrary, "clock")) ==
                host->exeBase + target.clockSlotRva &&
            host->patchIat(host->exeModule, clockLibrary, "clock",
                           reinterpret_cast<void*>(PlaceCustomsBeforeBorderLinks),
                           reinterpret_cast<void**>(&originalClock), "Advanced Map Generator border links");
        host->log("advanced-map-generator customs controls %s.", customPlacementAvailable ? "available" : "disabled");
    }
}

bool Available()
{
    return generatedDepositsAvailable;
}

bool BiomeAvailable(Biome biome)
{
    if (!Available()) return false;
    if (biome == Biome::Default) return true;
    const auto index = BiomeIndex(biome);
    unsigned char enabled = 0;
    return index < biomeFiles.size() && biomeFiles[index] &&
        ReadGameData(reinterpret_cast<std::uintptr_t>(host->exeBase + targets->dlcBiomeEnabledRva), enabled) && enabled != 0;
}

bool CustomsAvailable()
{
    return customPlacementAvailable;
}

bool EmptyMapSelected()
{
    int mode = -1;
    return ReadGameData(reinterpret_cast<std::uintptr_t>(host->exeBase + targets->initialBuildingsRva), mode) && mode == 0;
}

bool Armed()
{
    return armed;
}

Biome ArmedBiome()
{
    return armedBiome;
}

const char* LaunchError()
{
    switch (launchIssue.load()) {
    case LaunchIssue::Start: return "The game could not start the generated map. Disable the other installed DLL mods, then try again.";
    case LaunchIssue::WrongBiome: return "The game opened a different biome. Check the biome and try again.";
    case LaunchIssue::InitialBuildings: return "Select Don't build anything and try again.";
    case LaunchIssue::Terrain: return "The game could not apply the generated terrain. Try again.";
    case LaunchIssue::Deposits: return "The game could not apply the generated deposits.";
    case LaunchIssue::Gravel: return "The game could not apply the generated gravel.";
    case LaunchIssue::Customs: return "The game could not place all planned customs houses and power connections.";
    default: return nullptr;
    }
}

bool Arm(std::vector<float> heightmap, ResourceMaps resourceMaps, GravelMask gravel, CustomsPlan customs, Biome biome)
{
    if (!BiomeAvailable(biome) || !EmptyMapSelected() || heightmap.size() != HeightmapDds::size * HeightmapDds::size ||
        (customs.setup.enabled && !CustomsAvailable()) ||
        gravel.size() != gravelMaskSize * gravelMaskSize ||
        std::any_of(resourceMaps.begin(), resourceMaps.end(), [](const auto& map) {
            return map.size() != resourceMapSize * resourceMapSize;
        })) {
        return false;
    }
    auto input = std::make_unique<GeneratedMap>();
    input->biome = biome;
    input->heightmap.samples = std::move(heightmap);
    input->resources = std::move(resourceMaps);
    input->gravel = std::move(gravel);
    input->customs = std::move(customs);
    std::lock_guard lock(requestMutex);
    request = std::move(input);
    launchIssue = LaunchIssue::None;
    armedBiome = biome;
    armed = true;
    host->log("advanced-map-generator prepared the %s map.", biomes[BiomeIndex(biome)].name);
    return true;
}

void StartFailed()
{
    Cancel();
    RecordLaunchIssue(LaunchIssue::Start);
    host->log("advanced-map-generator could not queue the generated map.");
}

void Cancel()
{
    std::lock_guard lock(requestMutex);
    request.reset();
    armed = false;
}
}
