#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <cstring>

#include "tesmio_api.h"
#include "map_menu.h"

namespace {
constexpr DWORD baselineTimestamp = 0x6A8D4087;
constexpr std::size_t baselineImageSize = 0x00A9D000;
const TsmHost* baselineHost = nullptr;

static_assert(TSM_API_VERSION == 4);

bool MatchesBaseline(const TsmHost& host)
{
    const auto gameModule = GetModuleHandleW(L"SOVIET64.exe");
    if (!gameModule || host.exeModule != gameModule ||
        host.exeBase != reinterpret_cast<const unsigned char*>(gameModule) ||
        host.exeSize != baselineImageSize) {
        return false;
    }

    IMAGE_DOS_HEADER dosHeader{};
    std::memcpy(&dosHeader, host.exeBase, sizeof(dosHeader));
    if (dosHeader.e_magic != IMAGE_DOS_SIGNATURE ||
        dosHeader.e_lfanew < static_cast<LONG>(sizeof(dosHeader)) ||
        static_cast<std::size_t>(dosHeader.e_lfanew) > host.exeSize - sizeof(IMAGE_NT_HEADERS64)) {
        return false;
    }

    IMAGE_NT_HEADERS64 peHeader{};
    std::memcpy(&peHeader, host.exeBase + dosHeader.e_lfanew, sizeof(peHeader));
    return host.apiVersion == TSM_API_VERSION && peHeader.Signature == IMAGE_NT_SIGNATURE &&
           peHeader.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
           peHeader.FileHeader.TimeDateStamp == baselineTimestamp &&
           peHeader.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
           peHeader.OptionalHeader.SizeOfImage == baselineImageSize;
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
    const bool matches = MatchesBaseline(*host);
    baselineHost = matches ? host : nullptr;
    host->log("advanced-map-generator %s initialized. Host API %u. WRSR 1.1.1.13 baseline check %s.",
              info->version, host->apiVersion, matches ? "passed" : "failed");
    return 0;
}

extern "C" __declspec(dllexport) int TsmPluginStart()
{
    if (baselineHost) {
        map_menu::Install(*baselineHost);
    }
    return 0;
}
