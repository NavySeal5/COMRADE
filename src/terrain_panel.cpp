#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <future>
#include <memory>
#include <optional>
#include <random>
#include <thread>
#include <utility>

#include "default_terrain.h"
#include "customs.h"
#include "deposits.h"
#include "imgui.h"
#include "map_setup.h"
#include "preview_coordinates.h"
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
using map_generator::MapSettings;
using map_generator::SetupError;
using map_generator::Biome;
using map_generator::BiomeIndex;
using map_generator::biomes;
using Microsoft::WRL::ComPtr;

struct Request {
    MapSettings settings;
    bool full;
    bool acceptShortage;
};

struct Work {
    MapSettings settings;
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
Biome biomeSettings = Biome::Default;
int selectedDeposit = 0;
int selectedFaction = 0;
int depositLayer = 1;
bool showCustoms = true;
char seedText[21] = "1";
MapSettings previewSettings;
DepositPlan previewDeposits;
CustomsPlan previewCustoms;
std::shared_ptr<const TerrainLayout> preview;
ComPtr<ID3D11ShaderResourceView> previewTexture;
std::future<Work> pending;
std::optional<Request> queued;
bool discard = false;
bool generating = false;
const char* error = nullptr;
const char* sharingMessage = nullptr;
bool sharingError = false;

void StartWork(Request request)
{
    const auto cached = request.settings.setup == previewSettings.setup ? preview : nullptr;
    std::packaged_task<Work()> work([request, cached] {
        const auto& setup = request.settings.setup;
        Work result;
        result.settings = request.settings;
        result.layout = cached;
        if (!result.layout) {
            result.layout = std::make_shared<TerrainLayout>(map_generator::GenerateDefaultTerrain(setup));
        }
        result.plan = map_generator::PlanDeposits(setup.seed, *result.layout, request.settings.deposits);
        result.customsPlan = map_generator::PlanCustoms(setup.seed, *result.layout, request.settings.customs);
        result.full = request.full && (!result.customsPlan.NeedsApproval() || request.acceptShortage);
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
    generating = request.full;
    discard = false;
    error = nullptr;
}

void UploadPreview(ID3D11Device* device, Biome biome)
{
    constexpr int size = TerrainLayout::size;
    struct LandColor { int red, green, blue; };
    constexpr std::array landColors{
        LandColor{75, 119, 70}, LandColor{157, 117, 67},
        LandColor{37, 93, 52}, LandColor{77, 109, 103},
    };
    const auto land = landColors[BiomeIndex(biome)];
    std::vector<std::uint32_t> pixels(size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float height = preview->elevation[(size - 1 - y) * size + x];
            const auto light = static_cast<int>(std::clamp(height / 2.8f, 0.0f, 125.0f));
            const auto depth = static_cast<int>(std::clamp(-height, 0.0f, 42.0f));
            pixels[y * size + x] = height < 0 ? IM_COL32(32, 112 - depth, 152 - depth, 255) :
                IM_COL32(std::min(255, land.red + light), land.green + light / 2, land.blue + light, 255);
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

void Run(Request request)
{
    error = nullptr;
    if (pending.valid()) {
        queued = request;
        discard = true;
        generating = request.full;
        return;
    }
    try {
        StartWork(request);
    } catch (const std::exception&) {
        error = "Map preparation could not start. Try again.";
    }
}

void DiscardWork()
{
    queued.reset();
    discard = pending.valid();
    generating = false;
}

bool WriteClipboard(std::string_view text)
{
    const auto owner = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
    if (!owner) return false;
    const auto memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    if (!memory) return false;
    auto* buffer = static_cast<wchar_t*>(GlobalLock(memory));
    if (!buffer) {
        GlobalFree(memory);
        return false;
    }
    // Seed text and setup codes from this generator contain only ASCII characters.
    *std::copy(text.begin(), text.end(), buffer) = L'\0';
    GlobalUnlock(memory);
    bool copied = false;
    if (OpenClipboard(owner)) {
        copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
        CloseClipboard();
    }
    if (!copied) GlobalFree(memory);
    return copied;
}

void SetSharingMessage(const char* message, bool failed = false)
{
    sharingMessage = message;
    sharingError = failed;
}

const char* SetupErrorText(SetupError status)
{
    switch (status) {
    case SetupError::Format: return "This is not a COMRADE setup code.";
    case SetupError::FormatVersion: return "This setup format version is not supported.";
    case SetupError::GeneratorVersion: return "This generator version is not supported.";
    case SetupError::MapData: return "This map data version is not supported.";
    case SetupError::Biome: return "This biome is not available.";
    case SetupError::Seed: return "The setup contains an invalid seed.";
    case SetupError::Settings: return "A setup value is out of range.";
    default: return "The setup code is invalid or incomplete.";
    }
}

void ApplySharedSettings(const MapSettings& value)
{
    settings = value.setup;
    depositSettings = value.deposits;
    customsSettings = value.customs;
    biomeSettings = value.biome;
    const auto end = std::to_chars(seedText, seedText + sizeof(seedText) - 1, settings.seed).ptr;
    *end = '\0';
    Run({value, false, false});
}

enum class SharingAction { NewSeed, CopySeed, PasteSeed, CopySetup, PasteSetup };

void Share(SharingAction action)
{
    auto terrain = settings;
    const bool validSeed = map_generator::ParseSeed(seedText, terrain.seed);
    MapSettings value{terrain, depositSettings, customsSettings, biomeSettings};
    switch (action) {
    case SharingAction::NewSeed: {
        std::random_device random;
        const auto high = static_cast<std::uint64_t>(random());
        auto seed = (high << 32) | random();
        if (validSeed && seed == terrain.seed) ++seed;
        value.setup.seed = seed;
        ApplySharedSettings(value);
        SetSharingMessage("New seed selected.");
        break;
    }
    case SharingAction::CopySeed:
    case SharingAction::CopySetup: {
        const bool setup = action == SharingAction::CopySetup;
        if (!validSeed) {
            SetSharingMessage("Enter a valid seed first.", true);
        } else if (setup && !map_generator::IsValid(value)) {
            SetSharingMessage("Check the map settings.", true);
        } else if (WriteClipboard(setup ? map_generator::EncodeSetup(value) : std::to_string(terrain.seed))) {
            SetSharingMessage(setup ? "Setup copied." : "Seed copied.");
        } else {
            SetSharingMessage("Cannot write to the clipboard.", true);
        }
        break;
    }
    case SharingAction::PasteSeed:
    case SharingAction::PasteSetup: {
        const char* text = ImGui::GetClipboardText();
        if (!text || !*text) {
            SetSharingMessage("The clipboard has no text.", true);
            break;
        }
        if (action == SharingAction::PasteSeed) {
            if (!map_generator::ParseSharedSeed(text, value.setup.seed)) {
                SetSharingMessage("Paste a decimal seed from 0 to 18446744073709551615.", true);
                break;
            }
            ApplySharedSettings(value);
            SetSharingMessage("Seed applied.");
        } else {
            const auto status = map_generator::DecodeSetup(text, value);
            if (status != SetupError::None) {
                SetSharingMessage(SetupErrorText(status), true);
            } else if (value.biome != Biome::Default && !test_map_handoff::BiomeAvailable(value.biome)) {
                SetSharingMessage("This biome is not available in the game.", true);
            } else if (value.customs.enabled && !test_map_handoff::CustomsAvailable()) {
                SetSharingMessage("Customs controls are unavailable on this build.", true);
            } else {
                ApplySharedSettings(value);
                SetSharingMessage("Setup applied.");
            }
        }
        break;
    }
    }
}

void DrawSharingControls()
{
    try {
        if (ImGui::Button("New seed")) Share(SharingAction::NewSeed);
        ImGui::SameLine();
        if (ImGui::Button("Copy seed")) Share(SharingAction::CopySeed);
        ImGui::SameLine();
        if (ImGui::Button("Paste seed")) Share(SharingAction::PasteSeed);
        if (ImGui::Button("Copy setup")) Share(SharingAction::CopySetup);
        ImGui::SameLine();
        if (ImGui::Button("Paste setup")) Share(SharingAction::PasteSetup);
    } catch (const std::exception&) {
        SetSharingMessage("The operation failed. Try again.", true);
    }
    if (sharingMessage) {
        const auto wrap = ImGui::GetCursorPosX() + 340.0f;
        ImGui::PushTextWrapPos(wrap);
        if (sharingError) ImGui::TextColored({1.0f, 0.72f, 0.50f, 1.0f}, "%s", sharingMessage);
        else ImGui::TextUnformatted(sharingMessage);
        ImGui::PopTextWrapPos();
    }
}

bool ReadResult(ID3D11Device* device, const TsmHost& host, const MapSettings& current, bool valid)
{
    if (!pending.valid() || pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    generating = false;
    if (discard) {
        // Release the completed result. Only the latest request can replace the preview.
        pending = {};
        discard = false;
        const auto next = std::exchange(queued, std::nullopt);
        if (next && valid && next->settings == current) Run(*next);
        return false;
    }
    try {
        auto result = pending.get();
        if (!valid || result.settings != current) return false;
        if (preview != result.layout || previewSettings.biome != result.settings.biome || !previewTexture) {
            preview = std::move(result.layout);
            UploadPreview(device, result.settings.biome);
        }
        previewSettings = result.settings;
        previewDeposits = std::move(result.plan);
        previewCustoms = std::move(result.customsPlan);
        if (result.full) {
            if (!test_map_handoff::Arm(std::move(result.samples), std::move(result.resourceMaps),
                                       std::move(result.gravel), previewCustoms, current.biome)) {
                error = "The game could not prepare this map. Try again.";
                return false;
            }
            host.log("advanced-map-generator seed %llu, water %.1f%%, coast %.1f%%, hills %d.",
                     static_cast<unsigned long long>(current.setup.seed), preview->waterPercent,
                     preview->coastPercent, preview->hillCount);
            host.log("advanced-map-generator selected biome %s.", biomes[BiomeIndex(current.biome)].name);
            for (std::size_t type = 0; type < previewDeposits.size(); ++type) {
                const auto& resource = result.settings.deposits[type];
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
        host.log("advanced-map-generator preview ready: seed %llu, water %.1f%%, coast %.1f%%, hills %d, %zu planned customs houses.",
                 static_cast<unsigned long long>(current.setup.seed), preview->waterPercent,
                 preview->coastPercent, preview->hillCount, previewCustoms.sites.size());
    } catch (const std::exception&) {
        error = "Map generation failed. Try again with the same settings.";
    }
    return false;
}

void DrawCustomsCounts()
{
    for (std::size_t faction = 0; faction < map_generator::customsFactions.size(); ++faction) {
        ImGui::TextUnformatted(map_generator::customsFactions[faction]);
        const auto& planned = previewCustoms.planned[faction];
        const auto& requested = previewSettings.customs.counts[faction];
        for (std::size_t type = 0; type < planned.size(); ++type) {
            ImGui::BulletText("%s  %d of %d", map_generator::customsTypes[type], planned[type], requested[type]);
        }
        if (!previewCustoms.HasRoadAccess(faction)) {
            ImGui::TextUnformatted("No road access for this faction.");
        }
    }
}

constexpr ImU32 borderColor = IM_COL32(245, 232, 180, 255);
constexpr ImU32 markerOutline = IM_COL32(17, 22, 30, 255);
constexpr std::array factionColors{IM_COL32(83, 175, 255, 255), IM_COL32(251, 107, 108, 255)};
constexpr auto depositLayers = [] {
    std::array<const char*, map_generator::depositNames.size() + 1> labels{"None"};
    std::copy(map_generator::depositNames.begin(), map_generator::depositNames.end(), labels.begin() + 1);
    return labels;
}();

ImU32 DepositColor(unsigned richness)
{
    const auto alpha = 30 + static_cast<int>(richness * 225 / 255);
    return IM_COL32(255, 209, 70, alpha);
}

void DrawCustomsMarker(ImDrawList& draw, ImVec2 center, std::size_t type, ImU32 color)
{
    for (const float radius : {5.0f, 3.5f}) {
        const auto fill = radius == 5.0f ? markerOutline : color;
        switch (type) {
        case 0:
            draw.AddCircleFilled(center, radius, fill);
            break;
        case 1:
            draw.AddRectFilled({center.x - radius, center.y - radius}, {center.x + radius, center.y + radius}, fill);
            break;
        default:
            draw.AddQuadFilled({center.x, center.y - radius}, {center.x + radius, center.y},
                               {center.x, center.y + radius}, {center.x - radius, center.y}, fill);
            break;
        }
    }
}

void DrawLayers(ImVec2 corner, float size, bool hovered)
{
    auto& draw = *ImGui::GetWindowDrawList();
    const auto pixel = [corner, size](map_generator::PreviewPoint point) {
        return ImVec2{corner.x + point.x * size, corner.y + point.y * size};
    };
    constexpr float edge = TerrainLayout::playableBorderMetres;
    draw.AddRect(pixel(map_generator::WorldToPreview(-edge, edge)),
                 pixel(map_generator::WorldToPreview(edge, -edge)), borderColor);
    const auto mouse = ImGui::GetMousePos();
    const map_generator::DepositPatch* hoveredPatch = nullptr;
    const map_generator::CustomsSite* hoveredSite = nullptr;
    draw.PushClipRect(corner, {corner.x + size, corner.y + size}, true);
    if (depositLayer > 0) {
        for (const auto& patch : previewDeposits[static_cast<std::size_t>(depositLayer - 1)]) {
            const auto center = pixel(map_generator::DepositToPreview(patch));
            const auto radius = map_generator::DepositRadiusInPreview(patch) * size;
            const auto outerRichness = map_generator::DepositRichnessAt(patch.richness, 0.94f);
            draw.AddCircleFilled(center, radius, DepositColor(outerRichness));
            draw.AddCircleFilled(center, radius * 0.75f, DepositColor(patch.richness));
            if (hovered && std::hypot(mouse.x - center.x, mouse.y - center.y) <= radius) hoveredPatch = &patch;
        }
    }
    if (showCustoms) {
        float nearest = 7.0f;
        for (const auto& site : previewCustoms.sites) {
            const auto center = pixel(map_generator::WorldToPreview(site.x, site.z));
            DrawCustomsMarker(draw, center, site.type, factionColors[site.faction]);
            if (!hovered) continue;
            const float distance = std::hypot(mouse.x - center.x, mouse.y - center.y);
            if (distance < nearest) {
                hoveredSite = &site;
                nearest = distance;
            }
        }
    }
    draw.PopClipRect();
    if (hoveredSite) {
        ImGui::SetTooltip("%s\n%s\nX %.0f m   Z %.0f m\nPlanned site. The game checks placement.",
                         map_generator::customsFactions[hoveredSite->faction],
                         map_generator::customsTypes[hoveredSite->type], hoveredSite->x, hoveredSite->z);
    } else if (hoveredPatch) {
        ImGui::SetTooltip("%s\nPeak richness %.0f%%", depositLayers[static_cast<std::size_t>(depositLayer)],
                         hoveredPatch->richness * (100.0 / 255.0));
    }
}

void DrawLayerControls()
{
    ImGui::SetNextItemWidth(110.0f);
    ImGui::Combo("Deposit layer", &depositLayer, depositLayers.data(), static_cast<int>(depositLayers.size()));
    ImGui::Checkbox("Show customs houses", &showCustoms);
}

void DrawCustomsLegend()
{
    auto& draw = *ImGui::GetWindowDrawList();
    for (std::size_t faction = 0; faction < factionColors.size(); ++faction) {
        if (faction > 0) ImGui::SameLine();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(factionColors[faction]), "%s",
                           map_generator::customsFactions[faction]);
    }
    for (std::size_t type = 0; type < map_generator::customsTypes.size(); ++type) {
        if (type > 0) ImGui::SameLine();
        const auto origin = ImGui::GetCursorScreenPos();
        DrawCustomsMarker(draw, {origin.x + 5.0f, origin.y + ImGui::GetTextLineHeight() * 0.5f}, type,
                          IM_COL32(220, 225, 230, 255));
        ImGui::Dummy({10.0f, ImGui::GetTextLineHeight()});
        ImGui::SameLine(0, 4.0f);
        ImGui::TextUnformatted(map_generator::customsTypes[type]);
    }
}

void DrawPreview(bool current)
{
    constexpr float imageSize = 257.0f;
    ImGui::BeginGroup();
    DrawLayerControls();
    if (previewTexture) {
        const auto corner = ImGui::GetCursorScreenPos();
        ImGui::Image(reinterpret_cast<ImTextureID>(previewTexture.Get()), {imageSize, imageSize});
        DrawLayers(corner, imageSize, ImGui::IsItemHovered());
    } else {
        const auto corner = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(corner, {corner.x + imageSize, corner.y + imageSize},
                                                IM_COL32(22, 31, 38, 255));
        ImGui::Dummy({imageSize, imageSize});
    }
    if (!previewTexture) {
        ImGui::TextDisabled("Select Preview to see the terrain.");
    } else {
        const auto& setup = previewSettings.setup;
        if (!current) ImGui::Text("Preview is out of date. Seed %llu.", static_cast<unsigned long long>(setup.seed));
        ImGui::Text("%s biome", biomes[BiomeIndex(previewSettings.biome)].name);
        ImGui::TextDisabled("Estimates. The line marks the playable border.");
        ImGui::Text("Water %.1f%% of %d%%", preview->waterPercent, setup.waterPercent);
        ImGui::Text("Coastal border %.1f%% of %d%%", preview->coastPercent, setup.coastPercent);
        ImGui::Text("Hills %d of %d   Max slope %.1f deg", preview->hillCount, setup.hillCount,
                    preview->maxHillSlope);
        if (std::abs(preview->waterPercent - static_cast<float>(setup.waterPercent)) >= 0.5f ||
            std::abs(preview->coastPercent - static_cast<float>(setup.coastPercent)) >= 0.5f ||
            preview->hillCount != setup.hillCount) {
            ImGui::TextDisabled("Some targets could not fit.");
        }
        if (depositLayer > 0) {
            const auto type = static_cast<std::size_t>(depositLayer - 1);
            const auto& resource = previewSettings.deposits[type];
            const auto count = previewDeposits[type].size();
            const int target = resource.enabled && resource.richness > 0 ? map_generator::depositCounts[type] : 0;
            ImGui::Text("%s %zu of %d patches, %.2f km2 total", map_generator::depositNames[type], count, target,
                        static_cast<double>(count) * resource.areaKm2);
            if (target > 0) ImGui::TextDisabled("Brighter color shows higher richness.");
        }
        if (showCustoms) {
            if (previewSettings.customs.enabled) {
                DrawCustomsLegend();
                if (ImGui::TreeNode("Customs counts")) {
                    DrawCustomsCounts();
                    ImGui::TreePop();
                }
                ImGui::TextDisabled("The game checks each site during launch.");
            } else {
                ImGui::TextDisabled("The game selects stock customs sites at launch.");
            }
        }
    }
    ImGui::EndGroup();
}

void DrawBiomeSelection()
{
    if (!ImGui::BeginCombo("Biome", biomes[BiomeIndex(biomeSettings)].name)) return;
    for (std::size_t index = 0; index < biomes.size(); ++index) {
        const auto biome = static_cast<Biome>(index);
        const bool available = biome == Biome::Default || test_map_handoff::BiomeAvailable(biome);
        if (ImGui::Selectable(biomes[index].name, biome == biomeSettings,
                               available ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_Disabled)) {
            biomeSettings = biome;
        }
        if (biome == biomeSettings) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
}
}

Action Draw(ID3D11Device* device, const TsmHost& host, bool escapePressed)
{
    ImGui::BeginGroup();
    ImGui::BeginDisabled(generating || test_map_handoff::Armed());
    ImGui::PushItemWidth(150.0f);
    if (ImGui::InputText("Seed", seedText, sizeof(seedText), ImGuiInputTextFlags_CharsDecimal)) {
        sharingMessage = nullptr;
    }
    DrawSharingControls();
    constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
    if (ImGui::TreeNodeEx("Terrain", ImGuiTreeNodeFlags_DefaultOpen)) {
        DrawBiomeSelection();
        ImGui::SliderInt("Water coverage (%)", &settings.waterPercent, 0, 100, "%d", clamp);
        ImGui::SliderInt("Coastal border (%)", &settings.coastPercent, 0, 100, "%d", clamp);
        ImGui::SliderInt("Hill regions", &settings.hillCount, 0, 12, "%d", clamp);
        ImGui::SliderInt("Hill height (m)", &settings.hillHeight, 20, TerrainSetup::maxHillHeight, "%d", clamp);
        ImGui::SliderInt("Max hill slope (deg)", &settings.hillSlope, 2, 45, "%d", clamp);
        ImGui::TreePop();
    }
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
    const bool validSeed = map_generator::ParseSeed(seedText, setup.seed);
    const MapSettings current{setup, depositSettings, customsSettings, biomeSettings};
    const bool valid = validSeed && map_generator::IsValid(current);
    const bool needsApproval = valid && preview && current == previewSettings && previewCustoms.NeedsApproval();
    const bool shortage = needsApproval && previewCustoms.Shortage();
    const bool canLaunchBiome = test_map_handoff::BiomeAvailable(biomeSettings);
    const bool needsEmptyMap = canLaunchBiome && !test_map_handoff::EmptyMapSelected();
    ImGui::Spacing();
    if (test_map_handoff::Armed()) {
        if (ImGui::Button("Cancel launch")) {
            test_map_handoff::Cancel();
            error = "Launch canceled.";
        }
    } else if (generating) {
        if (ImGui::Button("Cancel generation")) {
            DiscardWork();
            error = "Generation canceled.";
        }
    } else {
        ImGui::BeginDisabled(!valid || generating);
        if (ImGui::Button("Preview")) Run({current, false, false});
        ImGui::SameLine();
        ImGui::BeginDisabled(!canLaunchBiome || needsEmptyMap);
        if (needsApproval) {
            if (ImGui::Button(shortage ? "Use available sites" : "Generate without road access")) Run({current, true, true});
        } else if (ImGui::Button("Generate")) {
            Run({current, true, false});
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    }
    if (!valid) ImGui::TextDisabled("Check the seed and map settings.");
    else if (queued || (pending.valid() && !discard)) {
        ImGui::TextDisabled(generating ? "Generating map..." : "Preparing preview...");
    }
    else if (error) ImGui::TextWrapped("%s", error);
    else if (!test_map_handoff::Available()) ImGui::TextDisabled("Map launch is unavailable on this build.");
    else if (!canLaunchBiome) ImGui::TextWrapped("This biome is not available in the game.");
    else if (needsEmptyMap) ImGui::TextWrapped("Select Don't build anything in Random Map Settings.");
    else if (shortage) ImGui::TextWrapped("Some houses do not fit. Edit the settings or use the available sites.");
    if (const auto* launchError = test_map_handoff::LaunchError()) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 340.0f);
        ImGui::TextWrapped("%s", launchError);
        ImGui::PopTextWrapPos();
    }
    if (needsApproval && (!previewCustoms.HasRoadAccess(0) || !previewCustoms.HasRoadAccess(1))) {
        ImGui::TextWrapped("A faction has no road access.");
    }
    ImGui::Spacing();
    const bool backPressed = ImGui::Button("Back", {110, 28});
    ImGui::EndGroup();
    if (escapePressed || backPressed) return escapePressed ? Action::Escape : Action::Back;
    const bool ready = ReadResult(device, host, current, valid);
    ImGui::SameLine(0, 22.0f);
    DrawPreview(valid && current == previewSettings);
    return ready ? Action::Launch : Action::KeepOpen;
}

void Close()
{
    DiscardWork();
    error = nullptr;
    sharingMessage = nullptr;
}
}
