#pragma once

#include "game_version.h"

struct TsmHost;

namespace map_menu {
void Install(const TsmHost& host, GameVersion version);
}
