#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <d3d11.h>
#include <dxgi.h>
#include <intrin.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "imgui.h"
#include "map_menu.h"
#include "terrain_panel.h"
#include "tesmio_api.h"
#include "test_map_handoff.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace map_menu {
namespace {
using Microsoft::WRL::ComPtr;
using DisplayFunction = void (*)(void*);
using TextFunction = wchar_t* (*)(void*, int);
using MenuFunction = void (*)(void*);
using PanelCollision = bool (*)(void*, const void*, float, float);
using MousePress = bool (*)(void*);

constexpr char engineName[] = "C3DDLL64.dll";
constexpr char textSymbol[] = "?GetString@C3D_LANGUAGE@@QEAAPEA_WH@Z";
constexpr char displaySymbol[] = "?Display@C3DAPI_D3D11_DEVICE@@UEAAXXZ";
constexpr char deviceTableSymbol[] = "??_7C3DAPI_D3D11_DEVICE@@6B@";
constexpr char iconCollisionSymbol[] = "?Collision@C3D_PANEL2D@@QEAA_NVC3DVECTOR3@@MM@Z";
constexpr char mousePressSymbol[] = "?GetMouseLeftPressAOff@C3D_INPUT@@QEAA_NXZ";
constexpr std::size_t displayRva = 0x153D0;
constexpr std::size_t displaySlot = 7;
constexpr int settingsTitleId = 39568;
constexpr std::size_t swapLoadOffset = 0x1F;
constexpr std::size_t settingsOpenCheckOffset = 0x84;
constexpr unsigned char settingsMenuPrologue[] = {
    0x48, 0x8B, 0xC4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x8D, 0xA8, 0x28, 0xF3, 0xFF, 0xFF
};

struct MenuTargets {
    std::size_t swapChainRva;
    unsigned char displayPrologue[16];
    unsigned char loadSwapChain[7];
    std::size_t settingsMenuRva;
    std::size_t settingsOpenOffset;
    unsigned char settingsOpenCheck[7];
    std::size_t settingsTitleRva;
    unsigned char settingsTitleCall[18];
    std::size_t iconCollisionRva;
    unsigned char iconCollisionCall[6];
    std::size_t iconPressRva;
    unsigned char iconPressCall[6];
    std::size_t startQueuedRva;
    std::size_t queueStartRva;
    unsigned char queueStart[7];
};
constexpr MenuTargets menu11113{
    .swapChainRva = 0x1D7730,
    .displayPrologue = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x3D, 0x4C, 0x23, 0x1C, 0x00, 0x00, 0x48, 0x8B, 0xD9},
    .loadSwapChain = {0x48, 0x8B, 0x0D, 0x3A, 0x23, 0x1C, 0x00},
    .settingsMenuRva = 0x278D60,
    .settingsOpenOffset = 0x14D41,
    .settingsOpenCheck = {0x80, 0xB9, 0x41, 0x4D, 0x01, 0x00, 0x00},
    .settingsTitleRva = 0x278F9C,
    .settingsTitleCall = {0xBA, 0x90, 0x9A, 0x00, 0x00, 0x48, 0x8D, 0x0D, 0xE8, 0xE5, 0x71, 0x00, 0xFF, 0x15, 0xE2, 0x38, 0x5F, 0x00},
    .iconCollisionRva = 0x281271,
    .iconCollisionCall = {0xFF, 0x15, 0xD9, 0xB5, 0x5E, 0x00},
    .iconPressRva = 0x28132B,
    .iconPressCall = {0xFF, 0x15, 0x7F, 0xB5, 0x5E, 0x00},
    .startQueuedRva = 0x993C66,
    .queueStartRva = 0x2813A5,
    .queueStart = {0xC6, 0x05, 0xBA, 0x28, 0x71, 0x00, 0x01},
};
constexpr MenuTargets menu1209{
    .swapChainRva = 0x1D8730,
    .displayPrologue = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x3D, 0x4C, 0x33, 0x1C, 0x00, 0x00, 0x48, 0x8B, 0xD9},
    .loadSwapChain = {0x48, 0x8B, 0x0D, 0x3A, 0x33, 0x1C, 0x00},
    .settingsMenuRva = 0x294480,
    .settingsOpenOffset = 0x14DF9,
    .settingsOpenCheck = {0x80, 0xB9, 0xF9, 0x4D, 0x01, 0x00, 0x00},
    .settingsTitleRva = 0x2946BC,
    .settingsTitleCall = {0xBA, 0x90, 0x9A, 0x00, 0x00, 0x48, 0x8D, 0x0D, 0xD8, 0xCE, 0x74, 0x00, 0xFF, 0x15, 0x62, 0xD2, 0x61, 0x00},
    .iconCollisionRva = 0x29C991,
    .iconCollisionCall = {0xFF, 0x15, 0x59, 0x4F, 0x61, 0x00},
    .iconPressRva = 0x29CA4B,
    .iconPressCall = {0xFF, 0x15, 0xFF, 0x4E, 0x61, 0x00},
    .startQueuedRva = 0x9DEC9A,
    .queueStartRva = 0x29CAC5,
    .queueStart = {0xC6, 0x05, 0xCE, 0x21, 0x74, 0x00, 0x01},
};
const MenuTargets* menuTargets = &menu11113;

struct MapStart {
    std::size_t selectedIcon;
    std::size_t nextIcon = 0;
    bool pressed = false;
};

const TsmHost* host = nullptr;
TextFunction originalText = nullptr;
MenuFunction originalMenu = nullptr;
PanelCollision originalCollision = nullptr;
MousePress* mousePressImport = nullptr;
thread_local MapStart* mapStart = nullptr;
DisplayFunction originalDisplay = nullptr;
IDXGISwapChain** gameChain = nullptr;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11ShaderResourceView> cursorTexture;
float cursorHeight = 0.0f;
HWND gameWindow = nullptr;
ImGuiContext* gui = nullptr;
std::recursive_mutex guiMutex;
std::atomic<bool> enabled = false;
std::atomic<bool> settingsDrawn = false;
std::atomic<bool> captureInput = false;
std::atomic<bool> startRequested = false;
std::atomic<bool> loggedSettings = false;
std::atomic<bool> loggedPresent = false;
bool loggedDraw = false;
bool loggedRenderTargetError = false;
bool settingsVisible = false;
bool panelOpen = false;
bool escapePressed = false;
bool drainInput = false;

constexpr float cursorWidth = 32.0f;

bool LoadCursorTexture()
{
    wchar_t executable[MAX_PATH];
    const auto length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    if (!length || length >= MAX_PATH) {
        return false;
    }
    std::wstring path(executable, length);
    const auto separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        return false;
    }
    path.resize(separator + 1);
    path += L"media_soviet\\editor\\cursor.png";

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> image;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&image)) ||
        FAILED(image->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                 WICBitmapPaletteTypeCustom)) ||
        FAILED(image->GetSize(&width, &height)) || !width || !height || width > 512 || height > 512) {
        return false;
    }

    const UINT stride = width * 4;
    std::vector<BYTE> pixels(stride * height);
    if (FAILED(image->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()))) {
        return false;
    }

    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels.data(), stride, 0};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device->CreateTexture2D(&description, &data, &texture)) ||
        FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &cursorTexture))) {
        return false;
    }
    cursorHeight = cursorWidth * static_cast<float>(height) / static_cast<float>(width);
    return true;
}

void SetMenuStyle(ImGuiIO& io)
{
    ImGui::StyleColorsLight();
    auto& style = ImGui::GetStyle();
    style.WindowPadding = {14.0f, 12.0f};
    style.FramePadding = {7.0f, 4.0f};
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowRounding = 3.0f;
    style.FrameRounding = 2.0f;
    auto* colors = style.Colors;
    const ImVec4 ink{0.21f, 0.12f, 0.09f, 1.0f};
    const ImVec4 paper{0.96f, 0.90f, 0.79f, 1.0f};
    const ImVec4 field{0.98f, 0.94f, 0.86f, 1.0f};
    const ImVec4 border{0.65f, 0.47f, 0.34f, 1.0f};
    const ImVec4 button{0.88f, 0.75f, 0.58f, 1.0f};
    const ImVec4 hover{0.91f, 0.71f, 0.55f, 1.0f};
    const ImVec4 pressed{0.80f, 0.56f, 0.44f, 1.0f};
    const ImVec4 accent{0.55f, 0.19f, 0.15f, 1.0f};
    colors[ImGuiCol_Text] = ink;
    colors[ImGuiCol_TextDisabled] = {0.42f, 0.31f, 0.24f, 1.0f};
    colors[ImGuiCol_WindowBg] = paper;
    colors[ImGuiCol_PopupBg] = field;
    colors[ImGuiCol_Border] = colors[ImGuiCol_Separator] = border;
    colors[ImGuiCol_FrameBg] = field;
    colors[ImGuiCol_FrameBgHovered] = colors[ImGuiCol_ButtonHovered] = colors[ImGuiCol_HeaderHovered] = hover;
    colors[ImGuiCol_FrameBgActive] = colors[ImGuiCol_ButtonActive] = colors[ImGuiCol_HeaderActive] = pressed;
    colors[ImGuiCol_Button] = colors[ImGuiCol_Header] = button;
    colors[ImGuiCol_CheckMark] = accent;
    colors[ImGuiCol_SliderGrab] = {0.80f, 0.54f, 0.43f, 1.0f};
    colors[ImGuiCol_SliderGrabActive] = {0.92f, 0.73f, 0.61f, 1.0f};
    colors[ImGuiCol_Tab] = colors[ImGuiCol_TabDimmed] = button;
    colors[ImGuiCol_TabHovered] = hover;
    colors[ImGuiCol_TabSelected] = colors[ImGuiCol_TabDimmedSelected] = field;
    colors[ImGuiCol_TabSelectedOverline] = colors[ImGuiCol_TabDimmedSelectedOverline] = accent;
    colors[ImGuiCol_TableHeaderBg] = button;
    colors[ImGuiCol_TableBorderLight] = {border.x, border.y, border.z, 0.4f};
    colors[ImGuiCol_TableRowBgAlt] = {button.x, button.y, button.z, 0.25f};
    colors[ImGuiCol_TextSelectedBg] = {0.73f, 0.36f, 0.29f, 0.45f};

    char windows[MAX_PATH];
    const auto length = GetWindowsDirectoryA(windows, MAX_PATH);
    if (length && length < MAX_PATH) {
        const auto fontPath = std::string(windows, length) + "\\Fonts\\arial.ttf";
        if (GetFileAttributesA(fontPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            io.FontDefault = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 18.0f);
        }
    }
}

void DrawPanelHeading()
{
    constexpr char title[] = "Advanced Map Generator";
    const auto text = ImGui::CalcTextSize(title);
    const auto origin = ImGui::GetCursorScreenPos();
    const float width = std::max(text.x + 18.0f, ImGui::GetContentRegionAvail().x);
    const float height = text.y + 12.0f;
    auto& draw = *ImGui::GetWindowDrawList();
    draw.AddRectFilled(origin, {origin.x + width, origin.y + height}, IM_COL32(131, 48, 41, 255), 2.0f);
    draw.AddText({origin.x + 9.0f, origin.y + 6.0f}, IM_COL32(255, 242, 218, 255), title);
    ImGui::Dummy({text.x + 18.0f, height});
}

wchar_t* ObserveText(void* language, int id)
{
    if (enabled && id == settingsTitleId &&
        _ReturnAddress() == host->exeBase + menuTargets->settingsTitleRva + sizeof(menuTargets->settingsTitleCall)) {
        settingsDrawn = true;
        if (!loggedSettings.exchange(true)) {
            host->log("advanced-map-generator observed the Random Map Settings title.");
        }
    }
    return originalText(language, id);
}

bool MapIconCollision(void* panel, const void* point, float width, float height)
{
    if (mapStart && _ReturnAddress() == host->exeBase + menuTargets->iconCollisionRva + sizeof(menuTargets->iconCollisionCall)) {
        return mapStart->nextIcon++ == mapStart->selectedIcon;
    }
    return originalCollision(panel, point, width, height);
}

bool MapIconPress(void* input)
{
    if (mapStart) {
        if (mapStart->pressed) return false;
        mapStart->pressed = true;
        return true;
    }
    return (*mousePressImport)(input);
}

bool HookMapIconPress()
{
    auto* call = host->exeBase + menuTargets->iconPressRva;
    auto* next = call + sizeof(menuTargets->iconPressCall);
    std::int32_t importOffset = 0;
    std::memcpy(&importOffset, menuTargets->iconPressCall + 2, sizeof(importOffset));
    auto* slot = host->findIatSlot(host->exeModule, engineName, mousePressSymbol);
    if (reinterpret_cast<unsigned char*>(slot) != next + importOffset || !*slot) {
        return false;
    }

    // Give this stock call its own slot. Other calls keep the shared import.
    auto* target = host->allocNear(call, sizeof(MousePress));
    if (!target) return false;
    const auto distance = reinterpret_cast<std::intptr_t>(target) - reinterpret_cast<std::intptr_t>(next);
    if (distance < (std::numeric_limits<std::int32_t>::min)() ||
        distance > (std::numeric_limits<std::int32_t>::max)()) {
        return false;
    }

    DWORD protection = 0;
    if (!VirtualProtect(call, sizeof(menuTargets->iconPressCall), PAGE_EXECUTE_READWRITE, &protection)) {
        return false;
    }
    mousePressImport = reinterpret_cast<MousePress*>(slot);
    const MousePress detour = MapIconPress;
    std::memcpy(target, &detour, sizeof(detour));
    const auto offset = static_cast<std::int32_t>(distance);
    std::memcpy(call + 2, &offset, sizeof(offset));
    DWORD ignored = 0;
    VirtualProtect(call, sizeof(menuTargets->iconPressCall), protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), call, sizeof(menuTargets->iconPressCall));
    return true;
}

void RunStockMenu(void* menu)
{
    // The stock routine reads a game mouse latch directly and draws the controls.
    // Skip that routine until the overlay releases input.
    if (enabled && captureInput) {
        settingsDrawn = true;
        return;
    }
    if (!enabled || mapStart || !startRequested.exchange(false) || !test_map_handoff::Armed()) {
        originalMenu(menu);
        return;
    }

    const auto biome = test_map_handoff::ArmedBiome();
    const auto* settingsOpen = static_cast<const unsigned char*>(menu) + menuTargets->settingsOpenOffset;
    const auto* queued = host->exeBase + menuTargets->startQueuedRva;
    if (!host->readablePtr(settingsOpen, 1) || !*settingsOpen || *queued ||
        !test_map_handoff::BiomeAvailable(biome) || !test_map_handoff::EmptyMapSelected()) {
        host->log("advanced-map-generator stock menu rejected the launch before icon selection.");
        test_map_handoff::StartFailed();
        originalMenu(menu);
        return;
    }

    // Only the selected icon receives a press during this stock menu call.
    MapStart start{map_generator::BiomeIndex(biome)};
    mapStart = &start;
    originalMenu(menu);
    mapStart = nullptr;
    if (start.pressed && *queued) {
        host->log("advanced-map-generator queued the %s map.",
                  map_generator::biomes[start.selectedIcon].name);
    } else if (test_map_handoff::Armed()) {
        host->log("advanced-map-generator stock menu checked %zu icons, press %d, queue flag %u.",
                  start.nextIcon, static_cast<int>(start.pressed), static_cast<unsigned>(*queued));
        test_map_handoff::StartFailed();
    }
}

LRESULT CALLBACK WindowInput(HWND window, UINT message, WPARAM key, LPARAM value,
                             UINT_PTR subclassId, DWORD_PTR)
{
    std::unique_lock lock(guiMutex);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, WindowInput, subclassId);
        cursorTexture.Reset();
        gameWindow = nullptr;
        captureInput = false;
        enabled = false;
    }
    const bool modal = enabled && captureInput;
    if (enabled && gui && settingsVisible) {
        auto* previous = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(gui);
        ImGui_ImplWin32_WndProcHandler(window, message, key, value);
        ImGui::SetCurrentContext(previous);
    }
    if (modal && message == WM_KEYDOWN && key == VK_ESCAPE && !(value & (1L << 30))) {
        escapePressed = true;
    }
    if (modal && ((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
                  (message >= WM_KEYDOWN && message <= WM_CHAR))) {
        return 0;
    }
    lock.unlock();
    return DefSubclassProc(window, message, key, value);
}

bool InitGui(IDXGISwapChain* swap)
{
    DXGI_SWAP_CHAIN_DESC description{};
    if (FAILED(swap->GetDesc(&description)) || !description.OutputWindow ||
        FAILED(swap->GetDevice(IID_PPV_ARGS(&device)))) {
        return false;
    }
    device->GetImmediateContext(&context);
    gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouseCursorChange;
    SetMenuStyle(io);
    const bool windowReady = ImGui_ImplWin32_Init(description.OutputWindow);
    const bool graphicsReady = windowReady && ImGui_ImplDX11_Init(device.Get(), context.Get());
    if (graphicsReady && SetWindowSubclass(description.OutputWindow, WindowInput, 1, 0)) {
        gameWindow = description.OutputWindow;
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool loaded = (SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE) && LoadCursorTexture();
        if (SUCCEEDED(apartment)) CoUninitialize();
        host->log("advanced-map-generator %s.", loaded ? "loaded the game cursor image" : "will use the default overlay cursor");
        return true;
    }
    if (graphicsReady) {
        ImGui_ImplDX11_Shutdown();
    }
    if (windowReady) {
        ImGui_ImplWin32_Shutdown();
    }
    ImGui::DestroyContext(gui);
    gui = nullptr;
    context.Reset();
    device.Reset();
    return false;
}

void DrawMenu()
{
    constexpr auto flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                           ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    auto& io = ImGui::GetIO();
    const auto display = io.DisplaySize;
    bool launcherHovered = false;
    bool openedThisFrame = false;
    if (!panelOpen) {
        ImGui::SetNextWindowPos({display.x * 0.50f, display.y * 0.77f}, ImGuiCond_Always, {0.5f, 0.0f});
        ImGui::Begin("##MapGeneratorButton", nullptr, flags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PushFont(nullptr, 18.0f);
        const bool starting = test_map_handoff::Armed();
        if (starting) {
            ImGui::TextUnformatted("Starting game...");
        } else if (ImGui::Button("Advanced Map Generator", {245, 38})) {
            terrain_panel::Open();
            panelOpen = true;
            openedThisFrame = true;
            host->log("advanced-map-generator panel opened.");
        }
        launcherHovered = !starting && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        ImGui::PopFont();
        ImGui::End();
    }
    const bool showCursor = (panelOpen || launcherHovered) && GetForegroundWindow() == gameWindow &&
                            ImGui::IsMousePosValid();
    io.MouseDrawCursor = showCursor && !cursorTexture;
    if (showCursor && cursorTexture) {
        constexpr float hotspot = 2.0f;
        const ImVec2 origin{io.MousePos.x - hotspot, io.MousePos.y - hotspot};
        const ImTextureID texture = reinterpret_cast<ImTextureID>(cursorTexture.Get());
        ImGui::GetForegroundDrawList()->AddImage(texture, origin, {origin.x + cursorWidth, origin.y + cursorHeight});
    }
    if (panelOpen) {
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, IM_COL32(0, 0, 0, 125));
        ImGui::SetNextWindowPos({display.x * 0.5f, display.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
        const auto size = terrain_panel::WindowSize();
        ImGui::SetNextWindowSize({size.width, size.height}, ImGuiCond_Always);
        if (openedThisFrame) ImGui::SetNextWindowFocus();
        ImGui::Begin("##MapGeneratorPanel", nullptr, flags);
        ImGui::PushFont(nullptr, 18.0f);
        DrawPanelHeading();
        const auto action = terrain_panel::Draw(device.Get(), *host, escapePressed);
        if (action != terrain_panel::Action::KeepOpen) {
            terrain_panel::Close();
            panelOpen = false;
            drainInput = true;
            if (action == terrain_panel::Action::Launch) {
                startRequested = true;
            } else {
                host->log("advanced-map-generator panel closed with %s.",
                          action == terrain_panel::Action::Escape ? "Escape" : "Back");
            }
        }
        ImGui::PopFont();
        ImGui::End();
    }
    captureInput = panelOpen || drainInput;
    escapePressed = false;
}

void Render(IDXGISwapChain* swap)
{
    std::lock_guard lock(guiMutex);
    if (!settingsDrawn.exchange(false)) {
        if (panelOpen) terrain_panel::Close();
        if (settingsVisible && gui) {
            auto* previous = ImGui::GetCurrentContext();
            ImGui::SetCurrentContext(gui);
            auto& io = ImGui::GetIO();
            io.MouseDrawCursor = false;
            io.ClearEventsQueue();
            io.ClearInputKeys();
            io.ClearInputMouse();
            ImGui::SetCurrentContext(previous);
        }
        settingsVisible = false;
        captureInput = false;
        panelOpen = false;
        escapePressed = false;
        drainInput = false;
        return;
    }
    auto* previous = ImGui::GetCurrentContext();
    if (!gui && !InitGui(swap)) {
        enabled = false;
        ImGui::SetCurrentContext(previous);
        host->log("advanced-map-generator could not start the overlay. Stock settings are available.");
        return;
    }

    ComPtr<ID3D11Texture2D> buffer;
    ComPtr<ID3D11RenderTargetView> target;
    if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&buffer))) ||
        FAILED(device->CreateRenderTargetView(buffer.Get(), nullptr, &target))) {
        settingsVisible = false;
        captureInput = false;
        if (!loggedRenderTargetError) {
            loggedRenderTargetError = true;
            host->log("advanced-map-generator could not get the game back buffer.");
        }
        return;
    }

    drainInput = false;
    settingsVisible = true;
    ImGui::SetCurrentContext(gui);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    DrawMenu();
    ImGui::Render();
    auto* drawData = ImGui::GetDrawData();
    if (!loggedDraw && drawData->TotalVtxCount) {
        loggedDraw = true;
        host->log("advanced-map-generator drew the menu at %.0f x %.0f (%d vertices).",
                  drawData->DisplaySize.x, drawData->DisplaySize.y, drawData->TotalVtxCount);
    }

    ComPtr<ID3D11RenderTargetView> oldTarget;
    ComPtr<ID3D11DepthStencilView> oldDepth;
    context->OMGetRenderTargets(1, &oldTarget, &oldDepth);
    ID3D11RenderTargetView* targets[] = {target.Get()};
    context->OMSetRenderTargets(1, targets, nullptr);
    ImGui_ImplDX11_RenderDrawData(drawData);
    targets[0] = oldTarget.Get();
    context->OMSetRenderTargets(1, targets, oldDepth.Get());
    ImGui::SetCurrentContext(previous);
}

void Display(void* displayDevice)
{
    if (enabled && !loggedPresent.exchange(true)) {
        host->log("advanced-map-generator received a DirectX 11 frame.");
    }
    if (enabled && *gameChain) {
        Render(*gameChain);
    }
    originalDisplay(displayDevice);
}

bool MatchesImport(void* caller, const char* moduleName, const char* name)
{
    const auto module = GetModuleHandleA(moduleName);
    auto** slot = host->findIatSlot(caller, moduleName, name);
    return module && slot && *slot && *slot == reinterpret_cast<void*>(GetProcAddress(module, name));
}

bool PatchDisplaySlot(void** slot, void* expected)
{
    DWORD protection = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection)) {
        return false;
    }
    originalDisplay = reinterpret_cast<DisplayFunction>(expected);
    const bool patched = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(Display), expected) == expected;
    DWORD ignored = 0;
    VirtualProtect(slot, sizeof(*slot), protection, &ignored);
    return patched;
}
}

void Install(const TsmHost& services, GameVersion version)
{
    constexpr auto patchFieldEnd = offsetof(TsmHost, readablePtr) + sizeof(TsmHost::readablePtr);
    if (services.structSize < patchFieldEnd || !services.findIatSlot || !services.patchIat ||
        !services.readablePtr || !services.installInlineHook || !services.allocNear) {
        services.log("advanced-map-generator cannot check the menu imports.");
        return;
    }
    host = &services;
    menuTargets = version == GameVersion::V1_2_0_9 ? &menu1209 : &menu11113;
    const auto& target = *menuTargets;
    const auto* title = host->exeBase + target.settingsTitleRva;
    auto* menu = host->exeBase + target.settingsMenuRva;
    auto* engine = static_cast<unsigned char*>(host->engineModule);
    if (!engine || engine != reinterpret_cast<unsigned char*>(GetModuleHandleA(engineName)) ||
        std::memcmp(title, target.settingsTitleCall, sizeof(target.settingsTitleCall)) != 0 ||
        std::memcmp(menu, settingsMenuPrologue, sizeof(settingsMenuPrologue)) != 0 ||
        std::memcmp(menu + settingsOpenCheckOffset, target.settingsOpenCheck, sizeof(target.settingsOpenCheck)) != 0 ||
        std::memcmp(host->exeBase + target.iconCollisionRva, target.iconCollisionCall, sizeof(target.iconCollisionCall)) != 0 ||
        std::memcmp(host->exeBase + target.iconPressRva, target.iconPressCall, sizeof(target.iconPressCall)) != 0 ||
        std::memcmp(host->exeBase + target.queueStartRva, target.queueStart, sizeof(target.queueStart)) != 0 ||
        !host->readablePtr(host->exeBase + target.startQueuedRva, 1) ||
        !MatchesImport(host->exeModule, engineName, iconCollisionSymbol) ||
        !MatchesImport(host->exeModule, engineName, textSymbol)) {
        host->log("advanced-map-generator menu target check failed. Stock settings are available.");
        return;
    }
    auto* display = engine + displayRva;
    const auto engineModule = static_cast<HMODULE>(host->engineModule);
    auto** table = reinterpret_cast<void**>(GetProcAddress(engineModule, deviceTableSymbol));
    gameChain = reinterpret_cast<IDXGISwapChain**>(engine + target.swapChainRva);
    if (!table || !host->readablePtr(table, (displaySlot + 1) * sizeof(*table)) ||
        table[displaySlot] != display || reinterpret_cast<void*>(GetProcAddress(engineModule, displaySymbol)) != display ||
        !host->readablePtr(display, swapLoadOffset + sizeof(target.loadSwapChain)) ||
        !host->readablePtr(gameChain, sizeof(*gameChain)) ||
        std::memcmp(display, target.displayPrologue, sizeof(target.displayPrologue)) != 0 ||
        std::memcmp(display + swapLoadOffset, target.loadSwapChain, sizeof(target.loadSwapChain)) != 0) {
        host->log("advanced-map-generator display target check failed. Stock settings are available.");
        return;
    }
    enabled = host->patchIat(host->exeModule, engineName, textSymbol, reinterpret_cast<void*>(ObserveText),
                            reinterpret_cast<void**>(&originalText), "Advanced Map Generator menu") &&
              host->patchIat(host->exeModule, engineName, iconCollisionSymbol, reinterpret_cast<void*>(MapIconCollision),
                            reinterpret_cast<void**>(&originalCollision), "Advanced Map Generator icon selection") &&
              HookMapIconPress() &&
              host->installInlineHook(menu, reinterpret_cast<void*>(RunStockMenu),
                                      reinterpret_cast<void**>(&originalMenu), settingsMenuPrologue,
                                      sizeof(settingsMenuPrologue), "Advanced Map Generator map settings") &&
              PatchDisplaySlot(table + displaySlot, display);
    host->log("advanced-map-generator menu hooks %s.", enabled ? "installed" : "failed");
    if (enabled) {
        test_map_handoff::Install(services, version);
    }
}
}
