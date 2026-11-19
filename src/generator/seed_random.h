#pragma once

#include <cstdint>

namespace map_generator {
inline std::uint64_t Mix(std::uint64_t value)
{
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

inline std::uint64_t Next(std::uint64_t& state)
{
    state += 0x9e3779b97f4a7c15ULL;
    return Mix(state);
}
}
