#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace setup_file {
bool Read(const std::filesystem::path& path, std::string& text);
bool Write(const std::filesystem::path& path, std::string_view text);
}
