#define _CRT_SECURE_NO_WARNINGS
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "data/fonts.h"
#include "glass/backdrop.h"
#include "glass/glass.h"
#include "glass/surfaces.h"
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
static ID3D11ShaderResourceView* g_riftLogoTex = nullptr;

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

HWND g_overlay_hwnd = nullptr;

void create_overlay_window(HINSTANCE inst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"GlassStatusOverlay";
    RegisterClassExW(&wc);
    int sx = GetSystemMetrics(SM_CXSCREEN);
    int sy = GetSystemMetrics(SM_CYSCREEN);
    g_overlay_hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                                         WS_EX_TRANSPARENT | WS_EX_LAYERED,
                                     wc.lpszClassName, L"BF Macro Status",
                                     WS_POPUP, sx - 320, 10, 300, 320,
                                     nullptr, nullptr, inst, nullptr);
    if (!g_overlay_hwnd) return;
    SetLayeredWindowAttributes(g_overlay_hwnd, RGB(0, 0, 0), 0, LWA_COLORKEY);
}

void destroy_overlay() {
    if (g_overlay_hwnd) { DestroyWindow(g_overlay_hwnd); g_overlay_hwnd = nullptr; }
}

void render_overlay(bool running, int kills, const std::string& time,
                    const std::string& action) {
    if (!g_overlay_hwnd) return;
    if (!running) {
        if (IsWindowVisible(g_overlay_hwnd)) ShowWindow(g_overlay_hwnd, SW_HIDE);
        return;
    }
    if (!IsWindowVisible(g_overlay_hwnd)) ShowWindow(g_overlay_hwnd, SW_SHOWNOACTIVATE);

    HDC sdc = GetDC(g_overlay_hwnd);
    RECT rc; GetClientRect(g_overlay_hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    HDC dc = CreateCompatibleDC(sdc);
    HBITMAP bm = CreateCompatibleBitmap(sdc, w, h);
    HGDIOBJ ob = SelectObject(dc, bm);

    HBRUSH bgB = CreateSolidBrush(RGB(0, 0, 0));
    HPEN nullP = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ ob2 = SelectObject(dc, bgB), ob3 = SelectObject(dc, nullP);
    Rectangle(dc, 0, 0, w, h);
    SelectObject(dc, ob2); SelectObject(dc, ob3);
    DeleteObject(bgB);

    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    lf.lfHeight = -14; lf.lfWeight = FW_NORMAL;
    HFONT f = CreateFontIndirectW(&lf);
    SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);

    const COLORREF WHITE = RGB(255, 255, 255);
    const COLORREF GREEN = RGB(57, 169, 107);
    const COLORREF ORANGE = RGB(255, 150, 80);
    const COLORREF PINK = RGB(255, 90, 120);
    const COLORREF RED = RGB(255, 60, 60);
    const COLORREF BLUE = RGB(60, 120, 255);
    const COLORREF GREY = RGB(80, 80, 80);
    const COLORREF CYAN = RGB(0, 255, 255);

    auto row = [&](int& y, int x, const char* label, COLORREF lc,
                   const char* value, COLORREF vc) {
        SetTextColor(dc, lc);
        TextOutA(dc, x, y, label, (int)strlen(label));
        y += 14;
        SetTextColor(dc, vc);
        TextOutA(dc, x, y, value, (int)strlen(value));
        y += 22;
    };

    int y = 8, x = 8;
    char kb[32]; snprintf(kb, sizeof(kb), "%d", kills);
    std::string astr = action.substr(0, 24);

    row(y, x, "Time", GREEN, time.c_str(), WHITE);
    row(y, x, "Kills", ORANGE, kb, WHITE);
    row(y, x, "Status:", PINK, astr.c_str(), WHITE);

    BitBlt(sdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, ob);
    DeleteObject(bm); DeleteDC(dc);
    ReleaseDC(g_overlay_hwnd, sdc);
    DeleteObject(f);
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
    create_overlay_window(wc.hInstance);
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
    IM_ASSERT(font_medium && font_semibold);
    io.FontDefault = font_medium;
    g_fontMedium = font_medium;
    g_fontSemi = font_semibold;
    std::string fa_solid_path  = AssetPath("data\\fa\\fa-solid-900.ttf",  nullptr);
    ImFont* fa_solid = io.Fonts->AddFontFromFileTTF(fa_solid_path.c_str(), 32.0f);
    std::string fa_brands_path = AssetPath("data\\fa\\fa-brands-400.ttf", nullptr);
    ImFont* fa_brands = io.Fonts->AddFontFromFileTTF(fa_brands_path.c_str(), 32.0f);
    if (fa_solid) Glass::SetIconFont(fa_solid);
    if (fa_brands) Glass::SetIconFontBrands(fa_brands);
    std::string hello_path = AssetPath("data\\Sacramento-Regular.ttf", nullptr);
    ImFont* hello_font = io.Fonts->AddFontFromFileTTF(hello_path.c_str(), 150.0f);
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

    g_discord.set_status_getter([] {
        if (!g_ctx || !g_ctx->bot || !g_ctx->bot->running()) return std::string();
        std::string uptime = g_ctx->bot->uptime_str();
        if (uptime.empty()) uptime = "00:00:00";
        std::string action = g_ctx->bot->action_text.get();
        if (action.empty()) action = "Idle";
        std::string msg = "Time: ";
        msg += uptime;
        msg += "\nKills: ";
        msg += std::to_string(g_ctx->bot->kills());
        msg += "\nStatus: ";
        msg += action;
        return msg;
    });
    g_discord.apply(*g_config);

    ApplyCfg(g_cfg);
    page = g_cfg.start_page;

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
        if (io.KeyCtrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_Comma, false)) page = 4;
            if (ImGui::IsKeyPressed(ImGuiKey_L,     false)) appearance ^= 1;
            if (ImGui::IsKeyPressed(ImGuiKey_1, false)) page = 0;
            if (ImGui::IsKeyPressed(ImGuiKey_2, false)) page = 1;
            if (ImGui::IsKeyPressed(ImGuiKey_3, false)) page = 2;
            if (ImGui::IsKeyPressed(ImGuiKey_4, false)) page = 3;
            if (ImGui::IsKeyPressed(ImGuiKey_5, false)) page = 4;
            if (ImGui::IsKeyPressed(ImGuiKey_0, false)) page = 7;
        }
        static float idleT = 0.0f;
        if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || ImGui::IsAnyMouseDown()) idleT = 0.0f; else idleT += io.DeltaTime;
        bool hideChrome = fxAutoHide && idleT > 3.0f;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            static const char* cm[] = { "Search\xE2\x80\xA6", "Account Settings", "Refresh", "Sign Out" };
            Glass::ContextMenuOpen(io.MousePos.x, io.MousePos.y, cm, 4, 3);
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
        io.FontDefault = boldText ? font_semibold : font_medium;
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
        static float helloT = -1.0f;
        if (screen != dispScreen) { dispScreen = screen; authT = 0.2f; if (screen == 1) helloT = 0.0f; }
        authT += io.DeltaTime * (reduceMotion ? 30.0f : 7.0f * animSpeed); if (authT > 1.0f) authT = 1.0f;
        float authA = authT * authT * (3.0f - 2.0f * authT);
        const float HELLO_DUR = 3.4f, HELLO_FI = 0.5f, HELLO_FO = 0.8f;
        float helloSplash = 0.0f;
        if (helloT >= 0.0f) {
            helloT += io.DeltaTime;
            if (helloT >= HELLO_DUR) helloT = -1.0f;
        }
        if (helloT >= 0.0f) {
            helloSplash = (helloT < HELLO_FI) ? (helloT / HELLO_FI)
                        : (helloT > HELLO_DUR - HELLO_FO ? (HELLO_DUR - helloT) / HELLO_FO : 1.0f);
            helloSplash = helloSplash < 0 ? 0 : (helloSplash > 1 ? 1 : helloSplash);
            float dashReveal = (helloT - (HELLO_DUR - HELLO_FO)) / HELLO_FO;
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
            float sideW = sidebarW * scale;
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            Glass::Icon navIcons[] = { Glass::Icon::House, Glass::Icon::Trophy, Glass::Icon::Gem, Glass::Icon::Fish, Glass::Icon::Gear, Glass::Icon::InfoCircle, Glass::Icon::Palette, Glass::Icon::PaperPlane };
            const char* navLabels[] = { "Main", "Mastery", "Materials", "Sea Beasts", "Config", "Info", "Customize", "Discord Webhook" };
            ImU32 navTints[] = { IM_COL32(10,132,255,255), IM_COL32(255,149,0,255), IM_COL32(52,199,89,255), IM_COL32(255,69,58,255), IM_COL32(94,92,230,255), IM_COL32(142,142,147,255), IM_COL32(255,204,0,255), IM_COL32(255,60,60,255) };
            const int navCount = 8;
            { float bs = 40.0f * uiScale;
              Glass::Primitive badge; badge.cx = o.x + bs*0.5f; badge.cy = o.y + bs*0.5f;
              badge.hw = bs*0.5f; badge.hh = bs*0.5f; badge.corner_radius = 12.0f*uiScale; badge.fade = 1.0f; badge.material = Glass::Material::Thin;
              g_glass_renderer.Submit(badge);
              if (g_riftLogoTex) {
                  float is = 40.0f * 0.62f * uiScale;
                  wdl->AddImage(g_riftLogoTex, ImVec2(badge.cx - is * 0.5f, badge.cy - bs * 0.02f - is * 0.5f),
                                ImVec2(badge.cx + is * 0.5f, badge.cy - bs * 0.02f + is * 0.5f),
                                ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
              } else {
                  Glass::DrawIcon(wdl, Glass::Icon::Cube, ImVec2(badge.cx, badge.cy - bs * 0.02f), 40.0f * 0.62f, IM_COL32(255, 255, 255, 255), 2.8f);
              }
                 wdl->AddText(font_semibold, 22.0f*uiScale, ImVec2(o.x + bs + 12.0f*uiScale, o.y + 8.0f*uiScale), IM_COL32(236,237,243,255), "Rift"); }
            ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + 64.0f*uiScale));
            int navCur = (page < navCount) ? page : -1;
            int navRes = Glass::SidebarNav("nav", navIcons, navLabels, navTints, navCount, navCur, sideW - 8.0f, 50.0f*uiScale);
            if (navRes >= 0) page = navRes;
            float sepX = o.x + sideW + 10.0f;
            wdl->AddLine(ImVec2(sepX, o.y + 4.0f),       ImVec2(sepX, o.y + innerH - 4.0f),       IM_COL32(0,0,0,28), 1.0f);
            wdl->AddLine(ImVec2(sepX + 1.0f, o.y + 4.0f), ImVec2(sepX + 1.0f, o.y + innerH - 4.0f), IM_COL32(255,255,255,40), 1.0f);
            float contentX = o.x + sideW + 30.0f;
            float contentW = innerW - sideW - 30.0f;
            bool wideSurface = (dispPage == 7 || dispPage >= 100);
            if (!wideSurface && contentW > 700.0f * scale) contentW = 700.0f * scale;
            float searchW = 240.0f * scale;
            ImGui::SetCursorScreenPos(ImVec2(contentX, o.y));
            Glass::SearchField(searchbuf, (int)sizeof(searchbuf), "Search", searchW);
            ImGui::SetCursorScreenPos(ImVec2(contentX + searchW + 12.0f, o.y));
            if (Glass::IconButton("hdr_close", Glass::Icon::Xmark, 40.0f)) ::PostMessage(hwnd, WM_CLOSE, 0, 0);
            float bodyY = o.y + 50.0f;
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
            #include "app/pages.inc"
            g_glass_renderer.SetSubmitFade(authA);
            style.Alpha = ent * authA; if (style.Alpha > 1.0f) style.Alpha = 1.0f;
            scrollMaxStored = ImGui::GetScrollMaxY();
            scrollYView     = ImGui::GetScrollY();
            ImGui::PopClipRect();
            ImGui::EndChild();
            g_glass_renderer.ClearClipRect();
            Glass::DrawColorPickerModal();
            Glass::DrawActionSheet();
            {
              static const char* cmds[200]; static int ncmds = 0;
              if (ncmds == 0) {
                  const char* pages[8] = { "General","Display","Battery","Storage","Customize","View Profile","Account Settings","Apps" };
                  for (int i=0;i<8;i++) cmds[ncmds++] = pages[i];
                  int sc = Glass::SurfaceCount();
                  for (int i=0;i<sc && ncmds<200;++i) cmds[ncmds++] = Glass::SurfaceName(i);
              }
              int r = Glass::DrawCommandPalette(cmds, ncmds);
              if (r >= 0) page = (r < 8) ? r : (100 + (r - 8));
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

// Status overlay: separate window HWND_TOPMOST (overlay logic
// old), new glass design (ImGui + D3D11). Always visible on top
// centered while farming, hidden when idle.
        render_overlay(g_ctx->bot->running(), g_ctx->bot->kills(),
                       g_ctx->bot->uptime_str(), g_ctx->bot->action_text.get());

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
        if (helloT >= 0.0f && helloSplash > 0.001f) {
            ImDrawList* fdl = ImGui::GetForegroundDrawList();
            const float mgn = 46.0f;
            fdl->AddRectFilled(ImVec2(mgn, mgn), ImVec2((float)cw - mgn, (float)ch - mgn),
                               IM_COL32(9, 10, 13, (int)(255 * helloSplash)), 26.0f);
            float logoA = helloSplash * (helloT < 0.9f ? (helloT / 0.9f) : 1.0f);
            logoA = logoA < 0 ? 0 : (logoA > 1 ? 1 : logoA);
            if (g_riftLogoTex) {
                float is = 116.0f * scale;
                ImVec2 center(cw * 0.5f, ch * 0.5f - 120.0f * scale);
                fdl->AddImage(g_riftLogoTex, ImVec2(center.x - is * 0.5f, center.y - is * 0.5f),
                              ImVec2(center.x + is * 0.5f, center.y + is * 0.5f),
                              ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, (int)(235 * logoA)));
            } else {
                Glass::DrawIcon(fdl, Glass::Icon::Spark, ImVec2(cw * 0.5f, ch * 0.5f - 120.0f * scale),
                                116.0f * scale, IM_COL32(255, 255, 255, (int)(235 * logoA)), 2.5f);
            }
            static const char* greet[] = { "hello", "Bonjour", "Hola" };
            const int N = 3;
            float body = HELLO_DUR - HELLO_FO;
            float per  = body / (float)N;
            int gi = (int)(helloT / per); if (gi < 0) gi = 0; if (gi >= N) gi = N - 1;
            float local = helloT - gi * per;
            float rev  = local / (per * 0.5f); rev = rev < 0 ? 0 : (rev > 1 ? 1 : rev);
            float ease = 1.0f - (1.0f - rev) * (1.0f - rev);
            float gout = 1.0f - (local - per * 0.74f) / (per * 0.26f);
            gout = gout < 0 ? 0 : (gout > 1 ? 1 : gout);
            float gA = helloSplash * gout;
            const char* txt = greet[gi];
            float fsz = 138.0f * scale;
            ImVec2 ts = hello_font ? hello_font->CalcTextSizeA(fsz, 99999.0f, 0.0f, txt)
                                   : ImGui::CalcTextSize(txt);
            ImVec2 pos(cw * 0.5f - ts.x * 0.5f, ch * 0.5f - ts.y * 0.5f + 38.0f * scale);
            fdl->PushClipRect(ImVec2(pos.x - 12.0f, pos.y - 50.0f),
                              ImVec2(pos.x + ts.x * ease + 8.0f, pos.y + ts.y + 50.0f), true);
            ImU32 hc = IM_COL32(255, 255, 255, (int)(255 * gA));
            if (hello_font) fdl->AddText(hello_font, fsz, pos, hc, txt);
            else            fdl->AddText(pos, hc, txt);
            fdl->PopClipRect();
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
    delete g_bot;
    delete g_navigator;
    delete g_game;
    delete g_memory;
    delete g_config;
    g_ctx = nullptr;
    destroy_overlay();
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
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) { ::PostMessageW(hWnd, WM_CLOSE, 0, 0); return 0; }
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}
