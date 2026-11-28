#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <cstring>

#include "tesmio_api.h"
#include "map_menu.h"

namespace {
struct GameBuild {
    GameVersion version;
    const char* name;
    DWORD timestamp;
    std::size_t imageSize;
};

constexpr GameBuild gameBuilds[] = {
    {GameVersion::V1_1_1_13, "1.1.1.13", 0x6A8D4087, 0x00A9D000},
    {GameVersion::V1_2_0_9, "1.2.0.9", 0x6B05A574, 0x00AE9000},
};
const TsmHost* supportedHost = nullptr;
GameVersion gameVersion = GameVersion::Unsupported;

static_assert(TSM_API_VERSION == 4);

const GameBuild* FindGameBuild(const TsmHost& host)
{
    const auto gameModule = GetModuleHandleW(L"SOVIET64.exe");
    if (host.apiVersion != TSM_API_VERSION || !gameModule || host.exeModule != gameModule ||
        host.exeBase != reinterpret_cast<const unsigned char*>(gameModule) ||
        host.exeSize < sizeof(IMAGE_DOS_HEADER) + sizeof(IMAGE_NT_HEADERS64)) {
        return nullptr;
    }

    IMAGE_DOS_HEADER dosHeader{};
    std::memcpy(&dosHeader, host.exeBase, sizeof(dosHeader));
    if (dosHeader.e_magic != IMAGE_DOS_SIGNATURE ||
        dosHeader.e_lfanew < static_cast<LONG>(sizeof(dosHeader)) ||
        static_cast<std::size_t>(dosHeader.e_lfanew) > host.exeSize - sizeof(IMAGE_NT_HEADERS64)) {
        return nullptr;
    }

    IMAGE_NT_HEADERS64 peHeader{};
    std::memcpy(&peHeader, host.exeBase + dosHeader.e_lfanew, sizeof(peHeader));
    if (peHeader.Signature != IMAGE_NT_SIGNATURE ||
        peHeader.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        peHeader.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        peHeader.OptionalHeader.SizeOfImage != host.exeSize) {
        return nullptr;
    }
    for (const auto& build : gameBuilds) {
        if (peHeader.FileHeader.TimeDateStamp == build.timestamp && host.exeSize == build.imageSize) {
            return &build;
        }
    }
    return nullptr;
}
}

extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion()
{
    return TSM_API_VERSION;
}

extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* host, TsmPluginInfo* info)
{
    constexpr auto logFieldEnd = offsetof(TsmHost, log) + sizeof(TsmHost::log);
    if (!host || !info || host->apiVersion < TSM_API_VERSION ||
        host->structSize < logFieldEnd || !host->log) {
        return 1;
    }

    info->name = "Advanced Map Generator";
    info->version = AMG_VERSION;
    const auto* build = FindGameBuild(*host);
    supportedHost = build ? host : nullptr;
    gameVersion = build ? build->version : GameVersion::Unsupported;
    if (build) {
        host->log("advanced-map-generator %s initialized. Host API %u. WRSR %s build check passed.",
                  info->version, host->apiVersion, build->name);
    } else {
        host->log("advanced-map-generator %s inactive. Host API %u. The game or host API is unsupported.",
                  info->version, host->apiVersion);
    }
    return 0;
}

extern "C" __declspec(dllexport) int TsmPluginStart()
{
    if (supportedHost) {
        map_menu::Install(*supportedHost, gameVersion);
    }
    return 0;
}
