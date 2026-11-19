#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>

#include "default_terrain.h"
#include "heightmap_dds.h"
#include "tesmio_api.h"
#include "test_map_handoff.h"

namespace test_map_handoff {
namespace {
using Action = void (*)(void*);
using Pause = decltype(&Sleep);
using GetTexture = void* (*)(void*);
using GetInt = int (*)(void*);
using SetSample = void (*)(void*, int, int, float);
using PlaceBuilding = void (*)(void*, const void*, bool, bool, std::uintptr_t, int, bool, bool);
using map_generator::HeightmapDds;

constexpr char engineName[] = "C3DDLL64.dll";
constexpr char kernelName[] = "KERNEL32.dll";
constexpr char collisionSymbol[] = "?RegenerateCollisionDataSoviet@C3D_TERRAIN@@QEAAXXZ";
constexpr std::size_t newGameCallRva = 0x437CB7;
constexpr std::size_t terrainPauseRva = 0x437C9C;
constexpr std::size_t resourcesPauseRva = 0x437CD2;
constexpr std::size_t citiesPauseRva = 0x437D2E;
constexpr std::size_t buildingsPauseRva = 0x437D61;
constexpr std::size_t placeBuildingRva = 0x2BAD60;
constexpr std::size_t collisionCallRva = 0x24C4FD;
constexpr std::size_t mapNameRva = 0x9962B0;
constexpr std::size_t defaultHeightScaleRva = 0x90AFAC;
constexpr std::size_t defaultHeightOffsetRva = 0x90B61C;
constexpr char defaultMap[] = "terrainblank";

constexpr unsigned char newGameCall[] = {0xE8, 0x64, 0xFC, 0xE0, 0xFF};
constexpr unsigned char terrainPauseCall[] = {0xFF, 0x15, 0x3E, 0x5B, 0x43, 0x00};
constexpr unsigned char resourcesPauseCall[] = {0xFF, 0x15, 0x08, 0x5B, 0x43, 0x00};
constexpr unsigned char citiesPauseCall[] = {0xFF, 0x15, 0xAC, 0x5A, 0x43, 0x00};
constexpr unsigned char buildingsPauseCall[] = {0xFF, 0x15, 0x79, 0x5A, 0x43, 0x00};
constexpr unsigned char collisionCall[] = {0xFF, 0x15, 0xC5, 0x0B, 0x62, 0x00};
constexpr unsigned char placeBuildingPrologue[] = {
    0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x8D, 0xAC, 0x24, 0xD8, 0x53, 0xFF, 0xFF
};
constexpr std::size_t categoryOffset = 0x360;
constexpr std::size_t buildingsRva = 0x9E6A18;
constexpr int customsCategory = 20;
struct Position { float x, y, z; };
struct BuildingRange { std::uintptr_t begin, end; };

const TsmHost* host = nullptr;
bool customsProbeAvailable = false;
thread_local bool customsProbeActive = false;
thread_local unsigned placementCalls = 0;
thread_local unsigned customsCalls = 0;
thread_local unsigned unreadablePlacementTypes = 0;
Pause originalPause = nullptr;
Action originalCollision = nullptr;
PlaceBuilding originalPlaceBuilding = nullptr;
GetTexture getTexture = nullptr;
GetInt getWidth = nullptr;
GetInt getHeight = nullptr;
GetInt getFormat = nullptr;
Action openTexture = nullptr;
Action closeTexture = nullptr;
SetSample setSample = nullptr;
std::mutex requestMutex;
std::unique_ptr<HeightmapDds> request;
std::atomic<bool> armed = false;
bool installed = false;
thread_local std::unique_ptr<HeightmapDds> activeHeightmap;
thread_local bool applied = false;

template <typename Function>
bool Bind(Function& target, const char* symbol, std::size_t rva)
{
    const auto engine = static_cast<HMODULE>(host->engineModule);
    target = reinterpret_cast<Function>(reinterpret_cast<std::uintptr_t>(GetProcAddress(engine, symbol)));
    return reinterpret_cast<std::uintptr_t>(target) == reinterpret_cast<std::uintptr_t>(engine) + rva;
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
    if (activeHeightmap && !applied && _ReturnAddress() == host->exeBase + collisionCallRva + sizeof(collisionCall)) {
        applied = CopyHeightmap(terrain, *activeHeightmap);
        if (applied) {
            host->log("advanced-map-generator applied the test heightmap before the stock collision rebuild.");
        }
    }
    originalCollision(terrain);
}

template<class T>
bool ReadCustomsData(std::uintptr_t address, T& value)
{
    const auto* bytes = reinterpret_cast<const void*>(address);
    if (!address || !host->readablePtr(bytes, sizeof(value))) {
        return false;
    }
    std::memcpy(&value, bytes, sizeof(value));
    return true;
}

void ObserveBuildingPlacement(void* world, const void* type, bool third, bool fourth,
                              std::uintptr_t fifth, int sixth, bool seventh, bool eighth)
{
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const auto base = reinterpret_cast<std::uintptr_t>(host->exeBase);
    const auto worldAddress = reinterpret_cast<std::uintptr_t>(world);
    const auto typeAddress = reinterpret_cast<std::uintptr_t>(type);
    constexpr std::size_t placementOriginOffset = 0xF6C;
    constexpr std::size_t placementAngleOffset = 0xF94;
    constexpr std::size_t placementStatusOffset = 0x11A10;
    constexpr unsigned maxLoggedCalls = 256;
    Position position{};
    float angle = 0.0f;
    int category = 0;
    char name[64]{};
    BuildingRange before{};
    BuildingRange after{};
    const bool traceCall = customsProbeActive && caller >= base && caller - base < host->exeSize;
    const bool typeReadable = traceCall && type && ReadCustomsData(typeAddress + categoryOffset, category);
    if (traceCall) {
        ++placementCalls;
        if (!typeReadable) ++unreadablePlacementTypes;
        if (typeReadable && category == customsCategory) ++customsCalls;
    }
    const bool sample = traceCall && placementCalls <= maxLoggedCalls;
    if (sample && (!type || !ReadCustomsData(typeAddress, name) || !std::memchr(name, '\0', sizeof(name)))) {
        std::memcpy(name, "<unavailable>", sizeof("<unavailable>"));
    }
    const bool observed = sample && world &&
        ReadCustomsData(worldAddress + placementOriginOffset, position) &&
        ReadCustomsData(worldAddress + placementAngleOffset, angle) &&
        ReadCustomsData(base + buildingsRva, before) && before.begin <= before.end;

    originalPlaceBuilding(world, type, third, fourth, fifth, sixth, seventh, eighth);

    int status = 0;
    if (observed && ReadCustomsData(worldAddress + placementStatusOffset, status) &&
        ReadCustomsData(base + buildingsRva, after) && after.begin <= after.end) {
        const auto beforeSlots = static_cast<long long>((before.end - before.begin) / sizeof(std::uintptr_t));
        const auto afterSlots = static_cast<long long>((after.end - after.begin) / sizeof(std::uintptr_t));
        host->log("advanced-map-generator placement return RVA %06llX: %s, input category %d, x=%.2f y=%.2f z=%.2f, angle=%.4f, status=%d, slots=%lld to %lld.",
                  static_cast<unsigned long long>(caller - base), name, category, position.x, position.y,
                  position.z, angle, status, beforeSlots, afterSlots);
    }
}

void LogCustomsHouses(const char* phase)
{
    constexpr std::size_t typeOffset = 0x318;
    constexpr std::size_t transformZOffset = 0x340;
    constexpr std::size_t originOffset = 0x350;
    constexpr std::size_t factionOffset = 0x9EC;
    constexpr std::size_t maxBuildings = 262144;
    constexpr unsigned maxLoggedHouses = 128;

    BuildingRange buildings{};
    const auto list = reinterpret_cast<std::uintptr_t>(host->exeBase + buildingsRva);
    if (!ReadCustomsData(list, buildings) || buildings.end < buildings.begin ||
        buildings.begin % alignof(std::uintptr_t) || buildings.end % alignof(std::uintptr_t) ||
        (buildings.end - buildings.begin) / sizeof(std::uintptr_t) > maxBuildings ||
        (!buildings.begin && buildings.end)) {
        host->log("advanced-map-generator customs %s: building list unavailable.", phase);
        return;
    }

    unsigned houses = 0;
    unsigned unreadable = 0;
    for (auto slot = buildings.begin; slot < buildings.end; slot += sizeof(std::uintptr_t)) {
        std::uintptr_t building = 0;
        std::uintptr_t type = 0;
        char name[64]{};
        if (!ReadCustomsData(slot, building) ||
            (building && !ReadCustomsData(building + typeOffset, type)) ||
            (type && (!ReadCustomsData(type, name) || !std::memchr(name, '\0', sizeof(name))))) {
            ++unreadable;
            continue;
        }
        std::string_view asset{name};
        const auto separator = asset.find_last_of("/\\");
        if (separator != std::string_view::npos) asset.remove_prefix(separator + 1);
        if (asset.starts_with("MIRRORZ_")) asset.remove_prefix(sizeof("MIRRORZ_") - 1);
        if (!asset.starts_with("zoll_") && !asset.starts_with("DLC3_customs_")) {
            continue;
        }
        ++houses;
        if (houses > maxLoggedHouses) {
            continue;
        }

        Position origin{};
        Position transformZ{};
        int category = 0;
        int faction = 0;
        if (!ReadCustomsData(building + originOffset, origin) ||
            !ReadCustomsData(building + transformZOffset, transformZ) ||
            !ReadCustomsData(building + factionOffset, faction) ||
            !ReadCustomsData(type + categoryOffset, category) ||
            !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
            ++unreadable;
            continue;
        }
        host->log("advanced-map-generator customs %s: %s at x=%.2f y=%.2f z=%.2f (category %d, faction code %d, local Z=(%.3f, %.3f, %.3f)).",
                  phase, name, origin.x, origin.y, origin.z, category, faction,
                  transformZ.x, transformZ.y, transformZ.z);
    }
    const auto slots = static_cast<unsigned>((buildings.end - buildings.begin) / sizeof(std::uintptr_t));
    host->log("advanced-map-generator customs %s: %u houses in %u building slots, %u unreadable entries.",
              phase, houses, slots, unreadable);
}

void BeginTerrainPass()
{
    std::unique_ptr<HeightmapDds> input;
    {
        std::lock_guard lock(requestMutex);
        input = std::move(request);
        armed = false;
    }
    const auto* mapName = host->exeBase + mapNameRva;
    if (!input) {
        return;
    }
    if (std::memcmp(mapName, defaultMap, sizeof(defaultMap)) == 0) {
        activeHeightmap = std::move(input);
        applied = false;
        host->log("advanced-map-generator started the default map test.");
        if (customsProbeAvailable) {
            placementCalls = 0;
            customsCalls = 0;
            unreadablePlacementTypes = 0;
            customsProbeActive = true;
            LogCustomsHouses("before terrain");
        }
    } else {
        host->log("advanced-map-generator test heightmap skipped. Select Create new default map for this test.");
    }
}

void WINAPI ObserveLoadingPause(DWORD duration)
{
    const auto* caller = _ReturnAddress();
    // Keep the stock generator call and its arguments intact. The game calls
    // Sleep on this thread immediately before terrain and before resources.
    if (caller == host->exeBase + terrainPauseRva + sizeof(terrainPauseCall)) {
        customsProbeActive = false;
        if (armed) BeginTerrainPass();
    } else if (activeHeightmap && caller == host->exeBase + resourcesPauseRva + sizeof(resourcesPauseCall)) {
        activeHeightmap.reset();
        host->log("advanced-map-generator %s.", applied ? "finished the test terrain pass" :
                  "test heightmap skipped. The game kept the stock terrain");
    } else if (customsProbeActive && caller == host->exeBase + citiesPauseRva + sizeof(citiesPauseCall)) {
        LogCustomsHouses("before city generation");
    } else if (customsProbeActive && caller == host->exeBase + buildingsPauseRva + sizeof(buildingsPauseCall)) {
        customsProbeActive = false;
        host->log("advanced-map-generator placement trace totals: %u calls, %u customs calls, %u unreadable types.",
                  placementCalls, customsCalls, unreadablePlacementTypes);
        LogCustomsHouses("after city generation");
    }
    originalPause(duration);
}
}

void Install(const TsmHost& services)
{
    host = &services;
    auto** collisionSlot = host->findIatSlot(host->exeModule, engineName, collisionSymbol);
    auto** pauseSlot = host->findIatSlot(host->exeModule, kernelName, "Sleep");
    const auto engine = static_cast<HMODULE>(host->engineModule);
    constexpr auto heightScale = map_generator::TerrainLayout::gameHeightScale;
    constexpr auto heightOffset = map_generator::TerrainLayout::gameHeightOffset;
    if (std::memcmp(host->exeBase + terrainPauseRva, terrainPauseCall, sizeof(terrainPauseCall)) != 0 ||
        std::memcmp(host->exeBase + newGameCallRva, newGameCall, sizeof(newGameCall)) != 0 ||
        std::memcmp(host->exeBase + resourcesPauseRva, resourcesPauseCall, sizeof(resourcesPauseCall)) != 0 ||
        std::memcmp(host->exeBase + collisionCallRva, collisionCall, sizeof(collisionCall)) != 0 ||
        std::memcmp(host->exeBase + defaultHeightScaleRva, &heightScale, sizeof(heightScale)) != 0 ||
        std::memcmp(host->exeBase + defaultHeightOffsetRva, &heightOffset, sizeof(heightOffset)) != 0 ||
        !pauseSlot || !*pauseSlot || *pauseSlot != reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA(kernelName), "Sleep")) ||
        !collisionSlot || *collisionSlot != reinterpret_cast<void*>(GetProcAddress(engine, collisionSymbol)) ||
        !Bind(getTexture, "?GetHeightmapTexture@C3D_TERRAIN@@QEAAPEAVC3DAPI_TEXTURE@@XZ", 0x29590) ||
        !Bind(getWidth, "?GetHeightmapSizeX@C3D_TERRAIN@@QEAAHXZ", 0x29570) ||
        !Bind(getHeight, "?GetHeightmapSizeZ@C3D_TERRAIN@@QEAAHXZ", 0x29580) ||
        !Bind(getFormat, "?GetFormat@C3DAPI_TEXTURE@@QEAA?AW4_C3DFORMAT@@XZ", 0x14240) ||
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
    customsProbeAvailable = installed &&
        std::memcmp(host->exeBase + citiesPauseRva, citiesPauseCall, sizeof(citiesPauseCall)) == 0 &&
        std::memcmp(host->exeBase + buildingsPauseRva, buildingsPauseCall, sizeof(buildingsPauseCall)) == 0;
    host->log("advanced-map-generator customs placement check %s.", customsProbeAvailable ? "available" : "disabled");
    if (customsProbeAvailable) {
        const bool traceReady = host->installInlineHook(host->exeBase + placeBuildingRva,
            reinterpret_cast<void*>(ObserveBuildingPlacement), reinterpret_cast<void**>(&originalPlaceBuilding),
            placeBuildingPrologue, sizeof(placeBuildingPrologue), "Advanced Map Generator customs placement trace");
        host->log("advanced-map-generator customs placement trace %s.", traceReady ? "available" : "disabled");
    }
}

bool Available()
{
    return installed;
}

bool Armed()
{
    return armed;
}

bool Arm(std::vector<float> heightmap)
{
    if (!installed || heightmap.size() != HeightmapDds::size * HeightmapDds::size) {
        return false;
    }
    auto input = std::make_unique<HeightmapDds>();
    input->samples = std::move(heightmap);
    std::lock_guard lock(requestMutex);
    request = std::move(input);
    armed = true;
    host->log("advanced-map-generator generated heightmap ready for the next default map.");
    return true;
}

void Cancel()
{
    std::lock_guard lock(requestMutex);
    request.reset();
    armed = false;
}
}
