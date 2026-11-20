#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <future>
#include <initializer_list>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>

#include "default_terrain.h"
#include "customs.h"
#include "deposits.h"
#include "imgui.h"
#include "map_setup.h"
#include "preview_coordinates.h"
#include "setup_file.h"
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

constexpr auto defaultLandscape = map_generator::Landscape::Rivers;
constexpr const auto& defaultPreset = map_generator::landscapePresets[static_cast<std::size_t>(defaultLandscape)];
TerrainSetup settings{
    .waterPercent = defaultPreset.waterPercent,
    .coastPercent = defaultPreset.coastPercent,
    .landscape = defaultLandscape,
};
DepositSetup depositSettings;
CustomsSetup customsSettings;
Biome biomeSettings = Biome::Default;
auto showDeposits = [] {
    std::array<bool, map_generator::depositNames.size()> visible{};
    visible.fill(true);
    return visible;
}();
bool showCustoms = true;
bool showAdvancedDeposits = false;
char seedText[21] = "1";
MapSettings previewSettings;
DepositPlan previewDeposits;
CustomsPlan previewCustoms;
std::shared_ptr<const TerrainLayout> preview;
ComPtr<ID3D11ShaderResourceView> previewTexture;
std::future<Work> pending;
std::optional<Request> queued;
std::optional<MapSettings> requestedSettings;
bool discard = false;
bool generating = false;
const char* error = nullptr;
const char* sharingMessage = nullptr;
bool sharingError = false;
bool setupPanelOpen = false;

struct BiomeFallback {
    MapSettings settings;
    bool limitsAdjusted;
};
std::optional<BiomeFallback> biomeFallback;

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
        result.plan = map_generator::PlanDeposits(setup.seed, *result.layout, request.settings.deposits,
                                                  setup.generatorVersion);
        result.customsPlan = map_generator::PlanCustoms(setup.seed, *result.layout, request.settings.customs);
        result.full = request.full && (!result.customsPlan.NeedsApproval() || request.acceptShortage);
        if (result.full) {
            result.samples = map_generator::MakeGameHeightmap(*result.layout);
            result.resourceMaps = map_generator::MakeResourceMaps(result.plan);
            result.gravel = map_generator::MakeGravelMask(result.plan, *result.layout, setup.seed,
                                                          setup.generatorVersion, result.samples);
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
            const int row = size - 1 - y;
            const auto heightAt = [](int column, int gridRow) {
                return preview->elevation[std::clamp(gridRow, 0, size - 1) * size + std::clamp(column, 0, size - 1)];
            };
            const float height = heightAt(x, row);
            const float slope = heightAt(x + 1, row) - heightAt(x - 1, row) +
                                heightAt(x, row - 1) - heightAt(x, row + 1);
            const auto light = static_cast<int>(std::clamp(height / 4.0f, 0.0f, 95.0f));
            const auto shade = static_cast<int>(std::clamp(slope, -36.0f, 36.0f));
            const auto depth = static_cast<int>(std::clamp(-height, 0.0f, 42.0f));
            const auto channel = [shade](int value) { return std::clamp(value + shade, 0, 255); };
            pixels[y * size + x] = height < 0 ? IM_COL32(32, 112 - depth, 152 - depth, 255) :
                IM_COL32(channel(land.red + light), channel(land.green + light / 2), channel(land.blue + light), 255);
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
    requestedSettings = request.settings;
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

void RefreshPreview(const MapSettings& current)
{
    if (requestedSettings == current) return;
    if (previewTexture && previewSettings == current) {
        requestedSettings = current;
        DiscardWork();
    } else {
        Run({current, false, false});
    }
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

std::uint64_t RandomSeed(std::uint64_t previous)
{
    static std::random_device random;
    std::uint64_t seed;
    do {
        const auto high = static_cast<std::uint64_t>(random());
        seed = (high << 32) | random();
    } while (seed == previous);
    return seed;
}

DepositSetup WithRandomDepositSeeds(DepositSetup deposits)
{
    for (auto& resource : deposits.resources) {
        resource.seed = RandomSeed(resource.seed);
    }
    return deposits;
}

DepositSetup RandomizedDeposits(DepositSetup deposits, std::uint64_t seed)
{
    using map_generator::DepositSettings;
    std::mt19937_64 random(seed);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::uniform_int_distribution<int> richness(0, 100);
    const auto biased = [&] {
        const float draw = unit(random);
        const float squared = draw * draw;
        return squared * squared;
    };
    const auto rounded = [](float value) { return std::round(value * 100.0f) / 100.0f; };
    const auto area = [&] {
        return rounded(std::lerp(DepositSettings::minAllowedArea, DepositSettings::maxAllowedArea, biased()));
    };

    for (auto& resource : deposits.resources) {
        resource.count = static_cast<int>(std::lround(std::lerp(
            static_cast<float>(DepositSettings::minCount), static_cast<float>(DepositSettings::maxCount), biased())));
        resource.richness = richness(random);
        resource.density = static_cast<int>(std::lround(100.0f * biased()));
        const float firstArea = area();
        const float secondArea = area();
        resource.minAreaKm2 = std::min(firstArea, secondArea);
        resource.maxAreaKm2 = std::max(firstArea, secondArea);
        resource.spacingKm = rounded(DepositSettings::maxSpacingKm * biased());
        const auto resourceSeed = random();
        resource.seed = resourceSeed == resource.seed ? resourceSeed + 1 : resourceSeed;
    }
    deposits.hardSteel = unit(random) < 0.25f;
    deposits.steelSpacingKm = rounded(DepositSetup::maxSteelSpacingKm * biased());
    return deposits;
}

map_generator::CustomsCounts RandomCustomsCounts(std::uint64_t seed)
{
    std::mt19937_64 random(seed);
    std::uniform_int_distribution<int> count(0, 2);
    map_generator::CustomsCounts counts{};
    for (auto& faction : counts) {
        for (auto& typeCount : faction) typeCount = count(random);
        if (std::ranges::none_of(faction, [](int value) { return value > 0; })) faction.front() = 1;
    }
    return counts;
}

void WriteSeedText()
{
    const auto end = std::to_chars(seedText, seedText + sizeof(seedText) - 1, settings.seed).ptr;
    *end = '\0';
}

void ApplySharedSettings(const MapSettings& value)
{
    settings = value.setup;
    depositSettings = value.deposits;
    customsSettings = value.customs;
    biomeSettings = value.biome;
    WriteSeedText();
    Run({value, false, false});
}

void LoadSharedSettings(std::string_view text, const char* success)
{
    biomeFallback.reset();
    MapSettings value;
    bool limitsAdjusted = false;
    const auto status = map_generator::DecodeSetup(text, value, &limitsAdjusted);
    if (status != SetupError::None) {
        SetSharingMessage(SetupErrorText(status), true);
    } else if (value.customs.enabled && !test_map_handoff::CustomsAvailable()) {
        SetSharingMessage("Customs controls are unavailable on this build.", true);
    } else if (value.biome != Biome::Default && !test_map_handoff::BiomeAvailable(value.biome)) {
        biomeFallback = BiomeFallback{value, limitsAdjusted};
        SetSharingMessage(nullptr);
    } else {
        ApplySharedSettings(value);
        SetSharingMessage(limitsAdjusted ? "Setup applied with current limits." : success);
    }
}

void DrawBiomeFallback(bool& escapePressed)
{
    if (!biomeFallback) return;
    constexpr auto title = "Biome unavailable";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowSize({std::min(350.0f, ImGui::GetIO().DisplaySize.x - 24.0f), 0.0f}, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    ImGui::TextWrapped("The %s biome is unavailable. Load this setup with the Default biome?",
                       biomes[BiomeIndex(biomeFallback->settings.biome)].name);
    const bool load = ImGui::Button("Load with Default");
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancel") || escapePressed;
    if (load || cancel) {
        auto fallback = *biomeFallback;
        biomeFallback.reset();
        escapePressed = false;
        ImGui::CloseCurrentPopup();
        if (!cancel) {
            fallback.settings.biome = Biome::Default;
            try {
                ApplySharedSettings(fallback.settings);
                SetSharingMessage(fallback.limitsAdjusted ? "Setup loaded with the Default biome and current limits." :
                                                            "Setup loaded with the Default biome.");
            } catch (const std::exception&) {
                SetSharingMessage("The operation failed. Try again.", true);
            }
        }
    }
    ImGui::EndPopup();
}

struct SetupConfirmation {
    std::filesystem::path path;
    std::string name;
    std::optional<std::string> replacement;
};

bool SaveNamedSetup(std::string_view name, std::optional<SetupConfirmation>& confirmation)
{
    if (!setup_file::ValidName(name)) {
        SetSharingMessage("Use 1 to 48 letters, numbers, spaces, hyphens, or underscores. Start and end without a space.", true);
        return false;
    }
    MapSettings value{settings, depositSettings, customsSettings, biomeSettings};
    if (!map_generator::ParseSeed(seedText, value.setup.seed)) {
        SetSharingMessage("Enter a valid seed first.", true);
        return false;
    }
    if (!map_generator::IsValid(value)) {
        SetSharingMessage("Check the map settings.", true);
        return false;
    }

    const auto directory = setup_file::Directory();
    if (directory.empty()) {
        SetSharingMessage("Cannot find the setup folder.", true);
        return false;
    }
    std::error_code errorCode;
    std::filesystem::create_directories(directory, errorCode);
    if (errorCode) {
        SetSharingMessage("Cannot create the setup folder.", true);
        return false;
    }

    const auto path = directory / (std::string(name) + ".json");
    auto code = map_generator::EncodeSetup(value);
    if (std::filesystem::exists(path, errorCode)) {
        if (!std::filesystem::is_regular_file(path, errorCode)) {
            SetSharingMessage("Cannot save a setup at this path.", true);
            return false;
        }
        confirmation = SetupConfirmation{path, std::string(name), std::move(code)};
        SetSharingMessage(nullptr);
        return false;
    }
    const bool written = setup_file::Write(path, code);
    SetSharingMessage(written ? "Setup saved." : "Cannot save the setup. Check the name and folder permissions.", !written);
    return written;
}

struct SavedSetup {
    std::string name;
    std::filesystem::path path;
};

std::vector<SavedSetup> FindSavedSetups()
{
    std::vector<SavedSetup> setups;
    const auto directory = setup_file::Directory();
    if (directory.empty()) throw std::runtime_error("Cannot find the setup folder.");
    if (!std::filesystem::exists(directory)) return setups;

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto& path = entry.path();
        if (_wcsicmp(path.extension().c_str(), L".json") != 0 || !entry.is_regular_file()) continue;
        const auto name = path.stem().u8string();
        setups.push_back({std::string(name.begin(), name.end()), path});
    }
    std::ranges::sort(setups, {}, &SavedSetup::name);
    return setups;
}

void DrawSharingMessage()
{
    if (!sharingMessage) return;
    ImGui::PushTextWrapPos(0.0f);
    if (sharingError) ImGui::TextColored({0.55f, 0.18f, 0.13f, 1.0f}, "%s", sharingMessage);
    else ImGui::TextUnformatted(sharingMessage);
    ImGui::PopTextWrapPos();
}

void DrawSetupPanel(bool openRequested, bool& escapePressed)
{
    static char name[49]{};
    static std::vector<SavedSetup> savedSetups;
    static std::optional<std::size_t> selected;
    static std::optional<SetupConfirmation> confirmation;
    const auto refresh = [&] {
        selected.reset();
        savedSetups.clear();
        try {
            savedSetups = FindSavedSetups();
        } catch (const std::exception&) {
            SetSharingMessage("Cannot read the setup folder.", true);
        }
    };
    if (openRequested) {
        setupPanelOpen = true;
        name[0] = '\0';
        confirmation.reset();
        SetSharingMessage(nullptr);
        refresh();
        ImGui::OpenPopup("Save and load setups");
    }

    const auto screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize({std::min(390.0f, screen.x - 24.0f), 0.0f}, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Save and load setups", &setupPanelOpen,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;

    const bool confirming = confirmation.has_value();
    ImGui::BeginDisabled(confirming || biomeFallback.has_value());
    ImGui::TextUnformatted("Saved setups");
    const float listHeight = ImGui::GetTextLineHeightWithSpacing() * 5.0f;
    if (ImGui::BeginListBox("##SavedSetups", {-FLT_MIN, listHeight})) {
        if (savedSetups.empty()) ImGui::TextUnformatted("No saved setups.");
        for (std::size_t i = 0; i < savedSetups.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const auto& entry = savedSetups[i];
            if (ImGui::Selectable(entry.name.c_str(), selected == i, ImGuiSelectableFlags_NoAutoClosePopups)) {
                selected = i;
                if (setup_file::ValidName(entry.name)) {
                    *std::copy(entry.name.begin(), entry.name.end(), name) = '\0';
                } else {
                    name[0] = '\0';
                }
            }
            ImGui::PopID();
        }
        ImGui::EndListBox();
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##SetupName", "Setup name", name, sizeof(name));
    const bool save = ImGui::Button("Save setup");
    ImGui::SameLine();
    ImGui::BeginDisabled(!selected);
    const bool load = ImGui::Button("Load setup");
    ImGui::SameLine();
    const bool remove = ImGui::Button("Delete");
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool close = ImGui::Button("Close");
    ImGui::EndDisabled();

    if (confirming) {
        const auto& action = *confirmation;
        const bool overwrite = action.replacement.has_value();
        ImGui::Separator();
        ImGui::TextWrapped(overwrite ? "Overwrite \"%s\" with the current settings?" :
                                       "Permanently delete \"%s\"?", action.name.c_str());
        const bool confirmed = ImGui::Button(overwrite ? "Confirm overwrite" : "Confirm delete");
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || escapePressed) {
            escapePressed = false;
            confirmation.reset();
        } else if (confirmed) {
            const bool done = overwrite ? setup_file::Write(action.path, *action.replacement, true) :
                                          setup_file::Delete(action.path);
            SetSharingMessage(overwrite ? (done ? "Setup overwritten." : "Cannot overwrite the setup.") :
                                           (done ? "Setup deleted." : "Cannot delete the setup."), !done);
            confirmation.reset();
            if (done) {
                name[0] = '\0';
                refresh();
            }
        }
    } else if (!biomeFallback && (close || escapePressed)) {
        escapePressed = false;
        setupPanelOpen = false;
        ImGui::CloseCurrentPopup();
    } else if (!biomeFallback) {
        try {
            if (save && SaveNamedSetup(name, confirmation)) {
                name[0] = '\0';
                refresh();
            }
            if (load && selected) {
                std::string text;
                if (setup_file::Read(savedSetups[*selected].path, text)) LoadSharedSettings(text, "Setup loaded.");
                else SetSharingMessage("Cannot read the setup file, or it exceeds 8 KiB.", true);
            }
            if (remove && selected) {
                const auto& entry = savedSetups[*selected];
                confirmation = SetupConfirmation{entry.path, entry.name, std::nullopt};
                SetSharingMessage(nullptr);
            }
        } catch (const std::exception&) {
            SetSharingMessage("The operation failed. Try again.", true);
        }
    }
    DrawBiomeFallback(escapePressed);
    DrawSharingMessage();
    ImGui::EndPopup();
}

enum class SharingAction { NewSeed, CopySeed, PasteSeed, CopySetup, PasteSetup };

void Share(SharingAction action)
{
    auto terrain = settings;
    const bool validSeed = map_generator::ParseSeed(seedText, terrain.seed);
    MapSettings value{terrain, depositSettings, customsSettings, biomeSettings};
    switch (action) {
    case SharingAction::NewSeed: {
        value.setup.seed = RandomSeed(terrain.seed);
        value.deposits = WithRandomDepositSeeds(value.deposits);
        ApplySharedSettings(value);
        SetSharingMessage(nullptr);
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
            if (value.setup.seed != settings.seed) {
                value.deposits = WithRandomDepositSeeds(value.deposits);
            }
            ApplySharedSettings(value);
            SetSharingMessage("Seed applied.");
        } else {
            LoadSharedSettings(text, "Setup applied.");
        }
        break;
    }
    }
}

void EditSeed()
{
    ImGui::SetNextItemWidth(std::min(220.0f, ImGui::GetContentRegionAvail().x * 0.8f));
    if (!ImGui::InputText("Seed", seedText, sizeof(seedText), ImGuiInputTextFlags_CharsDecimal)) return;
    SetSharingMessage(nullptr);
    std::uint64_t seed = 0;
    if (!map_generator::ParseSeed(seedText, seed) || seed == settings.seed) return;
    try {
        depositSettings = WithRandomDepositSeeds(depositSettings);
        settings.seed = seed;
    } catch (const std::exception&) {
        WriteSeedText();
        SetSharingMessage("Cannot select deposit seeds. Try again.", true);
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
    if (!setupPanelOpen) DrawSharingMessage();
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
        if (next) {
            if (valid && next->settings == current) Run(*next);
            else requestedSettings.reset();
        }
        return false;
    }
    try {
        auto result = pending.get();
        if (!valid || result.settings != current) {
            requestedSettings.reset();
            return false;
        }
        const auto previousDeposits = previewSettings.deposits;
        if (preview != result.layout || previewSettings.biome != result.settings.biome || !previewTexture) {
            preview = std::move(result.layout);
            UploadPreview(device, result.settings.biome);
        }
        previewSettings = result.settings;
        previewDeposits = std::move(result.plan);
        previewCustoms = std::move(result.customsPlan);
        if (current.setup.generatorVersion >= map_generator::landscapeShapeControlsVersion) {
            using map_generator::Landscape;
            const auto& shape = current.setup.shape;
            switch (current.setup.landscape) {
            case Landscape::Atoll: host.log("advanced-map-generator atoll land bridges: %d.", shape.atollBridges); break;
            case Landscape::RiverDelta: host.log("advanced-map-generator delta arms: %d.", shape.deltaArms); break;
            case Landscape::RiftValley:
                host.log("advanced-map-generator rift valley river: %s.", shape.riftRiver ? "on" : "off");
                break;
            case Landscape::MountainRanges:
                host.log("advanced-map-generator mountain ranges: %d/%d, maximum height %d m, target length %.2f km.",
                         preview->rangeCount, current.setup.relief.ranges, current.setup.relief.rangeHeight,
                         current.setup.relief.rangeLengthKm);
                if (current.setup.generatorVersion >= map_generator::windingMountainRangesVersion) {
                    host.log("advanced-map-generator longest mountain range: %.2f km.", preview->longestRangeKm);
                }
                if (map_generator::UsesLakeCoverage(current.setup)) {
                    host.log("advanced-map-generator mountain range rivers: %d, lake coverage %.1f%%, target %d%%.",
                             current.setup.relief.rangeRivers, preview->lakePercent, current.setup.waterPercent);
                }
                break;
            case Landscape::Rivers:
                if (map_generator::UsesLakeCoverage(current.setup)) {
                    host.log("advanced-map-generator river count: %d, lake coverage %.1f%%, target %d%%.",
                             shape.rivers, preview->lakePercent, current.setup.waterPercent);
                } else {
                    host.log("advanced-map-generator river count: %d.", shape.rivers);
                }
                break;
            default: break;
            }
        }
        if (current.setup.landscape == map_generator::Landscape::Archipelago &&
            current.setup.generatorVersion >= map_generator::islandControlsVersion) {
            const auto& islands = current.setup.islands;
            host.log("advanced-map-generator %s archipelago: %d islands, target %d, min area %.2f km2, max area %.2f km2, min gap %.2f km, %d undersized islands omitted.",
                     result.full ? "generated" : "preview", preview->islandCount, islands.count,
                     islands.minimumAreaKm2, islands.areaKm2, islands.gapKm, preview->undersizedIslandCount);
            if (current.setup.generatorVersion >= map_generator::landscapeBorderVersion) {
                host.log("advanced-map-generator archipelago land connections: %d/%d islands.",
                         preview->connectedIslandCount, islands.borderConnections);
            }
        }
        if (result.full) {
            if (!test_map_handoff::Arm(std::move(result.samples), std::move(result.resourceMaps),
                                       std::move(result.gravel), previewCustoms, current.biome)) {
                error = "The game could not prepare this map. Try again.";
                return false;
            }
            host.log("advanced-map-generator seed %llu, water %.1f%%, coast %.1f%%, hills %d.",
                     static_cast<unsigned long long>(current.setup.seed), preview->waterPercent,
                     preview->coastPercent, preview->hillCount);
            host.log("advanced-map-generator selected biome %s, landscape %s.", biomes[BiomeIndex(current.biome)].name,
                     map_generator::landscapePresets[static_cast<std::size_t>(current.setup.landscape)].name);
            if (current.setup.generatorVersion > 1 && !map_generator::UsesLandformRelief(current.setup.landscape)) {
                host.log("advanced-map-generator peak rise %.1f m, maximum hill slope %.2f deg.",
                         preview->maxHillRise, preview->maxHillSlope);
            }
            for (std::size_t type = 0; type < previewDeposits.size(); ++type) {
                const auto& resource = result.settings.deposits.resources[type];
                const auto& patches = previewDeposits[type];
                host.log("advanced-map-generator %s deposits: %zu patches, area %.2f to %.2f km2, spacing %.2f km, richness %d%%, enabled %d.",
                         map_generator::depositNames[type], patches.size(), resource.minAreaKm2, resource.maxAreaKm2,
                         resource.spacingKm, resource.richness, static_cast<int>(resource.enabled));
                host.log("advanced-map-generator %s requested %d patches, deposit seed %llu, minimum border distance %.2f km.",
                         map_generator::depositNames[type], resource.RequestedCount(),
                         static_cast<unsigned long long>(resource.seed), resource.borderDistanceKm);
                if (resource.density >= 0) {
                    host.log("advanced-map-generator %s deposit density %d%%.", map_generator::depositNames[type], resource.density);
                }
                for (const auto& patch : patches) {
                    host.log("advanced-map-generator %s center (%d, %d) radius %.3f texels, richness byte %u, area %.3f km2.",
                             map_generator::depositNames[type], patch.column, patch.row, patch.radius,
                             static_cast<unsigned>(patch.richness), map_generator::DepositAreaKm2(patch));
                }
            }
            if (result.settings.deposits.hardSteel) {
                host.log("advanced-map-generator Hard Steel enabled, minimum coal and iron gap %.2f km.",
                         result.settings.deposits.steelSpacingKm);
            }
            return true;
        }
        host.log("advanced-map-generator preview ready: seed %llu, water %.1f%%, coast %.1f%%, hills %d, %zu planned customs houses.",
                 static_cast<unsigned long long>(current.setup.seed), preview->waterPercent,
                 preview->coastPercent, preview->hillCount, previewCustoms.sites.size());
        const auto* landscapeName = map_generator::landscapePresets[static_cast<std::size_t>(current.setup.landscape)].name;
        if (map_generator::UsesLandformRelief(current.setup.landscape)) {
            host.log("advanced-map-generator preview landscape %s.", landscapeName);
        } else {
            host.log("advanced-map-generator preview landscape %s, water target %d%%.",
                     landscapeName, current.setup.waterPercent);
        }
        const auto& beach = current.setup.beach;
        host.log("advanced-map-generator preview beach %s, angle %.2f to %.2f deg.",
                 beach.varied ? "varied" : "fixed", beach.varied ? beach.minAngle : beach.fixedAngle,
                 beach.varied ? beach.maxAngle : beach.fixedAngle);
        for (std::size_t type = 0; type < previewDeposits.size(); ++type) {
            const auto& resource = result.settings.deposits.resources[type];
            if (resource == previousDeposits.resources[type]) continue;
            host.log("advanced-map-generator preview %s deposits: %zu/%d patches, seed %llu, richness %d%%, density %d.",
                     map_generator::depositNames[type], previewDeposits[type].size(), resource.RequestedCount(),
                     static_cast<unsigned long long>(resource.seed), resource.richness, resource.density);
        }
    } catch (const std::exception&) {
        error = "Map generation failed. Try again with the same settings.";
    }
    return false;
}

constexpr ImU32 borderColor = IM_COL32(245, 232, 180, 255);
constexpr ImU32 markerOutline = IM_COL32(17, 22, 30, 255);
constexpr std::array factionColors{IM_COL32(83, 175, 255, 255), IM_COL32(251, 107, 108, 255)};
constexpr std::array depositColors{
    IM_COL32(137, 147, 194, 255), IM_COL32(248, 109, 56, 255), IM_COL32(46, 204, 234, 255),
    IM_COL32(221, 247, 72, 255), IM_COL32(236, 107, 198, 255), IM_COL32(253, 240, 212, 255),
};
static_assert(depositColors.size() == map_generator::depositNames.size());

ImU32 DepositColor(std::size_t type, unsigned richness)
{
    const auto alpha = static_cast<ImU32>(35 + richness * 170 / 255);
    return (depositColors[type] & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
}

void DrawDepositPattern(ImDrawList& draw, std::size_t type, const map_generator::DepositPatch& patch,
                        ImVec2 center, float texelScale)
{
    constexpr int points = static_cast<int>(map_generator::depositOutlineSize);
    constexpr int rings = 8;
    draw.PrimReserve(3 * points * (2 * rings - 1), 1 + points * rings);
    const unsigned first = draw._VtxCurrentIdx;
    const auto uv = ImGui::GetFontTexUvWhitePixel();
    draw.PrimWriteVtx(center, uv, DepositColor(type, patch.richness));
    for (int ring = 0; ring < rings; ++ring) {
        const float fraction = static_cast<float>(ring + 1) / rings;
        for (int i = 0; i < points; ++i) {
            const auto [x, y] = map_generator::DepositOutlineOffset(patch, points - 1 - i);
            const auto richness = map_generator::DepositRichnessAt(patch, x * fraction * 0.995f, y * fraction * 0.995f);
            draw.PrimWriteVtx({center.x + x * texelScale * fraction, center.y - y * texelScale * fraction},
                              uv, DepositColor(type, richness));
        }
        const unsigned start = first + 1 + ring * points;
        const auto triangle = [&](unsigned a, unsigned b, unsigned c) {
            draw.PrimWriteIdx(static_cast<ImDrawIdx>(a));
            draw.PrimWriteIdx(static_cast<ImDrawIdx>(b));
            draw.PrimWriteIdx(static_cast<ImDrawIdx>(c));
        };
        for (int i = 0; i < points; ++i) {
            const unsigned a = start + i;
            const unsigned b = start + (i + 1) % points;
            if (ring == 0) {
                triangle(first, a, b);
            } else {
                triangle(a - points, a, b);
                triangle(a - points, b, b - points);
            }
        }
    }
}

void DrawDeposit(ImDrawList& draw, std::size_t type, const map_generator::DepositPatch& patch,
                 ImVec2 center, float texelScale)
{
    std::array<ImVec2, map_generator::depositOutlineSize> edge{}, core{};
    for (std::size_t i = 0; i < edge.size(); ++i) {
        const auto [column, row] = map_generator::DepositOutlineOffset(patch, edge.size() - 1 - i);
        edge[i] = {center.x + column * texelScale, center.y - row * texelScale};
        core[i] = {center.x + column * texelScale * 0.75f, center.y - row * texelScale * 0.75f};
    }
    const auto count = static_cast<int>(edge.size());
    if (patch.density == map_generator::DepositSettings::legacyDensity) {
        draw.AddConcavePolyFilled(edge.data(), count,
                                 DepositColor(type, map_generator::DepositRichnessAt(patch.richness, 0.94f)));
        draw.AddConcavePolyFilled(core.data(), count, DepositColor(type, patch.richness));
    } else if (patch.density == 100) {
        draw.AddConcavePolyFilled(edge.data(), count, DepositColor(type, patch.richness));
    } else {
        DrawDepositPattern(draw, type, patch, center, texelScale);
    }
    draw.AddPolyline(edge.data(), count, markerOutline, 2.5f, ImDrawFlags_Closed);
    draw.AddPolyline(edge.data(), count, depositColors[type], 1.2f, ImDrawFlags_Closed);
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
    std::array<const map_generator::DepositPatch*, map_generator::depositNames.size()> hoveredPatches{};
    std::array<unsigned, map_generator::depositNames.size()> hoveredRichness{};
    const map_generator::CustomsSite* hoveredSite = nullptr;
    draw.PushClipRect(corner, {corner.x + size, corner.y + size}, true);
    const float texelScale = size / map_generator::resourceMapSize;
    for (std::size_t type = 0; type < previewDeposits.size(); ++type) {
        if (!showDeposits[type]) continue;
        for (const auto& patch : previewDeposits[type]) {
            const auto center = pixel(map_generator::DepositToPreview(patch));
            DrawDeposit(draw, type, patch, center, texelScale);
            if (!hovered) continue;
            const float dx = (mouse.x - center.x) / texelScale;
            const float dy = (center.y - mouse.y) / texelScale;
            const auto richness = map_generator::DepositRichnessAt(patch, dx, dy);
            if (richness > 0) {
                hoveredPatches[type] = &patch;
                hoveredRichness[type] = richness;
            }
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
        ImGui::SetTooltip("%s\n%s\nX %.0f m   Z %.0f m",
                         map_generator::customsFactions[hoveredSite->faction],
                         map_generator::customsTypes[hoveredSite->type], hoveredSite->x, hoveredSite->z);
    } else if (std::ranges::any_of(hoveredPatches, [](const auto* patch) { return patch != nullptr; })) {
        ImGui::BeginTooltip();
        for (std::size_t type = 0; type < hoveredPatches.size(); ++type) {
            if (const auto* patch = hoveredPatches[type]) {
                ImGui::Text("%s   %.0f%% richness here   %.0f%% max   %.2f km2", map_generator::depositNames[type],
                            hoveredRichness[type] * (100.0 / 255.0), patch->richness * (100.0 / 255.0),
                            map_generator::DepositAreaKm2(*patch));
            }
        }
        ImGui::EndTooltip();
    }
}

void DrawDepositLegend()
{
    ImGui::BeginGroup();
    ImGui::TextUnformatted("Deposits");
    for (std::size_t type = 0; type < depositColors.size(); ++type) {
        auto origin = ImGui::GetCursorScreenPos();
        origin.y += (ImGui::GetFrameHeight() - 12.0f) * 0.5f;
        const ImVec2 end{origin.x + 14.0f, origin.y + 12.0f};
        auto& draw = *ImGui::GetWindowDrawList();
        draw.AddRectFilled(origin, end, depositColors[type]);
        draw.AddRect(origin, end, markerOutline);
        ImGui::Dummy({14.0f, ImGui::GetFrameHeight()});
        ImGui::SameLine();
        ImGui::Checkbox(map_generator::depositNames[type], &showDeposits[type]);
        if (previewTexture) {
            const auto& resource = previewSettings.deposits.resources[type];
            const auto count = previewDeposits[type].size();
            const int target = resource.RequestedCount();
            ImGui::SameLine();
            if (count < static_cast<std::size_t>(target)) {
                ImGui::TextColored({0.55f, 0.18f, 0.13f, 1.0f}, "%zu/%d", count, target);
            } else {
                ImGui::TextDisabled("%zu/%d", count, target);
            }
            if (ImGui::IsItemHovered()) {
                double area = 0.0;
                for (const auto& patch : previewDeposits[type]) area += map_generator::DepositAreaKm2(patch);
                ImGui::SetTooltip("%.2f km2 total", area);
            }
        }
    }
    ImGui::EndGroup();
}

void DrawCustomsLegend()
{
    ImGui::Checkbox("Customs houses", &showCustoms);
    if (!previewTexture) return;

    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 160.0f);
    if (!previewSettings.customs.enabled) {
        ImGui::TextDisabled("The game selects stock sites at launch.");
        ImGui::PopTextWrapPos();
        return;
    }

    auto& draw = *ImGui::GetWindowDrawList();
    constexpr std::array factionInk{ImVec4{0.15f, 0.34f, 0.62f, 1.0f}, ImVec4{0.64f, 0.16f, 0.19f, 1.0f}};
    constexpr std::array factionNames{"West", "Soviet"};
    for (std::size_t type = 0; type < map_generator::customsTypes.size(); ++type) {
        const auto origin = ImGui::GetCursorScreenPos();
        DrawCustomsMarker(draw, {origin.x + 5.0f, origin.y + ImGui::GetTextLineHeight() * 0.5f}, type,
                          IM_COL32(220, 225, 230, 255));
        ImGui::Dummy({10.0f, ImGui::GetTextLineHeight()});
        ImGui::SameLine(0, 4.0f);
        ImGui::TextUnformatted(map_generator::customsTypes[type]);
        for (std::size_t faction = 0; faction < factionNames.size(); ++faction) {
            if (faction > 0) ImGui::SameLine();
            const int planned = previewCustoms.planned[faction][type];
            const int requested = previewSettings.customs.counts[faction][type];
            ImGui::TextColored(factionInk[faction], "%s %d/%d", factionNames[faction], planned, requested);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\n%d of %d sites planned", map_generator::customsFactions[faction], planned, requested);
            }
        }
    }
    ImGui::PopTextWrapPos();
}

void DrawPreviewWarning(const TerrainSetup& setup, const TerrainLayout& layout, const CustomsPlan& customs)
{
    using map_generator::Landscape;
    const bool shapedBorder = setup.generatorVersion >= map_generator::landscapeBorderVersion &&
        setup.landscape != Landscape::Classic;
    const bool lakesOnly = map_generator::UsesLakeCoverage(setup);
    const bool reliefLandform = map_generator::UsesLandformRelief(setup.landscape);
    const float coverage = lakesOnly ? layout.lakePercent : layout.waterPercent;
    const bool waterMissed = (!reliefLandform || lakesOnly) &&
        std::abs(coverage - static_cast<float>(setup.waterPercent)) >= 0.5f;
    const bool coastMissed = !shapedBorder && std::abs(layout.coastPercent - static_cast<float>(setup.coastPercent)) >= 0.5f;
    const bool measuredHillCoverage = setup.generatorVersion >= map_generator::hillFormationsVersion;
    const bool hillsMissed = measuredHillCoverage
        ? std::abs(layout.hillCoveragePercent - static_cast<float>(setup.hillCoverage)) >= 8.0f
        : !reliefLandform && layout.hillCount != setup.hillCount;
    const bool islandsMissed = setup.landscape == Landscape::Archipelago &&
        setup.islands.count > 0 && layout.islandCount != setup.islands.count;
    const bool connectionsMissed = shapedBorder && setup.landscape == Landscape::Archipelago &&
        layout.connectedIslandCount != setup.islands.borderConnections;
    const bool islandsOmitted = layout.undersizedIslandCount > 0;
    const bool plateausMissed = setup.landscape == Landscape::MesaCountry &&
        setup.generatorVersion >= map_generator::reliefControlsVersion && layout.plateauCount < setup.relief.plateaus;
    const bool rangesMissed = setup.landscape == Landscape::MountainRanges && layout.rangeCount < setup.relief.ranges;
    if (!waterMissed && !coastMissed && !hillsMissed && !islandsMissed && !islandsOmitted && !connectionsMissed &&
        !plateausMissed && !rangesMissed && !customs.NeedsApproval()) return;

    const auto origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy({24.0f, 24.0f});
    auto& draw = *ImGui::GetWindowDrawList();
    const ImVec2 top{origin.x + 12.0f, origin.y + 3.0f};
    const ImVec2 right{origin.x + 22.0f, origin.y + 21.0f};
    const ImVec2 left{origin.x + 2.0f, origin.y + 21.0f};
    constexpr ImU32 ink = IM_COL32(65, 34, 12, 255);
    draw.AddTriangleFilled(top, right, left, IM_COL32(255, 188, 61, 255));
    draw.AddTriangle(top, right, left, ink);
    draw.AddLine({top.x, origin.y + 9.0f}, {top.x, origin.y + 14.0f}, ink, 2.0f);
    draw.AddCircleFilled({top.x, origin.y + 17.5f}, 1.1f, ink);

    if (!ImGui::IsItemHovered()) return;
    ImGui::BeginTooltip();
    if (waterMissed) {
        ImGui::Text("%s coverage, requested %d%%, preview %.1f%%", lakesOnly ? "Lake" : "Water",
                    setup.waterPercent, coverage);
    }
    if (coastMissed) {
        ImGui::Text("Coastal border, requested %d%%, preview %.1f%%", setup.coastPercent, layout.coastPercent);
    }
    if (hillsMissed) {
        if (measuredHillCoverage) {
            ImGui::Text("Hill coverage, requested %d%%, preview %.1f%%", setup.hillCoverage,
                        layout.hillCoveragePercent);
        } else {
            ImGui::Text("Hill regions, requested %d, preview %d", setup.hillCount, layout.hillCount);
        }
    }
    if (islandsMissed) {
        ImGui::Text("Islands, requested %d, preview %d", setup.islands.count, layout.islandCount);
    }
    if (connectionsMissed) {
        ImGui::Text("Islands connected to border, requested %d, preview %d", setup.islands.borderConnections,
                    layout.connectedIslandCount);
    }
    if (islandsOmitted) {
        ImGui::Text("Islands below %.1f km2 omitted: %d", setup.islands.minimumAreaKm2, layout.undersizedIslandCount);
    }
    if (plateausMissed) {
        ImGui::Text("Plateaus, requested %d, preview %d", setup.relief.plateaus, layout.plateauCount);
    }
    if (rangesMissed) {
        ImGui::Text("Mountain ranges, requested %d, preview %d", setup.relief.ranges, layout.rangeCount);
    }
    if (customs.Shortage()) {
        ImGui::TextUnformatted("Some customs houses do not fit.");
        ImGui::TextUnformatted("Edit the settings or use the available sites.");
    }
    if (customs.setup.enabled) {
        for (std::size_t faction = 0; faction < map_generator::customsFactions.size(); ++faction) {
            if (!customs.HasRoadAccess(faction)) {
                ImGui::Text("%s has no road access.", map_generator::customsFactions[faction]);
            }
        }
    }
    ImGui::EndTooltip();
}

void DrawPreview(float imageSize, bool legendBeside)
{
    ImGui::BeginGroup();
    ImGui::BeginGroup();
    const auto corner = ImGui::GetCursorScreenPos();
    bool imageHovered = false;
    if (previewTexture) {
        ImGui::Image(reinterpret_cast<ImTextureID>(previewTexture.Get()), {imageSize, imageSize});
        imageHovered = ImGui::IsItemHovered();
    } else {
        ImGui::GetWindowDrawList()->AddRectFilled(corner, {corner.x + imageSize, corner.y + imageSize},
                                                IM_COL32(22, 31, 38, 255));
        ImGui::Dummy({imageSize, imageSize});
    }
    if (legendBeside) ImGui::SameLine(0.0f, 14.0f);
    ImGui::BeginGroup();
    DrawDepositLegend();
    DrawCustomsLegend();
    ImGui::EndGroup();
    if (previewTexture) DrawLayers(corner, imageSize, imageHovered);
    ImGui::EndGroup();
    if (previewTexture) DrawPreviewWarning(previewSettings.setup, *preview, previewCustoms);
    ImGui::EndGroup();
}

void DrawBiomeSelection()
{
    std::array<Biome, biomes.size()> choices{Biome::Default};
    std::size_t count = 1;
    for (std::size_t index = 1; index < biomes.size(); ++index) {
        const auto biome = static_cast<Biome>(index);
        if (test_map_handoff::BiomeAvailable(biome)) choices[count++] = biome;
    }
    if (count == 1 && biomeSettings == Biome::Default) return;

    ImGui::TextUnformatted("Biome");
    for (std::size_t index = 0; index < count; ++index) {
        const auto biome = choices[index];
        if (index % 2 != 0) ImGui::SameLine(138.0f);
        if (ImGui::RadioButton(biomes[BiomeIndex(biome)].name, biome == biomeSettings)) biomeSettings = biome;
    }
}

constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
constexpr auto tableStyle = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH;

void DrawIslandSettings()
{
    using map_generator::IslandSettings;
    auto& islands = settings.islands;
    ImGui::SliderInt("Island count", &islands.count, 0, IslandSettings::maxCount,
                     islands.count == 0 ? "Auto" : "%d", clamp);
    if (ImGui::IsItemHovered() && previewTexture && previewSettings.setup.landscape == map_generator::Landscape::Archipelago &&
        previewSettings.setup.generatorVersion >= map_generator::islandControlsVersion) {
        ImGui::SetTooltip("Islands in preview: %d", preview->islandCount);
    }
    ImGui::SliderFloat("Min island gap (km)", &islands.gapKm, 0.0f, IslandSettings::maxGapKm,
                       islands.gapKm == 0.0f ? "Auto" : "%.2f", clamp);
    ImGui::SetItemTooltip("Minimum water gap between island regions.");
    if (settings.generatorVersion >= map_generator::landscapeBorderVersion) {
        ImGui::SliderInt("Islands with land access", &islands.borderConnections, 0, IslandSettings::maxCount, "%d", clamp);
        if (ImGui::IsItemHovered() && previewTexture && previewSettings.setup.landscape == map_generator::Landscape::Archipelago &&
            previewSettings.setup.generatorVersion >= map_generator::landscapeBorderVersion) {
            ImGui::SetTooltip("Islands connected to the playable border: %d", preview->connectedIslandCount);
        }
    }
}

bool HasLandscapeShape()
{
    using map_generator::Landscape;
    const auto version = settings.generatorVersion;
    switch (settings.landscape) {
    case Landscape::Archipelago: return version >= map_generator::islandControlsVersion;
    case Landscape::Peninsula: return version >= map_generator::peninsulaIslandsVersion;
    case Landscape::Atoll: return version >= map_generator::landscapeShapeControlsVersion;
    case Landscape::MountainSpine:
    case Landscape::HighBasin:
    case Landscape::MesaCountry:
    case Landscape::RiftValley: return version >= map_generator::reliefControlsVersion;
    case Landscape::MountainRanges: return version >= map_generator::mountainRangesVersion;
    default: return false;
    }
}

void DrawLandscapeShapeSettings()
{
    using map_generator::Landscape;
    using map_generator::LandscapeShapeSettings;
    using map_generator::ReliefSettings;
    using map_generator::RidgeSettings;

    auto& shape = settings.shape;
    auto& relief = settings.relief;
    switch (settings.landscape) {
    case Landscape::Archipelago:
        DrawIslandSettings();
        break;
    case Landscape::Peninsula:
        if (settings.generatorVersion >= map_generator::peninsulaIslandsVersion) {
            ImGui::SliderInt("Offshore islands", &shape.peninsulaIslands, 0,
                             LandscapeShapeSettings::maxPeninsulaIslands, "%d", clamp);
            ImGui::SetItemTooltip("Set 0 for no islands. The seed sets their size, shape, and position.");
        }
        break;
    case Landscape::Atoll:
        ImGui::SliderInt("Atoll land bridges", &shape.atollBridges, 0, LandscapeShapeSettings::maxAtollBridges, "%d", clamp);
        break;
    case Landscape::MountainSpine:
    case Landscape::HighBasin: {
        const bool spine = settings.landscape == Landscape::MountainSpine;
        auto& ridge = spine ? relief.spine : relief.basin;
        ImGui::SliderInt(spine ? "Spine height (m)" : "Rim height (m)", &ridge.height,
                         ReliefSettings::minHeight, ReliefSettings::maxHeight, "%d", clamp);
        ImGui::SliderFloat(spine ? "Spine width (km)" : "Rim width (km)", &ridge.widthKm,
                           spine ? ReliefSettings::minSpineWidth : ReliefSettings::minBasinWidth,
                           spine ? ReliefSettings::maxSpineWidth : ReliefSettings::maxBasinWidth, "%.2f", clamp);
        ImGui::SliderInt(spine ? "Spine angle (deg)" : "Basin angle (deg)", &ridge.angle,
                         RidgeSettings::autoAngle, RidgeSettings::maxAngle, ridge.angle == RidgeSettings::autoAngle ? "Auto" : "%d", clamp);
        ImGui::SetItemTooltip("Direction of the long axis. At 0 degrees, the axis runs from west to east.");
        ImGui::Checkbox(spine ? "Deposits on the spine only" : "Deposits on the rim only", &ridge.raisedDepositsOnly);
        if (spine && settings.generatorVersion >= map_generator::spineGravelVersion) {
            ImGui::SetItemTooltip("Gravel can also appear on the plains.");
        }
        break;
    }
    case Landscape::MesaCountry:
        ImGui::SliderInt("Plateau count", &relief.plateaus, 1, ReliefSettings::maxPlateaus, "%d", clamp);
        ImGui::SliderInt("Max plateau height (m)", &relief.plateauHeight, ReliefSettings::minHeight, ReliefSettings::maxHeight, "%d", clamp);
        break;
    case Landscape::MountainRanges:
        ImGui::SliderInt("Range count", &relief.ranges, ReliefSettings::minRanges, ReliefSettings::maxRanges, "%d", clamp);
        ImGui::SliderInt("Max range height (m)", &relief.rangeHeight,
                         ReliefSettings::minHeight, ReliefSettings::maxHeight, "%d", clamp);
        if (settings.generatorVersion >= map_generator::mountainRangeSizeVersion) {
            ImGui::SliderFloat("Range width (km)", &relief.rangeWidthKm, ReliefSettings::minRangeWidthKm,
                               ReliefSettings::maxRangeWidthKm, "%.2f", clamp);
            ImGui::SetItemTooltip("Target width. Ranges can be narrower where space is limited.");
            ImGui::SliderFloat("Range length (km)", &relief.rangeLengthKm, ReliefSettings::minRangeLengthKm,
                               map_generator::RangeLengthLimit(settings), "%.2f", clamp);
            if (ImGui::BeginItemTooltip()) {
                ImGui::TextUnformatted("Target length along the ridge. Ranges can be shorter where space is limited.");
                if (preview && previewSettings.setup == settings && preview->longestRangeKm > 0.0f) {
                    ImGui::Text("Longest range in preview: %.1f km", preview->longestRangeKm);
                }
                ImGui::EndTooltip();
            }
        }
        if (settings.generatorVersion >= map_generator::rangeDepositsVersion) {
            ImGui::Checkbox("Deposits on the ranges only", &relief.rangeDepositsOnly);
            ImGui::SetItemTooltip("Keep deposit patches on the mountain ranges. Gravel can still cover steep slopes.");
        }
        break;
    case Landscape::RiftValley:
        if (settings.generatorVersion >= map_generator::valleyWidthVersion) {
            ImGui::SliderFloat("Valley floor width (km)", &relief.valleyWidthKm, ReliefSettings::minValleyWidthKm,
                               ReliefSettings::maxValleyWidthKm, "%.2f", clamp);
            ImGui::SetItemTooltip("Sets the width between the bases of the valley walls. The width varies along the valley.");
        }
        ImGui::SliderInt("Valley wall slope (deg)", &relief.valleySlope, ReliefSettings::minValleySlope,
                         ReliefSettings::maxValleySlope, "%d", clamp);
        ImGui::SliderInt("Max valley wall height (m)", &relief.valleyHeight, ReliefSettings::minHeight,
                         ReliefSettings::maxHeight, "%d", clamp);
        break;
    default: break;
    }
}

void DrawLandscapeSelection()
{
    using map_generator::Landscape;
    const auto selected = settings.landscape;
    const auto& presets = map_generator::landscapePresets;
    ImGui::SetNextItemWidth(170.0f);
    if (!ImGui::BeginCombo("Landscape", presets[static_cast<std::size_t>(selected)].name)) return;

    const auto drawOptions = [&](const char* label, std::initializer_list<Landscape> landscapes) {
        ImGui::SeparatorText(label);
        for (const auto landscape : landscapes) {
            const auto& preset = presets[static_cast<std::size_t>(landscape)];
            if (ImGui::Selectable(preset.name, landscape == selected) && landscape != selected) {
                settings.landscape = landscape;
                settings.generatorVersion = map_generator::latestGeneratorVersion;
                settings.islands.areaKm2 = settings.islands.minimumAreaKm2 = 0.0f;
                settings.waterPercent = preset.waterPercent;
                settings.coastPercent = preset.coastPercent;
            }
            if (landscape == selected) ImGui::SetItemDefaultFocus();
        }
    };
    drawOptions("Inland water", {Landscape::Rivers, Landscape::Classic});
    drawOptions("Coasts and islands", {Landscape::SplitMainland, Landscape::Archipelago, Landscape::Peninsula,
                                      Landscape::Atoll, Landscape::Fjord, Landscape::Isthmus, Landscape::RiverDelta});
    drawOptions("Relief", {Landscape::MountainSpine, Landscape::MountainRanges, Landscape::MesaCountry,
                           Landscape::VolcanicCaldera, Landscape::RiftValley});
    ImGui::EndCombo();
}

bool HasShores(bool reliefLandform)
{
    using map_generator::Landscape;
    return !reliefLandform ||
        (settings.landscape == Landscape::RiftValley && settings.shape.riftRiver) ||
        (settings.landscape == Landscape::MesaCountry && settings.generatorVersion >= map_generator::reliefControlsVersion &&
         settings.relief.mesaRivers > 0) ||
        (settings.landscape == Landscape::MountainRanges && (settings.relief.rangeRivers > 0 || settings.waterPercent > 0));
}

void DrawWaterSettings(bool lakesOnly, bool reliefLandform)
{
    using map_generator::Landscape;
    using map_generator::LandscapeShapeSettings;
    using map_generator::ReliefSettings;
    if (settings.landscape == Landscape::Rivers &&
        settings.generatorVersion >= map_generator::landscapeShapeControlsVersion) {
        ImGui::SliderInt("River count", &settings.shape.rivers, 1, LandscapeShapeSettings::maxRivers, "%d", clamp);
    } else if (settings.landscape == Landscape::RiverDelta &&
               settings.generatorVersion >= map_generator::landscapeShapeControlsVersion) {
        ImGui::SliderInt("Delta arms", &settings.shape.deltaArms, 1, LandscapeShapeSettings::maxDeltaArms, "%d", clamp);
    } else if (settings.landscape == Landscape::MountainRanges && lakesOnly) {
        ImGui::SliderInt("River count", &settings.relief.rangeRivers, 0, ReliefSettings::maxRangeRivers, "%d", clamp);
    } else if (settings.landscape == Landscape::MesaCountry &&
               settings.generatorVersion >= map_generator::reliefControlsVersion) {
        ImGui::SliderInt("River count", &settings.relief.mesaRivers, 0, ReliefSettings::maxMesaRivers, "%d", clamp);
    } else if (settings.landscape == Landscape::RiftValley &&
               settings.generatorVersion >= map_generator::landscapeShapeControlsVersion) {
        ImGui::Checkbox("River on valley floor", &settings.shape.riftRiver);
    }

    if (!reliefLandform || lakesOnly) {
        const auto range = map_generator::WaterLimits(settings);
        ImGui::SliderInt(lakesOnly ? "Lake coverage (%)" : "Water coverage (%)", &settings.waterPercent,
                         range.minimum, range.maximum, "%d", clamp);
        if (previewTexture && ImGui::IsItemHovered()) {
            if (lakesOnly) {
                ImGui::SetTooltip("Lake coverage range: %d to %d%%\nLakes: %.1f%%\nTotal water: %.1f%%",
                                  range.minimum, range.maximum, preview->lakePercent, preview->waterPercent);
            } else {
                ImGui::SetTooltip("Water coverage range: %d to %d%%\nWater inside the playable border: %.1f%%\nCoastal border: %.1f%%",
                                  range.minimum, range.maximum, preview->waterPercent, preview->coastPercent);
            }
        }
        if (settings.landscape == Landscape::Classic || settings.generatorVersion < map_generator::landscapeBorderVersion) {
            ImGui::SliderInt("Coastal border (%)", &settings.coastPercent, 0, 100, "%d", clamp);
        }
    }
    if (!HasShores(reliefLandform)) return;
    using map_generator::BeachSettings;
    auto& beach = settings.beach;
    int beachMode = beach.varied ? 1 : 0;
    if (ImGui::Combo("Beach slope", &beachMode, "Fixed\0Varied\0")) beach.varied = beachMode == 1;
    if (beach.varied) {
        if (ImGui::SliderFloat("Min beach angle (deg)", &beach.minAngle, BeachSettings::minAllowedAngle,
                               BeachSettings::maxAllowedAngle, "%.2f", clamp)) {
            beach.maxAngle = std::max(beach.minAngle, beach.maxAngle);
        }
        if (ImGui::SliderFloat("Max beach angle (deg)", &beach.maxAngle, BeachSettings::minAllowedAngle,
                               BeachSettings::maxAllowedAngle, "%.2f", clamp)) {
            beach.minAngle = std::min(beach.minAngle, beach.maxAngle);
        }
    } else {
        ImGui::SliderFloat("Beach angle (deg)", &beach.fixedAngle, BeachSettings::minAllowedAngle,
                           BeachSettings::maxAllowedAngle, "%.2f", clamp);
    }
}

void DrawGroundSettings(bool reliefLandform)
{
    ImGui::SliderInt("Base ground height (m)", &settings.groundBaseHeight,
                     TerrainSetup::minGroundBaseHeight, TerrainSetup::maxGroundBaseHeight, "%d", clamp);
    ImGui::SetItemTooltip("Sets the height of flat ground above the water level.");
    if (settings.generatorVersion >= map_generator::groundVariationVersion) {
        ImGui::SliderInt("Ground height variation (m)", &settings.groundVariation,
                         0, TerrainSetup::maxGroundVariation, "%d", clamp);
        ImGui::SetItemTooltip("Varies the height of open ground. Set to 0 for flat plains.");
    }
    if (settings.generatorVersion >= map_generator::hillFormationsVersion) {
        ImGui::SliderInt("Hill coverage (%)", &settings.hillCoverage, 0, 100, "%d", clamp);
        ImGui::SetItemTooltip("Sets the share of ordinary land covered by irregular hill formations.");
    }
    if (settings.generatorVersion < map_generator::hillFormationsVersion && !reliefLandform) {
        ImGui::SliderInt("Hill regions", &settings.hillCount, 0, 12, "%d", clamp);
        ImGui::SliderInt("Hill height (m)", &settings.hillHeight, 20, TerrainSetup::maxHillHeight, "%d", clamp);
        ImGui::SliderInt("Max hill slope (deg)", &settings.hillSlope, 2, 45, "%d", clamp);
    }
}

void DrawTerrainSettings()
{
    using map_generator::Landscape;
    DrawLandscapeSelection();
    DrawBiomeSelection();
    if (settings.generatorVersion < map_generator::latestGeneratorVersion && ImGui::Button("Use current generator")) {
        settings.generatorVersion = map_generator::latestGeneratorVersion;
        settings.islands.areaKm2 = settings.islands.minimumAreaKm2 = 0.0f;
        const auto range = map_generator::WaterLimits(settings);
        settings.waterPercent = std::clamp(settings.waterPercent, range.minimum, range.maximum);
    }

    const bool hasShape = HasLandscapeShape();
    if (hasShape && ImGui::CollapsingHeader("Landscape shape", ImGuiTreeNodeFlags_DefaultOpen)) {
        DrawLandscapeShapeSettings();
    }

    const bool reliefLandform = map_generator::UsesLandformRelief(settings.landscape);
    const bool lakesOnly = map_generator::UsesLakeCoverage(settings);
    const bool hasRiverControl =
        (settings.landscape == Landscape::RiftValley &&
         settings.generatorVersion >= map_generator::landscapeShapeControlsVersion) ||
        (settings.landscape == Landscape::MesaCountry &&
         settings.generatorVersion >= map_generator::reliefControlsVersion);
    if (lakesOnly || hasRiverControl || HasShores(reliefLandform)) {
        static std::optional<bool> waterOpen;
        ImGui::SetNextItemOpen(waterOpen.value_or(!hasShape));
        const bool open = ImGui::CollapsingHeader("Water and shores");
        if (ImGui::IsItemToggledOpen()) waterOpen = open;
        if (open) DrawWaterSettings(lakesOnly, reliefLandform);
    }
    if (ImGui::CollapsingHeader("Ground")) DrawGroundSettings(reliefLandform);
}

void DrawAdvancedDeposits()
{
    using map_generator::DepositSettings;
    if (!ImGui::BeginTable("Advanced deposit settings", 6, tableStyle)) return;
    ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("Min area", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Max area", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Spacing", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Border", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Seed", ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableHeadersRow();
    for (std::size_t type = 0; type < depositSettings.resources.size(); ++type) {
        auto& resource = depositSettings.resources[type];
        ImGui::PushID(static_cast<int>(type));
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(map_generator::depositNames[type]);
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##Min area", &resource.minAreaKm2, DepositSettings::minAllowedArea,
                               DepositSettings::maxAllowedArea, "%.2f", clamp)) {
            resource.maxAreaKm2 = std::max(resource.minAreaKm2, resource.maxAreaKm2);
        }
        ImGui::TableSetColumnIndex(2);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##Max area", &resource.maxAreaKm2, DepositSettings::minAllowedArea,
                               DepositSettings::maxAllowedArea, "%.2f", clamp)) {
            resource.minAreaKm2 = std::min(resource.minAreaKm2, resource.maxAreaKm2);
        }
        ImGui::TableSetColumnIndex(3);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##Patch spacing", &resource.spacingKm, 0.0f, DepositSettings::maxSpacingKm, "%.2f", clamp);
        ImGui::TableSetColumnIndex(4);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##Border distance", &resource.borderDistanceKm, 0.0f, DepositSettings::maxBorderDistanceKm,
                           "%.2f", clamp);
        ImGui::SetItemTooltip("Minimum distance from the patch edge to the playable border (km).");
        ImGui::TableSetColumnIndex(5);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputScalar("##Seed", ImGuiDataType_U64, &resource.seed, nullptr, nullptr, nullptr,
                           ImGuiInputTextFlags_CharsDecimal);
        ImGui::PopID();
    }
    ImGui::EndTable();
    ImGui::TextDisabled("Area in km2. Distances in km.");
}

void DrawDepositSettings(bool validSeed)
{
    if (ImGui::Button("Randomize")) {
        try {
            depositSettings = RandomizedDeposits(depositSettings, RandomSeed(0));
        } catch (const std::exception&) {
            error = "Cannot randomize deposits. Try again.";
        }
    }
    if (!ImGui::BeginTable("Deposit settings", 5, tableStyle)) return;
    ImGui::TableSetupColumn("Generate", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthStretch, 0.70f);
    ImGui::TableSetupColumn("Rich. %", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Density", ImGuiTableColumnFlags_WidthStretch);
    const float buttonWidth = ImGui::CalcTextSize("Reroll").x + 2.0f * ImGui::GetStyle().FramePadding.x;
    ImGui::TableSetupColumn("##Reroll controls", ImGuiTableColumnFlags_WidthFixed, buttonWidth);
    ImGui::TableHeadersRow();
    for (std::size_t type = 0; type < depositSettings.resources.size(); ++type) {
        auto& resource = depositSettings.resources[type];
        ImGui::PushID(static_cast<int>(type));
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::Checkbox(map_generator::depositNames[type], &resource.enabled);
        ImGui::BeginDisabled(!resource.enabled);
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderInt("##Count", &resource.count, map_generator::DepositSettings::minCount,
                         map_generator::DepositSettings::maxCount, "%d", clamp);
        ImGui::TableSetColumnIndex(2);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderInt("##Richness", &resource.richness, 0, 100, "%d%%", clamp);
        ImGui::TableSetColumnIndex(3);
        ImGui::SetNextItemWidth(-1.0f);
        const bool classic = resource.density == map_generator::DepositSettings::legacyDensity;
        int density = classic ? 0 : resource.density;
        if (ImGui::SliderInt("##Density", &density, 0, 100, classic ? "Classic" : "%d%%", clamp) ||
            (classic && ImGui::IsItemDeactivated())) {
            resource.density = density;
        }
        ImGui::SetItemTooltip("100%% gives the whole patch the selected richness.");
        ImGui::EndDisabled();
        ImGui::TableSetColumnIndex(4);
        ImGui::BeginDisabled(!validSeed || resource.RequestedCount() == 0);
        if (ImGui::Button("Reroll")) {
            try {
                resource.seed = RandomSeed(resource.seed);
            } catch (const std::exception&) {
                error = "Cannot select a deposit seed. Try again.";
            }
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::EndTable();
    ImGui::Spacing();
    ImGui::Checkbox("Advanced", &showAdvancedDeposits);
    if (showAdvancedDeposits) DrawAdvancedDeposits();
    ImGui::Checkbox("Hard Steel", &depositSettings.hardSteel);
    if (depositSettings.hardSteel) {
        ImGui::SliderFloat("Coal and iron gap (km)", &depositSettings.steelSpacingKm, 0.0f,
                           DepositSetup::maxSteelSpacingKm, "%.2f", clamp);
    }
}

void DrawCustomsSettings()
{
    const bool available = test_map_handoff::CustomsAvailable();
    ImGui::BeginDisabled(!available);
    ImGui::Checkbox("Set customs house counts", &customsSettings.enabled);
    ImGui::BeginDisabled(!customsSettings.enabled);
    if (ImGui::Button("Randomize")) {
        try {
            auto counts = RandomCustomsCounts(RandomSeed(0));
            while (counts == customsSettings.counts) {
                counts = RandomCustomsCounts(RandomSeed(0));
            }
            customsSettings.counts = counts;
        } catch (const std::exception&) {
            error = "Cannot randomize customs house counts. Try again.";
        }
    }
    if (ImGui::BeginTable("Customs settings", 3, tableStyle)) {
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 1.7f);
        ImGui::TableSetupColumn("West", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Soviet", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        for (std::size_t type = 0; type < map_generator::customsTypes.size(); ++type) {
            ImGui::PushID(static_cast<int>(type));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(map_generator::customsTypes[type]);
            for (std::size_t faction = 0; faction < customsSettings.counts.size(); ++faction) {
                ImGui::TableSetColumnIndex(static_cast<int>(faction) + 1);
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::SliderInt(faction == 0 ? "##West" : "##Soviet", &customsSettings.counts[faction][type],
                                 0, CustomsSetup::maxCount, "%d", clamp);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::SliderFloat("Min. spacing (km)", &customsSettings.spacingKm, 0.0f, 6.0f, "%.2f", clamp);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (!available) ImGui::TextDisabled("Customs controls are unavailable on this build.");
}

void DrawSettingsTabs(bool validSeed)
{
    if (!ImGui::BeginTabBar("Map settings")) return;
    if (ImGui::BeginTabItem("Terrain")) {
        DrawTerrainSettings();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Deposits")) {
        DrawDepositSettings(validSeed);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Customs houses")) {
        DrawCustomsSettings();
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

struct WorkspaceLayout {
    bool stacked;
    bool legendBeside;
    float settingsWidth;
    float imageSize;
    float width;
};

WorkspaceLayout GetWorkspaceLayout()
{
    const auto screen = ImGui::GetIO().DisplaySize;
    const bool stacked = screen.x < 820.0f;
    const bool legendBeside = screen.x >= 1000.0f;
    const float legendWidth = legendBeside ? 180.0f : 0.0f;
    const float settingsWidth = stacked ? std::max(240.0f, screen.x - 76.0f) :
        std::clamp(screen.x * 0.27f, 365.0f, 440.0f);
    const float mapWidth = screen.x - 76.0f - (stacked ? 0.0f : settingsWidth) - legendWidth;
    const float imageSize = std::clamp(std::min(mapWidth, screen.y * 0.59f), 180.0f, 560.0f);
    const float width = stacked ? settingsWidth : settingsWidth + imageSize + legendWidth + 20.0f;
    return {stacked, legendBeside, settingsWidth, imageSize, width};
}
}

PanelSize WindowSize()
{
    const auto layout = GetWorkspaceLayout();
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto& style = ImGui::GetStyle();
    const float width = layout.width + 2.0f * style.WindowPadding.x + style.ScrollbarSize + 4.0f;
    const float height = layout.stacked ? screen.y : layout.imageSize + 245.0f;
    return {std::min(width, std::max(32.0f, screen.x - 32.0f)),
            std::min(height, std::max(32.0f, screen.y - 32.0f))};
}

Action Draw(ID3D11Device* device, const TsmHost& host, bool escapePressed)
{
    const auto layout = GetWorkspaceLayout();
    const auto& style = ImGui::GetStyle();
    const float footerHeight = 28.0f + ImGui::GetTextLineHeightWithSpacing() * 3.0f + style.ItemSpacing.y * 3.0f;
    const float bodyHeight = std::max(ImGui::GetFrameHeight(), ImGui::GetContentRegionAvail().y - footerHeight);
    const float settingsWidth = layout.stacked ? 0.0f : layout.settingsWidth;
    const bool drawSettings = ImGui::BeginChild("Settings", {settingsWidth, bodyHeight});
    std::uint64_t seed = 0;
    bool editing = false;
    if (drawSettings) {
        ImGui::BeginDisabled(generating);
        const float labelWidth = ImGui::CalcTextSize("Ground height variation (m)").x + style.ItemInnerSpacing.x;
        ImGui::PushItemWidth(std::clamp(ImGui::GetContentRegionAvail().x - labelWidth, 64.0f, 170.0f));
        ImGui::BeginGroup();
        DrawSettingsTabs(map_generator::ParseSeed(seedText, seed));
        if (ImGui::CollapsingHeader("Seed and setup")) {
            EditSeed();
            DrawSharingControls();
        }
        ImGui::EndGroup();
        editing = ImGui::IsItemActive();
        ImGui::PopItemWidth();
        ImGui::EndDisabled();

        if (layout.stacked) {
            ImGui::Spacing();
            DrawPreview(std::min(layout.imageSize, ImGui::GetContentRegionAvail().x), false);
        }
    }
    ImGui::EndChild();
    if (!layout.stacked) {
        ImGui::SameLine();
        if (ImGui::BeginChild("Map preview", {0.0f, bodyHeight})) {
            const float legendWidth = layout.legendBeside ? 180.0f : 0.0f;
            const float imageSize = std::min(layout.imageSize, ImGui::GetContentRegionAvail().x - legendWidth);
            DrawPreview(imageSize, layout.legendBeside);
        }
        ImGui::EndChild();
    }

    ImGui::Separator();
    const bool backPressed = ImGui::Button("Back", {110.0f, 28.0f});
    ImGui::SameLine();
    ImGui::BeginDisabled(generating);
    const bool openSetupPanel = ImGui::Button("Save and load setups", {0.0f, 28.0f});
    ImGui::EndDisabled();
    DrawSetupPanel(openSetupPanel, escapePressed);
    if (!setupPanelOpen) DrawBiomeFallback(escapePressed);
    if (escapePressed || backPressed) return escapePressed ? Action::Escape : Action::Back;

    const bool validSeed = map_generator::ParseSeed(seedText, seed);
    auto setup = settings;
    if (validSeed) setup.seed = seed;
    const MapSettings current{setup, depositSettings, customsSettings, biomeSettings};
    const bool valid = validSeed && map_generator::IsValid(current);
    const bool needsApproval = valid && preview && current == previewSettings && previewCustoms.NeedsApproval();
    const bool canLaunchBiome = test_map_handoff::BiomeAvailable(biomeSettings);
    const bool needsEmptyMap = canLaunchBiome && !test_map_handoff::EmptyMapSelected();
    const char* actionLabel = generating ? "Cancel generation" : "Generate";
    const float actionWidth = std::max(110.0f, ImGui::CalcTextSize(actionLabel).x + style.FramePadding.x * 2.0f);
    ImGui::SameLine();
    const float actionOffset = ImGui::GetContentRegionAvail().x - actionWidth;
    if (actionOffset > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + actionOffset);
    if (generating) {
        if (ImGui::Button(actionLabel, {actionWidth, 28.0f})) {
            DiscardWork();
            error = "Generation canceled.";
        }
    } else {
        ImGui::BeginDisabled(!valid || !canLaunchBiome || needsEmptyMap);
        const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
        ImGui::PushStyleColor(ImGuiCol_Text, {1.0f, 0.96f, 0.90f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_Button, accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.64f, 0.24f, 0.20f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.43f, 0.13f, 0.10f, 1.0f});
        if (ImGui::Button(actionLabel, {actionWidth, 28.0f})) Run({current, true, needsApproval});
        ImGui::PopStyleColor(4);
        ImGui::EndDisabled();
    }
    if (!valid) ImGui::TextDisabled("Check the seed and map settings.");
    else if (generating) ImGui::TextDisabled("Generating map...");
    else if (error) ImGui::TextWrapped("%s", error);
    else if (!test_map_handoff::Available()) ImGui::TextDisabled("Map launch is unavailable on this build.");
    else if (!canLaunchBiome) ImGui::TextWrapped("This biome is not available in the game.");
    else if (needsEmptyMap) ImGui::TextWrapped("Select Don't build anything in Random Map Settings.");
    if (const auto* launchError = test_map_handoff::LaunchError()) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 340.0f);
        ImGui::TextWrapped("%s", launchError);
        ImGui::PopTextWrapPos();
    }
    if (valid && !editing && !generating) RefreshPreview(current);
    // While a control is active, only values from the last request can update the preview.
    const bool ready = editing && requestedSettings
        ? ReadResult(device, host, *requestedSettings, true)
        : ReadResult(device, host, current, valid);
    return ready ? Action::Launch : Action::KeepOpen;
}

void Open()
{
    static bool initialized = false;
    if (initialized) return;
    try {
        const auto seed = RandomSeed(settings.seed);
        depositSettings = WithRandomDepositSeeds(depositSettings);
        settings.seed = seed;
        customsSettings.enabled = test_map_handoff::CustomsAvailable();
        if (customsSettings.enabled) customsSettings.counts = RandomCustomsCounts(seed);
        WriteSeedText();
        initialized = true;
    } catch (const std::exception&) {
        SetSharingMessage("Cannot select a random seed. Try New seed.", true);
    }
}

void Close()
{
    DiscardWork();
    requestedSettings.reset();
    error = nullptr;
    sharingMessage = nullptr;
    setupPanelOpen = false;
    biomeFallback.reset();
}
}
