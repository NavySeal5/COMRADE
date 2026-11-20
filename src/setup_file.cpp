#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <fstream>
#include "map_setup.h"
#include "setup_file.h"

namespace setup_file {
using map_generator::maxSetupSize;

std::filesystem::path Directory()
{
    wchar_t localAppData[MAX_PATH]{};
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    const std::filesystem::path base(localAppData);
    if (!base.is_absolute()) return {};
    return base / L"COMRADE" / L"Setups";
}

bool ValidName(std::string_view name)
{
    constexpr std::string_view allowed =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -_";
    return !name.empty() && name.size() <= 48 && name.front() != ' ' && name.back() != ' ' &&
           name.find_first_not_of(allowed) == std::string_view::npos;
}

bool Read(const std::filesystem::path& path, std::string& text)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    text.resize(maxSetupSize + 1);
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(file.gcount()));
    return file.eof() && !file.bad() && text.size() <= maxSetupSize;
}

bool Write(const std::filesystem::path& path, std::string_view text, bool replaceExisting)
{
    if (text.size() > maxSetupSize) return false;
    const auto directory = path.has_parent_path() ? path.parent_path() : std::filesystem::path(L".");
    wchar_t temporary[MAX_PATH]{};
    if (!GetTempFileNameW(directory.c_str(), L"amg", 0, temporary)) return false;

    const auto file = CreateFileW(temporary, GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    bool written = false;
    if (file != INVALID_HANDLE_VALUE) {
        DWORD bytesWritten = 0;
        written = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &bytesWritten, nullptr) &&
                  bytesWritten == text.size() && FlushFileBuffers(file);
        written = CloseHandle(file) && written;
    }
    if (written && MoveFileExW(temporary, path.c_str(), replaceExisting ? MOVEFILE_REPLACE_EXISTING : 0)) return true;
    DeleteFileW(temporary);
    return false;
}

bool Delete(const std::filesystem::path& path)
{
    return DeleteFileW(path.c_str()) != FALSE;
}
}
