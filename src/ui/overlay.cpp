#include "overlay.h"

#include "core/config.h"

#include <d2d1.h>
#include <dwrite.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;

namespace {

// Layout is authored in DIPs (96 dpi) and rasterised at the monitor DPI.
constexpr float kPad = 20.0f;      // transparent room for the soft shadow
constexpr float kCardW = 360.0f;
constexpr float kCardH = 470.0f;
constexpr float kCardRadius = 24.0f;
constexpr float kWinW = kCardW + kPad * 2.0f;
constexpr float kWinH = kCardH + kPad * 2.0f;

constexpr float kMaxMoney = 999999999999999.0f; // 15 digits
constexpr int   kMaxMoneyDigits = 15;
constexpr int   kMaxLevelDigits = 6;
constexpr int   kMaxLevel = 999999;

// Font Awesome 6 Free (solid) glyphs, same set the ImGui UI uses.
constexpr wchar_t kIcClock[]     = L"\uF017";
constexpr wchar_t kIcKills[]     = L"\uF05B"; // crosshairs
constexpr wchar_t kIcMoney[]     = L"\uF555"; // wallet
constexpr wchar_t kIcLevel[]     = L"\uF521"; // crown
constexpr wchar_t kIcArrowUp[]   = L"\uF062";
constexpr wchar_t kIcPencil[]    = L"\uF044"; // pen-to-square
constexpr wchar_t kIcReset[]     = L"\uF021"; // arrows-rotate
constexpr wchar_t kIcCube[]      = L"\uF1B2";
constexpr wchar_t kInterFamily[] = L"Inter 28pt";
// DirectWrite exposes the Font Awesome file under its Win32 family name
// ("... Solid"); the typographic name is accepted as a fallback.
constexpr wchar_t kIconFamilySolid[] = L"Font Awesome 6 Free Solid";
constexpr wchar_t kIconFamilyTypo[]  = L"Font Awesome 6 Free";
constexpr wchar_t kFallbackFamily[] = L"Segoe UI";

bool CollectionHas(IDWriteFontCollection* col, const wchar_t* name) {
    if (!col) return false;
    UINT index = 0;
    BOOL exists = FALSE;
    if (FAILED(col->FindFamilyName(name, &index, &exists))) return false;
    return exists == TRUE;
}

struct RectF {
    float l = 0, t = 0, r = 0, b = 0;
    float w() const { return r - l; }
    float h() const { return b - t; }
    float cx() const { return (l + r) * 0.5f; }
    float cy() const { return (t + b) * 0.5f; }
    bool contains(float x, float y) const { return x >= l && x <= r && y >= t && y <= b; }
    RectF inset(float d) const { return RectF{ l + d, t + d, r - d, b - d }; }
};

inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

inline D2D1_COLOR_F Col(float r, float g, float b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
inline D2D1_COLOR_F WithA(const D2D1_COLOR_F& c, float a) {
    return D2D1::ColorF(c.r, c.g, c.b, a);
}
inline D2D1_COLOR_F Mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    t = Clamp01(t);
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                        a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

bool InRoundRect(const RectF& rc, float rad, float x, float y) {
    if (x < rc.l || x > rc.r || y < rc.t || y > rc.b) return false;
    if (rad <= 0.0f) return true;
    const float cx = std::min(std::max(x, rc.l + rad), rc.r - rad);
    const float cy = std::min(std::max(y, rc.t + rad), rc.b - rad);
    const float dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= rad * rad;
}

std::wstring FormatThousands(long long value) {
    const bool neg = value < 0;
    unsigned long long v = neg ? (unsigned long long)(-(value + 1)) + 1ULL : (unsigned long long)value;
    wchar_t raw[32];
    int n = 0;
    if (v == 0) raw[n++] = L'0';
    while (v > 0 && n < 31) { raw[n++] = (wchar_t)(L'0' + (v % 10ULL)); v /= 10ULL; }
    std::wstring out;
    if (neg) out.push_back(L'-');
    for (int i = n - 1; i >= 0; --i) {
        out.push_back(raw[i]);
        if (i > 0 && i % 3 == 0) out.push_back(L',');
    }
    return out;
}

std::wstring FormatPlain(long long value) {
    return std::to_wstring(value);
}

std::wstring WideFromUtf8(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

UINT QueryDpi(HWND hwnd) {
    static auto fn_window = (UINT(WINAPI*)(HWND))((void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    static auto fn_system = (UINT(WINAPI*)())((void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"));
    if (hwnd && fn_window) {
        UINT d = fn_window(hwnd);
        if (d) return d;
    }
    if (fn_system) {
        UINT d = fn_system();
        if (d) return d;
    }
    HDC dc = GetDC(nullptr);
    int d = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return d > 0 ? (UINT)d : 96u;
}

bool WriteCachedFont(const std::wstring& dir, const wchar_t* file_name,
                     const unsigned char* data, size_t size) {
    if (!data || size == 0) return false;
    std::wstring path = dir + L"\\" + file_name;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        LARGE_INTEGER li{};
        li.LowPart = fad.nFileSizeLow;
        li.HighPart = (LONG)fad.nFileSizeHigh;
        if (li.QuadPart == (LONGLONG)size) return true;
    }
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(data), (std::streamsize)size);
    return out.good();
}

bool PrepareFontCache(const SessionOverlay::Fonts& fonts, std::wstring& dir) {
    wchar_t base[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        n = GetTempPathW(MAX_PATH, base);
        if (n == 0 || n >= MAX_PATH) return false;
    }
    std::wstring root = base;
    while (!root.empty() && (root.back() == L'\\' || root.back() == L'/')) root.pop_back();
    root += L"\\Rift";
    dir = root + L"\\cache";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    const bool a = WriteCachedFont(dir, L"overlay_inter_medium.ttf", fonts.inter_medium, fonts.inter_medium_size);
    const bool b = WriteCachedFont(dir, L"overlay_inter_semibold.ttf", fonts.inter_semibold, fonts.inter_semibold_size);
    return a && b;
}

} // namespace

// ---------------------------------------------------------------------------

struct SessionOverlay::Impl {
    HWND hwnd = nullptr;
    af::Config* cfg = nullptr;
    UINT dpi = 96;
    float scale = 1.0f;
    int width_px = 0, height_px = 0;
    int win_x = 0, win_y = 0;
    int dpi_awareness = 0;

    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteFontCollection> inter_collection;
    ComPtr<IDWriteFontCollection> icon_collection;
    const wchar_t* icon_family = nullptr;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> wic_target;
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<IWICFormatConverter> logo_wic;
    ComPtr<ID2D1Bitmap> logo_bitmap;

    HDC mem_dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ old_bmp = nullptr;
    void* dib_bits = nullptr;

    bool inter_ok = false;
    bool icons_ok = false;

    ComPtr<IDWriteTextFormat> fmt_title, fmt_sub, fmt_pill;
    ComPtr<IDWriteTextFormat> fmt_stat_label, fmt_stat_value, fmt_stat_value_small;
    ComPtr<IDWriteTextFormat> fmt_card_label, fmt_prefix;
    ComPtr<IDWriteTextFormat> fmt_field, fmt_field_mid, fmt_field_small;
    ComPtr<IDWriteTextFormat> fmt_earned_label, fmt_earned_value, fmt_earned_value_small, fmt_earned_value_tiny;
    ComPtr<IDWriteTextFormat> fmt_status_label, fmt_status, fmt_tooltip;
    ComPtr<IDWriteTextFormat> fmt_icon_stat, fmt_icon_tile, fmt_icon_tiny, fmt_icon_pencil, fmt_icon_reset;
    ComPtr<IDWriteTextFormat> fmt_fallback_title;

    // Hit / layout rectangles (DIPs).
    RectF card, time_tile, kills_tile, money_card, level_card, status_rect;
    RectF money_field, level_field, money_earned, level_earned, money_reset, level_reset;

    // Visible state and interaction.
    bool visible = false;
    bool pending_show = false;
    bool dirty = true;
    bool appear_active = false;
    float appear = 0.0f;
    ULONGLONG last_render_tick = 0;

    int hover = 0;        // 0 none, 1 money field, 2 level field, 3 money reset, 4 level reset, 5 card/header
    bool tracking_leave = false;

    int edit_field = 0;   // 0 none, 1 money, 2 level
    std::wstring edit_text;
    int caret = 0;
    bool select_all = false;
    bool caret_on = true;
    ULONGLONG caret_tick = 0;

    bool dragging = false;
    bool drag_moved = false;
    POINT drag_origin{};
    int drag_win_x0 = 0, drag_win_y0 = 0;

    HWND return_hwnd = nullptr;

    long long base_money = 0;
    long long base_level = 0;
    // Session baseline already anchored by an OCR read (the first read of a
    // session sets value and baseline, so Earned starts from zero).
    bool detect_ready_money = false;
    bool detect_ready_level = false;

    // Frame data.
    int kills = 0;
    std::wstring time_text = L"00:00";
    std::wstring action_text = L"Idle";
    bool light = false;
    float accent[3] = { 0.02f, 0.48f, 1.0f };
    bool reduce_motion = false;

    // ---- setup ----
    bool ensure_com()
    {
        if (!d2d) {
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                         nullptr, (void**)d2d.GetAddressOf())))
                return false;
        }
        if (!dwrite) {
            ComPtr<IDWriteFactory> base;
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           (IUnknown**)base.GetAddressOf())))
                return false;
            base.As(&dwrite);
        }
        if (!wic) {
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&wic))))
                return false;
        }
        return true;
    }

    bool build_collection(const std::vector<std::wstring>& files, ComPtr<IDWriteFontCollection>& out)
    {
        ComPtr<IDWriteFactory5> f5;
        if (FAILED(dwrite.As(&f5))) return false;
        ComPtr<IDWriteFontSetBuilder> builder0;
        if (FAILED(f5->CreateFontSetBuilder(&builder0))) return false;
        ComPtr<IDWriteFontSetBuilder1> builder;
        if (FAILED(builder0.As(&builder))) return false;

        bool added = false;
        for (const std::wstring& path : files) {
            if (path.empty()) continue;
            ComPtr<IDWriteFontFile> file;
            if (SUCCEEDED(dwrite->CreateFontFileReference(path.c_str(), nullptr, &file)) && file) {
                if (SUCCEEDED(builder->AddFontFile(file.Get()))) added = true;
            }
        }
        if (!added) return false;
        ComPtr<IDWriteFontSet> set;
        if (FAILED(builder->CreateFontSet(&set))) return false;
        ComPtr<IDWriteFontCollection1> col1;
        if (FAILED(f5->CreateFontCollectionFromFontSet(set.Get(), &col1))) return false;
        return SUCCEEDED(col1.As(&out));
    }

    // Inter and Font Awesome are loaded into separate private collections so
    // neither depends on fonts installed on the machine.
    void load_custom_fonts(const Fonts& fonts, const std::wstring& icon_font_path)
    {
        std::wstring dir;
        if (PrepareFontCache(fonts, dir)) {
            build_collection({ dir + L"\\overlay_inter_medium.ttf",
                               dir + L"\\overlay_inter_semibold.ttf" }, inter_collection);
        }
        if (!icon_font_path.empty() && build_collection({ icon_font_path }, icon_collection)) {
            if (CollectionHas(icon_collection.Get(), kIconFamilySolid)) icon_family = kIconFamilySolid;
            else if (CollectionHas(icon_collection.Get(), kIconFamilyTypo)) icon_family = kIconFamilyTypo;
            else icon_collection.Reset();
        }
    }

    bool make_format(const wchar_t* family, IDWriteFontCollection* collection,
                     DWRITE_FONT_WEIGHT weight, float size, ComPtr<IDWriteTextFormat>& out)
    {
        ComPtr<IDWriteTextFormat> fmt;
        const HRESULT hr = dwrite->CreateTextFormat(family, collection, weight, DWRITE_FONT_STYLE_NORMAL,
                                                    DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &fmt);
        if (FAILED(hr) || !fmt) return false;
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        out = fmt;
        return true;
    }

    bool create_formats()
    {
        inter_ok = CollectionHas(inter_collection.Get(), kInterFamily);
        icons_ok = icon_family != nullptr && icon_collection != nullptr;
        const wchar_t* inter = inter_ok ? kInterFamily : kFallbackFamily;
        IDWriteFontCollection* inter_coll = inter_ok ? inter_collection.Get() : nullptr;
        IDWriteFontCollection* icon_coll = icons_ok ? icon_collection.Get() : nullptr;
        const DWRITE_FONT_WEIGHT med = inter_ok ? DWRITE_FONT_WEIGHT_MEDIUM : DWRITE_FONT_WEIGHT_NORMAL;
        const DWRITE_FONT_WEIGHT semi = inter_ok ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_BOLD;

        bool ok = true;
        ok &= make_format(inter, inter_coll, semi, 18.5f, fmt_title);
        ok &= make_format(inter, inter_coll, med, 11.5f, fmt_sub);
        ok &= make_format(inter, inter_coll, semi, 10.5f, fmt_pill);
        ok &= make_format(inter, inter_coll, semi, 10.0f, fmt_stat_label);
        ok &= make_format(inter, inter_coll, semi, 17.5f, fmt_stat_value);
        ok &= make_format(inter, inter_coll, semi, 14.5f, fmt_stat_value_small);
        ok &= make_format(inter, inter_coll, semi, 10.5f, fmt_card_label);
        ok &= make_format(inter, inter_coll, med, 14.0f, fmt_prefix);
        ok &= make_format(inter, inter_coll, semi, 18.5f, fmt_field);
        ok &= make_format(inter, inter_coll, semi, 16.0f, fmt_field_mid);
        ok &= make_format(inter, inter_coll, semi, 13.5f, fmt_field_small);
        ok &= make_format(inter, inter_coll, semi, 10.5f, fmt_earned_label);
        ok &= make_format(inter, inter_coll, semi, 15.5f, fmt_earned_value);
        ok &= make_format(inter, inter_coll, semi, 13.5f, fmt_earned_value_small);
        ok &= make_format(inter, inter_coll, semi, 12.0f, fmt_earned_value_tiny);
        ok &= make_format(inter, inter_coll, semi, 10.0f, fmt_status_label);
        ok &= make_format(inter, inter_coll, med, 13.0f, fmt_status);
        ok &= make_format(inter, inter_coll, med, 11.5f, fmt_tooltip);
        ok &= make_format(inter, inter_coll, semi, 20.0f, fmt_fallback_title);
        if (icons_ok) {
            ok &= make_format(icon_family, icon_coll, DWRITE_FONT_WEIGHT_NORMAL, 15.0f, fmt_icon_stat);
            ok &= make_format(icon_family, icon_coll, DWRITE_FONT_WEIGHT_NORMAL, 16.0f, fmt_icon_tile);
            ok &= make_format(icon_family, icon_coll, DWRITE_FONT_WEIGHT_NORMAL, 9.5f, fmt_icon_tiny);
            ok &= make_format(icon_family, icon_coll, DWRITE_FONT_WEIGHT_NORMAL, 10.5f, fmt_icon_pencil);
            ok &= make_format(icon_family, icon_coll, DWRITE_FONT_WEIGHT_NORMAL, 11.5f, fmt_icon_reset);
        }
        return ok;
    }

    void load_logo(const std::wstring& path)
    {
        logo_wic.Reset();
        if (path.empty() || !wic) return;
        ComPtr<IWICBitmapDecoder> dec;
        if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnLoad, &dec)))
            return;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(dec->GetFrame(0, &frame))) return;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(&conv))) return;
        if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                    nullptr, 0.0, WICBitmapPaletteTypeCustom)))
            return;
        logo_wic = conv;
    }

    void release_target()
    {
        logo_bitmap.Reset();
        rt.Reset();
        wic_target.Reset();
        if (mem_dc) {
            if (old_bmp) { SelectObject(mem_dc, old_bmp); old_bmp = nullptr; }
            if (dib) { DeleteObject(dib); dib = nullptr; }
            DeleteDC(mem_dc);
            mem_dc = nullptr;
        }
        dib_bits = nullptr;
    }

    bool ensure_target()
    {
        if (!ensure_com() || !hwnd) return false;
        UINT want_dpi = QueryDpi(hwnd);
        if (want_dpi == 0) want_dpi = 96;
        const int w = (int)std::ceil(kWinW * (want_dpi / 96.0f));
        const int h = (int)std::ceil(kWinH * (want_dpi / 96.0f));
        if (rt && w == width_px && h == height_px && want_dpi == dpi) return true;

        release_target();
        dpi = want_dpi;
        scale = dpi / 96.0f;
        width_px = w;
        height_px = h;

        if (FAILED(wic->CreateBitmap((UINT)w, (UINT)h, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, &wic_target)))
            return false;
        const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            (float)dpi, (float)dpi, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
        if (FAILED(d2d->CreateWicBitmapRenderTarget(wic_target.Get(), &props, &rt)) || !rt)
            return false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        HDC screen = GetDC(nullptr);
        mem_dc = CreateCompatibleDC(screen);
        if (screen) ReleaseDC(nullptr, screen);
        if (!mem_dc) { release_target(); return false; }
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) { release_target(); return false; }
        old_bmp = SelectObject(mem_dc, dib);
        dib_bits = bits;

        logo_bitmap.Reset();
        if (logo_wic) rt->CreateBitmapFromWicBitmap(logo_wic.Get(), nullptr, &logo_bitmap);
        compute_layout();
        dirty = true;
        return true;
    }

    void compute_layout()
    {
        const float cl = kPad, ct = kPad;
        card = RectF{ cl, ct, cl + kCardW, ct + kCardH };
        time_tile  = RectF{ cl + 18.0f, ct + 70.0f, cl + 18.0f + 157.0f, ct + 132.0f };
        kills_tile = RectF{ cl + 185.0f, ct + 70.0f, cl + 185.0f + 157.0f, ct + 132.0f };
        money_card = RectF{ cl + 18.0f, ct + 144.0f, cl + 342.0f, ct + 264.0f };
        level_card = RectF{ cl + 18.0f, ct + 276.0f, cl + 342.0f, ct + 396.0f };
        status_rect = RectF{ cl + 18.0f, ct + 408.0f, cl + 342.0f, ct + 454.0f };

        money_field = RectF{ cl + 84.0f, money_card.t + 26.0f, cl + 330.0f, money_card.t + 58.0f };
        level_field = RectF{ cl + 84.0f, level_card.t + 26.0f, cl + 330.0f, level_card.t + 58.0f };
        money_earned = RectF{ cl + 31.0f, money_card.t + 70.0f, cl + 329.0f, money_card.t + 108.0f };
        level_earned = RectF{ cl + 31.0f, level_card.t + 70.0f, cl + 329.0f, level_card.t + 108.0f };
        money_reset = RectF{ money_earned.r - 30.0f, money_earned.cy() - 12.0f, money_earned.r - 6.0f, money_earned.cy() + 12.0f };
        level_reset = RectF{ level_earned.r - 30.0f, level_earned.cy() - 12.0f, level_earned.r - 6.0f, level_earned.cy() + 12.0f };
    }

    // ---- drawing primitives ----
    void fill_round(const RectF& rc, float rad, const D2D1_COLOR_F& c)
    {
        ComPtr<ID2D1SolidColorBrush> br;
        if (SUCCEEDED(rt->CreateSolidColorBrush(c, &br)))
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.l, rc.t, rc.r, rc.b), rad, rad), br.Get());
    }
    void stroke_round(const RectF& rc, float rad, const D2D1_COLOR_F& c, float width)
    {
        ComPtr<ID2D1SolidColorBrush> br;
        if (SUCCEEDED(rt->CreateSolidColorBrush(c, &br)))
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.l, rc.t, rc.r, rc.b), rad, rad), br.Get(), width);
    }
    void fill_ellipse(float cx, float cy, float rx, float ry, const D2D1_COLOR_F& c)
    {
        ComPtr<ID2D1SolidColorBrush> br;
        if (SUCCEEDED(rt->CreateSolidColorBrush(c, &br)))
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), br.Get());
    }
    void fill_grad_round(const RectF& rc, float rad, const D2D1_COLOR_F& c0, const D2D1_COLOR_F& c1,
                         bool horizontal = false)
    {
        D2D1_GRADIENT_STOP stops[2] = { { 0.0f, c0 }, { 1.0f, c1 } };
        ComPtr<ID2D1GradientStopCollection> sc;
        if (FAILED(rt->CreateGradientStopCollection(stops, 2, &sc))) return;
        const D2D1_POINT_2F p0 = D2D1::Point2F(rc.l, rc.t);
        const D2D1_POINT_2F p1 = horizontal ? D2D1::Point2F(rc.r, rc.t) : D2D1::Point2F(rc.r, rc.b);
        ComPtr<ID2D1LinearGradientBrush> br;
        if (FAILED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(p0, p1), sc.Get(), &br)))
            return;
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.l, rc.t, rc.r, rc.b), rad, rad), br.Get());
    }
    void stroke_grad_round(const RectF& rc, float rad, const D2D1_COLOR_F& c0, const D2D1_COLOR_F& c1, float width)
    {
        D2D1_GRADIENT_STOP stops[2] = { { 0.0f, c0 }, { 1.0f, c1 } };
        ComPtr<ID2D1GradientStopCollection> sc;
        if (FAILED(rt->CreateGradientStopCollection(stops, 2, &sc))) return;
        ComPtr<ID2D1LinearGradientBrush> br;
        if (FAILED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(rc.l, rc.t), D2D1::Point2F(rc.r, rc.b)),
                sc.Get(), &br)))
            return;
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.l, rc.t, rc.r, rc.b), rad, rad), br.Get(), width);
    }
    void fill_radial(float cx, float cy, float rx, float ry, const D2D1_COLOR_F& c, float a0, float aMid = 0.30f)
    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.0f, WithA(c, a0) }, { 0.5f, WithA(c, a0 * aMid) }, { 1.0f, WithA(c, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> sc;
        if (FAILED(rt->CreateGradientStopCollection(stops, 3, &sc))) return;
        const D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES rp =
            D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(cx, cy), rx, ry);
        ComPtr<ID2D1RadialGradientBrush> br;
        if (FAILED(rt->CreateRadialGradientBrush(rp, sc.Get(), &br))) return;
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), br.Get());
    }
    void fill_circle(float cx, float cy, float r, const D2D1_COLOR_F& c) { fill_ellipse(cx, cy, r, r, c); }

    ComPtr<IDWriteTextLayout> make_layout(const std::wstring& text, IDWriteTextFormat* fmt,
                                          float max_w = 100000.0f, bool ellipsis = false)
    {
        ComPtr<IDWriteTextLayout> lay;
        if (!dwrite || !fmt || text.empty()) return lay;
        if (FAILED(dwrite->CreateTextLayout(text.c_str(), (UINT32)text.size(), fmt, max_w, 1000.0f, &lay)) || !lay)
            return lay;
        if (ellipsis) {
            DWRITE_TRIMMING tr{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            ComPtr<IDWriteInlineObject> sign;
            if (SUCCEEDED(dwrite->CreateEllipsisTrimmingSign(lay.Get(), &sign)))
                lay->SetTrimming(&tr, sign.Get());
        }
        return lay;
    }
    D2D1_SIZE_F layout_size(IDWriteTextLayout* lay)
    {
        DWRITE_TEXT_METRICS m{};
        if (lay) lay->GetMetrics(&m);
        return D2D1::SizeF(m.widthIncludingTrailingWhitespace, m.height);
    }
    float text_w(const std::wstring& text, IDWriteTextFormat* fmt)
    {
        if (text.empty() || !fmt) return 0.0f;
        auto lay = make_layout(text, fmt);
        return layout_size(lay.Get()).width;
    }
    void draw_text(const std::wstring& text, IDWriteTextFormat* fmt, float x, float y, const D2D1_COLOR_F& c)
    {
        if (text.empty() || !fmt) return;
        auto lay = make_layout(text, fmt);
        if (!lay) return;
        ComPtr<ID2D1SolidColorBrush> br;
        if (FAILED(rt->CreateSolidColorBrush(c, &br))) return;
        rt->DrawTextLayout(D2D1::Point2F(x, y), lay.Get(), br.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    void draw_text_mid(const std::wstring& text, IDWriteTextFormat* fmt, float cx, float cy, const D2D1_COLOR_F& c)
    {
        if (text.empty() || !fmt) return;
        auto lay = make_layout(text, fmt);
        if (!lay) return;
        const D2D1_SIZE_F s = layout_size(lay.Get());
        ComPtr<ID2D1SolidColorBrush> br;
        if (FAILED(rt->CreateSolidColorBrush(c, &br))) return;
        rt->DrawTextLayout(D2D1::Point2F(cx - s.width * 0.5f, cy - s.height * 0.5f), lay.Get(), br.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    void draw_text_right(const std::wstring& text, IDWriteTextFormat* fmt, float right, float cy,
                         const D2D1_COLOR_F& c)
    {
        if (text.empty() || !fmt) return;
        auto lay = make_layout(text, fmt);
        if (!lay) return;
        const D2D1_SIZE_F s = layout_size(lay.Get());
        ComPtr<ID2D1SolidColorBrush> br;
        if (FAILED(rt->CreateSolidColorBrush(c, &br))) return;
        rt->DrawTextLayout(D2D1::Point2F(right - s.width, cy - s.height * 0.5f), lay.Get(), br.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    void draw_icon(const wchar_t* glyph, IDWriteTextFormat* fmt, float cx, float cy, const D2D1_COLOR_F& c)
    {
        if (!icons_ok || !glyph || !fmt) return;
        draw_text_mid(std::wstring(glyph), fmt, cx, cy, c);
    }

    // ---- input helpers ----
    long long current_money() const { return cfg ? cfg->overlay_money : 0; }
    long long current_level() const { return cfg ? cfg->overlay_level : 0; }
    long long earned_money() const { return std::max(0LL, current_money() - base_money); }
    long long earned_level() const { return std::max(0LL, current_level() - base_level); }

    std::wstring display_money() const { return FormatThousands(current_money()); }
    std::wstring display_level() const { return FormatThousands(current_level()); }

    void save_cfg()
    {
        if (cfg) cfg->save();
    }

    void restore_previous_focus()
    {
        HWND prev = return_hwnd;
        return_hwnd = nullptr;
        if (!prev || prev == hwnd || !IsWindow(prev)) return;
        if (GetForegroundWindow() == hwnd) SetForegroundWindow(prev);
    }

    void start_edit(int field)
    {
        if (edit_field == field) return;
        if (edit_field != 0) commit_edit(false);
        edit_field = field;
        edit_text = field == 1 ? FormatPlain(current_money()) : FormatPlain(current_level());
        caret = (int)edit_text.size();
        select_all = !edit_text.empty();
        caret_on = true;
        caret_tick = GetTickCount64();
        hover = field;
        SetFocus(hwnd);
        dirty = true;
    }

    long long parse_edit_text(int field) const
    {
        if (edit_text.empty()) return -1;
        unsigned long long v = 0;
        const int max_digits = field == 1 ? kMaxMoneyDigits : kMaxLevelDigits;
        int digits = 0;
        for (wchar_t ch : edit_text) {
            if (ch < L'0' || ch > L'9') continue;
            if (++digits > max_digits) return -1;
            v = v * 10ULL + (unsigned long long)(ch - L'0');
        }
        if (digits == 0) return -1;
        if (field == 1) return v > (unsigned long long)999999999999999ULL ? -1 : (long long)v;
        return v > (unsigned long long)kMaxLevel ? kMaxLevel : (long long)v;
    }

    void commit_edit(bool restore_focus)
    {
        if (edit_field == 0) return;
        const int field = edit_field;
        edit_field = 0;
        select_all = false;
        const long long parsed = parse_edit_text(field);
        if (parsed >= 0 && cfg) {
            if (field == 1) {
                const long long old = cfg->overlay_money;
                cfg->overlay_money = parsed;
                // Typing the starting amount for the first time (nothing earned
                // yet) must not count the whole balance as earned this session.
                if (old == base_money) base_money = parsed;
            } else {
                const long long old = cfg->overlay_level;
                cfg->overlay_level = (int)parsed;
                if (old == base_level) base_level = parsed;
            }
            save_cfg();
        }
        dirty = true;
        if (restore_focus) restore_previous_focus();
    }

    void cancel_edit()
    {
        if (edit_field == 0) return;
        edit_field = 0;
        select_all = false;
        dirty = true;
    }

    void reset_earned(int field)
    {
        if (field == 1) base_money = current_money();
        else base_level = current_level();
        dirty = true;
    }

    void insert_digits(const std::wstring& digits, int field)
    {
        if (digits.empty() || edit_field != field) return;
        const int max_digits = field == 1 ? kMaxMoneyDigits : kMaxLevelDigits;
        std::wstring clean;
        for (wchar_t ch : digits) {
            if (ch >= L'0' && ch <= L'9') clean.push_back(ch);
            if ((int)clean.size() > max_digits) clean.resize((size_t)max_digits);
        }
        if (clean.empty()) return;
        if (select_all) { edit_text.clear(); caret = 0; select_all = false; }
        if (caret < 0) caret = 0;
        if (caret > (int)edit_text.size()) caret = (int)edit_text.size();
        const int room = max_digits - (int)edit_text.size();
        if (room <= 0) return;
        if ((int)clean.size() > room) clean.resize((size_t)room);
        edit_text.insert((size_t)caret, clean);
        caret += (int)clean.size();
        caret_on = true;
        caret_tick = GetTickCount64();
        dirty = true;
    }

    void backspace()
    {
        if (edit_field == 0) return;
        if (select_all) { edit_text.clear(); caret = 0; select_all = false; }
        else if (caret > 0 && !edit_text.empty()) {
            edit_text.erase((size_t)(caret - 1), 1);
            --caret;
        }
        caret_on = true;
        caret_tick = GetTickCount64();
        dirty = true;
    }

    void delete_forward()
    {
        if (edit_field == 0) return;
        if (select_all) { edit_text.clear(); caret = 0; select_all = false; }
        else if (caret >= 0 && caret < (int)edit_text.size()) edit_text.erase((size_t)caret, 1);
        caret_on = true;
        caret_tick = GetTickCount64();
        dirty = true;
    }

    void paste_clipboard()
    {
        if (edit_field == 0 || !hwnd) return;
        if (!OpenClipboard(hwnd)) return;
        std::wstring pasted;
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) {
                pasted = p;
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
        insert_digits(pasted, edit_field);
    }

    void move_caret(int delta)
    {
        if (edit_field == 0) return;
        select_all = false;
        const int len = (int)edit_text.size();
        caret = std::min(std::max(caret + delta, 0), len);
        caret_on = true;
        caret_tick = GetTickCount64();
        dirty = true;
    }
    void caret_home() { if (edit_field) { select_all = false; caret = 0; caret_on = true; caret_tick = GetTickCount64(); dirty = true; } }
    void caret_end()  { if (edit_field) { select_all = false; caret = (int)edit_text.size(); caret_on = true; caret_tick = GetTickCount64(); dirty = true; } }

    int hit_test(float x, float y) const
    {
        if (money_field.contains(x, y)) return 1;
        if (level_field.contains(x, y)) return 2;
        if (money_reset.contains(x, y)) return 3;
        if (level_reset.contains(x, y)) return 4;
        if (InRoundRect(card, kCardRadius, x, y)) return 5;
        return 0;
    }

    void update_hover_from_px(int px, int py)
    {
        const float x = px / scale, y = py / scale;
        const int h = hit_test(x, y);
        if (h != hover) { hover = h; dirty = true; }
    }

    void update_cursor()
    {
        if (!hwnd) return;
        if (dragging) { SetCursor(LoadCursor(nullptr, IDC_SIZEALL)); return; }
        if (edit_field != 0) {
            const bool over_field = (edit_field == 1 && money_field.contains(last_mx / scale, last_my / scale)) ||
                                    (edit_field == 2 && level_field.contains(last_mx / scale, last_my / scale));
            SetCursor(LoadCursor(nullptr, over_field ? IDC_IBEAM : IDC_ARROW));
            return;
        }
        if (hover == 1 || hover == 2) SetCursor(LoadCursor(nullptr, IDC_IBEAM));
        else if (hover == 3 || hover == 4) SetCursor(LoadCursor(nullptr, IDC_HAND));
        else if (hover == 5) SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
        else SetCursor(LoadCursor(nullptr, IDC_ARROW));
    }

    int last_mx = 0, last_my = 0;

    void on_mouse_move(int px, int py)
    {
        last_mx = px; last_my = py;
        if (!tracking_leave) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            if (TrackMouseEvent(&tme)) tracking_leave = true;
        }
        if (dragging) {
            POINT p{};
            GetCursorPos(&p);
            const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            int nx = drag_win_x0 + (p.x - drag_origin.x);
            int ny = drag_win_y0 + (p.y - drag_origin.y);
            nx = std::min(std::max(nx, vx), std::max(vx, vx + vw - width_px));
            ny = std::min(std::max(ny, vy), std::max(vy, vy + vh - height_px));
            if (nx != win_x || ny != win_y) {
                if (!drag_moved) { drag_moved = true; }
                win_x = nx; win_y = ny;
                dirty = true;
            }
            return;
        }
        const int old_hover = hover;
        update_hover_from_px(px, py);
        if (old_hover != hover) update_cursor();
    }

    void on_lbutton_down(int px, int py)
    {
        SetFocus(hwnd);
        last_mx = px; last_my = py;
        const float x = px / scale, y = py / scale;
        const int hit = hit_test(x, y);
        if (edit_field != 0) {
            const int active = edit_field;
            const bool same_field = (active == 1 && hit == 1) || (active == 2 && hit == 2);
            if (same_field) {
                // Second click inside the active field: drop the selection and
                // leave the caret at the end so the value can be adjusted.
                select_all = false;
                caret = (int)edit_text.size();
                caret_on = true;
                caret_tick = GetTickCount64();
                dirty = true;
                return;
            }
            commit_edit(false);
        }
        if (hit == 1 || hit == 2) {
            start_edit(hit);
            return;
        }
        if (hit == 3) { reset_earned(1); restore_previous_focus(); return; }
        if (hit == 4) { reset_earned(2); restore_previous_focus(); return; }
        if (hit == 5) {
            dragging = true;
            drag_moved = false;
            GetCursorPos(&drag_origin);
            drag_win_x0 = win_x;
            drag_win_y0 = win_y;
            SetCapture(hwnd);
            SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
            dirty = true;
        }
    }

    void on_lbutton_up()
    {
        if (!dragging) return;
        dragging = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        if (drag_moved && cfg) {
            cfg->overlay_x = win_x;
            cfg->overlay_y = win_y;
            save_cfg();
        }
        drag_moved = false;
        restore_previous_focus();
        dirty = true;
    }

    void on_key_down(WPARAM vk)
    {
        if (edit_field == 0) {
            // Enter or space on a hovered reset button.
            if ((vk == VK_RETURN || vk == VK_SPACE) && (hover == 3 || hover == 4)) {
                reset_earned(hover == 3 ? 1 : 2);
                restore_previous_focus();
            }
            return;
        }
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        switch (vk) {
        case VK_BACK: backspace(); break;
        case VK_DELETE: delete_forward(); break;
        case VK_LEFT: move_caret(-1); break;
        case VK_RIGHT: move_caret(1); break;
        case VK_HOME: caret_home(); break;
        case VK_END: caret_end(); break;
        case VK_RETURN: commit_edit(true); break;
        case VK_ESCAPE: cancel_edit(); restore_previous_focus(); break;
        case VK_TAB: {
            const int next = (edit_field == 1) ? 2 : 1;
            commit_edit(false);
            start_edit(next);
            break;
        }
        case 'A':
            if (ctrl && !edit_text.empty()) {
                select_all = true;
                caret = (int)edit_text.size();
                caret_on = true; caret_tick = GetTickCount64(); dirty = true;
            }
            break;
        case 'V':
            if (ctrl) paste_clipboard();
            break;
        default:
            break;
        }
    }

    void on_char(WPARAM ch)
    {
        if (edit_field == 0) return;
        if (ch >= L'0' && ch <= L'9') {
            std::wstring s(1, (wchar_t)ch);
            insert_digits(s, edit_field);
        }
        // Everything else (control characters, letters, symbols) is swallowed
        // while editing so the field only ever contains digits.
    }

    // ---- window lifecycle ----
    void hide_now()
    {
        if (edit_field != 0) commit_edit(false);
        if (dragging) {
            dragging = false;
            if (GetCapture() == hwnd) ReleaseCapture();
        }
        visible = false;
        pending_show = false;
        hover = 0;
        return_hwnd = nullptr;
        if (hwnd && IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        dirty = true;
    }

    void show_now(const Frame& f)
    {
        if (!hwnd) return;
        base_money = current_money();
        base_level = current_level();
        detect_ready_money = false;
        detect_ready_level = false;
        edit_field = 0;
        select_all = false;
        dragging = false;
        drag_moved = false;
        hover = 0;
        return_hwnd = nullptr;
        appear = f.reduce_motion ? 1.0f : 0.0f;
        appear_active = true;
        last_render_tick = 0;
        dirty = true;
        visible = true;
        pending_show = true;

        ensure_target();
        // (-1, -1) means "never positioned": start in the top-right corner.
        // Any other pair is honoured, including monitors at negative origin.
        if (cfg && !(cfg->overlay_x == -1 && cfg->overlay_y == -1)) {
            win_x = cfg->overlay_x;
            win_y = cfg->overlay_y;
        } else {
            win_x = GetSystemMetrics(SM_CXSCREEN) - width_px;
            win_y = 0;
        }
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        win_x = std::min(std::max(win_x, vx), std::max(vx, vx + vw - width_px));
        win_y = std::min(std::max(win_y, vy), std::max(vy, vy + vh - height_px));
    }

    void set_detected(bool money_ok, long long money, bool level_ok, int level)
    {
        if (!cfg) return;
        if (money_ok && edit_field != 1) {
            cfg->overlay_money = money;
            if (!detect_ready_money) {
                base_money = money;
                detect_ready_money = true;
            }
            dirty = true;
        }
        if (level_ok && edit_field != 2) {
            cfg->overlay_level = level;
            if (!detect_ready_level) {
                base_level = level;
                detect_ready_level = true;
            }
            dirty = true;
        }
    }

    void update(const Frame& f)
    {
        if (!hwnd || !cfg) return;
        if (!f.running) {
            if (visible) hide_now();
            return;
        }
        kills = f.kills;
        time_text = WideFromUtf8(f.time.empty() ? std::string("00:00") : f.time);
        action_text = WideFromUtf8(f.action.empty() ? std::string("Idle") : f.action);
        light = f.light;
        for (int i = 0; i < 3; ++i) accent[i] = Clamp01(f.accent[i]);
        reduce_motion = f.reduce_motion;

        if (!visible) show_now(f);
        if (!visible) return;

        // Follow the DPI of the monitor the card sits on.
        const UINT want_dpi = QueryDpi(hwnd);
        if (want_dpi != dpi) {
            if (ensure_target()) dirty = true;
        }

        const ULONGLONG now = GetTickCount64();
        if (!dirty && last_render_tick != 0 && now - last_render_tick < 32) return;
        float dt = last_render_tick ? (float)((now - last_render_tick) / 1000.0) : 0.016f;
        if (dt > 0.1f) dt = 0.1f;
        if (appear < 1.0f) {
            if (reduce_motion) appear = 1.0f;
            else appear = std::min(1.0f, appear + dt / 0.22f);
        }
        // Caret blink state (only meaningful while a field is being edited).
        caret_on = ((now - caret_tick) / 530ULL) % 2ULL == 0ULL;
        if (select_all) caret_on = false;

        render(now);
        last_render_tick = now;
        dirty = false;
    }

    // ---- rendering ----
    void draw_stat_tile(const RectF& r, const wchar_t* icon, const D2D1_COLOR_F& g0, const D2D1_COLOR_F& g1,
                        const wchar_t* label, const std::wstring& value, const D2D1_COLOR_F& ink,
                        const D2D1_COLOR_F& soft, const D2D1_COLOR_F& tile_fill, const D2D1_COLOR_F& tile_stroke)
    {
        fill_round(r, 16.0f, tile_fill);
        stroke_round(r, 16.0f, tile_stroke, 1.0f);
        const RectF it{ r.l + 12.0f, r.t + 14.0f, r.l + 46.0f, r.t + 48.0f };
        fill_grad_round(it, 10.0f, g0, g1);
        stroke_round(it, 10.0f, Col(255, 255, 255, 0.22f), 1.0f);
        draw_icon(icon, fmt_icon_stat.Get(), it.cx(), it.cy(), Col(255, 255, 255, 0.98f));
        draw_text(label, fmt_stat_label.Get(), r.l + 56.0f, r.t + 12.0f, soft);
        const float max_w = r.r - 10.0f - (r.l + 56.0f);
        IDWriteTextFormat* vf = fmt_stat_value.Get();
        float vy = r.t + 25.0f;
        if (!vf || text_w(value, vf) > max_w) {
            vf = fmt_stat_value_small.Get();
            vy = r.t + 28.0f;
        }
        draw_text(value, vf, r.l + 56.0f, vy, ink);
    }

    void draw_earned_row(const RectF& row, const RectF& reset, int field, const std::wstring& earned_text,
                         const D2D1_COLOR_F& green_text, const D2D1_COLOR_F& soft,
                         const D2D1_COLOR_F& tile_stroke)
    {
        const D2D1_COLOR_F green = Col(52, 199, 89);
        fill_round(row, 11.0f, WithA(green, light ? 0.11f : 0.105f));
        stroke_round(row, 11.0f, WithA(green, light ? 0.24f : 0.20f), 1.0f);

        const float cy = row.cy();
        const float ix = row.l + 20.0f;
        fill_circle(ix, cy, 10.0f, WithA(green, 0.20f));
        draw_icon(kIcArrowUp, fmt_icon_tiny.Get(), ix, cy, green);
        draw_text(L"EARNED", fmt_earned_label.Get(), row.l + 36.0f, cy - 6.5f, soft);

        // Reset button (circle on hover, refresh glyph).
        const bool rhov = (hover == (field == 1 ? 3 : 4)) && !dragging;
        if (rhov) fill_circle(reset.cx(), reset.cy(), 12.0f, light ? Col(20, 22, 30, 0.07f) : Col(255, 255, 255, 0.09f));
        draw_icon(kIcReset, fmt_icon_reset.Get(), reset.cx(), reset.cy(), rhov ? green_text : WithA(soft, 0.85f));

        const float right_edge = reset.l - 4.0f;
        const float label_end = row.l + 36.0f + text_w(L"EARNED", fmt_earned_label.Get()) + 8.0f;
        const float max_w = std::max(20.0f, right_edge - label_end);
        IDWriteTextFormat* vf = fmt_earned_value.Get();
        float w = text_w(earned_text, vf);
        if (w > max_w) { vf = fmt_earned_value_small.Get(); w = text_w(earned_text, vf); }
        if (w > max_w) vf = fmt_earned_value_tiny.Get();
        draw_text_right(earned_text, vf, right_edge, cy, green_text);
    }

    void draw_field(const RectF& field, int which, const std::wstring& formatted, const wchar_t* prefix,
                    const D2D1_COLOR_F& ink, const D2D1_COLOR_F& soft, const D2D1_COLOR_F& acc)
    {
        const bool focused = edit_field == which;
        const bool hovered = hover == which && !dragging;
        const bool editing = focused;

        // Background + border.
        if (light) {
            fill_round(field, 9.0f, Col(255, 255, 255, hovered || focused ? 0.92f : 0.70f));
            if (focused) fill_round(field, 9.0f, WithA(acc, 0.08f));
        } else {
            fill_round(field, 9.0f, Col(0, 0, 0, hovered || focused ? 0.36f : 0.27f));
            if (focused) fill_round(field, 9.0f, WithA(acc, 0.13f));
        }
        if (focused) {
            stroke_round(field, 9.0f, WithA(acc, 0.95f), 1.5f);
        } else if (hovered) {
            stroke_round(field, 9.0f, light ? Col(20, 22, 30, 0.18f) : Col(255, 255, 255, 0.17f), 1.0f);
        } else {
            stroke_round(field, 9.0f, light ? Col(20, 22, 30, 0.10f) : Col(255, 255, 255, 0.075f), 1.0f);
        }

        const float cy = field.cy();
        const float pad_l = 11.0f;
        // Prefix ("$" / "Lv").
        auto play = make_layout(prefix, fmt_prefix.Get());
        const D2D1_SIZE_F ps = layout_size(play.Get());
        const float prefix_w = ps.width;
        draw_text(prefix, fmt_prefix.Get(), field.l + pad_l, cy - ps.height * 0.5f + 0.5f, soft);

        const float text_x = field.l + pad_l + prefix_w + 6.0f;
        const float text_right = field.r - 32.0f;
        const float avail = std::max(20.0f, text_right - text_x);

        std::wstring shown = editing ? edit_text : formatted;
        IDWriteTextFormat* vf = fmt_field.Get();
        if (text_w(shown, vf) > avail) vf = fmt_field_mid.Get();
        if (text_w(shown, vf) > avail) vf = fmt_field_small.Get();
        auto lay = make_layout(shown, vf);
        const D2D1_SIZE_F ts = layout_size(lay.Get());
        const float ty = cy - ts.height * 0.5f + 0.5f;

        if (editing) {
            rt->PushAxisAlignedClip(D2D1::RectF(field.l + 7.0f, field.t + 2.0f, text_right + 4.0f, field.b - 2.0f),
                                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (select_all && !shown.empty()) {
                fill_round(RectF{ text_x - 3.0f, field.t + 6.0f, text_x + ts.width + 3.0f, field.b - 6.0f },
                           5.0f, WithA(acc, 0.38f));
            }
            if (!shown.empty()) {
                ComPtr<ID2D1SolidColorBrush> br;
                if (SUCCEEDED(rt->CreateSolidColorBrush(ink, &br)))
                    rt->DrawTextLayout(D2D1::Point2F(text_x, ty), lay.Get(), br.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
            }
            if (!select_all && caret_on) {
                const std::wstring before = edit_text.substr(0, (size_t)std::min(std::max(caret, 0), (int)edit_text.size()));
                const float cw = text_w(before, vf);
                const float cx = text_x + cw;
                fill_round(RectF{ cx, field.t + 7.0f, cx + 1.7f, field.b - 7.0f }, 0.85f, light ? ConvertAccentDark(acc) : Col(255, 255, 255, 0.96f));
            }
            rt->PopAxisAlignedClip();
        } else {
            draw_text(shown, vf, text_x, ty, ink);
        }

        // Edit affordance.
        draw_icon(kIcPencil, fmt_icon_pencil.Get(), field.r - 19.0f, cy, focused ? WithA(acc, 1.0f) : WithA(soft, 0.80f));
    }

    D2D1_COLOR_F ConvertAccentDark(const D2D1_COLOR_F& acc) const
    {
        // A darker accent reads better as a caret on the light theme.
        return D2D1::ColorF(acc.r * 0.62f, acc.g * 0.62f, acc.b * 0.70f, 1.0f);
    }

    void draw_stat_card(const RectF& rc, const RectF& field, const RectF& earned_rc, const RectF& reset_rc,
                        int which, const wchar_t* label, const wchar_t* prefix, const std::wstring& formatted,
                        const std::wstring& earned_text, const wchar_t* icon, const D2D1_COLOR_F& g0,
                        const D2D1_COLOR_F& g1, const D2D1_COLOR_F& ink, const D2D1_COLOR_F& soft,
                        const D2D1_COLOR_F& tile_fill, const D2D1_COLOR_F& tile_stroke,
                        const D2D1_COLOR_F& green_text, const D2D1_COLOR_F& acc)
    {
        fill_round(rc, 16.0f, tile_fill);
        stroke_round(rc, 16.0f, tile_stroke, 1.0f);

        const RectF it{ rc.l + 13.0f, rc.t + 14.0f, rc.l + 51.0f, rc.t + 52.0f };
        fill_grad_round(it, 11.0f, g0, g1);
        stroke_round(it, 11.0f, Col(255, 255, 255, 0.22f), 1.0f);
        if (icons_ok) draw_icon(icon, fmt_icon_tile.Get(), it.cx(), it.cy(), Col(255, 255, 255, 0.98f));
        else draw_text_mid(label, fmt_card_label.Get(), it.cx(), it.cy(), Col(255, 255, 255, 0.98f));

        draw_text(label, fmt_card_label.Get(), field.l, rc.t + 11.0f, soft);
        draw_field(field, which, formatted, prefix, ink, soft, acc);
        draw_earned_row(earned_rc, reset_rc, which, earned_text, green_text, soft, tile_stroke);
    }

    void draw_tooltip(const RectF& anchor, const wchar_t* text, const D2D1_COLOR_F& ink)
    {
        (void)ink;
        const float tw = text_w(text, fmt_tooltip.Get());
        const float w = tw + 20.0f, h = 25.0f;
        float x0 = anchor.cx() - w * 0.5f;
        x0 = std::min(std::max(x0, card.l + 10.0f), card.r - 10.0f - w);
        const float y0 = anchor.t - h - 8.0f;
        const RectF tip{ x0, y0, x0 + w, y0 + h };
        fill_round(tip, 8.0f, Col(12, 13, 17, 0.98f));
        stroke_round(tip, 8.0f, Col(255, 255, 255, 0.14f), 1.0f);
        draw_text_mid(text, fmt_tooltip.Get(), tip.cx(), tip.cy(), Col(245, 246, 250, 0.97f));
    }

    void render(ULONGLONG now)
    {
        if (!rt || !mem_dc || !dib_bits) return;
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));

        const D2D1_COLOR_F white = Col(255, 255, 255);
        const D2D1_COLOR_F black = Col(0, 0, 0);
        const D2D1_COLOR_F ink = light ? Col(20, 22, 28) : Col(236, 237, 243);
        const D2D1_COLOR_F soft = light ? Col(92, 96, 110) : Col(151, 154, 168);
        const D2D1_COLOR_F green = Col(52, 199, 89);
        const D2D1_COLOR_F green_text = light ? Col(22, 150, 72) : Col(72, 220, 126);
        const D2D1_COLOR_F tile_fill = light ? Col(255, 255, 255, 0.62f) : Col(255, 255, 255, 0.045f);
        const D2D1_COLOR_F tile_stroke = light ? Col(20, 22, 30, 0.08f) : Col(255, 255, 255, 0.065f);
        const D2D1_COLOR_F acc = D2D1::ColorF(accent[0], accent[1], accent[2], 1.0f);

        // 1. Soft drop shadow (stacked translucent rounded rectangles).
        const int shadow_layers = 15;
        for (int i = shadow_layers; i >= 1; --i) {
            const float t = (float)i / (float)shadow_layers;
            const float grow = 0.8f + t * 14.5f;
            const float dy = t * 3.5f;
            const float a = (light ? 0.020f : 0.026f) * (1.0f - t * 0.72f);
            const RectF sr{ card.l - grow, card.t - grow + dy, card.r + grow, card.b + grow + dy };
            fill_round(sr, kCardRadius + grow * 0.85f, Col(0, 0, 0, a));
        }

        // 2. Card body.
        if (light) fill_grad_round(card, kCardRadius, Col(252, 252, 254, 0.975f), Col(238, 240, 246, 0.975f));
        else       fill_grad_round(card, kCardRadius, Col(36, 38, 47, 0.975f), Col(20, 21, 26, 0.975f));

        // Coloured glass glows clipped to the rounded card shape.
        {
            ComPtr<ID2D1RoundedRectangleGeometry> geo;
            if (SUCCEEDED(d2d->CreateRoundedRectangleGeometry(
                    D2D1::RoundedRect(D2D1::RectF(card.l, card.t, card.r, card.b), kCardRadius, kCardRadius), &geo))) {
                D2D1_LAYER_PARAMETERS lp{};
                lp.contentBounds = D2D1::RectF(card.l, card.t, card.r, card.b);
                lp.geometricMask = geo.Get();
                lp.maskAntialiasMode = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE;
                lp.maskTransform = D2D1::Matrix3x2F::Identity();
                lp.opacity = 1.0f;
                lp.opacityBrush = nullptr;
                rt->PushLayer(&lp, nullptr);
                fill_radial(card.l + 70.0f, card.t + 20.0f, 260.0f, 200.0f, acc, light ? 0.13f : 0.20f);
                fill_radial(card.r - 30.0f, card.b - 10.0f, 220.0f, 170.0f, green, light ? 0.035f : 0.055f);
                fill_radial(card.l + 190.0f, card.t + 250.0f, 190.0f, 200.0f, Col(255, 170, 40), light ? 0.025f : 0.035f);
                rt->PopLayer();
            } else {
                fill_radial(card.l + 70.0f, card.t + 20.0f, 260.0f, 200.0f, acc, light ? 0.10f : 0.16f);
            }
        }

        // Subtle top sheen.
        fill_round(RectF{ card.l + 26.0f, card.t + 1.0f, card.r - 26.0f, card.t + 2.2f },
                   0.6f, light ? Col(255, 255, 255, 0.85f) : Col(255, 255, 255, 0.075f));
        if (light) stroke_round(card, kCardRadius, Col(20, 22, 30, 0.10f), 1.0f);
        else stroke_grad_round(card, kCardRadius, Col(255, 255, 255, 0.17f), Col(255, 255, 255, 0.045f), 1.0f);

        // 3. Header: logo, name, live pill.
        const RectF logo_rc{ card.l + 18.0f, card.t + 18.0f, card.l + 54.0f, card.t + 54.0f };
        if (logo_bitmap) {
            rt->DrawBitmap(logo_bitmap.Get(), D2D1::RectF(logo_rc.l, logo_rc.t, logo_rc.r, logo_rc.b), 1.0f,
                           D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, nullptr);
        } else {
            fill_grad_round(logo_rc, 10.0f, Mix(acc, white, 0.24f), Mix(acc, black, 0.18f));
            draw_icon(kIcCube, fmt_icon_tile.Get(), logo_rc.cx(), logo_rc.cy(), white);
        }
        stroke_round(logo_rc, 10.0f, light ? Col(20, 22, 30, 0.08f) : Col(255, 255, 255, 0.10f), 1.0f);
        draw_text(L"Rift", fmt_title.Get(), card.l + 65.0f, card.t + 15.0f, ink);
        draw_text(L"Session overlay", fmt_sub.Get(), card.l + 65.5f, card.t + 39.0f, soft);

        // "AUTO" tag when the card values are being read from the screen.
        if (cfg && cfg->overlay_ocr && (cfg->overlay_money_w > 0 || cfg->overlay_level_w > 0)) {
            const std::wstring tag = L"AUTO";
            const float tw = text_w(tag, fmt_pill.Get());
            const float sx = card.l + 65.5f + text_w(L"Session overlay", fmt_sub.Get()) + 8.0f;
            const RectF chip{ sx, card.t + 40.0f, sx + tw + 12.0f, card.t + 55.0f };
            fill_round(chip, 7.0f, WithA(acc, 0.16f));
            stroke_round(chip, 7.0f, WithA(acc, 0.30f), 1.0f);
            draw_text(tag, fmt_pill.Get(), chip.l + 6.0f, chip.t + 1.5f,
                      light ? Mix(acc, black, 0.25f) : Mix(acc, white, 0.42f));
        }

        {
            const std::wstring pill_text = L"FARMING";
            const float tw = text_w(pill_text, fmt_pill.Get());
            const float pw = 11.0f + 7.0f + 5.0f + tw + 11.0f;
            const RectF pill{ card.r - 18.0f - pw, card.t + 23.0f, card.r - 18.0f, card.t + 49.0f };
            fill_round(pill, 13.0f, WithA(green, 0.16f));
            stroke_round(pill, 13.0f, WithA(green, 0.30f), 1.0f);
            float pulse = 0.0f;
            if (!reduce_motion) {
                const float ph = (float)((now % 1800ULL) / 1800.0);
                pulse = 0.5f + 0.5f * std::sin(ph * 6.2831853f);
            }
            if (!reduce_motion)
                fill_circle(pill.l + 14.5f, pill.cy(), 3.6f + 3.8f * pulse, WithA(green, 0.30f * (1.0f - pulse)));
            fill_circle(pill.l + 14.5f, pill.cy(), 3.6f, green);
            draw_text(pill_text, fmt_pill.Get(), pill.l + 23.0f, pill.cy() - 6.5f, green_text);
        }

        // 4. Time / Kills tiles.
        const D2D1_COLOR_F acc_light = Mix(acc, white, 0.26f);
        const D2D1_COLOR_F acc_dark = Mix(acc, black, 0.16f);
        draw_stat_tile(time_tile, kIcClock, acc_light, acc_dark, L"TIME", time_text, ink, soft, tile_fill, tile_stroke);
        draw_stat_tile(kills_tile, kIcKills, Col(255, 107, 82), Col(232, 62, 58), L"KILLS",
                       FormatThousands(kills), ink, soft, tile_fill, tile_stroke);

        // 5. Money / Level cards with editable values and earned rows.
        const D2D1_COLOR_F money_g0 = Col(72, 218, 122), money_g1 = Col(28, 170, 84);
        const D2D1_COLOR_F level_g0 = Col(255, 203, 48), level_g1 = Col(242, 136, 10);
        const std::wstring em = L"+ $" + FormatThousands(earned_money());
        const long long el = earned_level();
        const std::wstring el_text = L"+ " + FormatThousands(el) + (el == 1 ? L" level" : L" levels");
        draw_stat_card(money_card, money_field, money_earned, money_reset, 1, L"MONEY", L"$", display_money(),
                       em, kIcMoney, money_g0, money_g1, ink, soft, tile_fill, tile_stroke, green_text, acc);
        draw_stat_card(level_card, level_field, level_earned, level_reset, 2, L"LEVEL", L"Lv", display_level(),
                       el_text, kIcLevel, level_g0, level_g1, ink, soft, tile_fill, tile_stroke, green_text, acc);

        // 6. Status strip.
        {
            fill_round(status_rect, 14.0f, tile_fill);
            stroke_round(status_rect, 14.0f, tile_stroke, 1.0f);
            const float cy = status_rect.cy();
            float pulse = 0.0f;
            if (!reduce_motion) {
                const float ph = (float)(((now + 600ULL) % 1800ULL) / 1800.0);
                pulse = 0.5f + 0.5f * std::sin(ph * 6.2831853f);
            }
            if (!reduce_motion)
                fill_circle(status_rect.l + 18.0f, cy, 4.2f + 4.2f * pulse, WithA(green, 0.28f * (1.0f - pulse)));
            fill_circle(status_rect.l + 18.0f, cy, 4.2f, green);
            draw_text(L"STATUS", fmt_status_label.Get(), status_rect.l + 34.0f, status_rect.t + 7.0f, soft);
            const float max_w = status_rect.r - 12.0f - (status_rect.l + 34.0f);
            auto lay = make_layout(action_text, fmt_status.Get(), max_w, true);
            if (lay) {
                DWRITE_TEXT_METRICS tm{};
                lay->GetMetrics(&tm);
                ComPtr<ID2D1SolidColorBrush> br;
                if (SUCCEEDED(rt->CreateSolidColorBrush(ink, &br)))
                    rt->DrawTextLayout(D2D1::Point2F(status_rect.l + 34.0f, status_rect.t + 20.0f - tm.top), lay.Get(),
                                       br.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }

        // 7. Tooltips for the reset buttons (drawn last so they float on top).
        if (hover == 3 && !dragging) draw_tooltip(money_reset, L"Reset earned", ink);
        else if (hover == 4 && !dragging) draw_tooltip(level_reset, L"Reset earned", ink);

        const HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            ensure_target();
            return;
        }

        // 4b. Copy the WIC surface into the layered-window DIB and present it.
        WICRect lock_rc{ 0, 0, width_px, height_px };
        ComPtr<IWICBitmapLock> lock;
        if (FAILED(wic_target->Lock(&lock_rc, WICBitmapLockRead, &lock)) || !lock) return;
        UINT stride = 0, size = 0;
        BYTE* src = nullptr;
        if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&size, &src)) || !src) return;
        const int dst_stride = width_px * 4;
        const int copy_bytes = std::min((int)stride, dst_stride);
        BYTE* dst = (BYTE*)dib_bits;
        for (int y = 0; y < height_px; ++y)
            std::memcpy(dst + (size_t)y * dst_stride, src + (size_t)y * stride, (size_t)copy_bytes);

        BYTE alpha = 255;
        if (!reduce_motion && appear < 1.0f) {
            const float e = appear * appear * (3.0f - 2.0f * appear);
            alpha = (BYTE)std::min(255.0f, std::max(0.0f, e * 255.0f + 0.5f));
        }
        HDC screen = GetDC(nullptr);
        POINT dst_pt{ win_x, win_y };
        SIZE sz{ width_px, height_px };
        POINT src_pt{ 0, 0 };
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA };
        UpdateLayeredWindow(hwnd, screen, &dst_pt, &sz, mem_dc, &src_pt, 0, &blend, ULW_ALPHA);
        if (screen) ReleaseDC(nullptr, screen);

        if (pending_show) {
            pending_show = false;
            SetWindowPos(hwnd, HWND_TOPMOST, win_x, win_y, width_px, height_px,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    // ---- window procedure ----
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = reinterpret_cast<Impl*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd = hwnd;
        } else {
            self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_NCHITTEST: {
            if (self->dragging) return HTCLIENT;
            const int sx = GET_X_LPARAM(lParam), sy = GET_Y_LPARAM(lParam);
            const float x = (sx - self->win_x) / self->scale;
            const float y = (sy - self->win_y) / self->scale;
            return InRoundRect(self->card, kCardRadius, x, y) ? HTCLIENT : HTTRANSPARENT;
        }
        case WM_MOUSEACTIVATE: {
            HWND fg = GetForegroundWindow();
            if (fg && fg != hwnd) self->return_hwnd = fg;
            return MA_ACTIVATE;
        }
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                if (self->dragging) SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
                else self->update_cursor();
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE:
            self->on_mouse_move(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSELEAVE:
            self->tracking_leave = false;
            if (!self->dragging && self->hover != 0) { self->hover = 0; self->dirty = true; }
            return 0;
        case WM_LBUTTONDOWN:
            self->on_lbutton_down(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_LBUTTONUP:
            self->on_lbutton_up();
            return 0;
        case WM_CAPTURECHANGED:
            if (self->dragging) self->on_lbutton_up();
            return 0;
        case WM_KEYDOWN:
            self->on_key_down(wParam);
            return 0;
        case WM_CHAR:
            self->on_char(wParam);
            return 0;
        case WM_PASTE:
            self->paste_clipboard();
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                if (self->edit_field != 0) self->commit_edit(false);
                self->return_hwnd = nullptr;
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            self->hwnd = nullptr;
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

// ---------------------------------------------------------------------------

SessionOverlay::SessionOverlay() : impl_(new Impl()) {}
SessionOverlay::~SessionOverlay() { destroy(); delete impl_; impl_ = nullptr; }

bool SessionOverlay::create(HINSTANCE inst, af::Config* cfg, const Fonts& fonts,
                            const std::wstring& icon_font_path, const std::wstring& logo_path)
{
    impl_->cfg = cfg;
    if (!impl_->ensure_com()) return false;
    impl_->load_custom_fonts(fonts, icon_font_path);
    if (!impl_->create_formats()) return false;
    impl_->load_logo(logo_path);
    impl_->compute_layout();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = &Impl::WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"RiftSessionOverlay";
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    impl_->dpi = QueryDpi(nullptr);
    impl_->scale = impl_->dpi / 96.0f;
    impl_->width_px = (int)std::ceil(kWinW * impl_->scale);
    impl_->height_px = (int)std::ceil(kWinH * impl_->scale);
    impl_->win_x = GetSystemMetrics(SM_CXSCREEN) - impl_->width_px;
    impl_->win_y = 0;
    impl_->hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                                  wc.lpszClassName, L"Rift Session Overlay", WS_POPUP,
                                  impl_->win_x, impl_->win_y, impl_->width_px, impl_->height_px,
                                  nullptr, nullptr, inst, impl_);
    if (!impl_->hwnd) return false;
    return impl_->ensure_target();
}

void SessionOverlay::destroy()
{
    if (!impl_) return;
    if (impl_->hwnd) {
        impl_->edit_field = 0;
        DestroyWindow(impl_->hwnd);
        impl_->hwnd = nullptr;
    }
    impl_->release_target();
    impl_->logo_wic.Reset();
    impl_->fmt_title.Reset();
    impl_->d2d.Reset();
    impl_->dwrite.Reset();
    impl_->inter_collection.Reset();
    impl_->icon_collection.Reset();
    impl_->icon_family = nullptr;
    impl_->wic.Reset();
}

void SessionOverlay::update(const Frame& frame)
{
    if (impl_) impl_->update(frame);
}

void SessionOverlay::set_detected(bool money_ok, long long money, bool level_ok, int level)
{
    if (impl_) impl_->set_detected(money_ok, money, level_ok, level);
}
