#include "region_picker.h"

#include "core/config.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClassName[] = L"RiftRegionPicker";

struct RectF {
    float l = 0, t = 0, r = 0, b = 0;
    float w() const { return r - l; }
    float h() const { return b - t; }
    float cx() const { return (l + r) * 0.5f; }
    float cy() const { return (t + b) * 0.5f; }
    bool contains(float x, float y) const { return x >= l && x <= r && y >= t && y <= b; }
};

inline D2D1_COLOR_F Col(float r, float g, float b, float a = 1.0f)
{
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}
inline D2D1_COLOR_F WithA(const D2D1_COLOR_F& c, float a) { return D2D1::ColorF(c.r, c.g, c.b, a); }
inline D2D1_COLOR_F Mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t)
{
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
                        a.a + (b.a - a.a) * t);
}

std::wstring Wide(const char* s)
{
    if (!s || !*s) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out((size_t)n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
    return out;
}

} // namespace

// ---------------------------------------------------------------------------

struct RegionPicker::Impl {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    bool open_ = false;
    bool saved = false;
    bool cancelled = false;
    int vx = 0, vy = 0, vw = 0, vh = 0;
    RECT money{}, level{};

    // Drag state.
    int drag_box = 0;      // 1 money, 2 level
    int drag_handle = 0;   // 0 move, 1 TL, 2 T, 3 TR, 4 R, 5 BR, 6 B, 7 BL, 8 L
    int drag_dx = 0, drag_dy = 0;
    RECT drag_start{};
    POINT drag_origin{};
    bool drag_moved = false;
    bool tracking = false;
    int hover_box = 0;
    int hover_handle = 0;
    int pressed_button = 0; // 1 save, 2 cancel
    int hover_button = 0;

    D2D1_COLOR_F accent = Col(10, 132, 255);

    // Direct2D / WIC / layered-window resources.
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> target;
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<IDWriteTextFormat> fmt_title, fmt_hint, fmt_label, fmt_btn;
    HDC mem_dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ old_bmp = nullptr;
    void* dib_bits = nullptr;
    int width_px = 0, height_px = 0;

    // ---- setup ----
    bool ensure_com()
    {
        if (!d2d && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                             nullptr, (void**)d2d.GetAddressOf())))
            return false;
        if (!dwrite) {
            ComPtr<IDWriteFactory> base;
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           (IUnknown**)base.GetAddressOf())))
                return false;
            dwrite = base;
        }
        if (!wic && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                            IID_PPV_ARGS(&wic))))
            return false;
        if (!fmt_title && dwrite) {
            auto mk = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float size,
                          ComPtr<IDWriteTextFormat>& out) {
                if (FAILED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                    DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &out)))
                    return false;
                out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                return true;
            };
            bool ok = true;
            ok &= mk(L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 17.0f, fmt_title);
            ok &= mk(L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, 12.5f, fmt_hint);
            ok &= mk(L"Segoe UI", DWRITE_FONT_WEIGHT_BOLD, 10.5f, fmt_label);
            ok &= mk(L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.5f, fmt_btn);
            if (!ok) return false;
        }
        return d2d && dwrite && wic && fmt_title;
    }

    void release_target()
    {
        rt.Reset();
        target.Reset();
        if (mem_dc) {
            if (old_bmp) SelectObject(mem_dc, old_bmp);
            if (dib) DeleteObject(dib);
            DeleteDC(mem_dc);
        }
        mem_dc = nullptr;
        dib = nullptr;
        old_bmp = nullptr;
        dib_bits = nullptr;
        width_px = height_px = 0;
    }

    bool ensure_target(int w, int h)
    {
        if (w <= 0 || h <= 0) return false;
        if (!ensure_com()) return false;
        if (rt && w == width_px && h == height_px) return true;
        release_target();
        if (FAILED(wic->CreateBitmap((UINT)w, (UINT)h, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, &target)))
            return false;
        const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
        if (FAILED(d2d->CreateWicBitmapRenderTarget(target.Get(), props, &rt)) || !rt) return false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        HDC screen = GetDC(nullptr);
        mem_dc = CreateCompatibleDC(screen);
        if (screen) ReleaseDC(nullptr, screen);
        if (!mem_dc) { release_target(); return false; }
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) { release_target(); return false; }
        old_bmp = SelectObject(mem_dc, dib);
        dib_bits = bits;
        width_px = w;
        height_px = h;
        return true;
    }

    // ---- drawing helpers ----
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
    float text_w(const std::wstring& s, IDWriteTextFormat* fmt) const
    {
        if (!dwrite || !fmt || s.empty()) return 0.0f;
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(dwrite->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt, 10000.0f, 100.0f, &lay)))
            return 0.0f;
        DWRITE_TEXT_METRICS tm{};
        lay->GetMetrics(&tm);
        return tm.widthIncludingTrailingWhitespace;
    }
    void draw_text(const std::wstring& s, IDWriteTextFormat* fmt, float x, float y, const D2D1_COLOR_F& c)
    {
        if (!dwrite || !fmt || s.empty()) return;
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(dwrite->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt, 10000.0f, 100.0f, &lay)))
            return;
        ComPtr<ID2D1SolidColorBrush> br;
        if (SUCCEEDED(rt->CreateSolidColorBrush(c, &br)))
            rt->DrawTextLayout(D2D1::Point2F(x, y), lay.Get(), br.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
    }

    // ---- layout ----
    RectF local_rect(const RECT& r) const
    {
        return RectF{ (float)r.left, (float)r.top, (float)r.right, (float)r.bottom };
    }
    RectF toolbar_rect() const
    {
        float w = std::min(720.0f, (float)vw - 24.0f);
        if (w < 360.0f) w = (float)vw - 8.0f;
        const float h = 78.0f;
        const float x = ((float)vw - w) * 0.5f;
        return RectF{ x, 20.0f, x + w, 20.0f + h };
    }
    RectF button_rect(int which) const
    {
        const RectF tb = toolbar_rect();
        const float bw = 92.0f, bh = 36.0f;
        const float by = tb.t + (tb.h() - bh) * 0.5f;
        if (which == 1) return RectF{ tb.r - 24.0f - bw, by, tb.r - 24.0f, by + bh };
        return RectF{ tb.r - 24.0f - bw - 10.0f - bw, by, tb.r - 24.0f - bw - 10.0f, by + bh };
    }

    // ---- hit testing / drag ----
    static bool valid_rect(const RECT& r) { return r.right - r.left >= 8 && r.bottom - r.top >= 8; }

    void clamp_rect(RECT& r) const
    {
        int w = std::min(std::max((int)(r.right - r.left), 60), std::max(60, vw));
        int h = std::min(std::max((int)(r.bottom - r.top), 24), std::max(24, vh));
        int l = std::min(std::max((int)r.left, 0), std::max(0, vw - w));
        int t = std::min(std::max((int)r.top, 0), std::max(0, vh - h));
        r.left = l; r.top = t; r.right = l + w; r.bottom = t + h;
    }

    int hit_handle(const RECT& r, int x, int y) const
    {
        if (!valid_rect(r)) return 0;
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        struct H { int id, hx, hy; };
        const H hs[8] = {
            { 1, r.left, r.top }, { 2, cx, r.top }, { 3, r.right, r.top }, { 4, r.right, cy },
            { 5, r.right, r.bottom }, { 6, cx, r.bottom }, { 7, r.left, r.bottom }, { 8, r.left, cy },
        };
        int best = 0, best_d = 11 * 11;
        for (const H& h : hs) {
            const int dx = x - h.hx, dy = y - h.hy;
            const int d = dx * dx + dy * dy;
            if (d <= best_d) { best_d = d; best = h.id; }
        }
        return best;
    }

    int hit_box(int x, int y) const
    {
        // Handles win over the interior so edges stay easy to grab.
        for (int pass = 0; pass < 2; ++pass) {
            const RECT& r = pass == 0 ? money : level;
            if (!valid_rect(r)) continue;
            if (hit_handle(r, x, y)) return pass + 1;
        }
        for (int pass = 0; pass < 2; ++pass) {
            const RECT& r = pass == 0 ? money : level;
            if (valid_rect(r) && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
                return pass + 1;
        }
        return 0;
    }

    int hit_button(int x, int y) const
    {
        if (button_rect(1).contains((float)x, (float)y)) return 1;
        if (button_rect(2).contains((float)x, (float)y)) return 2;
        return 0;
    }

    void apply_drag(int x, int y, bool modify)
    {
        RECT& r = drag_box == 1 ? money : level;
        if (drag_handle == 0) {
            const int w = drag_start.right - drag_start.left;
            const int h = drag_start.bottom - drag_start.top;
            int l = x - drag_dx;
            int t = y - drag_dy;
            l = std::min(std::max(l, 0), std::max(0, vw - w));
            t = std::min(std::max(t, 0), std::max(0, vh - h));
            r.left = l; r.right = l + w;
            r.top = t; r.bottom = t + h;
            return;
        }
        int l = drag_start.left, t = drag_start.top, rt2 = drag_start.right, b = drag_start.bottom;
        const int min_w = 60, min_h = 24;
        switch (drag_handle) {
        case 1: l = x; t = y; break;
        case 2: t = y; break;
        case 3: rt2 = x; t = y; break;
        case 4: rt2 = x; break;
        case 5: rt2 = x; b = y; break;
        case 6: b = y; break;
        case 7: l = x; b = y; break;
        case 8: l = x; break;
        default: break;
        }
        if (l < 0) l = 0;
        if (t < 0) t = 0;
        if (rt2 > vw) rt2 = vw;
        if (b > vh) b = vh;
        if (rt2 - l < min_w) {
            if (drag_handle == 1 || drag_handle == 7 || drag_handle == 8) l = rt2 - min_w;
            else rt2 = l + min_w;
            if (l < 0) { l = 0; rt2 = min_w; }
            if (rt2 > vw) { rt2 = vw; l = vw - min_w; }
        }
        if (b - t < min_h) {
            if (drag_handle == 1 || drag_handle == 2 || drag_handle == 3) t = b - min_h;
            else b = t + min_h;
            if (t < 0) { t = 0; b = min_h; }
            if (b > vh) { b = vh; t = vh - min_h; }
        }
        r.left = l; r.top = t; r.right = rt2; r.bottom = b;
    }

    void update_hover(int x, int y)
    {
        int hb = 0, hh = 0, bt = 0;
        if (drag_box) {
            hb = drag_box;
            hh = drag_handle;
        } else {
            const int b = hit_button(x, y);
            if (b) bt = b;
            else hb = hit_box(x, y);
            if (hb) hh = hit_handle(hb == 1 ? money : level, x, y);
        }
        if (hb != hover_box || hh != hover_handle || bt != hover_button) {
            hover_box = hb;
            hover_handle = hh;
            hover_button = bt;
            paint();
        }
    }

    void update_cursor()
    {
        if (drag_box || hover_box) {
            const int h = drag_box ? drag_handle : hover_handle;
            LPCTSTR cur = IDC_SIZEALL;
            switch (h) {
            case 1: case 5: cur = IDC_SIZENWSE; break;
            case 3: case 7: cur = IDC_SIZENESW; break;
            case 2: case 6: cur = IDC_SIZENS; break;
            case 4: case 8: cur = IDC_SIZEWE; break;
            default: cur = IDC_SIZEALL; break;
            }
            SetCursor(LoadCursor(nullptr, cur));
        } else if (hover_button || pressed_button) {
            SetCursor(LoadCursor(nullptr, IDC_HAND));
        } else {
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
        }
    }

    // ---- open/save/cancel ----
    void finish(bool save)
    {
        if (!open_) return;
        if (drag_box) {
            drag_box = 0;
            if (GetCapture() == hwnd) ReleaseCapture();
        }
        pressed_button = 0;
        open_ = false;
        saved = save;
        cancelled = !save;
        hover_box = hover_handle = hover_button = 0;
        tracking = false;
        if (hwnd) ShowWindow(hwnd, SW_HIDE);
        if (owner && IsWindow(owner)) SetForegroundWindow(owner);
    }

    bool open(HWND owner, af::Config* cfg, const float acc[3])
    {
        if (open_) return true;
        this->owner = owner;
        if (acc) accent = D2D1::ColorF(acc[0], acc[1], acc[2], 1.0f);

        vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw <= 0 || vh <= 0) {
            vx = vy = 0;
            vw = GetSystemMetrics(SM_CXSCREEN);
            vh = GetSystemMetrics(SM_CYSCREEN);
        }
        if (vw <= 0 || vh <= 0) return false;

        if (!hwnd) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_DBLCLKS;
            wc.lpfnWndProc = &Impl::WndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            wc.lpszClassName = kClassName;
            if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
            hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                                   kClassName, L"Rift Overlay Regions", WS_POPUP,
                                   vx, vy, vw, vh, nullptr, nullptr, wc.hInstance, this);
            if (!hwnd) return false;
        }
        if (!ensure_target(vw, vh)) return false;

        // Rects are stored in screen pixels; inside the picker they are local.
        auto load_rect = [&](const RECT& def, int x, int y, int w, int h) {
            RECT r{};
            if (w >= 8 && h >= 8) {
                r.left = x - vx; r.top = y - vy; r.right = r.left + w; r.bottom = r.top + h;
            } else {
                r = def;
            }
            clamp_rect(r);
            return r;
        };
        RECT wa{ 0, 0, vw, vh };
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        const int wb = wa.bottom - vy;
        const int wl = wa.left - vx;
        const RECT def_money{ wl + 8, wb - 284, wl + 8 + 300, wb - 284 + 52 };
        const RECT def_level{ wl + 8, wb - 230, wl + 8 + 200, wb - 230 + 52 };
        money = load_rect(def_money, cfg ? cfg->overlay_money_x : 0, cfg ? cfg->overlay_money_y : 0,
                          cfg ? cfg->overlay_money_w : 0, cfg ? cfg->overlay_money_h : 0);
        level = load_rect(def_level, cfg ? cfg->overlay_level_x : 0, cfg ? cfg->overlay_level_y : 0,
                          cfg ? cfg->overlay_level_w : 0, cfg ? cfg->overlay_level_h : 0);

        drag_box = 0;
        drag_handle = 0;
        drag_dx = drag_dy = 0;
        drag_moved = false;
        tracking = false;
        hover_box = hover_handle = hover_button = 0;
        pressed_button = 0;
        saved = cancelled = false;
        open_ = true;

        SetWindowPos(hwnd, HWND_TOPMOST, vx, vy, vw, vh, SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        paint();
        return true;
    }

    // ---- painting ----
    void fill_dim(const RECT& a, const RECT& b, bool has_a, bool has_b)
    {
        ComPtr<ID2D1SolidColorBrush> br;
        if (FAILED(rt->CreateSolidColorBrush(Col(5, 7, 12, 0.60f), &br))) return;
        if (!has_a && !has_b) {
            rt->FillRectangle(D2D1::RectF(0, 0, (float)vw, (float)vh), br.Get());
            return;
        }
        std::vector<int> xs = { 0, vw }, ys = { 0, vh };
        auto addx = [&](const RECT& r) { xs.push_back(std::min(std::max((int)r.left, 0), vw)); xs.push_back(std::min(std::max((int)r.right, 0), vw)); };
        auto addy = [&](const RECT& r) { ys.push_back(std::min(std::max((int)r.top, 0), vh)); ys.push_back(std::min(std::max((int)r.bottom, 0), vh)); };
        if (has_a) { addx(a); addy(a); }
        if (has_b) { addx(b); addy(b); }
        std::sort(xs.begin(), xs.end());
        xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
        std::sort(ys.begin(), ys.end());
        ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
        for (size_t yi = 0; yi + 1 < ys.size(); ++yi) {
            const int y0 = ys[yi], y1 = ys[yi + 1];
            if (y1 <= y0) continue;
            const float cy = (float)(y0 + y1) * 0.5f;
            for (size_t xi = 0; xi + 1 < xs.size(); ++xi) {
                const int x0 = xs[xi], x1 = xs[xi + 1];
                if (x1 <= x0) continue;
                const float cx = (float)(x0 + x1) * 0.5f;
                const bool in_a = has_a && cx > a.left && cx < a.right && cy > a.top && cy < a.bottom;
                const bool in_b = has_b && cx > b.left && cx < b.right && cy > b.top && cy < b.bottom;
                if (!in_a && !in_b)
                    rt->FillRectangle(D2D1::RectF((float)x0, (float)y0, (float)x1, (float)y1), br.Get());
            }
        }
    }

    void draw_box(int which)
    {
        const RECT& r = which == 1 ? money : level;
        if (!valid_rect(r)) return;
        const RectF rc = local_rect(r);
        const D2D1_COLOR_F col = which == 1 ? Col(52, 199, 89) : Col(255, 203, 48);
        const bool active = drag_box == which;
        const bool hovered = hover_box == which && !drag_box;
        const D2D1_COLOR_F ink = Col(236, 237, 243);
        const D2D1_COLOR_F soft = Col(160, 164, 178);

        // Layered windows let mouse input pass through pixels whose alpha is 0.
        // Give the clear interior the smallest non-zero alpha so the box can be
        // grabbed anywhere while the game still shows through unmodified.
        fill_round(rc, 5.0f, Col(0, 0, 0, 1.0f / 255.0f));

        // Soft outer glow, then the solid border.
        stroke_round(RectF{ rc.l - 2.0f, rc.t - 2.0f, rc.r + 2.0f, rc.b + 2.0f }, 8.0f,
                     WithA(col, active ? 0.30f : 0.18f), 5.0f);
        stroke_round(rc, 5.0f, WithA(col, active ? 1.0f : (hovered ? 0.95f : 0.85f)), 2.0f);

        // Handles (corners + edge midpoints).
        const float cx = rc.cx(), cy = rc.cy();
        const float hs[8][2] = {
            { rc.l, rc.t }, { cx, rc.t }, { rc.r, rc.t }, { rc.r, cy },
            { rc.r, rc.b }, { cx, rc.b }, { rc.l, rc.b }, { rc.l, cy },
        };
        for (int i = 0; i < 8; ++i) {
            const bool hh = (hover_handle == i + 1 && hover_box == which) ||
                            (drag_box == which && drag_handle == i + 1);
            const float s = hh ? 5.5f : 4.5f;
            const RectF hr{ hs[i][0] - s, hs[i][1] - s, hs[i][0] + s, hs[i][1] + s };
            fill_round(hr, 2.5f, hh ? col : Col(250, 251, 253));
            stroke_round(hr, 2.5f, hh ? Col(255, 255, 255) : WithA(col, 0.9f), 1.5f);
        }

        // Label chip above the box (inside when there is no room above).
        const std::wstring label = which == 1 ? L"MONEY" : L"LEVEL";
        const int w = r.right - r.left, h = r.bottom - r.top;
        wchar_t sz[64];
        std::swprintf(sz, 64, L"%d x %d", w, h);
        const std::wstring size_txt = sz;
        const float lw = text_w(label, fmt_label.Get());
        const float sw = text_w(size_txt, fmt_hint.Get());
        const float chip_w = 10.0f + lw + 8.0f + sw + 10.0f;
        float chx = rc.l;
        float chy = rc.t - 30.0f;
        if (chy < 4.0f) chy = rc.t + 8.0f;
        if (chx + chip_w > (float)vw - 4.0f) chx = (float)vw - 4.0f - chip_w;
        if (chx < 4.0f) chx = 4.0f;
        const RectF chip{ chx, chy, chx + chip_w, chy + 24.0f };
        fill_round(chip, 8.0f, Col(14, 16, 22, 0.92f));
        stroke_round(chip, 8.0f, WithA(col, 0.55f), 1.0f);
        draw_text(label, fmt_label.Get(), chip.l + 10.0f, chip.t + 5.5f, col);
        draw_text(size_txt, fmt_hint.Get(), chip.l + 10.0f + lw + 8.0f, chip.t + 3.5f, soft);
    }

    void draw_toolbar()
    {
        const RectF tb = toolbar_rect();
        const D2D1_COLOR_F ink = Col(236, 237, 243);
        const D2D1_COLOR_F soft = Col(160, 164, 178);

        // Soft shadow.
        for (int i = 10; i >= 1; --i) {
            const float t = (float)i / 10.0f;
            const float grow = 1.0f + t * 9.0f;
            fill_round(RectF{ tb.l - grow, tb.t - grow + t * 3.0f, tb.r + grow, tb.b + grow + t * 3.0f },
                       18.0f + grow * 0.8f, Col(0, 0, 0, 0.030f * (1.0f - t * 0.7f)));
        }
        fill_round(tb, 18.0f, Col(22, 24, 32, 0.94f));
        stroke_round(tb, 18.0f, Col(255, 255, 255, 0.13f), 1.0f);

        draw_text(L"Overlay capture regions", fmt_title.Get(), tb.l + 24.0f, tb.t + 13.0f, ink);
        draw_text(L"Drag the boxes over the money and level text.  Enter saves, Esc cancels.",
                  fmt_hint.Get(), tb.l + 24.0f, tb.t + 44.0f, soft);

        // Save (primary) and Cancel.
        auto draw_btn = [&](int which, const wchar_t* label, bool primary) {
            const RectF b = button_rect(which);
            const bool hot = (pressed_button == which) || (hover_button == which && !pressed_button);
            D2D1_COLOR_F fill = primary ? accent : Col(255, 255, 255, 0.07f);
            if (hot) fill = primary ? Mix(accent, Col(255, 255, 255), 0.16f) : Col(255, 255, 255, 0.14f);
            fill_round(b, 11.0f, fill);
            if (!primary) stroke_round(b, 11.0f, Col(255, 255, 255, 0.14f), 1.0f);
            const float tw = text_w(label, fmt_btn.Get());
            const D2D1_COLOR_F tc = primary ? Col(255, 255, 255) : ink;
            draw_text(label, fmt_btn.Get(), b.cx() - tw * 0.5f, b.t + 8.0f, tc);
        };
        draw_btn(2, L"Cancel", false);
        draw_btn(1, L"Save", true);
    }

    void paint()
    {
        if (!open_ || !hwnd) return;
        if (!ensure_target(vw, vh)) return;
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));

        fill_dim(money, level, valid_rect(money), valid_rect(level));
        draw_box(1);
        draw_box(2);
        draw_toolbar();

        const HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            release_target();
            return;
        }
        if (FAILED(hr)) return;

        WICRect lock_rc{ 0, 0, width_px, height_px };
        ComPtr<IWICBitmapLock> lock;
        if (FAILED(target->Lock(&lock_rc, WICBitmapLockRead, &lock)) || !lock) return;
        UINT stride = 0, size = 0;
        BYTE* src = nullptr;
        if (FAILED(lock->GetStride(&stride)) || FAILED(lock->GetDataPointer(&size, &src)) || !src) return;
        const int dst_stride = width_px * 4;
        const int copy_bytes = std::min((int)stride, dst_stride);
        BYTE* dst = (BYTE*)dib_bits;
        for (int y = 0; y < height_px; ++y)
            std::memcpy(dst + (size_t)y * dst_stride, src + (size_t)y * stride, (size_t)copy_bytes);

        HDC screen = GetDC(nullptr);
        POINT dst_pt{ vx, vy };
        SIZE sz{ width_px, height_px };
        POINT src_pt{ 0, 0 };
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(hwnd, screen, &dst_pt, &sz, mem_dc, &src_pt, 0, &blend, ULW_ALPHA);
        if (screen) ReleaseDC(nullptr, screen);
    }

    // ---- messages ----
    void on_mouse_move(int x, int y)
    {
        if (!tracking) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            tracking = true;
        }
        if (drag_box) {
            if (std::abs(x - drag_origin.x) > 1 || std::abs(y - drag_origin.y) > 1) drag_moved = true;
            apply_drag(x, y, true);
            paint();
            return;
        }
        update_hover(x, y);
        update_cursor();
    }

    void on_lbutton_down(int x, int y)
    {
        const int bt = hit_button(x, y);
        if (bt) {
            pressed_button = bt;
            SetCapture(hwnd);
            paint();
            return;
        }
        const int box = hit_box(x, y);
        if (box) {
            RECT& r = box == 1 ? money : level;
            drag_box = box;
            drag_handle = hit_handle(r, x, y);
            drag_start = r;
            drag_origin = POINT{ x, y };
            drag_dx = x - r.left;
            drag_dy = y - r.top;
            drag_moved = false;
            hover_box = box;
            hover_handle = drag_handle;
            hover_button = 0;
            SetCapture(hwnd);
            update_cursor();
            paint();
        }
    }

    void on_lbutton_up()
    {
        if (pressed_button) {
            const int bt = pressed_button;
            pressed_button = 0;
            POINT pt{};
            GetCursorPos(&pt);
            const int over = hit_button(pt.x - vx, pt.y - vy);
            if (GetCapture() == hwnd) ReleaseCapture();
            if (over == bt) {
                finish(bt == 1);
                return;
            }
            update_hover(pt.x - vx, pt.y - vy);
            paint();
            return;
        }
        if (drag_box) {
            drag_box = 0;
            drag_handle = 0;
            if (GetCapture() == hwnd) ReleaseCapture();
            hover_box = 0;
            hover_handle = 0;
            paint();
        }
    }

    void on_key_down(WPARAM vk)
    {
        if (vk == VK_ESCAPE) finish(false);
        else if (vk == VK_RETURN) finish(true);
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = reinterpret_cast<Impl*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self) self->hwnd = hwnd;
        } else {
            self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                self->update_cursor();
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE:
            self->on_mouse_move(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSELEAVE:
            self->tracking = false;
            if (!self->drag_box && (self->hover_box || self->hover_handle || self->hover_button)) {
                self->hover_box = self->hover_handle = self->hover_button = 0;
                self->paint();
            }
            return 0;
        case WM_LBUTTONDOWN:
            self->on_lbutton_down(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_LBUTTONUP:
            self->on_lbutton_up();
            return 0;
        case WM_CAPTURECHANGED:
            if (self->drag_box || self->pressed_button) {
                self->drag_box = 0;
                self->drag_handle = 0;
                self->pressed_button = 0;
                self->paint();
            }
            return 0;
        case WM_KEYDOWN:
            self->on_key_down(wParam);
            return 0;
        case WM_DPICHANGED:
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            self->paint();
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

RegionPicker::RegionPicker() : impl_(new Impl()) {}
RegionPicker::~RegionPicker()
{
    if (impl_) {
        if (impl_->hwnd) {
            DestroyWindow(impl_->hwnd);
            impl_->hwnd = nullptr;
        }
        impl_->release_target();
        impl_->fmt_title.Reset();
        impl_->fmt_hint.Reset();
        impl_->fmt_label.Reset();
        impl_->fmt_btn.Reset();
        impl_->d2d.Reset();
        impl_->dwrite.Reset();
        impl_->wic.Reset();
        delete impl_;
        impl_ = nullptr;
    }
}

bool RegionPicker::open(HWND owner, af::Config* cfg, const float accent[3])
{
    return impl_ && impl_->open(owner, cfg, accent);
}

void RegionPicker::close()
{
    if (impl_ && impl_->open_) impl_->finish(false);
}

bool RegionPicker::is_open() const { return impl_ && impl_->open_; }

int RegionPicker::poll(af::Config* cfg)
{
    if (!impl_ || impl_->open_) return 0;
    if (impl_->saved) {
        impl_->saved = false;
        if (cfg) {
            cfg->overlay_money_x = impl_->money.left + impl_->vx;
            cfg->overlay_money_y = impl_->money.top + impl_->vy;
            cfg->overlay_money_w = impl_->money.right - impl_->money.left;
            cfg->overlay_money_h = impl_->money.bottom - impl_->money.top;
            cfg->overlay_level_x = impl_->level.left + impl_->vx;
            cfg->overlay_level_y = impl_->level.top + impl_->vy;
            cfg->overlay_level_w = impl_->level.right - impl_->level.left;
            cfg->overlay_level_h = impl_->level.bottom - impl_->level.top;
            cfg->save();
        }
        return 1;
    }
    if (impl_->cancelled) {
        impl_->cancelled = false;
        return -1;
    }
    return 0;
}
