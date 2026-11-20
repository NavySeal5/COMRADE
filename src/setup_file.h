#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace setup_file {
std::filesystem::path Directory();
bool ValidName(std::string_view name);
bool Read(const std::filesystem::path& path, std::string& text);
bool Write(const std::filesystem::path& path, std::string_view text, bool replaceExisting = false);
bool Delete(const std::filesystem::path& path);
}
