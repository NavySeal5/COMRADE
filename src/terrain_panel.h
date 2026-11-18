#pragma once

struct ID3D11Device;
struct TsmHost;

namespace terrain_panel {
bool Draw(ID3D11Device* device, const TsmHost& host);
void Close();
}
