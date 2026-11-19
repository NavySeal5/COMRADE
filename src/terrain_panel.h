#pragma once

struct ID3D11Device;
struct TsmHost;

namespace terrain_panel {
struct PanelSize { float width, height; };
enum class Action { KeepOpen, Back, Escape, Launch };
PanelSize WindowSize();
void Open();
Action Draw(ID3D11Device* device, const TsmHost& host, bool escapePressed);
void Close();
}
