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
#include "customs.h"
#include "deposits.h"
#include "imgui.h"
#include "terrain_panel.h"
#include "tesmio_api.h"
#include "test_map_handoff.h"

namespace terrain_panel {
namespace {
using map_generator::TerrainLayout;
using map_generator::TerrainSetup;
using map_generator::DepositSetup;
using map_generator::DepositPlan;
using map_generator::CustomsSetup;
using map_generator::CustomsPlan;
using Microsoft::WRL::ComPtr;

struct Work {
    TerrainSetup setup;
    DepositSetup deposits;
    CustomsSetup customs;
    std::shared_ptr<const TerrainLayout> layout;
    DepositPlan plan;
    CustomsPlan customsPlan;
    map_generator::ResourceMaps resourceMaps;
    map_generator::GravelMask gravel;
    std::vector<float> samples;
    bool full = false;
};

TerrainSetup settings;
DepositSetup depositSettings;
CustomsSetup customsSettings;
int selectedDeposit = 0;
int selectedFaction = 0;
char seedText[21] = "1";
TerrainSetup previewSetup;
DepositSetup previewDepositSetup;
DepositPlan previewDeposits;
CustomsPlan previewCustoms;
std::shared_ptr<const TerrainLayout> preview;
ComPtr<ID3D11ShaderResourceView> previewTexture;
std::future<Work> pending;
bool discard = false;
bool generating = false;
const char* error = nullptr;

void StartWork(TerrainSetup setup, DepositSetup deposits, CustomsSetup customs, bool full, bool acceptShortage)
{
    auto cached = setup == previewSetup ? preview : nullptr;
    std::packaged_task<Work()> work([setup, deposits, customs, full, acceptShortage, cached = std::move(cached)] {
        Work result;
        result.setup = setup;
        result.deposits = deposits;
        result.customs = customs;
        result.layout = cached;
        if (!result.layout) {
            result.layout = std::make_shared<TerrainLayout>(map_generator::GenerateDefaultTerrain(setup));
        }
        result.plan = map_generator::PlanDeposits(setup.seed, *result.layout, deposits);
        result.customsPlan = map_generator::PlanCustoms(setup.seed, *result.layout, customs);
        result.full = full && (!result.customsPlan.NeedsApproval() || acceptShortage);
        if (result.full) {
            result.samples = map_generator::MakeGameHeightmap(*result.layout);
            result.resourceMaps = map_generator::MakeResourceMaps(result.plan);
            result.gravel = map_generator::MakeGravelMask(result.plan);
        }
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
        if (discard || !valid || result.setup != setup || result.deposits != depositSettings ||
            result.customs != customsSettings) return false;
        if (preview != result.layout || !previewTexture) {
            preview = std::move(result.layout);
            previewSetup = result.setup;
            UploadPreview(device);
        }
        previewDepositSetup = result.deposits;
        previewDeposits = std::move(result.plan);
        previewCustoms = std::move(result.customsPlan);
        if (result.full) {
            if (!test_map_handoff::Arm(std::move(result.samples), std::move(result.resourceMaps),
                                       std::move(result.gravel), previewCustoms)) {
                error = "The game could not prepare this map for launch.";
                return false;
            }
            host.log("advanced-map-generator seed %llu, water %.1f%%, coast %.1f%%, hills %d.",
                     static_cast<unsigned long long>(setup.seed), preview->waterPercent,
                     preview->coastPercent, preview->hillCount);
            for (std::size_t type = 0; type < previewDeposits.size(); ++type) {
                const auto& resource = result.deposits[type];
                const auto& patches = previewDeposits[type];
                host.log("advanced-map-generator %s deposits: %zu patches, target area %.2f km2, spacing %.2f km, richness %d%%, enabled %d.",
                         map_generator::depositNames[type], patches.size(), resource.areaKm2,
                         resource.spacingKm, resource.richness, static_cast<int>(resource.enabled));
                for (const auto& patch : patches) {
                    host.log("advanced-map-generator %s center (%d, %d) radius %.3f texels, richness byte %u.",
                             map_generator::depositNames[type], patch.column, patch.row, patch.radius,
                             static_cast<unsigned>(patch.richness));
                }
            }
            return true;
        }
    } catch (const std::exception&) {
        error = "Map generation failed. Try again with the same settings.";
    }
    return false;
}

void Run(TerrainSetup setup, bool full, bool acceptShortage = false)
{
    try {
        StartWork(setup, depositSettings, customsSettings, full, acceptShortage);
    } catch (const std::exception&) {
        error = "Terrain generation could not start. Try again.";
    }
}

bool CurrentCustomsPreview(const TerrainSetup& setup, bool valid)
{
    return valid && preview && setup == previewSetup && customsSettings.enabled && previewCustoms.setup == customsSettings;
}

void DrawCustomsCounts()
{
    ImGui::TextUnformatted("Planned customs houses");
    for (std::size_t faction = 0; faction < map_generator::customsFactions.size(); ++faction) {
        ImGui::TextUnformatted(map_generator::customsFactions[faction]);
        const auto& planned = previewCustoms.planned[faction];
        const auto& requested = customsSettings.counts[faction];
        for (std::size_t type = 0; type < planned.size(); ++type) {
            ImGui::BulletText("%s  %d of %d", map_generator::customsTypes[type], planned[type], requested[type]);
        }
        if (!previewCustoms.HasRoadAccess(faction)) {
            ImGui::TextUnformatted("No road access for this faction.");
        }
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
        if (!valid || setup != previewSetup || depositSettings != previewDepositSetup ||
            customsSettings != previewCustoms.setup) {
            ImGui::TextDisabled("Preview is out of date.");
        } else if (std::abs(preview->waterPercent - static_cast<float>(setup.waterPercent)) >= 0.5f ||
                   preview->hillCount != setup.hillCount) {
            ImGui::TextDisabled("Some targets could not fit.");
        } else {
            ImGui::TextDisabled("Estimates. The line marks the playable border.");
        }
        if (CurrentCustomsPreview(setup, valid)) DrawCustomsCounts();
        if (valid && setup == previewSetup && depositSettings == previewDepositSetup) {
            const auto type = static_cast<std::size_t>(selectedDeposit);
            const auto& resource = depositSettings[type];
            const auto count = previewDeposits[type].size();
            const int target = resource.enabled && resource.richness > 0 ? map_generator::depositCounts[type] : 0;
            ImGui::Text("%s %zu of %d patches, %.2f km2 total", map_generator::depositNames[type], count, target,
                        static_cast<double>(count) * resource.areaKm2);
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
    if (ImGui::TreeNode("Deposits")) {
        ImGui::Combo("Resource", &selectedDeposit, map_generator::depositNames.data(),
                     static_cast<int>(map_generator::depositNames.size()));
        auto& resource = depositSettings[static_cast<std::size_t>(selectedDeposit)];
        ImGui::Checkbox("Available", &resource.enabled);
        ImGui::BeginDisabled(!resource.enabled);
        ImGui::SliderInt("Richness (%)", &resource.richness, 0, 100, "%d", clamp);
        ImGui::SliderFloat("Patch area (km2)", &resource.areaKm2, 0.25f, 4.0f, "%.2f", clamp);
        ImGui::SliderFloat("Patch spacing (km)", &resource.spacingKm, 0.0f, 6.0f, "%.2f", clamp);
        ImGui::EndDisabled();
        ImGui::TreePop();
    }
    if (ImGui::TreeNode("Customs houses")) {
        ImGui::BeginDisabled(!test_map_handoff::CustomsAvailable());
        ImGui::Checkbox("Set customs house counts", &customsSettings.enabled);
        ImGui::BeginDisabled(!customsSettings.enabled);
        ImGui::Combo("Faction", &selectedFaction, map_generator::customsFactions.data(),
                     static_cast<int>(map_generator::customsFactions.size()));
        ImGui::PushID(selectedFaction);
        auto& counts = customsSettings.counts[static_cast<std::size_t>(selectedFaction)];
        for (std::size_t type = 0; type < counts.size(); ++type) {
            ImGui::SliderInt(map_generator::customsTypes[type], &counts[type], 0, CustomsSetup::maxCount, "%d", clamp);
        }
        ImGui::PopID();
        ImGui::SliderFloat("Min. spacing (km)", &customsSettings.spacingKm, 0.0f, 6.0f, "%.2f", clamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (!test_map_handoff::CustomsAvailable()) ImGui::TextDisabled("Customs controls are unavailable on this build.");
        ImGui::TreePop();
    }
    ImGui::PopItemWidth();
    ImGui::EndDisabled();

    auto setup = settings;
    const bool valid = map_generator::ParseSeed(seedText, setup.seed) && map_generator::IsValid(setup) &&
                       map_generator::IsValid(depositSettings);
    const auto ready = ReadResult(device, host, setup, valid);
    const bool needsApproval = CurrentCustomsPreview(setup, valid) && previewCustoms.NeedsApproval();
    const bool shortage = needsApproval && previewCustoms.Shortage();
    const bool needsEmptyMap = customsSettings.enabled && !test_map_handoff::EmptyMapSelected();
    ImGui::Spacing();
    if (test_map_handoff::Armed()) {
        if (ImGui::Button("Cancel launch")) test_map_handoff::Cancel();
    } else {
        ImGui::BeginDisabled(!valid || pending.valid());
        if (ImGui::Button("Preview")) Run(setup, false);
        ImGui::SameLine();
        ImGui::BeginDisabled(!test_map_handoff::Available() || needsEmptyMap);
        if (needsApproval) {
            if (ImGui::Button(shortage ? "Use available sites" : "Generate without road access")) Run(setup, true, true);
        } else if (ImGui::Button("Generate")) {
            Run(setup, true);
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    }
    if (!valid) ImGui::TextDisabled("Check the seed and map settings.");
    else if (pending.valid() && !discard) ImGui::TextDisabled(generating ? "Generating map..." : "Preparing preview...");
    else if (error) ImGui::TextWrapped("%s", error);
    else if (!test_map_handoff::Available()) ImGui::TextDisabled("Map launch is unavailable on this build.");
    else if (needsEmptyMap) ImGui::TextWrapped("Select Don't build anything in Random Map Settings.");
    else if (shortage) ImGui::TextWrapped("Some houses do not fit. Edit the settings or use the available sites.");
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
