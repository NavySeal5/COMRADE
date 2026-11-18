#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <memory>
#include <thread>
#include <utility>

#include "default_terrain.h"
#include "imgui.h"
#include "terrain_panel.h"
#include "tesmio_api.h"
#include "test_map_handoff.h"

namespace terrain_panel {
namespace {
using map_generator::TerrainLayout;
using map_generator::TerrainSetup;
using Microsoft::WRL::ComPtr;

struct Work {
    TerrainSetup setup;
    std::shared_ptr<const TerrainLayout> layout;
    std::vector<float> samples;
    bool full = false;
};

TerrainSetup settings;
char seedText[21] = "1";
TerrainSetup previewSetup;
std::shared_ptr<const TerrainLayout> preview;
ComPtr<ID3D11ShaderResourceView> previewTexture;
std::future<Work> pending;
bool discard = false;
bool generating = false;
const char* error = nullptr;

void StartWork(TerrainSetup setup, bool full)
{
    auto cached = setup == previewSetup ? preview : nullptr;
    std::packaged_task<Work()> work([setup, full, cached = std::move(cached)] {
        Work result{setup, cached, {}, full};
        if (!result.layout) {
            result.layout = std::make_shared<TerrainLayout>(map_generator::GenerateDefaultTerrain(setup));
        }
        if (full) result.samples = map_generator::MakeGameHeightmap(*result.layout);
        return result;
    });
    auto result = work.get_future();
    std::thread worker(std::move(work));
    worker.detach();
    pending = std::move(result);
    generating = full;
    discard = false;
    error = nullptr;
}

void UploadPreview(ID3D11Device* device)
{
    constexpr int size = TerrainLayout::size;
    std::vector<std::uint32_t> pixels(size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float height = preview->elevation[(size - 1 - y) * size + x];
            const auto light = static_cast<int>(std::clamp(height / 2.8f, 0.0f, 125.0f));
            const auto depth = static_cast<int>(std::clamp(-height, 0.0f, 42.0f));
            pixels[y * size + x] = height < 0 ? IM_COL32(32, 112 - depth, 152 - depth, 255) :
                IM_COL32(75 + light, 119 + light / 2, 70 + light, 255);
        }
    }
    D3D11_TEXTURE2D_DESC description{};
    description.Width = size;
    description.Height = size;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data{pixels.data(), size * sizeof(std::uint32_t), 0};
    previewTexture.Reset();
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(device->CreateTexture2D(&description, &data, &texture))) {
        device->CreateShaderResourceView(texture.Get(), nullptr, &previewTexture);
    }
    if (!previewTexture) error = "The preview image could not be displayed.";
}

bool ReadResult(ID3D11Device* device, const TsmHost& host, const TerrainSetup& setup, bool valid)
{
    if (!pending.valid() || pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    generating = false;
    try {
        auto result = pending.get();
        if (discard || !valid || result.setup != setup) return false;
        if (preview != result.layout || !previewTexture) {
            preview = std::move(result.layout);
            previewSetup = result.setup;
            UploadPreview(device);
        }
        if (result.full) {
            if (!test_map_handoff::Arm(std::move(result.samples))) {
                error = "The game could not prepare this terrain for launch.";
                return false;
            }
            host.log("advanced-map-generator seed %llu, water %.1f%%, coast %.1f%%, hills %d.",
                     static_cast<unsigned long long>(setup.seed), preview->waterPercent,
                     preview->coastPercent, preview->hillCount);
            return true;
        }
    } catch (const std::exception&) {
        error = "Terrain generation failed. Try again with the same settings.";
    }
    return false;
}

void Run(TerrainSetup setup, bool full)
{
    try {
        StartWork(setup, full);
    } catch (const std::exception&) {
        error = "Terrain generation could not start. Try again.";
    }
}

void DrawPreview(const TerrainSetup& setup, bool valid)
{
    constexpr float imageSize = 257.0f;
    ImGui::BeginGroup();
    if (previewTexture) {
        const auto corner = ImGui::GetCursorScreenPos();
        ImGui::Image(reinterpret_cast<ImTextureID>(previewTexture.Get()), {imageSize, imageSize});
        constexpr float inset = imageSize * TerrainLayout::playableMin / (TerrainLayout::size - 1);
        ImGui::GetWindowDrawList()->AddRect({corner.x + inset, corner.y + inset},
            {corner.x + imageSize - inset, corner.y + imageSize - inset}, IM_COL32(245, 232, 180, 255));
    } else {
        const auto corner = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(corner, {corner.x + imageSize, corner.y + imageSize},
                                                IM_COL32(22, 31, 38, 255));
        ImGui::Dummy({imageSize, imageSize});
    }
    if (!preview) {
        ImGui::TextDisabled("Select Preview to see the terrain.");
    } else {
        ImGui::Text("Water %.1f%%   Coast %.1f%%", preview->waterPercent, preview->coastPercent);
        ImGui::Text("Hills %d of %d   Max slope %.1f deg", preview->hillCount,
                    previewSetup.hillCount, preview->maxHillSlope);
        if (!valid || setup != previewSetup) {
            ImGui::TextDisabled("Preview is out of date.");
        } else if (std::abs(preview->waterPercent - static_cast<float>(setup.waterPercent)) >= 0.5f ||
                   preview->hillCount != setup.hillCount) {
            ImGui::TextDisabled("Some targets could not fit.");
        } else {
            ImGui::TextDisabled("Estimates. The line marks the playable border.");
        }
    }
    ImGui::EndGroup();
}
}

bool Draw(ID3D11Device* device, const TsmHost& host)
{
    ImGui::BeginGroup();
    ImGui::TextUnformatted("Default biome");
    ImGui::Spacing();
    ImGui::BeginDisabled(generating || test_map_handoff::Armed());
    ImGui::PushItemWidth(150.0f);
    ImGui::InputText("Seed", seedText, sizeof(seedText), ImGuiInputTextFlags_CharsDecimal);
    constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
    ImGui::SliderInt("Water coverage (%)", &settings.waterPercent, 0, 100, "%d", clamp);
    ImGui::SliderInt("Coastal border (%)", &settings.coastPercent, 0, 100, "%d", clamp);
    ImGui::SliderInt("Hill regions", &settings.hillCount, 0, 12, "%d", clamp);
    ImGui::SliderInt("Hill height (m)", &settings.hillHeight, 20, TerrainSetup::maxHillHeight, "%d", clamp);
    ImGui::SliderInt("Max hill slope (deg)", &settings.hillSlope, 2, 45, "%d", clamp);
    ImGui::PopItemWidth();
    ImGui::EndDisabled();

    auto setup = settings;
    const bool valid = map_generator::ParseSeed(seedText, setup.seed) && map_generator::IsValid(setup);
    const auto ready = ReadResult(device, host, setup, valid);
    ImGui::Spacing();
    if (test_map_handoff::Armed()) {
        if (ImGui::Button("Cancel launch")) test_map_handoff::Cancel();
    } else {
        ImGui::BeginDisabled(!valid || pending.valid());
        if (ImGui::Button("Preview")) Run(setup, false);
        ImGui::SameLine();
        ImGui::BeginDisabled(!test_map_handoff::Available());
        if (ImGui::Button("Generate")) Run(setup, true);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    }
    if (!valid) ImGui::TextDisabled("Enter a valid unsigned 64-bit seed.");
    else if (pending.valid() && !discard) ImGui::TextDisabled(generating ? "Generating terrain..." : "Preparing preview...");
    else if (error) ImGui::TextWrapped("%s", error);
    else if (!test_map_handoff::Available()) ImGui::TextDisabled("Map launch is unavailable on this build.");
    ImGui::EndGroup();
    ImGui::SameLine(0, 22.0f);
    DrawPreview(setup, valid);
    return ready;
}

void Close()
{
    discard = pending.valid();
    generating = false;
    error = nullptr;
}
}
