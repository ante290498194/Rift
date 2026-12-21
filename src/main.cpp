#define _CRT_SECURE_NO_WARNINGS
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "data/fonts.h"
#include "glass/backdrop.h"
#include "glass/glass.h"
#include "glass/surfaces.h"
#include "overlay.h"
#include "region_picker.h"
#include <d3d11.h>
#include <tchar.h>
#include <dwmapi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cmath>
#include <algorithm>
#include <objbase.h>
#include <wincodec.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <string>
#include <vector>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "shell32.lib")

#ifndef APP_VERSION
#define APP_VERSION "1.3.2"
#endif

#include "core/config.h"
#include "core/discord_webhook.h"
#include "core/farm_bot.h"
#include "core/game.h"
#include "core/instances.h"
#include "core/input.h"
#include "core/memory.h"
#include "core/navigator.h"
#include "core/obstacle_ia.h"
#include "core/offsets.h"
#include "core/screen_ocr.h"

namespace {

struct AppContext {
    af::Config* config = nullptr;
    af::FarmBot* bot = nullptr;
    bool* pick_request = nullptr;
};
AppContext* g_ctx = nullptr;

std::wstring GetExeDir() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p(path);
    size_t slash = p.find_last_of(L"\\/");
    if (slash != std::wstring::npos) p = p.substr(0, slash + 1);
    return p;
}

static ID3D11Device*             g_pd3dDevice          = nullptr;
static ID3D11DeviceContext*      g_pd3dDeviceContext   = nullptr;
static IDXGISwapChain*           g_pSwapChain          = nullptr;
static bool                      g_SwapChainOccluded   = false;
static UINT                      g_ResizeWidth = 0, g_ResizeHeight = 0;
static ID3D11RenderTargetView*   g_mainRenderTargetView = nullptr;
static Glass::Backdrop           g_backdrop;
static Glass::Renderer           g_glass_renderer;
static bool                      g_backdrop_uiblur = true;
static ImFont*                   g_fontMedium = nullptr;
static ImFont*                   g_fontSemi = nullptr;
static ImFont*                   g_fontSmall = nullptr;
static ImFont*                   g_fontCaption = nullptr;
static ImFont*                   g_fontBody = nullptr;
static ImFont*                   g_fontLabel = nullptr;
static ImFont*                   g_fontHeading = nullptr;
static ImFont*                   g_fontDisplay = nullptr;
static ID3D11ShaderResourceView* g_riftLogoTex = nullptr;

// Searchable pages, settings and quick actions for the search panel and
// command palette. Kept in sync with the pages in ui/app/pages.
enum SearchAction : int { SA_None = 0, SA_ToggleFarm = 1, SA_JoinDiscord = 2 };
struct AppSearchEntry {
    const char* label;
    const char* sub;
    const char* keys;
    Glass::Icon icon;
    int page;
    int action;
    bool quick;
};
static const AppSearchEntry kAppSearchEntries[] = {
    { "Main", "Overview and start farming", "home start stop farm island weapon buddha shiftlock configuration", Glass::Icon::House, 0, SA_None, true },
    { "Mastery", "Gun and fruit skill grinding", "gun fruit skills grinding keys threshold enable", Glass::Icon::Trophy, 1, SA_None, true },
    { "Materials", "Farm materials while you grind", "materials leather scrap magma dragon ectoplasm vampire fang mystic droplet fish tail mini tusk", Glass::Icon::Gem, 2, SA_None, true },
    { "Sea Beasts", "Hunt sea beasts with boats", "sea beasts boats lantern sleigh tiki terror jaw shark", Glass::Icon::Fish, 3, SA_None, true },
    { "Instinct", "Drain Instinct dodges at Starter Island", "instinct dodge observation haki starter island bandit server hop wait time", Glass::Icon::Eye, 4, SA_None, true },
    { "Config", "Navigation and behavior options", "settings navigation key auto v3 v4 pickup quest performance mode", Glass::Icon::Gear, 5, SA_None, true },
    { "Info", "About Rift and community links", "about version author hotkey f7 discord community support invite", Glass::Icon::InfoCircle, 6, SA_None, true },
    { "Customize", "Personalize the interface", "appearance accent color palette ui refresh always on top fps", Glass::Icon::Palette, 7, SA_None, true },
    { "Discord Webhook", "Send farming updates to your server", "discord webhook url interval enable delivery status notifications", Glass::Icon::PaperPlane, 8, SA_None, true },
    { "Overlay", "Session card and on-screen OCR", "overlay session card money level ocr screen capture regions earned auto", Glass::Icon::Display, 9, SA_None, true },

    { "Start / Stop Farming", "Main - Action", "start stop toggle run bot f7 farm", Glass::Icon::Play, 0, SA_ToggleFarm, false },
    { "Island", "Main - Setting", "map location desert starter colosseum underwater lava green zone snow winter castle haunted cake turtle mansion island", Glass::Icon::MapPin, 0, SA_None, false },
    { "Weapon", "Main - Setting", "melee sword fruit tool combat weapon", Glass::Icon::Crosshairs, 0, SA_None, false },
    { "Buddha Fruit", "Main - Setting", "buddha fruit logia defense transform", Glass::Icon::Leaf, 0, SA_None, false },
    { "Use Shiftlock", "Main - Setting", "shiftlock camera lock mouse", Glass::Icon::Keyboard, 0, SA_None, false },
    { "Gun Mastery", "Mastery - Setting", "gun farm mastery enable threshold health skill keys", Glass::Icon::Crosshairs, 1, SA_None, false },
    { "Fruit Mastery", "Mastery - Setting", "fruit farm mastery enable threshold health skill keys", Glass::Icon::Leaf, 1, SA_None, false },
    { "Farm Materials", "Materials - Setting", "farm materials enable select material", Glass::Icon::Box, 2, SA_None, false },
    { "Enable Sea Beasts", "Sea Beasts - Setting", "enable sea beasts owned boats lantern sleigh", Glass::Icon::Fish, 3, SA_None, false },
    { "Enable Instinct", "Instinct - Setting", "enable instinct dodge server hop toggle", Glass::Icon::Eye, 4, SA_None, false },
    { "Instinct Wait Time", "Instinct - Setting", "instinct wait time seconds after changing server", Glass::Icon::Clock, 4, SA_None, false },
    { "Navigation Key", "Config - Setting", "navigation key keybind hotkey", Glass::Icon::Keyboard, 5, SA_None, false },
    { "Auto V3", "Config - Setting", "auto v3 gear third toggle", Glass::Icon::Bolt, 5, SA_None, false },
    { "Auto V4", "Config - Setting", "auto v4 gear fourth toggle", Glass::Icon::Bolt, 5, SA_None, false },
    { "Pick Up Quest", "Config - Setting", "pick up quest pickup toggle", Glass::Icon::Box, 5, SA_None, false },
    { "Performance Mode", "Config - Setting", "performance mode obstacle detection slower toggle", Glass::Icon::Gauge, 5, SA_None, false },
    { "UI Refresh", "Customize - Setting", "ui refresh fps rate performance slider", Glass::Icon::Sliders, 7, SA_None, false },
    { "Always on Top", "Customize - Setting", "always on top window toggle", Glass::Icon::Lock, 7, SA_None, false },
    { "Accent Color", "Customize - Setting", "accent color palette theme appearance", Glass::Icon::Palette, 7, SA_None, false },
    { "Enable Discord Webhook", "Discord Webhook - Setting", "enable discord webhook toggle notifications", Glass::Icon::PaperPlane, 8, SA_None, false },
    { "Webhook URL", "Discord Webhook - Setting", "webhook url link endpoint discord", Glass::Icon::Link, 8, SA_None, false },
    { "Discord Interval", "Discord Webhook - Setting", "discord interval minutes every update", Glass::Icon::Clock, 8, SA_None, false },
    { "Overlay Auto Read", "Overlay - Setting", "overlay auto read ocr screen money level toggle", Glass::Icon::Display, 9, SA_None, false },
    { "Configure Overlay Regions", "Overlay - Action", "overlay capture regions configure on screen money level boxes", Glass::Icon::Crosshairs, 9, SA_None, false },
    { "Test OCR", "Overlay - Action", "overlay ocr test read screen money level", Glass::Icon::Eye, 9, SA_None, false },
    { "Join Discord", "Info - Action", "join discord community server support invite link", Glass::Icon::Discord, 6, SA_JoinDiscord, false },
    { "Hotkey F7", "Info - Setting", "hotkey f7 start stop", Glass::Icon::Keyboard, 6, SA_None, false },
};
static const int kAppSearchCount = (int)(sizeof(kAppSearchEntries) / sizeof(kAppSearchEntries[0]));

static bool SearchContainsCI(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return true;
    auto lc = [](char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; };
    for (const char* h = hay; *h; ++h) {
        const char* a = h;
        const char* b = needle;
        while (*a && *b && lc(*a) == lc(*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}
static bool SearchTrimCopy(const char* src, char* dst, int cap) {
    if (!src || cap <= 0) return false;
    while (*src == ' ' || *src == '\t') ++src;
    int n = 0;
    while (*src && n < cap - 1) dst[n++] = *src++;
    while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '\t')) --n;
    dst[n] = 0;
    return n > 0;
}
static char SearchLower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static bool SearchEqualsCI(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) { if (SearchLower(*a++) != SearchLower(*b++)) return false; }
    return *a == 0 && *b == 0;
}
static bool SearchStartsCI(const char* text, const char* prefix) {
    if (!text || !prefix) return false;
    while (*prefix) {
        if (!*text || SearchLower(*text++) != SearchLower(*prefix++)) return false;
    }
    return true;
}
static int SearchScore(const AppSearchEntry& e, const char* q) {
    if (!q || !*q) return 1;
    if (SearchEqualsCI(e.label, q)) return 100;
    if (SearchStartsCI(e.label, q)) return 90;
    if (SearchContainsCI(e.label, q)) return 80;
    if (e.sub && SearchEqualsCI(e.sub, q)) return 70;
    if (e.sub && SearchStartsCI(e.sub, q)) return 65;
    if (e.sub && SearchContainsCI(e.sub, q)) return 60;
    if (SearchContainsCI(e.keys, q)) return 50;
    return 0;
}
struct AppSearchHit { int idx; int score; };

bool  CreateDeviceD3D(HWND);
void  CleanupDeviceD3D();
void  CreateRenderTarget();
void  CleanupRenderTarget();
bool  LoadRiftLogo();

static inline float Glass_Clampf(float x, float a, float b){ return x < a ? a : (x > b ? b : x); }

static std::string ExeDir() {
    char buf[MAX_PATH] = {};
    DWORD n = ::GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf, (n && n < MAX_PATH) ? n : 0u);
    size_t s = p.find_last_of("\\/");
    return (s == std::string::npos) ? std::string(".") : p.substr(0, s);
}
static bool FileExists(const std::string& p) {
    DWORD a = ::GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::string AssetPath(const char* rel, const char* abs_fallback) {
    std::string exeDir = ExeDir();
    // 1. Relative path as-is (e.g. data\fa\fa-solid-900.ttf next to exe)
    std::string cand = exeDir + "\\" + rel;
    if (FileExists(cand)) return cand;
    // 2. Only the filename next to the exe (portable)
    size_t slash = rel ? std::string(rel).find_last_of("\\/") : std::string::npos;
    std::string fname = (slash == std::string::npos) ? std::string(rel) : std::string(rel).substr(slash + 1);
    if (!fname.empty()) {
        cand = exeDir + "\\" + fname;
        if (FileExists(cand)) return cand;
    }
    // 3. Upward search upwards (for development in the project)
    std::string up = exeDir;
    for (int d = 0; d <= 6; ++d) {
        cand = up + "\\" + rel;
        if (FileExists(cand)) return cand;
        std::string srcCand = up + "\\..\\..\\src\\ui\\" + rel;
        if (FileExists(srcCand)) return srcCand;
        up += "\\..";
    }
    char env[MAX_PATH] = {};
    DWORD en = ::GetEnvironmentVariableA("GLASS_ASSET_DIR", env, MAX_PATH);
    if (en > 0 && en < MAX_PATH) {
        cand = std::string(env) + "\\" + rel;
        if (FileExists(cand)) return cand;
    }
    return abs_fallback ? std::string(abs_fallback) : std::string(rel);
}

// ========== Auto-update (GitHub Releases) ==========
#include "app/megasettings.inc"
#include "app/config.inc"

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT flags = 0;
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    const D3D_FEATURE_LEVEL levels[4] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                         D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3};
    IDXGISwapChain* swapChain = nullptr;
    ID3D11Device*   device    = nullptr;
    ID3D11DeviceContext* ctx  = nullptr;

    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 4, D3D11_SDK_VERSION, &sd,
        &swapChain, &device, &featureLevel, &ctx);
    if (FAILED(res)) {
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 4, D3D11_SDK_VERSION, &sd,
            &swapChain, &device, &featureLevel, &ctx);
    }
    if (FAILED(res) || !swapChain || !device || !ctx) return false;
    g_pSwapChain = swapChain;
    g_pd3dDevice = device;
    g_pd3dDeviceContext = ctx;

    ID3D11Texture2D* back_buffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&back_buffer));
    if (back_buffer) {
        g_pd3dDevice->CreateRenderTargetView(back_buffer, nullptr, &g_mainRenderTargetView);
        back_buffer->Release();
    }
    return g_mainRenderTargetView != nullptr;
}

void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

void CreateRenderTarget() {
    if (!g_pSwapChain || !g_pd3dDevice) return;
    ID3D11Texture2D* back_buffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&back_buffer));
    if (back_buffer) {
        g_pd3dDevice->CreateRenderTargetView(back_buffer, nullptr, &g_mainRenderTargetView);
        back_buffer->Release();
    }
}

void CleanupRenderTarget() {
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

bool LoadRiftLogo() {
    if (!g_pd3dDevice) return false;
    // Find RiftV2.png next to the executable (portable, any folder)
    std::string exeDir = ExeDir();
    std::string path = exeDir + "\\RiftV2.png";
    if (path.empty()) return false;

    int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen == 0) return false;
    std::wstring wpath(wlen, 0);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);

    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return false;

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) { factory->Release(); return false; }

    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) { decoder->Release(); factory->Release(); return false; }

    UINT width = 0, height = 0;
    frame->GetSize(&width, &height);
    if (width == 0 || height == 0) { frame->Release(); decoder->Release(); factory->Release(); return false; }

    IWICFormatConverter* converter = nullptr;
    hr = factory->CreateFormatConverter(&converter);
    if (FAILED(hr)) { frame->Release(); decoder->Release(); factory->Release(); return false; }

    hr = converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) { converter->Release(); frame->Release(); decoder->Release(); factory->Release(); return false; }

    UINT stride = width * 4;
    std::vector<BYTE> buf(stride * height);
    hr = converter->CopyPixels(nullptr, stride, (UINT)buf.size(), buf.data());
    if (FAILED(hr)) { converter->Release(); frame->Release(); decoder->Release(); factory->Release(); return false; }

    // Round off the opaque square corners so the mark fits inside rounded badges.
    {
        const float w = (float)width, h = (float)height;
        const float r = std::min(w, h) * 0.30f;
        const float hx = w * 0.5f, hy = h * 0.5f;
        const float aa = std::max(1.0f, std::min(w, h) * 0.012f);
        for (UINT y = 0; y < height; ++y) {
            BYTE* row = buf.data() + (size_t)y * stride;
            const float py = (float)y + 0.5f - hy;
            for (UINT x = 0; x < width; ++x) {
                const float px = (float)x + 0.5f - hx;
                const float qx = std::fabs(px) - (hx - r);
                const float qy = std::fabs(py) - (hy - r);
                const float ax = std::max(qx, 0.0f), ay = std::max(qy, 0.0f);
                const float sd = std::sqrt(ax * ax + ay * ay) + std::min(std::max(qx, qy), 0.0f) - r;
                const float cov = std::min(1.0f, std::max(0.0f, 0.5f - sd / aa));
                row[x * 4 + 3] = (BYTE)((float)row[x * 4 + 3] * cov + 0.5f);
            }
        }
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width; td.Height = height; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA srd{};
    srd.pSysMem = buf.data(); srd.SysMemPitch = stride;

    ID3D11Texture2D* tex = nullptr;
    hr = g_pd3dDevice->CreateTexture2D(&td, &srd, &tex);
    if (FAILED(hr)) { converter->Release(); frame->Release(); decoder->Release(); factory->Release(); return false; }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = td.Format;
    srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvd.Texture2D.MipLevels = 1;

    hr = g_pd3dDevice->CreateShaderResourceView(tex, &srvd, &g_riftLogoTex);
    tex->Release();

    converter->Release(); frame->Release(); decoder->Release(); factory->Release();
    return SUCCEEDED(hr);
}

af::Config*        g_config = nullptr;
af::Memory*        g_memory = nullptr;
af::Game*          g_game = nullptr;
af::Navigator*     g_navigator = nullptr;
af::Input*         g_input = nullptr;
af::FarmBot*       g_bot = nullptr;
af::DiscordWebhook g_discord;
af::Offsets        g_offsets;
bool               g_pick_request = false;

int parse_kills_arg() {
    const wchar_t* cmd = GetCommandLineW();
    const wchar_t* p = cmd ? wcsstr(cmd, L"--kills=") : nullptr;
    return p ? _wtoi(p + 8) : 0;
}

void render_instance_picker(float win_w, float win_h) {
    if (!g_ctx || !g_ctx->bot) return;
    ImGui::SetNextWindowPos(ImVec2(win_w * 0.5f, win_h * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f, 344.0f));
    if (ImGui::BeginPopupModal("##pick_instance", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                               ImGuiWindowFlags_NoMove)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(ImVec2(p.x - 22.0f, p.y - 4.0f), ImVec2(p.x + 482.0f, p.y + 340.0f), IM_COL32(14,14,16,255), 10.0f);
        dl->AddText(p, ImGui::ColorConvertFloat4ToU32(ImVec4(0,0,0,1)), "SELECT INSTANCE");
        dl->AddText(ImVec2(p.x, p.y + 20.0f), ImGui::ColorConvertFloat4ToU32(ImVec4(0.2f,0.2f,0.2f,1)),
                    "Which client should the macro drive");
        ImGui::Dummy(ImVec2(0.0f, 44.0f));

        std::vector<af::RobloxInstance> list = af::list_instances(g_ctx->bot->game.off);
        constexpr float kRowW = 416.0f, kRowH = 26.0f, kRowGap = 8.0f;
        static int g_pick_sel = 0;
        const int count = (int)list.size();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        if (count == 0) {
            ImGui::TextColored(ImVec4(0.59f,0.60f,0.66f,1), "No Roblox client found");
        } else {
            ImDrawList* rdl = ImGui::GetWindowDrawList();
            for (int i = 0; i < count; ++i) {
                const af::RobloxInstance& inst = list[static_cast<size_t>(i)];
                const ImVec2 a(origin.x, origin.y + static_cast<float>(i) * (kRowH + kRowGap));
                const ImVec2 b(a.x + kRowW, a.y + kRowH);
                ImGui::SetCursorScreenPos(a);
                ImGui::PushID(i);
                ImGui::InvisibleButton("##row", ImVec2(kRowW, kRowH));
                if (ImGui::IsItemClicked()) g_pick_sel = i;
                const bool hover = ImGui::IsItemHovered();
                const bool sel = g_pick_sel == i;
                rdl->AddRectFilled(a, b, ImGui::ColorConvertFloat4ToU32(sel || hover ? ImVec4(21,23,26,1) : ImVec4(11,11,11,1)), 5.0f);
                if (sel) {
                    rdl->AddRect(a, b, ImGui::ColorConvertFloat4ToU32(ImVec4(0.47f,0.41f,0.90f,1)), 5.0f, 0, 1.4f);
                    rdl->AddRectFilled(ImVec2(a.x, a.y + 5.0f), ImVec2(a.x + 3.0f, b.y - 5.0f),
                                       ImGui::ColorConvertFloat4ToU32(ImVec4(0.47f,0.41f,0.90f,1)), 2.0f);
                } else {
                    rdl->AddRect(a, b, ImGui::ColorConvertFloat4ToU32(ImVec4(28,26,37,1)), 5.0f);
                }
                std::string name = inst.user;
                if (name.empty()) {
                    name = !inst.opened ? "(no access)" : (inst.resolved ? "(in menu)" : "(loading)");
                } else if (name.size() > 22) {
                    name = name.substr(0, 21) + "...";
                }
                char pid_text[32];
                std::snprintf(pid_text, sizeof(pid_text), "PID %u", inst.pid);
                ImVec2 nsz = ImGui::CalcTextSize(name.c_str());
                ImVec2 psz = ImGui::CalcTextSize(pid_text);
                float ty = a.y + (kRowH - nsz.y) * 0.5f;
                rdl->AddText(ImVec2(a.x + 12.0f, ty), ImGui::ColorConvertFloat4ToU32(ImVec4(0,0,0,1)), name.c_str());
                rdl->AddText(ImVec2(b.x - 12.0f - psz.x, ty), ImGui::ColorConvertFloat4ToU32(ImVec4(0,0,0,0.7)), pid_text);
                ImGui::PopID();
            }
        }

        const ImVec2 wpos = ImGui::GetWindowPos();
        ImGui::SetCursorScreenPos(ImVec2(wpos.x + 22.0f, wpos.y + ImGui::GetWindowHeight() - 18.0f - 32.0f));
        const bool valid = g_pick_sel >= 0 && g_pick_sel < count;
        if (!valid) ImGui::BeginDisabled();
        if (ImGui::Button("Start", ImVec2(132.0f, 32.0f))) {
            const af::RobloxInstance& inst = list[static_cast<size_t>(g_pick_sel)];
            g_ctx->bot->select_instance(inst.pid, inst.user);
            g_ctx->bot->toggle();
            ImGui::CloseCurrentPopup();
        }
        if (!valid) ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Refresh", ImVec2(132.0f, 32.0f))) {
            g_ctx->bot->select_instance(0, std::string());
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(132.0f, 32.0f))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// Session overlay (glass card shown while the macro runs).
SessionOverlay g_session_overlay;

// ---- Screen OCR state (money and level read from the game HUD) ----
af::ScreenOcr g_screen_ocr;
RegionPicker  g_region_picker;

struct OcrUiState {
    bool        has_result = false;
    bool        money_ok = false;
    long long   money = 0;
    std::string money_text;
    bool        level_ok = false;
    int         level = 0;
    std::string level_text;
    std::string error;
    std::string last_time; // local HH:MM:SS of the last read
    bool        request_test = false;
} g_ocr_ui;

bool ocr_region_valid(int w, int h) { return w >= 8 && h >= 8; }

bool ocr_any_region(const af::Config& c) {
    return ocr_region_valid(c.overlay_money_w, c.overlay_money_h) ||
           ocr_region_valid(c.overlay_level_w, c.overlay_level_h);
}

std::string ocr_format_thousands(long long v) {
    if (v < 0) v = 0;
    std::string s = std::to_string(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return s;
}

std::string ocr_preview(const std::string& in, size_t max_len) {
    std::string s;
    s.reserve(in.size());
    bool space = false;
    for (unsigned char c : in) {
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!s.empty()) space = true;
            continue;
        }
        if (c < 32) continue;
        if (space) { s.push_back(' '); space = false; }
        s.push_back((char)c);
    }
    if (s.empty()) return "(empty)";
    if (s.size() > max_len) {
        if (max_len > 3) s.resize(max_len - 3);
        else s.resize(max_len);
        s += "...";
    }
    return s;
}

void ocr_stamp_now() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", (int)st.wHour, (int)st.wMinute, (int)st.wSecond);
    g_ocr_ui.last_time = buf;
}

std::string clock_hms_now() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", (int)st.wHour, (int)st.wMinute, (int)st.wSecond);
    return buf;
}

// Per-session bookkeeping for the Discord webhook cards (baseline, level-ups).
struct WebhookSessionState {
    bool        prev_running = false;
    bool        base_money_ok = false;
    long long   base_money = 0;
    bool        base_level_ok = false;
    int         base_level = 0;
    bool        baseline_posted = false;
    bool        have_last_level = false;
    int         last_level = 0;
    ULONGLONG   last_fail_post = 0;
} g_wh_state;

af::DiscordStatus build_discord_status(bool running, bool ocr_configured) {
    af::DiscordStatus s;
    s.running = running;
    if (g_ctx && g_ctx->bot) {
        s.kills = g_ctx->bot->kills();
        const std::string up = g_ctx->bot->uptime_str();
        s.uptime = up.empty() ? "00:00:00" : up;
        const std::string act = g_ctx->bot->action_text.get();
        s.action = act.empty() ? (running ? "Farming" : "Idle") : act;
    } else {
        s.action = "Idle";
    }
    s.version = APP_VERSION;
    if (g_config) {
        s.island = g_config->island;
        s.tool = g_config->tool;
    }
    s.has_ocr = ocr_configured;
    s.money_ok = g_ocr_ui.money_ok;
    s.money = g_ocr_ui.money;
    s.level_ok = g_ocr_ui.level_ok;
    s.level = g_ocr_ui.level;
    s.ocr_time = g_ocr_ui.last_time;
    s.base_money_ok = g_wh_state.base_money_ok;
    s.base_money = g_wh_state.base_money;
    s.base_level_ok = g_wh_state.base_level_ok;
    s.base_level = g_wh_state.base_level;
    if (g_ocr_ui.money_ok) {
        s.has_money = true;
        s.shown_money = g_ocr_ui.money;
    } else if (g_config && g_config->overlay_money > 0) {
        s.has_money = true;
        s.shown_money = g_config->overlay_money;
    }
    if (g_ocr_ui.level_ok) {
        s.has_level = true;
        s.shown_level = g_ocr_ui.level;
    } else if (g_config && g_config->overlay_level > 1) {
        s.has_level = true;
        s.shown_level = g_config->overlay_level;
    }
    return s;
}

void poll_hotkeys() {
    static bool f7_down = false;
    static bool f7_up_seen = false;
    static ULONGLONG last_toggle = 0;
    static bool was_running = false;

    const SHORT state = GetAsyncKeyState(VK_F7);
    const bool down = (state & 0x8000) != 0;
    const bool edge = down && !f7_down;
    f7_down = down;
    if (!down) f7_up_seen = true;

    const ULONGLONG now = GetTickCount64();
    if (f7_up_seen && edge && now - last_toggle >= 350) {
        last_toggle = now;
        if (g_ctx && g_ctx->bot) {
            if (g_ctx->bot->running()) {
                wchar_t exe[MAX_PATH]{};
                GetModuleFileNameW(nullptr, exe, MAX_PATH);
                std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --kills=" +
                                   std::to_wstring(g_ctx->bot->kills());
                STARTUPINFOW si{}; si.cb = sizeof(si);
                PROCESS_INFORMATION pi{};
                std::vector<wchar_t> buf(cmd.begin(), cmd.end());
                buf.push_back(L'\0');
                if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0,
                                   nullptr, nullptr, &si, &pi)) {
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                    ExitProcess(0);
                }
                return;
            }
            g_ctx->bot->toggle();
        }
    }

    // Detect transition from on to off from any origin (UI, F7, etc.)
    if (g_ctx && g_ctx->bot) {
        const bool is_running = g_ctx->bot->running();
        if (was_running && !is_running) {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --kills=" +
                               std::to_wstring(g_ctx->bot->kills());
            STARTUPINFOW si{}; si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            std::vector<wchar_t> buf(cmd.begin(), cmd.end());
            buf.push_back(L'\0');
            if (CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0,
                               nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                ExitProcess(0);
            }
        }
        was_running = is_running;
    }
}

} // namespace

LRESULT WINAPI WndProc(HWND, UINT, WPARAM, LPARAM);

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam,
                                                             LPARAM lParam);

#include "app/ui_state.inc"
#include "app/config_apply.inc"

// ---------------------------------------------------------------------------
// Splash / loading screen
// ---------------------------------------------------------------------------
static inline float Spl_Clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
static inline float Spl_EaseOut(float x) { x = Spl_Clamp01(x); float i = 1.0f - x; return 1.0f - i * i * i; }
static inline float Spl_Smooth(float x) { x = Spl_Clamp01(x); return x * x * (3.0f - 2.0f * x); }
static inline ImU32 Spl_Rgba(int r, int g, int b, int a) {
    r = r < 0 ? 0 : (r > 255 ? 255 : r);
    g = g < 0 ? 0 : (g > 255 ? 255 : g);
    b = b < 0 ? 0 : (b > 255 ? 255 : b);
    a = a < 0 ? 0 : (a > 255 ? 255 : a);
    return IM_COL32(r, g, b, a);
}
static inline ImU32 Spl_Fade(ImU32 col, float a) {
    float al = (float)((col >> IM_COL32_A_SHIFT) & 0xFF) * Spl_Clamp01(a);
    return (col & ~IM_COL32_A_MASK) | ((ImU32)(int)(al + 0.5f) << IM_COL32_A_SHIFT);
}
static inline ImU32 Spl_Mix(ImU32 a, ImU32 b, float t) {
    t = Spl_Clamp01(t);
    auto ch = [&](int sh) {
        int x = (int)((a >> sh) & 0xFF), y = (int)((b >> sh) & 0xFF);
        return (int)((float)x + ((float)y - (float)x) * t + 0.5f);
    };
    return IM_COL32(ch(IM_COL32_R_SHIFT), ch(IM_COL32_G_SHIFT), ch(IM_COL32_B_SHIFT), ch(IM_COL32_A_SHIFT));
}
// Soft radial gradient (triangle fan): one draw command, smooth falloff.
static void Spl_Glow(ImDrawList* dl, ImVec2 c, float radius, float squashY, ImU32 colIn, ImU32 colOut) {
    if (!dl || radius <= 0.0f) return;
    const int seg = 56;
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(seg * 3, seg + 2);
    const unsigned int base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(c, uv, colIn);
    for (int i = 0; i <= seg; ++i) {
        float an = 6.28318530718f * (float)i / (float)seg;
        dl->PrimWriteVtx(ImVec2(c.x + std::cos(an) * radius, c.y + std::sin(an) * radius * squashY), uv, colOut);
    }
    for (int i = 0; i < seg; ++i) {
        dl->PrimWriteIdx((ImDrawIdx)base);
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
        dl->PrimWriteIdx((ImDrawIdx)(base + 2 + i));
    }
}
static ImVec2 Spl_TextSize(ImFont* font, float size, const char* text, float tracking = 0.0f) {
    if (!font) return ImVec2(0.0f, size);
    ImVec2 full = font->CalcTextSizeA(size, 99999.0f, 0.0f, text);
    if (tracking <= 0.0f) return full;
    float w = 0.0f; int n = 0;
    for (const char* p = text; *p; ) {
        const char* q = p + 1; while ((*q & 0xC0) == 0x80) ++q;
        w += font->CalcTextSizeA(size, 99999.0f, 0.0f, p, q).x; ++n; p = q;
    }
    if (n > 1) w += tracking * (float)(n - 1);
    return ImVec2(w, full.y);
}
static void Spl_Text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float tracking = 0.0f) {
    if (!font || !text || !*text) return;
    if (tracking <= 0.0f) { dl->AddText(font, size, pos, col, text); return; }
    float x = pos.x;
    for (const char* p = text; *p; ) {
        const char* q = p + 1; while ((*q & 0xC0) == 0x80) ++q;
        dl->AddText(font, size, ImVec2(x, pos.y), col, p, q);
        x += font->CalcTextSizeA(size, 99999.0f, 0.0f, p, q).x + tracking;
        p = q;
    }
}

static void DrawSplash(ImDrawList* dl, float cw, float ch, float scale, float t, float alpha,
                       bool lightMode, ImFont* fontMedium, ImFont* fontSemi,
                       ImTextureID logoTex, bool reduceMotion)
{
    if (!dl || alpha <= 0.001f) return;
    const float mgn = 46.0f, cornerR = 26.0f;
    const ImVec2 p0(mgn, mgn), p1(cw - mgn, ch - mgn);
    const float pw = p1.x - p0.x, ph = p1.y - p0.y;
    if (pw < 260.0f || ph < 280.0f) return;
    const float cx = (p0.x + p1.x) * 0.5f, cy = (p0.y + p1.y) * 0.5f;

    // Responsive scale: DPI scale, adapted to the card footprint.
    float fit = std::min(pw / (908.0f * scale), ph / (668.0f * scale));
    fit = std::max(0.68f, std::min(1.25f, fit));
    const float k = scale * fit;

    // Timeline (must match the constants used by the main loop).
    const float DUR = 3.4f, FO = 0.8f, READY_T = 2.45f;
    const float fadeOut = Spl_Smooth((t - (DUR - FO)) / FO);
    const float exit = -12.0f * k * fadeOut;
    const float bob  = reduceMotion ? 0.0f : std::sin(t * 1.6f) * 2.4f * k;

    // Palette (follows active appearance + accent colour).
    const Glass::MaterialParams& accM = Glass::Params(Glass::Material::Accent);
    const ImU32 accent = Spl_Rgba((int)(accM.tint_rgb[0] * 255.0f + 0.5f),
                                  (int)(accM.tint_rgb[1] * 255.0f + 0.5f),
                                  (int)(accM.tint_rgb[2] * 255.0f + 0.5f), 255);
    const ImU32 white = Spl_Rgba(255, 255, 255, 255);
    const ImU32 black = Spl_Rgba(0, 0, 0, 255);
    const ImU32 accentHi = Spl_Mix(accent, white, 0.42f);
    const ImU32 ink     = lightMode ? Spl_Rgba(25, 26, 32, 255)    : Spl_Rgba(236, 237, 243, 255);
    const ImU32 inkSoft = lightMode ? Spl_Rgba(105, 108, 121, 255) : Spl_Rgba(151, 154, 168, 255);
    const ImU32 panelCol = lightMode ? Spl_Rgba(238, 240, 246, 255) : Spl_Rgba(10, 11, 15, 255);

    // ---- Background surface ------------------------------------------------
    dl->AddRectFilled(p0, p1, Spl_Fade(panelCol, alpha), cornerR);
    dl->PushClipRect(p0, p1, true);

    const float pulse = reduceMotion ? 0.66f : (0.68f + 0.32f * std::sin(t * 1.35f));
    const ImVec2 logoC(cx, cy - 70.0f * k + exit);
    Spl_Glow(dl, ImVec2(logoC.x, logoC.y + 6.0f * k), 330.0f * k, 0.72f,
             Spl_Fade(accent, alpha * (lightMode ? 0.15f : 0.135f) * pulse), Spl_Fade(accent, 0.0f));
    Spl_Glow(dl, logoC, 190.0f * k, 0.85f,
             Spl_Fade(accent, alpha * 0.145f * pulse), Spl_Fade(accent, 0.0f));
    Spl_Glow(dl, ImVec2(p0.x + pw * 0.80f, p0.y + ph * 0.28f), 140.0f * k, 0.85f,
             Spl_Fade(accentHi, alpha * (lightMode ? 0.085f : 0.075f)), Spl_Fade(accentHi, 0.0f));
    Spl_Glow(dl, ImVec2(p0.x + pw * 0.17f, p0.y + ph * 0.80f), 130.0f * k, 0.82f,
             Spl_Fade(accent, alpha * (lightMode ? 0.075f : 0.065f)), Spl_Fade(accent, 0.0f));
    if (!lightMode) {
        Spl_Glow(dl, ImVec2(cx, p0.y + 62.0f * k), 300.0f * k, 0.16f,
                 Spl_Fade(white, alpha * 0.06f), Spl_Fade(white, 0.0f));
    }

    // Faint dot matrix, denser around the brand mark.
    {
        const float spacing = 30.0f * k;
        const float falloffR = std::min(pw, ph) * 0.58f;
        const float inset = 30.0f * k;
        const int cols = (int)((pw - inset * 2.0f) / spacing);
        const int rows = (int)((ph - inset * 2.0f) / spacing);
        const float gx0 = p0.x + (pw - (float)cols * spacing) * 0.5f;
        const float gy0 = p0.y + (ph - (float)rows * spacing) * 0.5f;
        const ImU32 dotCol = lightMode ? black : white;
        const float dotA = (lightMode ? 0.075f : 0.095f) * alpha;
        if (dotA > 0.002f) {
            for (int iy = 0; iy < rows; ++iy) {
                const float dy = gy0 + (float)iy * spacing;
                for (int ix = 0; ix < cols; ++ix) {
                    const float dx = gx0 + (float)ix * spacing;
                    const float ox = dx - cx, oy = dy - logoC.y;
                    const float d = std::sqrt(ox * ox + oy * oy);
                    float w = 1.0f - d / falloffR;
                    if (w <= 0.0f) continue;
                    w = w * w * (3.0f - 2.0f * w);
                    dl->AddCircleFilled(ImVec2(dx, dy), 1.0f * k, Spl_Fade(dotCol, dotA * w), 8);
                }
            }
        }
    }

    // Card outline + glossy top edge.
    dl->PopClipRect();
    dl->AddRect(p0, p1, Spl_Fade(lightMode ? black : white, alpha * (lightMode ? 0.10f : 0.11f)), cornerR, 1.0f);
    {
        const float hy = p0.y + 1.2f * k;
        const ImU32 tr = Spl_Fade(white, 0.0f);
        const ImU32 hi = Spl_Fade(white, alpha * (lightMode ? 0.55f : 0.20f));
        const float lx0 = p0.x + cornerR + 8.0f * k, lx1 = p1.x - cornerR - 8.0f * k;
        const float mx = (lx0 + lx1) * 0.5f;
        dl->AddRectFilledMultiColor(ImVec2(lx0, hy), ImVec2(mx, hy + 1.3f * k), tr, hi, hi, tr);
        dl->AddRectFilledMultiColor(ImVec2(mx, hy), ImVec2(lx1, hy + 1.3f * k), hi, tr, tr, hi);
    }

    // ---- Logo mark ---------------------------------------------------------
    const float logoA = Spl_Clamp01(t / 0.36f);
    const float ringA = logoA * alpha;
    const float popX = Spl_Clamp01(t / 0.62f);
    float pop = 1.0f; // gentle overshoot: 1 + c3*y^3 + c1*y^2
    { const float c1 = 1.35f, c3 = c1 + 1.0f, y = popX - 1.0f; pop = 1.0f + c3 * y * y * y + c1 * y * y; }
    const float badgeBase = 122.0f * k;
    const float badgeSz = badgeBase * (0.82f + 0.18f * pop);
    const ImVec2 bC(logoC.x, logoC.y + bob);

    // Orbital rings + slow comet arcs
    dl->AddCircle(bC, badgeBase * 0.86f, Spl_Fade(ink, ringA * 0.09f), 72, 1.0f);
    dl->AddCircle(bC, badgeBase * 1.06f, Spl_Fade(ink, ringA * (lightMode ? 0.06f : 0.055f)), 80, 1.0f);
    auto comet = [&](float radius, float head, float span, float thick, ImU32 col, float aMax) {
        const int steps = 22;
        const float a0 = head - span;
        ImVec2 prev(bC.x + std::cos(a0) * radius, bC.y + std::sin(a0) * radius);
        for (int i = 1; i <= steps; ++i) {
            const float u = (float)i / (float)steps;
            const float an = a0 + span * u;
            ImVec2 cur(bC.x + std::cos(an) * radius, bC.y + std::sin(an) * radius);
            dl->AddLine(prev, cur, Spl_Fade(col, aMax * Spl_Smooth(u)), thick);
            prev = cur;
        }
        const ImVec2 hp(bC.x + std::cos(head) * radius, bC.y + std::sin(head) * radius);
        Spl_Glow(dl, hp, thick * 5.0f, 1.0f, Spl_Fade(col, aMax * 0.5f), Spl_Fade(col, 0.0f));
        dl->AddCircleFilled(hp, thick * 0.8f, Spl_Fade(col, aMax), 12);
    };
    if (!reduceMotion) {
        const float rot = t * 0.85f;
        comet(badgeBase * 0.86f, rot, 1.15f, 2.0f * k, accentHi, ringA * (lightMode ? 0.80f : 0.85f));
        comet(badgeBase * 1.06f, -rot * 0.6f + 2.1f, 0.65f, 1.3f * k, Spl_Mix(ink, accent, 0.35f), ringA * 0.42f);
    } else {
        dl->PathArcTo(bC, badgeBase * 0.86f, -0.95f, 0.20f, 28);
        dl->PathStroke(Spl_Fade(accentHi, ringA * 0.70f), 2.0f * k);
    }

    // Badge shadow + glass tile
    Spl_Glow(dl, ImVec2(bC.x, bC.y + badgeBase * 0.17f), badgeBase * 0.80f, 0.72f,
             Spl_Fade(black, ringA * (lightMode ? 0.10f : 0.34f)), Spl_Fade(black, 0.0f));
    const ImVec2 b0(bC.x - badgeSz * 0.5f, bC.y - badgeSz * 0.5f);
    const ImVec2 b1(bC.x + badgeSz * 0.5f, bC.y + badgeSz * 0.5f);
    const float badgeR = badgeSz * 0.30f;
    dl->AddRectFilled(b0, b1, Spl_Fade(lightMode ? Spl_Rgba(248, 249, 253, 255) : Spl_Rgba(23, 26, 35, 255), ringA), badgeR);
    Spl_Glow(dl, ImVec2(bC.x, b0.y + badgeSz * 0.24f), badgeSz * 0.46f, 0.60f,
             Spl_Fade(white, ringA * (lightMode ? 0.85f : 0.16f)), Spl_Fade(white, 0.0f));
    Spl_Glow(dl, ImVec2(bC.x, b1.y - badgeSz * 0.10f), badgeSz * 0.50f, 0.45f,
             Spl_Fade(accent, ringA * (lightMode ? 0.10f : 0.15f)), Spl_Fade(accent, 0.0f));
    dl->AddRect(ImVec2(b0.x + 0.5f, b0.y + 0.5f), ImVec2(b1.x - 0.5f, b1.y - 0.5f),
                Spl_Fade(lightMode ? black : white, ringA * (lightMode ? 0.10f : 0.12f)), badgeR, 1.2f);
    {
        const float lx0 = b0.x + badgeR, lx1 = b1.x - badgeR;
        const float mx = (lx0 + lx1) * 0.5f, ly = b0.y + 1.5f * k;
        const ImU32 tr = Spl_Fade(white, 0.0f);
        const ImU32 hi = Spl_Fade(white, ringA * (lightMode ? 0.90f : 0.30f));
        dl->AddRectFilledMultiColor(ImVec2(lx0, ly), ImVec2(mx, ly + 1.3f * k), tr, hi, hi, tr);
        dl->AddRectFilledMultiColor(ImVec2(mx, ly), ImVec2(lx1, ly + 1.3f * k), hi, tr, tr, hi);
    }
    if (logoTex) {
        const float ls = badgeSz * 0.90f;
        dl->AddImage(ImTextureRef(logoTex), ImVec2(bC.x - ls * 0.5f, bC.y - ls * 0.5f),
                     ImVec2(bC.x + ls * 0.5f, bC.y + ls * 0.5f), ImVec2(0, 0), ImVec2(1, 1),
                     Spl_Fade(white, ringA));
    } else {
        Glass::DrawIcon(dl, Glass::Icon::Spark, bC, badgeSz * 0.40f, Spl_Fade(ink, ringA), 2.4f);
    }

    // ---- Brand text --------------------------------------------------------
    const float titleSize = 35.0f * k;
    const ImVec2 titleSz = Spl_TextSize(fontSemi, titleSize, "Rift");
    const float titleBaseY = logoC.y + badgeBase * 0.5f + 22.0f * k;
    const float t1 = Spl_EaseOut(Spl_Clamp01((t - 0.26f) / 0.50f));
    const float rise1 = (1.0f - t1) * 12.0f * k;
    Spl_Text(dl, fontSemi, titleSize, ImVec2(cx - titleSz.x * 0.5f, titleBaseY + rise1),
             Spl_Fade(ink, alpha * t1), "Rift");

    const float subSize = 11.5f * k, subTrack = 2.6f * k;
    const char* subText = "AUTOMATION SUITE";
    const ImVec2 subSz = Spl_TextSize(fontMedium, subSize, subText, subTrack);
    const float subBaseY = titleBaseY + titleSz.y + 7.0f * k;
    const float t2 = Spl_EaseOut(Spl_Clamp01((t - 0.40f) / 0.50f));
    const float rise2 = (1.0f - t2) * 10.0f * k;
    Spl_Text(dl, fontMedium, subSize, ImVec2(cx - subSz.x * 0.5f, subBaseY + rise2),
             Spl_Fade(inkSoft, alpha * t2 * 0.95f), subText, subTrack);
    if (t2 > 0.002f) {
        const float ly = subBaseY + subSz.y * 0.5f + rise2;
        const float gap = 14.0f * k, len = 26.0f * k;
        const ImU32 lc = Spl_Fade(inkSoft, alpha * t2 * 0.42f);
        const ImU32 zc = Spl_Fade(inkSoft, 0.0f);
        const float lxr = cx - subSz.x * 0.5f - gap, lxl = lxr - len;
        dl->AddRectFilledMultiColor(ImVec2(lxl, ly), ImVec2(lxr, ly + 1.0f), zc, lc, lc, zc);
        const float rxl = cx + subSz.x * 0.5f + gap, rxr = rxl + len;
        dl->AddRectFilledMultiColor(ImVec2(rxl, ly), ImVec2(rxr, ly + 1.0f), lc, zc, zc, lc);
    }

    // ---- Progress block ----------------------------------------------------
    const float pIn = Spl_EaseOut(Spl_Clamp01((t - 0.55f) / 0.50f));
    const float pA = alpha * pIn;
    const float pRise = (1.0f - pIn) * 10.0f * k;
    const float barW = std::min(340.0f * k, pw - 140.0f * k);
    const float barH = 6.0f * k;
    const float barX = cx - barW * 0.5f;
    const float barY = subBaseY + subSz.y + 62.0f * k + pRise;
    if (pA > 0.002f) {
        struct SplStage { float t0, t1, p0, p1; const char* label; };
        static const SplStage stages[4] = {
            { 0.00f, 0.72f, 0.00f, 0.30f, "Starting core" },
            { 0.72f, 1.42f, 0.30f, 0.62f, "Loading configuration" },
            { 1.42f, 2.08f, 0.62f, 0.88f, "Preparing interface" },
            { 2.08f, 2.45f, 0.88f, 1.00f, "Finalizing" },
        };
        float progress = 1.0f;
        if (t < READY_T) {
            progress = 0.0f;
            for (int i = 0; i < 4; ++i) {
                if (t >= stages[i].t1) { progress = stages[i].p1; continue; }
                if (t >= stages[i].t0) {
                    const float u = Spl_Smooth((t - stages[i].t0) / (stages[i].t1 - stages[i].t0));
                    progress = stages[i].p0 + (stages[i].p1 - stages[i].p0) * u;
                }
                break;
            }
        }
        const bool ready = (t >= READY_T);
        const char* curLabel = "Starting core";
        const char* prevLabel = nullptr;
        float curT0 = 0.0f;
        if (ready) {
            curLabel = "Ready"; prevLabel = "Finalizing"; curT0 = READY_T;
        } else {
            for (int i = 0; i < 4; ++i) {
                if (t >= stages[i].t0) {
                    curLabel = stages[i].label; curT0 = stages[i].t0;
                    prevLabel = (i > 0) ? stages[i - 1].label : nullptr;
                }
            }
        }
        const float rawF = Spl_Clamp01((t - curT0) / 0.24f);
        const float cf = Spl_Smooth(rawF);

        // Label row: status (left) + percentage (right)
        const float rowH = 18.0f * k;
        const float labelSize = 14.0f * k;
        const float rowY = barY - 12.0f * k - rowH;
        const ImVec2 statSz = Spl_TextSize(fontMedium, labelSize, "Loading configuration");
        const float rowTextY = rowY + (rowH - statSz.y) * 0.5f;
        const float slotX = barX + 8.0f * k;
        const float textX = barX + 24.0f * k;
        const float slotY = rowY + rowH * 0.5f;

        // Leading indicator: pulsing dot while loading, check icon when ready.
        {
            const float dotVis = ready ? (1.0f - cf) : 1.0f;
            const float dotPulse = reduceMotion ? 0.78f : (0.62f + 0.38f * std::sin(t * 5.2f));
            if (dotVis > 0.01f) {
                Spl_Glow(dl, ImVec2(slotX, slotY), 11.0f * k, 1.0f,
                         Spl_Fade(accent, pA * 0.45f * dotVis * dotPulse), Spl_Fade(accent, 0.0f));
                dl->AddCircleFilled(ImVec2(slotX, slotY), 3.0f * k, Spl_Fade(accentHi, pA * dotVis), 16);
            }
            if (ready && cf > 0.004f) {
                Glass::DrawIcon(dl, Glass::Icon::CheckCircle, ImVec2(slotX, slotY), 17.0f * k,
                                Spl_Fade(accent, pA * cf), 2.0f);
            }
        }
        auto drawStatus = [&](const char* txt, float a, float dy) {
            if (!txt || a <= 0.004f) return;
            Spl_Text(dl, fontMedium, labelSize, ImVec2(textX, rowTextY + dy),
                     Spl_Fade(ink, pA * a * 0.94f), txt);
        };
        const float prevA = 1.0f - Spl_Smooth(Spl_Clamp01(rawF / 0.45f));
        const float curA  = Spl_Smooth(Spl_Clamp01((rawF - 0.40f) / 0.60f));
        if (prevLabel) drawStatus(prevLabel, prevA, -5.0f * k * (1.0f - prevA));
        drawStatus(curLabel, curA, 7.0f * k * (1.0f - curA));

        int pct = (int)(progress * 100.0f + 0.0001f);
        if (progress < 0.999f && pct >= 100) pct = 99;
        if (progress >= 0.999f) pct = 100;
        char pctBuf[16]; std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", pct);
        const ImVec2 pctSz = Spl_TextSize(fontMedium, labelSize, pctBuf);
        const ImU32 pctCol = ready ? accent : inkSoft;
        dl->AddText(fontMedium, labelSize, ImVec2(barX + barW - pctSz.x, rowTextY),
                    Spl_Fade(pctCol, pA * (ready ? 0.98f : 0.95f)), pctBuf);

        // Progress bar
        const float trackR = barH * 0.5f;
        dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH),
                          Spl_Fade(lightMode ? black : white, pA * (lightMode ? 0.08f : 0.09f)), trackR);
        dl->AddRect(ImVec2(barX + 0.5f, barY + 0.5f), ImVec2(barX + barW - 0.5f, barY + barH - 0.5f),
                    Spl_Fade(lightMode ? black : white, pA * (lightMode ? 0.08f : 0.10f)), trackR, 1.0f);
        const float fillW = barW * progress;
        if (fillW > 0.5f) {
            const float drawW = std::max(fillW, barH);
            dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + drawW, barY + barH), Spl_Fade(accent, pA), trackR);
            if (drawW > barH * 1.6f) {
                dl->AddRectFilledMultiColor(ImVec2(barX + trackR, barY), ImVec2(barX + drawW - trackR, barY + barH),
                                            Spl_Fade(accent, pA), Spl_Fade(accentHi, pA),
                                            Spl_Fade(accentHi, pA), Spl_Fade(accent, pA));
            }
            const ImVec2 tip(barX + drawW - trackR, barY + barH * 0.5f);
            Spl_Glow(dl, tip, 4.8f * barH, 1.0f, Spl_Fade(accentHi, pA * 0.38f), Spl_Fade(accentHi, 0.0f));
            dl->AddCircleFilled(tip, trackR, Spl_Fade(Spl_Mix(accentHi, white, 0.35f), pA), 20);
            if (!reduceMotion && !ready && drawW > barH * 1.6f) {
                const float shX = barX + ((std::fmod(t * 0.85f, 1.25f) - 0.12f) * barW);
                if (shX > barX + trackR && shX < barX + drawW - barH) {
                    dl->PushClipRect(ImVec2(barX + 1.0f, barY + 1.0f), ImVec2(barX + drawW - trackR, barY + barH - 1.0f), true);
                    Spl_Glow(dl, ImVec2(shX, barY + barH * 0.5f), 26.0f * k, 0.35f, Spl_Fade(white, pA * 0.42f), Spl_Fade(white, 0.0f));
                    dl->PopClipRect();
                }
            }
        }
    }

    // ---- Footer ------------------------------------------------------------
    const float fIn = Spl_EaseOut(Spl_Clamp01((t - 0.70f) / 0.50f));
    const float fA = alpha * fIn;
    if (fA > 0.002f) {
        const float footSize = 12.5f * k;
        const float footMidY = p1.y - 27.0f * k;
        const char* hint = "Start / Stop";
        const ImVec2 hintSz = Spl_TextSize(fontMedium, footSize, hint);
        const char ver[] = "Version " APP_VERSION;
        const ImVec2 verSz = Spl_TextSize(fontMedium, footSize, ver);
        const ImVec2 vdot(p0.x + 28.0f * k, footMidY);
        Spl_Glow(dl, vdot, 9.0f * k, 1.0f, Spl_Fade(accent, fA * 0.55f), Spl_Fade(accent, 0.0f));
        dl->AddCircleFilled(vdot, 3.2f * k, Spl_Fade(accent, fA), 16);
        dl->AddText(fontMedium, footSize, ImVec2(p0.x + 40.0f * k, footMidY - verSz.y * 0.5f),
                    Spl_Fade(inkSoft, fA * 0.98f), ver);
        const float keyW = 30.0f * k, keyH = 21.0f * k, keyGap = 9.0f * k;
        const float hintX = p1.x - 28.0f * k - hintSz.x;
        const ImVec2 k0(hintX - keyGap - keyW, footMidY - keyH * 0.5f);
        const ImVec2 k1(hintX - keyGap, footMidY + keyH * 0.5f);
        dl->AddRectFilled(k0, k1, Spl_Fade(lightMode ? black : white, fA * (lightMode ? 0.055f : 0.075f)), 6.5f * k);
        dl->AddRect(ImVec2(k0.x + 0.5f, k0.y + 0.5f), ImVec2(k1.x - 0.5f, k1.y - 0.5f),
                    Spl_Fade(lightMode ? black : white, fA * (lightMode ? 0.13f : 0.17f)), 6.5f * k, 1.0f);
        const float keySize = 10.0f * k;
        const ImVec2 keySz = Spl_TextSize(fontSemi, keySize, "F7");
        dl->AddText(fontSemi, keySize, ImVec2(k0.x + (keyW - keySz.x) * 0.5f, footMidY - keySz.y * 0.5f),
                    Spl_Fade(ink, fA * 0.92f), "F7");
        dl->AddText(fontMedium, footSize, ImVec2(hintX, footMidY - hintSz.y * 0.5f),
                    Spl_Fade(inkSoft, fA * 0.96f), hint);
    }
}

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int)
{
    (void)hInstance;
    HANDLE hOneInstance = ::CreateMutexW(nullptr, TRUE, L"Local\\RiftSingleInstance");
    for (int i = 0; i < 20 && hOneInstance && ::GetLastError() == ERROR_ALREADY_EXISTS; ++i) {
        ::CloseHandle(hOneInstance);
        ::Sleep(100);
        hOneInstance = ::CreateMutexW(nullptr, TRUE, L"Local\\RiftSingleInstance");
    }
    if (hOneInstance && ::GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND prev = ::FindWindowW(L"RiftMainClass", nullptr)) ::SetForegroundWindow(prev);
        return 0;
    }
    ImGui_ImplWin32_EnableDpiAwareness();
    float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(::MonitorFromPoint(POINT{0,0}, MONITOR_DEFAULTTOPRIMARY));
    LoadOrCreateConfig();
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandle(nullptr), nullptr, nullptr, nullptr, nullptr, L"RiftMainClass", nullptr };
    // Icon relative to the executable (portable, any folder)
    std::string exeDirStr = ExeDir();
    std::wstring exeDir(exeDirStr.begin(), exeDirStr.end());
    std::wstring icoPath = exeDir + L"\\RiftV2.ico";
    HICON hIcon = (HICON)LoadImageW(nullptr, icoPath.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE);
    if (hIcon) { wc.hIcon = hIcon; wc.hIconSm = hIcon; }
    ::RegisterClassExW(&wc);
    const int win_w = (int)(g_cfg.win_w * scale);
    const int win_h = (int)(g_cfg.win_h * scale);
    int sx = ::GetSystemMetrics(SM_CXSCREEN), sy = ::GetSystemMetrics(SM_CYSCREEN);
    int px = (g_cfg.win_x >= 0) ? g_cfg.win_x : (sx - win_w) / 2;
    int py = (g_cfg.win_y >= 0) ? g_cfg.win_y : (sy - win_h) / 2;
     HWND hwnd = ::CreateWindowExW(WS_EX_LAYERED, wc.lpszClassName, L"Rift",
                                   WS_POPUP, px, py, win_w, win_h,
                                   nullptr, nullptr, wc.hInstance, nullptr);
    if (!CreateDeviceD3D(hwnd)) { CleanupDeviceD3D(); ::UnregisterClassW(wc.lpszClassName, wc.hInstance); return 1; }
    if (hIcon) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG,   (LPARAM)hIcon);
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
    }
    ::SetLayeredWindowAttributes(hwnd, RGB(0,0,0), 255, LWA_ALPHA);
    MARGINS margins = { -1 };
    ::DwmExtendFrameIntoClientArea(hwnd, &margins);
    ::ShowWindow(hwnd, SW_SHOWDEFAULT);
    ::UpdateWindow(hwnd);
    ::SetForegroundWindow(hwnd);
    ::SetActiveWindow(hwnd);
    ::SetFocus(hwnd);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    ImVec4* gcol = style.Colors;
    auto frost = [](float a){ return ImVec4(1.0f, 1.0f, 1.0f, a); };
    gcol[ImGuiCol_Text]               = ImVec4(0.925f, 0.929f, 0.953f, 1.00f);
    gcol[ImGuiCol_TextDisabled]       = ImVec4(0.592f, 0.604f, 0.659f, 1.00f);
    gcol[ImGuiCol_NavCursor]          = ImVec4(0, 0, 0, 0);
    gcol[ImGuiCol_Border]             = frost(0.07f);
    gcol[ImGuiCol_Separator]          = frost(0.10f);
    gcol[ImGuiCol_Button]             = frost(0.06f);
    gcol[ImGuiCol_ButtonHovered]      = frost(0.12f);
    gcol[ImGuiCol_ButtonActive]       = frost(0.18f);
    gcol[ImGuiCol_FrameBg]            = frost(0.06f);
    gcol[ImGuiCol_FrameBgHovered]     = frost(0.10f);
    gcol[ImGuiCol_FrameBgActive]      = frost(0.14f);
    gcol[ImGuiCol_Header]             = frost(0.10f);
    gcol[ImGuiCol_HeaderHovered]      = frost(0.14f);
    gcol[ImGuiCol_HeaderActive]       = frost(0.18f);
    gcol[ImGuiCol_CheckMark]          = ImVec4(1, 1, 1, 0.95f);
    gcol[ImGuiCol_SliderGrab]         = frost(0.55f);
    gcol[ImGuiCol_SliderGrabActive]   = frost(0.75f);
    gcol[ImGuiCol_PopupBg]            = ImVec4(0.10f, 0.105f, 0.125f, 0.94f);
    gcol[ImGuiCol_ScrollbarBg]        = ImVec4(0, 0, 0, 0);
    gcol[ImGuiCol_ScrollbarGrab]      = frost(0.16f);
    gcol[ImGuiCol_ScrollbarGrabHovered] = frost(0.24f);
    gcol[ImGuiCol_ScrollbarGrabActive]  = frost(0.30f);
    style.FrameRounding     = 10.0f;
    style.GrabRounding      = 10.0f;
    style.PopupRounding     = 13.0f;
    style.ChildRounding     = 13.0f;
    style.ScrollbarRounding = 12.0f;
    style.FrameBorderSize   = 0.0f;
    style.WindowBorderSize  = 0.0f;
    style.PopupBorderSize   = 0.0f;
    style.ScrollbarSize     = 10.0f;
    style.AntiAliasedLines        = true;
    style.AntiAliasedLinesUseTex  = true;
    style.AntiAliasedFill         = true;
    style.CircleTessellationMaxError = 0.10f;
    style.CurveTessellationTol       = 0.80f;
    style.ScaleAllSizes(scale);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);
    ImFontConfig font_cfg; font_cfg.FontDataOwnedByAtlas = false;
    ImFont* font_medium   = io.Fonts->AddFontFromMemoryTTF(inter_medium.data(),   (int)inter_medium.size(),   17.0f, &font_cfg);
    ImFont* font_semibold = io.Fonts->AddFontFromMemoryTTF(inter_semibold.data(), (int)inter_semibold.size(), 26.0f, &font_cfg);
    ImFont* font_small    = io.Fonts->AddFontFromMemoryTTF(inter_medium.data(),   (int)inter_medium.size(),   13.0f, &font_cfg);
    ImFont* font_caption  = io.Fonts->AddFontFromMemoryTTF(inter_semibold.data(), (int)inter_semibold.size(), 13.0f, &font_cfg);
    ImFont* font_body     = io.Fonts->AddFontFromMemoryTTF(inter_medium.data(),   (int)inter_medium.size(),   15.5f, &font_cfg);
    ImFont* font_label    = io.Fonts->AddFontFromMemoryTTF(inter_semibold.data(), (int)inter_semibold.size(), 15.5f, &font_cfg);
    ImFont* font_heading  = io.Fonts->AddFontFromMemoryTTF(inter_semibold.data(), (int)inter_semibold.size(), 20.0f, &font_cfg);
    ImFont* font_display  = io.Fonts->AddFontFromMemoryTTF(inter_semibold.data(), (int)inter_semibold.size(), 24.0f, &font_cfg);
    IM_ASSERT(font_medium && font_semibold && font_small && font_caption && font_body && font_label && font_heading && font_display);
    io.FontDefault = font_body;
    g_fontMedium = font_medium;
    g_fontSemi = font_semibold;
    g_fontSmall = font_small;
    g_fontCaption = font_caption;
    g_fontBody = font_body;
    g_fontLabel = font_label;
    g_fontHeading = font_heading;
    g_fontDisplay = font_display;
    Glass::SetFonts(font_small, font_caption, font_body, font_label, font_heading, font_display);
    std::string fa_solid_path  = AssetPath("data\\fa\\fa-solid-900.ttf",  nullptr);
    ImFont* fa_solid = io.Fonts->AddFontFromFileTTF(fa_solid_path.c_str(), 32.0f);
    std::string fa_brands_path = AssetPath("data\\fa\\fa-brands-400.ttf", nullptr);
    ImFont* fa_brands = io.Fonts->AddFontFromFileTTF(fa_brands_path.c_str(), 32.0f);
    if (fa_solid) Glass::SetIconFont(fa_solid);
    if (fa_brands) Glass::SetIconFontBrands(fa_brands);
    if (!g_glass_renderer.Init(g_pd3dDevice, g_pd3dDeviceContext)) {
        ::MessageBoxA(hwnd, "Glass renderer init failed (shader compile?)", "Error", MB_OK | MB_ICONERROR);
        return 1;
    }
    Glass::g = &g_glass_renderer;
    g_backdrop.Init(g_pd3dDevice, g_pd3dDeviceContext, hwnd);
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    { char up[MAX_PATH] = {}; DWORD ul = ::GetEnvironmentVariableA("USERPROFILE", up, MAX_PATH);
      (void)up; (void)ul; }
    LoadRiftLogo();

    // ---- Macro core ----
    g_config = new af::Config();
    g_memory = new af::Memory{"RobloxPlayerBeta.exe"};
    g_game = new af::Game(*g_memory, g_offsets);
    g_navigator = new af::Navigator(*g_game);
    g_input = new af::Input();
    g_bot = new af::FarmBot(*g_game, *g_navigator, *g_input, *g_config);
    g_bot->set_kills(parse_kills_arg());

    static AppContext ctx;
    ctx.config = g_config;
    ctx.bot = g_bot;
    ctx.pick_request = &g_pick_request;
    g_ctx = &ctx;

    g_discord.apply(*g_config);

    ApplyCfg(g_cfg);
    page = g_cfg.start_page;

    {
        auto to_wide = [](const std::string& s) {
            if (s.empty()) return std::wstring();
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
            if (n <= 0) return std::wstring();
            std::wstring w((size_t)n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
            return w;
        };
        SessionOverlay::Fonts of;
        of.inter_medium = inter_medium.data();
        of.inter_medium_size = inter_medium.size();
        of.inter_semibold = inter_semibold.data();
        of.inter_semibold_size = inter_semibold.size();
        g_session_overlay.create(wc.hInstance, g_config, of,
                                 to_wide(AssetPath("data\\fa\\fa-solid-900.ttf", nullptr)),
                                 to_wide(AssetPath("RiftV2.png", nullptr)));
    }
    g_screen_ocr.start();

    LARGE_INTEGER s_qpf = {}; ::QueryPerformanceFrequency(&s_qpf);
    LARGE_INTEGER lastBlurTick = {}, lastFrameTick = {};
    bool done = false;

    while (!done)
    {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        poll_hotkeys();
        // Only reconfigure the webhook when something changes: avoid creating
        // duplicate worker threads every frame.
        {
            static bool   last_enabled = false;
            static std::string last_url;
            static int    last_interval = 0;
            bool changed = (last_enabled != g_config->discord_enabled) ||
                           (last_url != g_config->discord_webhook_url) ||
                           (last_interval != g_config->discord_interval_min);
            if (changed) {
                last_enabled = g_config->discord_enabled;
                last_url = g_config->discord_webhook_url;
                last_interval = g_config->discord_interval_min;
                g_discord.apply(*g_config);
            }
        }

        // ---- Screen OCR: updates the overlay money/level from the game HUD ----
        // Runs before the occlusion early-continue (like the overlay itself) so
        // reads keep happening while the Rift window is hidden behind the game.
        {
            const bool running = (g_ctx && g_ctx->bot) ? g_ctx->bot->running() : false;
            static bool     last_run_active = false;
            static int      last_kills = -1;
            static ULONGLONG last_req = 0;
            const ULONGLONG now = GetTickCount64();

            // Poll the region picker first: saving writes the new regions, so
            // the configuration check below sees them in the same frame.
            const int pick_res = g_region_picker.poll(g_config);
            if (pick_res == 1) g_ocr_ui.request_test = true;
            const bool configured = g_config->overlay_ocr && ocr_any_region(*g_config);

            bool due = false;
            if (running && configured) {
                const int kills = g_ctx->bot->kills();
                if (!last_run_active || kills != last_kills) due = true;
                if (now - last_req >= 30000) due = true;
            }
            if (g_ocr_ui.request_test) {
                if (configured) {
                    due = true;
                } else {
                    g_ocr_ui.request_test = false;
                    g_ocr_ui.has_result = true;
                    g_ocr_ui.money_ok = g_ocr_ui.level_ok = false;
                    g_ocr_ui.money = 0;
                    g_ocr_ui.level = 0;
                    g_ocr_ui.money_text.clear();
                    g_ocr_ui.level_text.clear();
                    g_ocr_ui.error = "Capture regions are not configured";
                    ocr_stamp_now();
                }
            }
            if (due && !g_screen_ocr.busy()) {
                af::ScreenOcr::Region mr{ g_config->overlay_money_x, g_config->overlay_money_y,
                                          g_config->overlay_money_w, g_config->overlay_money_h };
                af::ScreenOcr::Region lr{ g_config->overlay_level_x, g_config->overlay_level_y,
                                          g_config->overlay_level_w, g_config->overlay_level_h };
                g_screen_ocr.request(mr, lr);
                last_req = now;
                last_run_active = running;
                last_kills = running ? g_ctx->bot->kills() : -1;
                if (g_ocr_ui.request_test) g_ocr_ui.request_test = false;
            }
            if (!running || !configured) {
                last_run_active = false;
                last_kills = -1;
            }

            bool got_ocr = false;
            af::ScreenOcr::Result res;
            if (g_screen_ocr.take(res)) {
                got_ocr = true;
                g_ocr_ui.has_result = true;
                g_ocr_ui.money_ok = res.money_ok;
                g_ocr_ui.money = res.money;
                g_ocr_ui.money_text = res.money_text;
                g_ocr_ui.level_ok = res.level_ok;
                g_ocr_ui.level = res.level;
                g_ocr_ui.level_text = res.level_text;
                g_ocr_ui.error = res.error;
                ocr_stamp_now();
                if (g_config->overlay_ocr && (res.money_ok || res.level_ok)) {
                    const long long old_m = g_config->overlay_money;
                    const int old_l = g_config->overlay_level;
                    g_session_overlay.set_detected(res.money_ok, res.money,
                                                   res.level_ok, res.level);
                    if (old_m != g_config->overlay_money || old_l != g_config->overlay_level)
                        g_config->save();
                }
            }

            // ---- Discord webhook: publish the overlay values and queue event cards ----
            {
                const bool started = running && !g_wh_state.prev_running;
                const bool stopped = !running && g_wh_state.prev_running;
                if (started) {
                    g_wh_state.base_money_ok = false;
                    g_wh_state.base_money = 0;
                    g_wh_state.base_level_ok = false;
                    g_wh_state.base_level = 0;
                    g_wh_state.baseline_posted = false;
                    g_wh_state.have_last_level = false;
                    g_wh_state.last_level = 0;
                    g_wh_state.last_fail_post = 0;
                }
                if (running && got_ocr) {
                    if (res.money_ok && !g_wh_state.base_money_ok) {
                        g_wh_state.base_money_ok = true;
                        g_wh_state.base_money = res.money;
                    }
                    if (res.level_ok && !g_wh_state.base_level_ok) {
                        g_wh_state.base_level_ok = true;
                        g_wh_state.base_level = res.level;
                    }
                }
                const af::DiscordStatus snap = build_discord_status(running, configured);
                g_discord.set_snapshot(snap);

                if (started) {
                    af::DiscordEvent ev;
                    ev.type = af::DiscordEventType::SessionStart;
                    ev.status = snap;
                    ev.time = clock_hms_now();
                    g_discord.push_event(std::move(ev));
                }
                if (running && got_ocr) {
                    if (!g_wh_state.baseline_posted && (res.money_ok || res.level_ok)) {
                        g_wh_state.baseline_posted = true;
                        af::DiscordEvent ev;
                        ev.type = af::DiscordEventType::BaselineLocked;
                        ev.status = snap;
                        ev.time = clock_hms_now();
                        g_discord.push_event(std::move(ev));
                    }
                    if (res.level_ok) {
                        if (g_wh_state.have_last_level && res.level > g_wh_state.last_level) {
                            af::DiscordEvent ev;
                            ev.type = af::DiscordEventType::LevelUp;
                            ev.status = snap;
                            ev.time = clock_hms_now();
                            ev.old_level = g_wh_state.last_level;
                            ev.new_level = res.level;
                            g_discord.push_event(std::move(ev));
                        }
                        g_wh_state.last_level = res.level;
                        g_wh_state.have_last_level = true;
                    }
                    if (configured && !res.money_ok && !res.level_ok) {
                        if (now - g_wh_state.last_fail_post >= 60000) {
                            g_wh_state.last_fail_post = now;
                            af::DiscordEvent ev;
                            ev.type = af::DiscordEventType::OcrFailed;
                            ev.status = snap;
                            ev.time = clock_hms_now();
                            ev.detail = res.error.empty()
                                ? std::string("No text found in the capture regions")
                                : res.error;
                            g_discord.push_event(std::move(ev));
                        }
                    }
                }
                if (stopped) {
                    af::DiscordEvent ev;
                    ev.type = af::DiscordEventType::SessionStop;
                    ev.status = snap;
                    ev.time = clock_hms_now();
                    g_discord.push_event(std::move(ev));
                    g_wh_state.base_money_ok = false;
                    g_wh_state.base_level_ok = false;
                    g_wh_state.baseline_posted = false;
                    g_wh_state.have_last_level = false;
                    g_wh_state.last_fail_post = 0;
                }
                g_wh_state.prev_running = running;
            }
        }

        // Session overlay: shown while the macro runs. Updated before the
        // occlusion early-continue so it stays responsive when the main window
        // is hidden behind the game.
        {
            SessionOverlay::Frame of;
            of.running = (g_ctx && g_ctx->bot) ? g_ctx->bot->running() : false;
            if (of.running) {
                of.kills = g_ctx->bot->kills();
                of.time = g_ctx->bot->uptime_str();
                of.action = g_ctx->bot->action_text.get();
            }
            of.light = (appearance == 1);
            of.accent[0] = accent[0];
            of.accent[1] = accent[1];
            of.accent[2] = accent[2];
            of.reduce_motion = reduceMotion;
            g_session_overlay.update(of);
        }

        if (g_SwapChainOccluded && g_pSwapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            ::Sleep(10); continue;
        }
        g_SwapChainOccluded = false;
        if (g_ResizeWidth != 0 && g_ResizeHeight != 0) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, g_ResizeWidth, g_ResizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_ResizeWidth = g_ResizeHeight = 0;
            CreateRenderTarget();
        }
        LARGE_INTEGER nowTick; ::QueryPerformanceCounter(&nowTick);
        double sinceBlur = lastBlurTick.QuadPart ? (double)(nowTick.QuadPart - lastBlurTick.QuadPart) / (double)s_qpf.QuadPart : 1.0;
        double blurMinDt = 1.0 / (blurFps >= 1.0f ? (double)blurFps : 1.0);
        // Opaque UI without transparency: screen backdrop is not captured.
        //if (doBlur) { lastBlurTick = nowTick; g_backdrop.Capture(); }
        RECT cr; ::GetClientRect(hwnd, &cr);
        RECT wr; ::GetWindowRect(hwnd, &wr);
        const int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
        const int origin_x = wr.left - g_backdrop.originX();
        const int origin_y = wr.top  - g_backdrop.originY();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        if (io.DeltaTime > 0.05f) io.DeltaTime = 1.0f / 30.0f;
        ImVec2 cursor_local = ImVec2(io.MousePos.x - (float)wr.left, io.MousePos.y - (float)wr.top);
        g_glass_renderer.BeginFrame(cw, ch, origin_x, origin_y,
                                    g_backdrop.width(), g_backdrop.height(), cursor_local);
        static bool search_focus_req = false, search_open = false, search_input_active = false;
        static int  search_sel = 0;
        static char search_last_q[64] = "";
        if (io.KeyCtrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_Comma, false)) page = 5;
            if (ImGui::IsKeyPressed(ImGuiKey_L,     false)) appearance ^= 1;
            if (ImGui::IsKeyPressed(ImGuiKey_1, false)) page = 0;
            if (ImGui::IsKeyPressed(ImGuiKey_2, false)) page = 1;
            if (ImGui::IsKeyPressed(ImGuiKey_3, false)) page = 2;
            if (ImGui::IsKeyPressed(ImGuiKey_4, false)) page = 3;
            if (ImGui::IsKeyPressed(ImGuiKey_5, false)) page = 4;
            if (ImGui::IsKeyPressed(ImGuiKey_0, false)) page = 8;
            if (ImGui::IsKeyPressed(ImGuiKey_K, false)) {
                search_open = false;
                ImGui::ClearActiveID();
                Glass::CommandPaletteToggle();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
                search_focus_req = true;
                search_open = true;
            }
        }
        static float idleT = 0.0f;
        if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || ImGui::IsAnyMouseDown()) idleT = 0.0f; else idleT += io.DeltaTime;
        bool hideChrome = fxAutoHide && idleT > 3.0f;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            static const char* cm[] = { "Search\xE2\x80\xA6", "Command Palette", "Config", "Customize" };
            Glass::ContextMenuOpen(io.MousePos.x, io.MousePos.y, cm, 4, -1);
        }
        static int prevL = wr.left, prevT = wr.top;
        static float tiltx = 0.0f, tilty = 0.0f;
        float vx = (float)(wr.left - prevL), vy = (float)(wr.top - prevT);
        prevL = wr.left; prevT = wr.top;
        float mvx = -vx * 0.05f; mvx = mvx < -1.2f ? -1.2f : (mvx > 1.2f ? 1.2f : mvx);
        float mvy = -vy * 0.05f; mvy = mvy < -1.2f ? -1.2f : (mvy > 1.2f ? 1.2f : mvy);
        float tgtx = mvx;
        float tgty = mvy;
        float aa = io.DeltaTime * 9.0f; if (aa > 1.0f) aa = 1.0f;
        tiltx += (tgtx - tiltx) * aa; tilty += (tgty - tilty) * aa;
        g_glass_renderer.SetTilt(fxParallax ? tiltx : 0.0f, fxParallax ? tilty : 0.0f);
        float ent = g_glass_renderer.Entrance();
        ent = (ent >= 0.0f) ? (ent > 1.0f ? 1.0f : ent) : 0.0f;
        style.Alpha = ent;
        float rise = (1.0f - ent) * 18.0f;
        ImGui::SetNextWindowPos(ImVec2(cw * 0.5f, ch * 0.5f + rise), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        Glass::SetAppearance(appearance);
        Glass::SetReduceMotion(reduceMotion);
        io.FontDefault = boldText ? Glass::FontLabel() : Glass::FontBody();
        (void)uiScale;
        io.FontGlobalScale = fontScale;
        { float ds = uiDensity==0 ? 0.72f : (uiDensity==2 ? 1.28f : 1.0f); Glass::SetDensity(ds); }
        Glass::Set24Hour(time24);
        { static int lastTop = -1; if ((int)alwaysTop != lastTop) {
            ::SetWindowPos(hwnd, alwaysTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE);
            lastTop = (int)alwaysTop; } }
        { static float accSm[3] = { accent[0], accent[1], accent[2] };
          float ka = 1.0f - std::exp(-io.DeltaTime * 12.0f);
          accSm[0] += (accent[0]-accSm[0])*ka; accSm[1] += (accent[1]-accSm[1])*ka; accSm[2] += (accent[2]-accSm[2])*ka;
          Glass::SetAccent(accSm[0], accSm[1], accSm[2]); }
        float eBlur=gBlur, eOp=gOpacity, eSat=gSat, eRefr=gRefr, eChroma=gChroma, eEdge=gEdge, eShadow=gShadow;
        if (reduceTransp) { eOp = eOp*0.45f + 0.55f; eBlur = eBlur*0.4f + 0.6f; eRefr *= 0.5f; eChroma *= 0.3f; }
        if (hiContrast)   { eEdge += 0.45f; eShadow += 0.25f; eSat += 0.4f; }
        if (!vibrantUI)   { eSat *= 0.6f; }
        Glass::SetGlobalMaterial(eBlur, eOp, eSat, eRefr, eChroma, eEdge, eShadow);
        Glass::SetLiquidFlow(reduceMotion ? 0.0f : gFlow);
        g_backdrop.SetUIBlurSpread(uiBlurAmt);
        { Glass::GlassEdgeConfig ec;
          ec.fresnel_exp  = eFresExp; ec.bevel_scale = eBevel;   ec.lip       = eLip;     ec.specular_exp = eSpecExp;
          ec.specular_amt = eSpecAmt; ec.front_amt   = eFront;   ec.back_amt  = eBack;    ec.sat_pop      = eSatPop;
          ec.bevel_tilt = eBevelTilt; ec.light_height = eLightH; ec.edge_shadow = eEdgeSh; ec.cursor_size = eCurSize;
          ec.cursor_glow = eCurGlow;  ec.sheen_amt = eSheen;     ec.grain_amt = eGrain;    ec.ambient_rim = eAmbRim;
          ec.front_spread = eFrontSpread * 0.01f; ec.back_spread = eBackSpread * 0.01f;
          ec.panel_br_spread = ePanelBRSpread * 0.01f; ec.panel_br_smooth = ePanelBRSmooth * 0.01f;
          ec.panel_rim_angle = ePanelRimAngle;
          ec.tbl_fill = eTBLRemove ? eTBLFill : 0.0f;
          ec.adapt_strength = eAdaptOn ? eAdaptStrength : 0.0f;
          ec.adapt_pivot = eAdaptPivot; ec.adapt_soft = eAdaptSoft;
          ec.smooth_refraction = eSmoothRefr ? 1.0f : 0.0f;
          ec.squircle_power = eSquircle ? eSquirclePow : 2.0f;
          ec.lens_amount = eLensAmt; ec.lens_power = eLensPow;
          ec.lens_a = eLensA; ec.lens_b = eLensB; ec.lens_c = eLensC; ec.lens_d = eLensD;
          ec.glow_weight = eGlowW; ec.glow_phase = eGlowPhase; ec.glow_edge0 = eGlowE0;
          ec.glow_edge1 = eGlowE1; ec.glow_bias = eGlowBias; ec.glow_anim = eGlowAnim;
          g_glass_renderer.SetEdgeConfig(ec); }
        g_glass_renderer.SetLights(eLightAngle, eLight1Amt, eLight2Angle, eLight2Amt);
        prog += io.DeltaTime * 0.16f; if (prog > 1.0f) prog -= 1.0f;
        static int dispPage = 0; static float pageT = 1.0f;
        static int dispScreen = 0; static float authT = 1.0f;
        int screen = 1;
        static float splashT = -1.0f;
        if (screen != dispScreen) { dispScreen = screen; authT = 0.2f; if (screen == 1) splashT = 0.0f; }
        authT += io.DeltaTime * (reduceMotion ? 30.0f : 7.0f * animSpeed); if (authT > 1.0f) authT = 1.0f;
        float authA = authT * authT * (3.0f - 2.0f * authT);
        const float SPLASH_DUR = 3.4f, SPLASH_FI = 0.45f, SPLASH_FO = 0.8f;
        float splashA = 0.0f;
        if (splashT >= 0.0f) {
            splashT += io.DeltaTime;
            if (splashT >= SPLASH_DUR) splashT = -1.0f;
        }
        if (splashT >= 0.0f) {
            if (splashT < SPLASH_FI)                          splashA = Spl_Smooth(splashT / SPLASH_FI);
            else if (splashT > SPLASH_DUR - SPLASH_FO)        splashA = Spl_Smooth((SPLASH_DUR - splashT) / SPLASH_FO);
            else                                              splashA = 1.0f;
            splashA = splashA < 0 ? 0 : (splashA > 1 ? 1 : splashA);
            float dashReveal = (splashT - (SPLASH_DUR - SPLASH_FO)) / SPLASH_FO;
            dashReveal = dashReveal < 0 ? 0 : (dashReveal > 1 ? 1 : dashReveal);
            dashReveal = dashReveal * dashReveal * (3.0f - 2.0f * dashReveal);
            authA *= dashReveal;
        }
        if (page != dispPage) { dispPage = page; pageT = 0.25f; scrollVel = 0.0f; scrollResetReq = true; }
        pageT += io.DeltaTime * (reduceMotion ? 34.0f : 8.5f * animSpeed); if (pageT > 1.0f) pageT = 1.0f;
        float pageA = pageT * pageT * (3.0f - 2.0f * pageT);
        auto center_text = [&](const char* t, bool disabled) {
            float tw = ImGui::CalcTextSize(t).x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - tw) * 0.5f);
            if (disabled) ImGui::TextDisabled("%s", t); else ImGui::TextUnformatted(t);
        };

        float dashW = (float)win_w - 92.0f;
        float dashH = (float)win_h - 92.0f;
        if (Glass::BeginCard("dash", Glass::Material::Regular, ImVec2(dashW, dashH))) {
            g_glass_renderer.SetSubmitFade(authA);
            style.Alpha = ent * authA; if (style.Alpha > 1.0f) style.Alpha = 1.0f;
            ImVec2 o = ImGui::GetCursorScreenPos();
            float innerW = ImGui::GetContentRegionAvail().x;
            float innerH = ImGui::GetContentRegionAvail().y;
            float sideW = 230.0f * scale;
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            Glass::Icon navIcons[] = { Glass::Icon::House, Glass::Icon::Trophy, Glass::Icon::Gem, Glass::Icon::Fish, Glass::Icon::Eye, Glass::Icon::Gear, Glass::Icon::InfoCircle, Glass::Icon::Palette, Glass::Icon::PaperPlane, Glass::Icon::Display };
            const char* navLabels[] = { "Main", "Mastery", "Materials", "Sea Beasts", "Instinct", "Config", "Info", "Customize", "Discord Webhook", "Overlay" };
            ImU32 navTints[] = { IM_COL32(10,132,255,255), IM_COL32(255,149,0,255), IM_COL32(52,199,89,255), IM_COL32(255,69,58,255), IM_COL32(48,176,199,255), IM_COL32(94,92,230,255), IM_COL32(142,142,147,255), IM_COL32(255,204,0,255), IM_COL32(88,101,242,255), IM_COL32(255,55,95,255) };
            const int navCount = 10;
            {
                const float bs = 40.0f;
                ImVec2 bmin(o.x + 4.0f, o.y + 10.0f), bmax(bmin.x + bs, bmin.y + bs);
                Glass::Primitive badge; badge.cx = bmin.x + bs * 0.5f; badge.cy = bmin.y + bs * 0.5f;
                badge.hw = bs * 0.5f; badge.hh = bs * 0.5f; badge.corner_radius = 12.0f; badge.fade = 1.0f;
                badge.material = Glass::Material::Thin;
                g_glass_renderer.Submit(badge);
                wdl->AddRectFilled(bmin, bmax, appearance == 1 ? IM_COL32(255,255,255,235) : IM_COL32(255,255,255,16), 12.0f);
                if (g_riftLogoTex) {
                    wdl->AddImage(g_riftLogoTex, bmin, bmax,
                                  ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
                } else {
                    Glass::DrawIcon(wdl, Glass::Icon::Cube, ImVec2(badge.cx, badge.cy), bs * 0.62f,
                                    appearance == 1 ? IM_COL32(24, 28, 40, 255) : IM_COL32(255, 255, 255, 255), 2.8f);
                }
                wdl->AddRect(bmin, bmax, appearance == 1 ? IM_COL32(20,22,30,26) : IM_COL32(255,255,255,34), 12.0f, 0, 1.0f);
                wdl->AddText(Glass::FontHeading(), 20.0f, ImVec2(o.x + 54.0f, o.y + 7.0f), Glass::InkColor(), "Rift");
                wdl->AddText(Glass::FontSmall(), 13.0f, ImVec2(o.x + 55.0f, o.y + 29.0f), Glass::InkSoftColor(), "Macro Suite");
                char verbuf[32]; std::snprintf(verbuf, sizeof(verbuf), "v%s", APP_VERSION);
                ImFont* vf = Glass::FontCaption();
                ImVec2 vts = vf->CalcTextSizeA(13.0f, 99999.0f, 0.0f, verbuf);
                float vw = vts.x + 14.0f;
                ImVec2 v0(o.x + sideW - 8.0f - vw, o.y + 19.0f), v1(o.x + sideW - 8.0f, o.y + 41.0f);
                wdl->AddRectFilled(v0, v1, appearance == 1 ? IM_COL32(20,22,30,14) : IM_COL32(255,255,255,18), 11.0f);
                wdl->AddRect(v0, v1, appearance == 1 ? IM_COL32(20,22,30,22) : IM_COL32(255,255,255,26), 11.0f, 0, 1.0f);
                wdl->AddText(vf, 13.0f, ImVec2(v0.x + 7.0f, v0.y + (22.0f - 13.0f) * 0.5f), Glass::InkSoftColor(), verbuf);
            }
            wdl->AddLine(ImVec2(o.x + 8.0f, o.y + 58.0f), ImVec2(o.x + sideW - 8.0f, o.y + 58.0f),
                         appearance == 1 ? IM_COL32(20, 22, 30, 24) : IM_COL32(255, 255, 255, 28), 1.0f);
            wdl->AddText(Glass::FontCaption(), 13.0f, ImVec2(o.x + 16.0f, o.y + 69.0f), Glass::InkSoftColor(), "MENU");
            ImGui::SetCursorScreenPos(ImVec2(o.x + 4.0f, o.y + 92.0f));
            int navCur = (page < navCount) ? page : -1;
            int navRes = Glass::SidebarNav("nav", navIcons, navLabels, navTints, navCount, navCur, sideW - 8.0f, 46.0f);
            if (navRes >= 0) page = navRes;
            float sepX = o.x + sideW + 4.0f;
            wdl->AddLine(ImVec2(sepX, o.y + 8.0f), ImVec2(sepX, o.y + innerH - 8.0f),
                         appearance == 1 ? IM_COL32(20, 22, 30, 24) : IM_COL32(255, 255, 255, 28), 1.0f);
            wdl->AddLine(ImVec2(sepX + 1.0f, o.y + 8.0f), ImVec2(sepX + 1.0f, o.y + innerH - 8.0f),
                         appearance == 1 ? IM_COL32(255, 255, 255, 160) : IM_COL32(0, 0, 0, 26), 1.0f);
            {
                const bool running = g_ctx->bot->running();
                float ex = o.x + 6.0f, ey = o.y + innerH - 68.0f, ew = sideW - 12.0f, eh = 60.0f;
                Glass::Primitive ep; ep.cx = ex + ew * 0.5f; ep.cy = ey + eh * 0.5f;
                ep.hw = ew * 0.5f; ep.hh = eh * 0.5f; ep.corner_radius = 14.0f; ep.fade = 1.0f;
                ep.material = Glass::Material::Thin;
                g_glass_renderer.Submit(ep);
                ImVec2 e0(ex, ey), e1(ex + ew, ey + eh);
                wdl->AddRectFilled(e0, e1, appearance == 1 ? IM_COL32(255,255,255,150) : IM_COL32(255,255,255,10), 14.0f);
                wdl->AddRect(e0, e1, appearance == 1 ? IM_COL32(20,22,30,26) : IM_COL32(255,255,255,34), 14.0f, 0, 1.0f);
                float cy = ey + eh * 0.5f;
                if (running && !reduceMotion) {
                    float pulse = 0.5f + 0.5f * sinf((float)ImGui::GetTime() * 2.2f);
                    wdl->AddCircleFilled(ImVec2(ex + 22.0f, cy), 6.0f + 4.0f * pulse,
                                         IM_COL32(52, 199, 89, (int)(34.0f * (1.0f - pulse))), 24);
                }
                wdl->AddCircleFilled(ImVec2(ex + 22.0f, cy), 4.5f, IM_COL32(52, 199, 89, 255), 16);
                wdl->AddText(Glass::FontLabel(), 15.5f, ImVec2(ex + 38.0f, ey + 11.0f), Glass::InkColor(), "Engine");
                wdl->AddText(Glass::FontSmall(), 13.0f, ImVec2(ex + 38.0f, ey + 31.0f), Glass::InkSoftColor(),
                             running ? "Running" : "Ready");
                ImVec2 k0(ex + ew - 42.0f, cy - 12.0f), k1(ex + ew - 12.0f, cy + 12.0f);
                wdl->AddRectFilled(k0, k1, appearance == 1 ? IM_COL32(20,22,30,16) : IM_COL32(255,255,255,18), 7.0f);
                wdl->AddRect(k0, k1, appearance == 1 ? IM_COL32(20,22,30,22) : IM_COL32(255,255,255,26), 7.0f, 0, 1.0f);
                ImFont* kf = Glass::FontCaption();
                ImVec2 kts = kf->CalcTextSizeA(13.0f, 99999.0f, 0.0f, "F7");
                wdl->AddText(kf, 13.0f, ImVec2(k0.x + (30.0f - kts.x) * 0.5f, k0.y + (24.0f - 13.0f) * 0.5f),
                             Glass::InkSoftColor(), "F7");
            }
            float contentX = o.x + sideW + 28.0f;
            float contentW = innerW - sideW - 28.0f;
            bool wideSurface = (dispPage == 8 || dispPage >= 100);
            if (!wideSurface && contentW > 700.0f * scale) contentW = 700.0f * scale;
            float searchW = 300.0f * scale;
            float searchMax = contentW - 190.0f * scale;
            if (searchMax < 120.0f * scale) searchMax = 120.0f * scale;
            if (searchW > searchMax) searchW = searchMax;
            ImVec2 search_field_min(contentX, o.y + 6.0f);
            ImVec2 search_field_max(contentX + searchW, o.y + 46.0f);
            ImGui::SetCursorScreenPos(search_field_min);
            if (search_focus_req) {
                ImGui::SetKeyboardFocusHere();
                search_focus_req = false;
                search_open = true;
            }
            Glass::SearchField(searchbuf, (int)sizeof(searchbuf), "Search", searchW);
            search_input_active = Glass::FieldWasFocused();
            if (search_input_active) search_open = true;
            if (std::strcmp(search_last_q, searchbuf) != 0) {
                std::snprintf(search_last_q, sizeof(search_last_q), "%s", searchbuf);
                search_sel = 0;
            }
            if (search_open && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                searchbuf[0] = 0;
                search_last_q[0] = 0;
                search_open = false;
                search_sel = 0;
                ImGui::ClearActiveID();
            }
            float closeX = contentX + contentW - 36.0f;
            ImGui::SetCursorScreenPos(ImVec2(closeX, o.y + 8.0f));
            if (Glass::IconButton("hdr_close", Glass::Icon::Xmark, 36.0f)) ::PostMessage(hwnd, WM_CLOSE, 0, 0);
            {
                const bool running = g_ctx->bot->running();
                const char* ptext = running ? "Farming" : "Ready";
                ImU32 pcol = running ? IM_COL32(52, 199, 89, 255) : Glass::AccentColor();
                float pw = Glass::StatusPillWidth(ptext, 28.0f);
                ImGui::SetCursorScreenPos(ImVec2(closeX - 8.0f - pw, o.y + 12.0f));
                Glass::StatusPill(ptext, pcol, 28.0f);
            }
            wdl->AddLine(ImVec2(contentX, o.y + 54.0f), ImVec2(contentX + contentW, o.y + 54.0f),
                         appearance == 1 ? IM_COL32(20, 22, 30, 24) : IM_COL32(255, 255, 255, 28), 1.0f);
            float bodyY = o.y + 62.0f;
            float viewH = o.y + innerH - bodyY;
            ImGui::SetCursorScreenPos(ImVec2(contentX, bodyY + overscroll));
            ImGui::BeginChild("content", ImVec2(contentW, viewH), 0,
                              ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PushClipRect(ImVec2(contentX - 16.0f, bodyY), ImVec2(contentX + contentW + 4.0f, o.y + innerH), true);
            g_glass_renderer.SetClipRect(contentX - 14.0f, bodyY, contentX + contentW, o.y + innerH);
            {
                const float dt = io.DeltaTime;
                if (scrollResetReq) { ImGui::SetScrollY(0.0f); scrollVel = 0.0f; overscroll = 0.0f; scrollResetReq = false; }
                float maxs = scrollMaxStored;
                bool  hoverScroll = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
                if (hoverScroll && io.MouseWheel != 0.0f) {
                    float atTop = ImGui::GetScrollY() <= 0.5f, atBot = ImGui::GetScrollY() >= maxs - 0.5f;
                    if ((io.MouseWheel > 0 && atTop) || (io.MouseWheel < 0 && atBot))
                        overscroll += io.MouseWheel * 22.0f / (1.0f + fabsf(overscroll) * 0.06f);
                    else
                        scrollVel -= io.MouseWheel * 1500.0f;
                }
                scrollVel = Glass_Clampf(scrollVel, -9000.0f, 9000.0f);
                float syT = ImGui::GetScrollY() + scrollVel * dt;
                float fr = 1.0f - 6.0f * dt; if (fr < 0.0f) fr = 0.0f;
                scrollVel *= fr;
                if (scrollVel < 2.0f && scrollVel > -2.0f) scrollVel = 0.0f;
                if (syT < 0.0f)   { overscroll -= syT;          syT = 0.0f; scrollVel *= 0.30f; }
                if (syT > maxs)   { overscroll -= (syT - maxs); syT = maxs; scrollVel *= 0.30f; }
                ImGui::SetScrollY(syT);
                overscroll *= 1.0f - Glass_Clampf(13.0f * dt, 0.0f, 1.0f);
                if (overscroll < 0.4f && overscroll > -0.4f) overscroll = 0.0f;
                overscroll = Glass_Clampf(overscroll, -100.0f, 100.0f);
                bool moving = (scrollVel != 0.0f) || (overscroll != 0.0f) || (hoverScroll && io.MouseWheel != 0.0f);
                scrollIndA += ((moving ? 1.0f : 0.0f) - scrollIndA) * Glass_Clampf((moving ? 16.0f : 4.0f) * dt, 0.0f, 1.0f);
            }
            g_glass_renderer.SetSubmitFade(authA * pageA);
            style.Alpha = ent * authA * pageA; if (style.Alpha > 1.0f) style.Alpha = 1.0f;
            ImGui::Dummy(ImVec2(0, 4.0f + (1.0f - pageA) * 18.0f));
            Glass::SetContentTint((dispPage >= 0 && dispPage < navCount) ? navTints[dispPage] : 0);
            #include "app/pages.inc"
            Glass::SetContentTint(0);
            g_glass_renderer.SetSubmitFade(authA);
            style.Alpha = ent * authA; if (style.Alpha > 1.0f) style.Alpha = 1.0f;
            scrollMaxStored = ImGui::GetScrollMaxY();
            scrollYView     = ImGui::GetScrollY();
            ImGui::PopClipRect();
            ImGui::EndChild();
            g_glass_renderer.ClearClipRect();
            auto run_search_entry = [&](int idx) {
                if (idx < 0 || idx >= kAppSearchCount) return;
                const AppSearchEntry& e = kAppSearchEntries[idx];
                if (e.action == SA_ToggleFarm) {
                    if (g_ctx->bot->running()) {
                        g_ctx->bot->toggle();
                    } else {
                        std::vector<af::RobloxInstance> list = af::list_instances(g_ctx->bot->game.off);
                        if (list.size() > 1) {
                            page = 0;
                            g_pick_request = true;
                        } else if (list.size() == 1) {
                            g_ctx->bot->select_instance(list[0].pid, list[0].user);
                            g_ctx->bot->toggle();
                        } else {
                            g_ctx->bot->select_instance(0, std::string());
                            g_ctx->bot->toggle();
                        }
                    }
                } else if (e.action == SA_JoinDiscord) {
                    ::ShellExecuteW(nullptr, L"open", L"https://discord.gg/XdZHYacHMa", nullptr, nullptr, SW_SHOWNORMAL);
                    Glass::Notify(Glass::Icon::ShareNodes, IM_COL32(10, 132, 255, 255), "Info", "Discord", "Opening invite link...");
                } else if (e.page >= 0) {
                    page = e.page;
                }
                searchbuf[0] = 0;
                search_last_q[0] = 0;
                search_open = false;
                search_sel = 0;
                ImGui::ClearActiveID();
            };

            Glass::DrawColorPickerModal();
            Glass::DrawActionSheet();

            // ---- Live search results under the top search bar ----
            if (search_open) {
                char query[64] = "";
                const bool hasQuery = SearchTrimCopy(searchbuf, query, (int)sizeof(query));
                int matches[64]; int nm = 0;
                if (!hasQuery) {
                    for (int i = 0; i < kAppSearchCount && nm < 64; ++i)
                        if (kAppSearchEntries[i].quick) matches[nm++] = i;
                } else {
                    AppSearchHit hits[64]; int nh = 0;
                    for (int i = 0; i < kAppSearchCount && nh < 64; ++i) {
                        int score = SearchScore(kAppSearchEntries[i], query);
                        if (score <= 0) continue;
                        int pos = nh;
                        while (pos > 0 && hits[pos - 1].score < score) {
                            hits[pos] = hits[pos - 1];
                            --pos;
                        }
                        hits[pos].idx = i;
                        hits[pos].score = score;
                        ++nh;
                    }
                    for (int i = 0; i < nh; ++i) matches[nm++] = hits[i].idx;
                }
                int activate_idx = -1;
                bool nav_key = false;
                if (nm > 0) {
                    if (search_sel < 0) search_sel = 0;
                    if (search_sel >= nm) search_sel = nm - 1;
                    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) { search_sel = (search_sel + 1) % nm; nav_key = true; }
                    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) { search_sel = (search_sel + nm - 1) % nm; nav_key = true; }
                    if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
                        activate_idx = matches[search_sel];
                }
                bool popup_drawn = false;
                ImVec2 pop_min(0.0f, 0.0f), pop_max(0.0f, 0.0f);
                if (activate_idx < 0) {
                    const int maxRows = 8;
                    const int visible = nm < maxRows ? nm : maxRows;
                    const float rowh = 42.0f, pad = 6.0f, noResH = 48.0f;
                    const float listH = nm > 0 ? (pad * 2.0f + visible * rowh) : noResH;
                    const float rw = std::min(std::max(searchW, 360.0f * scale), contentW);
                    const float px = contentX;
                    const float py = o.y + 52.0f;
                    pop_min = ImVec2(px, py);
                    pop_max = ImVec2(px + rw, py + listH);
                    ImGui::SetCursorScreenPos(pop_min);
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                    ImGui::BeginChild("##search_results", ImVec2(rw, listH), 0,
                                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                                      ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoMove);
                    ImDrawList* sdl = ImGui::GetWindowDrawList();
                    const float pause = pageA * authA;
                    Glass::Primitive bg;
                    bg.cx = px + rw * 0.5f; bg.cy = py + listH * 0.5f;
                    bg.hw = rw * 0.5f; bg.hh = listH * 0.5f;
                    bg.corner_radius = 18.0f; bg.fade = pause; bg.material = Glass::Material::Thick;
                    g_glass_renderer.SubmitOverlay(bg);
                    Glass::DrawUIBlurPanel(sdl, pop_min, pop_max, 18.0f, pause, IM_COL32(22, 23, 29, 118));
                    sdl->AddRectFilled(pop_min, pop_max,
                                       appearance == 1 ? IM_COL32(248, 249, 252, 248) : IM_COL32(24, 26, 33, 248), 18.0f);
                    sdl->AddRect(pop_min, pop_max,
                                 appearance == 1 ? IM_COL32(20, 22, 30, 34) : IM_COL32(255, 255, 255, 36), 18.0f, 0, 1.0f);
                    int clicked = -1;
                    if (nm == 0) {
                        Glass::DrawIcon(sdl, Glass::Icon::Search, ImVec2(px + 26.0f, py + noResH * 0.5f),
                                        15.0f, Glass::InkSoftColor(), 2.0f);
                        sdl->AddText(Glass::FontBody(), 15.0f, ImVec2(px + 44.0f, py + (noResH - 15.0f) * 0.5f),
                                     Glass::InkSoftColor(), "No results");
                    } else {
                        int first = search_sel >= maxRows ? search_sel - (maxRows - 1) : 0;
                        if (first > nm - visible) first = nm - visible;
                        if (first < 0) first = 0;
                        for (int k = 0; k < visible; ++k) {
                            int mi = first + k;
                            int ei = matches[mi];
                            const AppSearchEntry& e = kAppSearchEntries[ei];
                            float ry = py + pad + k * rowh;
                            bool selected = (mi == search_sel);
                            ImGui::PushID(k);
                            ImGui::SetCursorScreenPos(ImVec2(px + 6.0f, ry));
                            ImGui::InvisibleButton("##sr", ImVec2(rw - 12.0f, rowh - 2.0f), ImGuiButtonFlags_AllowOverlap);
                            bool hov = ImGui::IsItemHovered();
                            if (hov && !nav_key && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
                                selected = true;
                                search_sel = mi;
                            }
                            if (ImGui::IsItemDeactivated() && hov) clicked = ei;
                            ImGui::PopID();
                            if (selected)
                                sdl->AddRectFilled(ImVec2(px + 6.0f, ry), ImVec2(px + rw - 6.0f, ry + rowh - 2.0f),
                                                   Glass::WithAlpha(Glass::AccentColor(), 0.86f), 11.0f);
                            else if (hov)
                                sdl->AddRectFilled(ImVec2(px + 6.0f, ry), ImVec2(px + rw - 6.0f, ry + rowh - 2.0f),
                                                   Glass::WithAlpha(Glass::InkColor(), 0.10f), 11.0f);
                            ImU32 ink = selected ? IM_COL32(255, 255, 255, 255) : Glass::InkColor();
                            ImU32 inkSoft = selected ? IM_COL32(255, 255, 255, 200) : Glass::InkSoftColor();
                            Glass::DrawIcon(sdl, e.icon, ImVec2(px + 28.0f, ry + (rowh - 2.0f) * 0.5f),
                                            15.0f, inkSoft, 2.0f);
                            sdl->AddText(Glass::FontLabel(), 15.0f,
                                         ImVec2(px + 48.0f, ry + (rowh - 2.0f - 15.0f) * 0.5f), ink, e.label);
                            if (e.sub && *e.sub) {
                                ImFont* sf = Glass::FontSmall();
                                ImVec2 sts = sf->CalcTextSizeA(12.5f, 99999.0f, 0.0f, e.sub);
                                sdl->AddText(sf, 12.5f,
                                             ImVec2(px + rw - 18.0f - sts.x, ry + (rowh - 2.0f - 12.5f) * 0.5f),
                                             inkSoft, e.sub);
                            }
                        }
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleVar();
                    popup_drawn = true;
                    if (clicked >= 0) activate_idx = clicked;
                }
                if (activate_idx >= 0) {
                    run_search_entry(activate_idx);
                } else if (search_open && io.MouseClicked[0]) {
                    ImVec2 mp = io.MousePos;
                    bool inField = mp.x >= search_field_min.x && mp.x <= search_field_max.x &&
                                   mp.y >= search_field_min.y && mp.y <= search_field_max.y;
                    bool inPop = popup_drawn && mp.x >= pop_min.x && mp.x <= pop_max.x &&
                                 mp.y >= pop_min.y && mp.y <= pop_max.y;
                    if (!inField && !inPop) { search_open = false; search_sel = 0; }
                }
            }

            {
              static const char* cmds[128]; static const char* cmdKeys[128]; static int cmdMap[128]; static int ncmd = 0;
              if (ncmd == 0) {
                  for (int i = 0; i < kAppSearchCount && ncmd < 128; ++i) {
                      cmds[ncmd] = kAppSearchEntries[i].label;
                      cmdKeys[ncmd] = kAppSearchEntries[i].keys;
                      cmdMap[ncmd] = i;
                      ++ncmd;
                  }
              }
              int r = Glass::DrawCommandPalette(cmds, ncmd, cmdKeys);
              if (r >= 0 && r < ncmd) run_search_entry(cmdMap[r]);
            }

            {
              int cmr = Glass::DrawContextMenu();
              if (cmr == 0) { search_focus_req = true; search_open = true; }
              else if (cmr == 1) {
                  search_open = false;
                  ImGui::ClearActiveID();
                  Glass::CommandPaletteToggle();
              } else if (cmr == 2) page = 5;
              else if (cmr == 3) page = 7;
            }
            g_glass_renderer.SetSubmitFade(1.0f);
            style.Alpha = ent;
        }
        Glass::EndCard();

        if (g_pick_request && !g_ctx->bot->running()) {
            g_pick_request = false;
            ImGui::OpenPopup("##pick_instance");
        }
        render_instance_picker((float)cw, (float)ch);

        // Session overlay is a separate layered window (src/ui/overlay.cpp),
        // updated once per loop iteration above.
        static bool dragging = false;
        static POINT dragCur0; static int dragWin0X = 0, dragWin0Y = 0;
        bool overItem = ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive();
        bool anyPopup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        if (!dragging && io.MouseClicked[0] && !overItem && !anyPopup) {
            dragging = true; ::GetCursorPos(&dragCur0); dragWin0X = wr.left; dragWin0Y = wr.top;
        }
        if (dragging) {
            if (!io.MouseDown[0]) dragging = false;
            else {
                POINT p; ::GetCursorPos(&p);
                ::SetWindowPos(hwnd, nullptr, dragWin0X + (p.x - dragCur0.x), dragWin0Y + (p.y - dragCur0.y),
                               0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        static float appClock = 0.0f; static bool welcomed = false;
        appClock += io.DeltaTime;
        if (!welcomed && appClock > 1.0f) {
            Glass::Notify(Glass::Icon::CheckCircle, IM_COL32(52,209,88,255), "Glass",
                          "Welcome", "Everything is up to date.");
            welcomed = true;
        }
        Glass::DrawNotifications((float)cw, (float)ch);
        Glass::DrawBanner((float)cw);
        if (splashT >= 0.0f && splashA > 0.001f) {
            ImDrawList* fdl = ImGui::GetForegroundDrawList();
            DrawSplash(fdl, (float)cw, (float)ch, scale, splashT, splashA,
                       appearance == 1, font_medium, font_semibold,
                       (ImTextureID)(intptr_t)g_riftLogoTex, reduceMotion);
        }
        if (fxShowFps) {
            ImDrawList* fdl = ImGui::GetForegroundDrawList();
            char fb[32]; std::snprintf(fb, sizeof(fb), "%.0f FPS", io.Framerate);
            ImVec2 fs = ImGui::GetFont()->CalcTextSizeA(13.0f, 99999.0f, 0.0f, fb);
            ImVec2 fp(cw * 0.5f - fs.x * 0.5f, 8.0f);
            fdl->AddRectFilled(ImVec2(fp.x - 8, fp.y - 3), ImVec2(fp.x + fs.x + 8, fp.y + fs.y + 3), IM_COL32(0,0,0,120), 6.0f);
            fdl->AddText(ImGui::GetFont(), 13.0f, fp, IM_COL32(120,255,140,255), fb);
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsAnyItemHovered() && !Glass::SfxConsumed())
            Glass::PlaySfx(Glass::Sfx::Tap);
        Glass::SfxResetConsumed();
        ImGui::Render();
        const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        g_glass_renderer.SetRenderScale(1.0f);
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear);
        D3D11_VIEWPORT vp{}; vp.Width = (float)cw; vp.Height = (float)ch; vp.MaxDepth = 1.0f;
        g_pd3dDeviceContext->RSSetViewports(1, &vp);
        g_glass_renderer.Render(nullptr, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        { double uiTarget = 1.0 / (uiFps >= 1.0f ? (double)uiFps : 1.0);
          LARGE_INTEGER fc; ::QueryPerformanceCounter(&fc);
          if (lastFrameTick.QuadPart) {
              double el = (double)(fc.QuadPart - lastFrameTick.QuadPart) / (double)s_qpf.QuadPart;
              double rem = uiTarget - el; if (rem > 0.001) ::Sleep((DWORD)(rem * 1000.0));
          }
          ::QueryPerformanceCounter(&lastFrameTick); }
        HRESULT hr = g_pSwapChain->Present(1, 0);
        g_SwapChainOccluded = (hr == DXGI_STATUS_OCCLUDED);
    }
    g_backdrop.Shutdown();
    g_glass_renderer.Shutdown();
    if (g_riftLogoTex) { g_riftLogoTex->Release(); g_riftLogoTex = nullptr; }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);

    g_discord.stop();
    g_region_picker.close();
    g_screen_ocr.stop();
    g_session_overlay.destroy();
    delete g_bot;
    delete g_navigator;
    delete g_game;
    delete g_memory;
    delete g_config;
    g_ctx = nullptr;
    return 0;
}
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
    switch (msg) {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) return 0;
        g_ResizeWidth  = (UINT)LOWORD(lParam);
        g_ResizeHeight = (UINT)HIWORD(lParam);
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    // Escape is handled by the UI (closes search, command palette, menus and
    // modals). Do not close the whole window here.
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}
