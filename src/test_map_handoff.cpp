#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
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
using map_generator::HeightmapDds;

constexpr char engineName[] = "C3DDLL64.dll";
constexpr char kernelName[] = "KERNEL32.dll";
constexpr char collisionSymbol[] = "?RegenerateCollisionDataSoviet@C3D_TERRAIN@@QEAAXXZ";
constexpr std::size_t newGameCallRva = 0x437CB7;
constexpr std::size_t terrainPauseRva = 0x437C9C;
constexpr std::size_t resourcesPauseRva = 0x437CD2;
constexpr std::size_t collisionCallRva = 0x24C4FD;
constexpr std::size_t mapNameRva = 0x9962B0;
constexpr std::size_t defaultHeightScaleRva = 0x90AFAC;
constexpr std::size_t defaultHeightOffsetRva = 0x90B61C;
constexpr char defaultMap[] = "terrainblank";

constexpr unsigned char newGameCall[] = {0xE8, 0x64, 0xFC, 0xE0, 0xFF};
constexpr unsigned char terrainPauseCall[] = {0xFF, 0x15, 0x3E, 0x5B, 0x43, 0x00};
constexpr unsigned char resourcesPauseCall[] = {0xFF, 0x15, 0x08, 0x5B, 0x43, 0x00};
constexpr unsigned char collisionCall[] = {0xFF, 0x15, 0xC5, 0x0B, 0x62, 0x00};

const TsmHost* host = nullptr;
Pause originalPause = nullptr;
Action originalCollision = nullptr;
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
    } else {
        host->log("advanced-map-generator test heightmap skipped. Select Create new default map for this test.");
    }
}

void WINAPI ObserveLoadingPause(DWORD duration)
{
    const auto* caller = _ReturnAddress();
    // Keep the stock generator call and its arguments intact. The game calls
    // Sleep on this thread immediately before terrain and before resources.
    if (armed && caller == host->exeBase + terrainPauseRva + sizeof(terrainPauseCall)) {
        BeginTerrainPass();
    } else if (activeHeightmap && caller == host->exeBase + resourcesPauseRva + sizeof(resourcesPauseCall)) {
        activeHeightmap.reset();
        host->log("advanced-map-generator %s.", applied ? "finished the test terrain pass" :
                  "test heightmap skipped. The game kept the stock terrain");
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
