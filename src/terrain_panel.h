#pragma once

struct ID3D11Device;
struct TsmHost;

namespace terrain_panel {
enum class Action { KeepOpen, Back, Escape, Launch };
Action Draw(ID3D11Device* device, const TsmHost& host, bool escapePressed);
void Close();
}
