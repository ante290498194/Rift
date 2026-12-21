#include "core/screen_ocr.h"

#include <windows.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#pragma comment(lib, "WindowsApp.lib")

namespace af {
namespace {

namespace W = winrt::Windows;

using OcrEngine = W::Media::Ocr::OcrEngine;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

std::string to_utf8(const wchar_t* s)
{
    if (!s || !*s) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out((size_t)n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n, nullptr, nullptr);
    return out;
}

float median(std::vector<int> v)
{
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 ? (float)v[n / 2] : 0.5f * (float)(v[n / 2 - 1] + v[n / 2]);
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

std::string digits_of(const std::string& s)
{
    std::string out;
    for (char c : s)
        if (is_digit(c)) out.push_back(c);
    return out;
}

size_t find_ci(const std::string& hay, const std::string& needle)
{
    if (needle.empty() || hay.size() < needle.size()) return std::string::npos;
    auto lower = [](char c) { return (char)tolower((unsigned char)c); };
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        size_t j = 0;
        while (j < needle.size() && lower(hay[i + j]) == lower(needle[j])) ++j;
        if (j == needle.size()) return i;
    }
    return std::string::npos;
}

// Splits a text into runs of digits ("Lv 2820 | 15045" -> 2820, 15045).
std::vector<std::string> digit_runs(const std::string& s)
{
    std::vector<std::string> runs;
    std::string cur;
    for (char c : s) {
        if (is_digit(c)) {
            cur.push_back(c);
        } else if (!cur.empty()) {
            runs.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) runs.push_back(cur);
    return runs;
}

// ---------------------------------------------------------------------------
// Screen capture
// ---------------------------------------------------------------------------

bool capture_region(const ScreenOcr::Region& r, std::vector<uint8_t>& px, int& w, int& h)
{
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const int x0 = std::max(r.x, vx);
    const int y0 = std::max(r.y, vy);
    const int x1 = std::min(r.x + r.w, vx + vw);
    const int y1 = std::min(r.y + r.h, vy + vh);
    w = x1 - x0;
    h = y1 - y0;
    if (w < 8 || h < 8) return false;

    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    HDC mem = CreateCompatibleDC(screen);
    if (!mem) { ReleaseDC(nullptr, screen); return false; }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        return false;
    }
    HGDIOBJ old = SelectObject(mem, dib);
    // Plain SRCCOPY leaves out layered windows (our own overlay), so a card
    // sitting on top of the capture region does not leak into the OCR image.
    const BOOL ok = BitBlt(mem, 0, 0, w, h, screen, x0, y0, SRCCOPY);
    if (ok) {
        const size_t bytes = (size_t)w * h * 4;
        px.assign((const uint8_t*)bits, (const uint8_t*)bits + bytes);
        for (size_t i = 3; i < bytes; i += 4) px[i] = 255; // opaque
    }
    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok != FALSE;
}

// ---------------------------------------------------------------------------
// Text-colour extraction (validated against real Blox Fruits HUD crops)
// ---------------------------------------------------------------------------

struct Comp {
    int id = 0, l = 0, t = 0, r = 0, b = 0, area = 0;
};

struct MaskInfo {
    int w = 0, h = 0;
    std::vector<uint8_t> mask;
    std::vector<int> label;
    std::vector<Comp> comps;
    std::vector<int> kept; // component ids (1-based) of the winning line
    float glyph_h = 0.0f;
};

int label_components(const std::vector<uint8_t>& mask, int w, int h,
                     std::vector<int>& label, std::vector<Comp>& comps)
{
    label.assign((size_t)w * h, 0);
    std::vector<int> stack;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t start = (size_t)y * w + x;
            if (!mask[start] || label[start]) continue;
            const int id = (int)comps.size() + 1;
            Comp c;
            c.id = id;
            c.l = c.r = x;
            c.t = c.b = y;
            c.area = 0;
            stack.clear();
            stack.push_back((int)start);
            label[start] = id;
            while (!stack.empty()) {
                const int cur = stack.back();
                stack.pop_back();
                const int cx = cur % w;
                const int cy = cur / w;
                c.l = std::min(c.l, cx);
                c.r = std::max(c.r, cx);
                c.t = std::min(c.t, cy);
                c.b = std::max(c.b, cy);
                ++c.area;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (!dx && !dy) continue;
                        const int nx = cx + dx;
                        const int ny = cy + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        const size_t idx = (size_t)ny * w + nx;
                        if (mask[idx] && !label[idx]) {
                            label[idx] = id;
                            stack.push_back((int)idx);
                        }
                    }
                }
            }
            comps.push_back(c);
        }
    }
    return (int)comps.size();
}

void extract_mask(const uint8_t* px, int w, int h, int mode, MaskInfo& mi)
{
    mi = MaskInfo{};
    mi.w = w;
    mi.h = h;
    mi.mask.assign((size_t)w * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = px + ((size_t)y * w + x) * 4;
            const int b = p[0], g = p[1], r = p[2];
            bool on = false;
            if (mode == 1) {
                // Money: bright saturated green fill with a black outline.
                on = (g > 140 && g - r > 45 && g - b > 45);
            } else {
                // Level: white fill, low saturation.
                const int mx = std::max({ r, g, b });
                const int mn = std::min({ r, g, b });
                on = (mn > 160 && mx - mn < 55);
            }
            mi.mask[(size_t)y * w + x] = on ? 1 : 0;
        }
    }

    label_components(mi.mask, w, h, mi.label, mi.comps);
    if (mi.comps.empty()) return;

    // Dominant glyph height (ignores blobs that span most of the crop).
    float hmax = 0.0f;
    for (const auto& c : mi.comps) {
        const int ch = c.b - c.t + 1;
        const int cw = c.r - c.l + 1;
        if (ch >= 6 && (float)ch <= 0.86f * (float)h && cw >= 2 && cw <= 5 * ch &&
            (float)ch >= 0.4f * (float)cw) {
            hmax = std::max(hmax, (float)ch);
        }
    }
    if (hmax < 8.0f) return;

    std::vector<int> cand;
    for (size_t i = 0; i < mi.comps.size(); ++i) {
        const auto& c = mi.comps[i];
        const int ch = c.b - c.t + 1;
        const int cw = c.r - c.l + 1;
        if ((float)ch >= 0.5f * hmax && (float)ch <= 1.45f * hmax && cw >= 2 &&
            (float)cw <= 2.4f * (float)ch && c.area >= 12) {
            cand.push_back((int)i + 1);
        }
    }
    if (cand.empty()) return;

    // A tight crop can hold a single glyph: keep it so the caller can try the
    // duplicate-glyph trick for one-digit values.
    if (cand.size() == 1) {
        const Comp& c = mi.comps[cand[0] - 1];
        mi.kept = cand;
        mi.glyph_h = (float)(c.b - c.t + 1);
        return;
    }

    // Cluster candidate glyphs into lines by vertical overlap.
    std::sort(cand.begin(), cand.end(), [&](int a, int b) {
        return mi.comps[a - 1].t < mi.comps[b - 1].t;
    });
    struct Line {
        std::vector<int> ids;
        int top = 0, bot = 0;
    };
    std::vector<Line> lines;
    for (int id : cand) {
        const Comp& c = mi.comps[id - 1];
        bool placed = false;
        for (auto& ln : lines) {
            const int ov = std::min(ln.bot, c.b) - std::max(ln.top, c.t) + 1;
            const int mn = std::min(ln.bot - ln.top + 1, c.b - c.t + 1);
            if (ov > 0 && (float)ov >= 0.5f * (float)mn) {
                ln.ids.push_back(id);
                ln.top = std::min(ln.top, c.t);
                ln.bot = std::max(ln.bot, c.b);
                placed = true;
                break;
            }
        }
        if (!placed) {
            Line ln;
            ln.ids.push_back(id);
            ln.top = c.t;
            ln.bot = c.b;
            lines.push_back(ln);
        }
    }

    // Winner: greatest median glyph height; a line within 8% of the best keeps
    // the win when it sits higher (the box should cover a single HUD line).
    int best = -1;
    float best_h = 0.0f;
    int best_top = 0;
    for (size_t li = 0; li < lines.size(); ++li) {
        const auto& ln = lines[li];
        if (ln.ids.size() < 2) continue;
        std::vector<int> hs;
        hs.reserve(ln.ids.size());
        for (int id : ln.ids) hs.push_back(mi.comps[id - 1].b - mi.comps[id - 1].t + 1);
        const float mh = median(hs);
        if (best < 0) {
            best = (int)li;
            best_h = mh;
            best_top = ln.top;
            continue;
        }
        if (mh > best_h * 1.08f) {
            best = (int)li;
            best_h = mh;
            best_top = ln.top;
        } else if (mh >= best_h * 0.92f && ln.top < best_top) {
            best = (int)li;
            best_h = std::max(best_h, mh);
            best_top = ln.top;
        }
    }
    if (best < 0) {
        // Only single-glyph lines: keep the tallest candidate.
        int id = cand[0];
        float bh = 0.0f;
        for (int cid : cand) {
            const float ch = (float)(mi.comps[cid - 1].b - mi.comps[cid - 1].t + 1);
            if (ch > bh) { bh = ch; id = cid; }
        }
        mi.kept = { id };
        mi.glyph_h = bh;
        return;
    }

    const Line& win = lines[best];
    std::vector<int> tops, bots, heights;
    for (int id : win.ids) {
        const Comp& c = mi.comps[id - 1];
        tops.push_back(c.t);
        bots.push_back(c.b);
        heights.push_back(c.b - c.t + 1);
    }
    const float H = median(heights);
    const float band_top = median(tops);
    const float band_bot = median(bots);
    mi.glyph_h = H;

    for (const auto& c : mi.comps) {
        const int ch = c.b - c.t + 1;
        const int cw = c.r - c.l + 1;
        const float cy = 0.5f * (float)(c.t + c.b);
        bool erase = false;
        if (c.area < 5) erase = true;                                          // noise
        else if ((float)ch > 2.0f * H || (float)cw > 3.0f * H) erase = true;    // background blob
        else if (cy < band_top - 0.18f * H || cy > band_bot + 0.18f * H) erase = true; // other line
        else if ((float)ch < 0.55f * H) erase = true;                          // comma, dot
        else if ((float)c.t < band_top - 1.5f && (float)c.b > band_bot + 1.5f) erase = true; // $

        if (erase) {
            for (int y = c.t; y <= c.b; ++y) {
                for (int x = c.l; x <= c.r; ++x) {
                    const size_t idx = (size_t)y * w + x;
                    if (mi.label[idx] == c.id) mi.mask[idx] = 0;
                }
            }
        } else if (std::find(win.ids.begin(), win.ids.end(), c.id) != win.ids.end()) {
            mi.kept.push_back(c.id);
        }
    }
}

// ---------------------------------------------------------------------------
// BGRA image helpers
// ---------------------------------------------------------------------------

bool resize_bgra(const std::vector<uint8_t>& src, int sw, int sh, float scale,
                 std::vector<uint8_t>& out, int& ow, int& oh)
{
    ow = std::max(1, (int)((float)sw * scale));
    oh = std::max(1, (int)((float)sh * scale));
    out.assign((size_t)ow * oh * 4, 255);
    for (int y = 0; y < oh; ++y) {
        const float fy = (y + 0.5f) / scale - 0.5f;
        int y0 = (int)fy;
        float ty = fy - (float)y0;
        if (y0 < 0) { y0 = 0; ty = 0.0f; }
        if (y0 > sh - 1) { y0 = sh - 1; ty = 0.0f; }
        const int y1 = y0 + 1 < sh ? y0 + 1 : y0;
        for (int x = 0; x < ow; ++x) {
            const float fx = (x + 0.5f) / scale - 0.5f;
            int x0 = (int)fx;
            float tx = fx - (float)x0;
            if (x0 < 0) { x0 = 0; tx = 0.0f; }
            if (x0 > sw - 1) { x0 = sw - 1; tx = 0.0f; }
            const int x1 = x0 + 1 < sw ? x0 + 1 : x0;
            for (int c = 0; c < 4; ++c) {
                const float a = (float)src[((size_t)y0 * sw + x0) * 4 + c];
                const float b = (float)src[((size_t)y0 * sw + x1) * 4 + c];
                const float d = (float)src[((size_t)y1 * sw + x0) * 4 + c];
                const float e = (float)src[((size_t)y1 * sw + x1) * 4 + c];
                const float v = (a * (1.0f - tx) + b * tx) * (1.0f - ty) +
                                (d * (1.0f - tx) + e * tx) * ty;
                out[((size_t)y * ow + x) * 4 + c] = (uint8_t)(v + 0.5f);
            }
        }
    }
    return true;
}

// White background with the mask pixels in black.
bool mask_to_image(const std::vector<uint8_t>& mask, int w, int h, int pad, float scale,
                   std::vector<uint8_t>& out, int& ow, int& oh)
{
    if (w <= 0 || h <= 0) return false;
    const int pw = w + pad * 2;
    const int ph = h + pad * 2;
    std::vector<uint8_t> tmp((size_t)pw * ph * 4, 255);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!mask[(size_t)y * w + x]) continue;
            uint8_t* q = &tmp[((size_t)(y + pad) * pw + (x + pad)) * 4];
            q[0] = q[1] = q[2] = 0;
            q[3] = 255;
        }
    }
    float s = scale;
    while (s > 1.0f && ((float)pw * s > 4000.0f || (float)ph * s > 4000.0f)) s -= 0.25f;
    if (s < 1.0f) s = 1.0f;
    if (s <= 1.001f) {
        out.swap(tmp);
        ow = pw;
        oh = ph;
        return true;
    }
    return resize_bgra(tmp, pw, ph, s, out, ow, oh);
}

// Builds a padded image with the given glyph group repeated twice (with a
// gap). OCR reliably reads two digits, so a lone "7" becomes "77" and the
// caller keeps the first digit.
bool duplicate_group_image(const MaskInfo& mi, const std::vector<int>& ids,
                           std::vector<uint8_t>& out, int& ow, int& oh, int& count)
{
    if (ids.empty()) return false;
    int gl = INT_MAX, gt = INT_MAX, gr = INT_MIN, gb = INT_MIN;
    for (int id : ids) {
        const Comp& c = mi.comps[id - 1];
        gl = std::min(gl, c.l);
        gt = std::min(gt, c.t);
        gr = std::max(gr, c.r);
        gb = std::max(gb, c.b);
    }
    const int gw = gr - gl + 1;
    const int gh = gb - gt + 1;
    if (gw < 2 || gh < 6) return false;
    const int gap = std::max(6, gw / 2);
    const int w = gw * 2 + gap;
    std::vector<uint8_t> m((size_t)w * gh, 0);
    for (int id : ids) {
        const Comp& c = mi.comps[id - 1];
        for (int y = c.t; y <= c.b; ++y) {
            for (int x = c.l; x <= c.r; ++x) {
                if (mi.label[(size_t)y * mi.w + x] != id) continue;
                const int yy = y - gt;
                m[(size_t)yy * w + (x - gl)] = 1;
                m[(size_t)yy * w + (gw + gap + (x - gl))] = 1;
            }
        }
    }
    count = (int)ids.size();
    const float scale = std::min(3.0f, std::max(1.0f, 36.0f / std::max(1.0f, mi.glyph_h)));
    return mask_to_image(m, w, gh, 16, scale, out, ow, oh);
}

// ---------------------------------------------------------------------------
// OCR + parsing
// ---------------------------------------------------------------------------

bool ocr_bgra(const OcrEngine& engine, const std::vector<uint8_t>& px, int w, int h,
              std::string& text)
{
    if (w <= 0 || h <= 0 || w > 10000 || h > 10000) return false;
    W::Graphics::Imaging::SoftwareBitmap bmp(
        W::Graphics::Imaging::BitmapPixelFormat::Bgra8, w, h,
        W::Graphics::Imaging::BitmapAlphaMode::Premultiplied);
    auto buf = W::Security::Cryptography::CryptographicBuffer::CreateFromByteArray(
        winrt::array_view<const uint8_t>(px.data(), px.data() + px.size()));
    bmp.CopyFromBuffer(buf);
    auto res = engine.RecognizeAsync(bmp).get();
    text = to_utf8(res.Text().c_str());
    return true;
}

bool parse_money(const std::string& text, long long& out)
{
    std::string s = text;
    // A generous box may also catch the level line below the money line.
    const size_t lv = find_ci(s, "lv");
    if (lv != std::string::npos) s = s.substr(0, lv);

    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '$')) ++i;
    // OCR often reads "$" as "S".
    if (i + 1 < s.size() && (s[i] == 'S' || s[i] == 's') && is_digit(s[i + 1])) ++i;

    std::string digits;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (is_digit(c)) digits.push_back(c);
        else if (c == ' ' || c == ',' || c == '.' || c == '\'' || c == '$') continue;
        else return false; // letters or symbols: not a clean money reading
    }
    if (digits.empty() || digits.size() > 15) return false;
    unsigned long long v = 0;
    for (char c : digits) v = v * 10ULL + (unsigned long long)(c - '0');
    if (v > 999999999999999ULL) return false;
    out = (long long)v;
    return true;
}

bool parse_level(const std::string& text, int& out)
{
    size_t p = find_ci(text, "level");
    if (p == std::string::npos) p = find_ci(text, "lv");
    const std::string s = (p == std::string::npos) ? text : text.substr(p);
    const std::vector<std::string> runs = digit_runs(s);
    if (runs.empty()) return false;
    // With an "Lv" prefix the first number after it is the level. Without the
    // prefix the text must be a single number (avoids the health bar text).
    if (p == std::string::npos && runs.size() != 1) return false;
    const std::string& d = runs.front();
    if (d.empty() || d.size() > 6) return false;
    const int v = std::atoi(d.c_str());
    if (v < 1 || v > 999999) return false;
    out = v;
    return true;
}

struct ReadOut {
    bool ok = false;
    long long value = 0;
    std::string text;
};

// ids of the digit glyphs inside the winning line. The HUD writes "Lv." before
// the level number; the "v" is an x-height glyph, so the first two components
// are skipped when that shape is present.
std::vector<int> digit_ids(const MaskInfo& mi)
{
    std::vector<int> ids = mi.kept;
    std::sort(ids.begin(), ids.end(), [&](int a, int b) {
        return mi.comps[a - 1].l < mi.comps[b - 1].l;
    });
    if (ids.size() >= 3) {
        const Comp& c0 = mi.comps[ids[0] - 1];
        const Comp& c1 = mi.comps[ids[1] - 1];
        const float h1 = (float)(c1.b - c1.t + 1);
        if (h1 < 0.88f * mi.glyph_h && (float)c1.t > (float)c0.t + 0.06f * mi.glyph_h) {
            ids.erase(ids.begin(), ids.begin() + 2);
        }
    }
    return ids;
}

ReadOut recognize(const OcrEngine& engine, const std::vector<uint8_t>& px, int w, int h,
                  bool money)
{
    ReadOut out;
    MaskInfo mi;
    extract_mask(px.data(), w, h, money ? 1 : 2, mi);
    std::string text;

    if (mi.kept.size() >= 2) {
        std::vector<uint8_t> img;
        int iw = 0, ih = 0;
        const float scale = std::min(3.0f, std::max(1.0f, 36.0f / std::max(1.0f, mi.glyph_h)));
        if (mask_to_image(mi.mask, mi.w, mi.h, 16, scale, img, iw, ih) &&
            ocr_bgra(engine, img, iw, ih, text)) {
            bool ok = false;
            long long v = 0;
            if (money) ok = parse_money(text, v);
            else {
                int lv = 0;
                ok = parse_level(text, lv);
                v = lv;
            }
            if (ok) {
                out.ok = true;
                out.value = v;
                out.text = text;
                return out;
            }
        }
    }

    // Raw fallback: the unmodified crop, upscaled for small HUD text.
    {
        const int max_dim = std::max(w, h);
        const float scale = max_dim <= 2400 ? 2.0f : 1.0f;
        std::vector<uint8_t> up;
        int uw = 0, uh = 0;
        if (resize_bgra(px, w, h, scale, up, uw, uh) && ocr_bgra(engine, up, uw, uh, text)) {
            bool ok = false;
            long long v = 0;
            if (money) ok = parse_money(text, v);
            else {
                int lv = 0;
                ok = parse_level(text, lv);
                v = lv;
            }
            if (ok) {
                out.ok = true;
                out.value = v;
                out.text = text;
                return out;
            }
        }
    }

    // Duplicate the digit group so OCR can read one-digit values ("Lv. 7").
    {
        const std::vector<int> ids = digit_ids(mi);
        if (!ids.empty()) {
            std::vector<uint8_t> img;
            int iw = 0, ih = 0;
            int count = 0;
            if (duplicate_group_image(mi, ids, img, iw, ih, count) &&
                ocr_bgra(engine, img, iw, ih, text)) {
                std::string d = digits_of(text);
                if (!d.empty()) {
                    const size_t take = std::min(d.size(), (size_t)count);
                    d.resize(take);
                    const long long v = std::atoll(d.c_str());
                    const bool ok = money ? (v >= 0 && v <= 999999999999999LL)
                                          : (v >= 1 && v <= 999999);
                    if (ok) {
                        out.ok = true;
                        out.value = v;
                        out.text = text + " (x2)";
                        return out;
                    }
                }
            }
        }
    }

    out.text = text;
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Worker thread
// ---------------------------------------------------------------------------

struct ScreenOcr::Impl {
    HANDLE worker = nullptr;
    DWORD  worker_id = 0;
    HANDLE wake = nullptr;
    std::mutex mu;
    Region req_money, req_level;
    bool has_job = false;
    bool stop_flag = false;
    std::atomic<bool> busy{ false };
    std::atomic<bool> ready{ false };
    std::atomic<bool> engine_ok{ false };
    std::string engine_error;
    Result result;
    bool has_result = false;

    bool start()
    {
        if (worker) return true;
        wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!wake) return false;
        {
            std::lock_guard<std::mutex> lk(mu);
            stop_flag = false;
            has_job = false;
            has_result = false;
        }
        ready = false;
        engine_ok = false;
        busy = false;
        worker = CreateThread(nullptr, 0, &Impl::thread_entry, this, 0, &worker_id);
        if (!worker) {
            CloseHandle(wake);
            wake = nullptr;
            return false;
        }
        return true;
    }

    void stop()
    {
        if (!worker) return;
        {
            std::lock_guard<std::mutex> lk(mu);
            stop_flag = true;
            has_job = false;
        }
        if (wake) SetEvent(wake);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = nullptr;
        worker_id = 0;
        if (wake) {
            CloseHandle(wake);
            wake = nullptr;
        }
        busy = false;
        ready = false;
        engine_ok = false;
    }

    static DWORD WINAPI thread_entry(LPVOID self)
    {
        static_cast<Impl*>(self)->thread_main();
        return 0;
    }

    void request(const Region& money, const Region& level)
    {
        if (!wake || busy.load()) return;
        {
            std::lock_guard<std::mutex> lk(mu);
            req_money = money;
            req_level = level;
            has_job = true;
        }
        busy = true;
        SetEvent(wake);
    }

    bool take(Result& out)
    {
        std::lock_guard<std::mutex> lk(mu);
        if (!has_result) return false;
        out = result;
        has_result = false;
        return true;
    }

    void thread_main()
    {
        bool com_ok = false;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            com_ok = true;
        } catch (...) {
        }

        OcrEngine engine{ nullptr };
        std::string err;
        if (com_ok) {
            try {
                engine = OcrEngine::TryCreateFromUserProfileLanguages();
                if (!engine) {
                    auto langs = OcrEngine::AvailableRecognizerLanguages();
                    for (auto const& l : langs) {
                        engine = OcrEngine::TryCreateFromLanguage(l);
                        if (engine) break;
                    }
                }
                if (!engine) err = "Windows OCR is not installed for any language";
            } catch (winrt::hresult_error const& e) {
                err = "OCR engine error 0x" + std::to_string((unsigned)e.code().value);
            } catch (...) {
                err = "OCR engine error";
            }
        } else {
            err = "Could not start the OCR worker";
        }

        {
            std::lock_guard<std::mutex> lk(mu);
            engine_error = err;
        }
        engine_ok = engine != nullptr;
        ready = true;

        while (true) {
            WaitForSingleObject(wake, INFINITE);
            Region money, level;
            {
                std::lock_guard<std::mutex> lk(mu);
                if (stop_flag) break;
                if (!has_job) continue;
                money = req_money;
                level = req_level;
                has_job = false;
            }

            Result res;
            if (!engine) {
                res.error = err.empty() ? "Windows OCR is not available" : err;
            } else {
                if (money.valid()) {
                    std::vector<uint8_t> px;
                    int w = 0, h = 0;
                    if (capture_region(money, px, w, h)) {
                        try {
                            ReadOut ro = recognize(engine, px, w, h, true);
                            res.money_ok = ro.ok;
                            res.money = ro.value;
                            res.money_text = ro.text;
                        } catch (winrt::hresult_error const& e) {
                            res.error = "OCR error 0x" + std::to_string((unsigned)e.code().value);
                        } catch (...) {
                            res.error = "OCR failed on the money region";
                        }
                    }
                }
                if (level.valid()) {
                    std::vector<uint8_t> px;
                    int w = 0, h = 0;
                    if (capture_region(level, px, w, h)) {
                        try {
                            ReadOut ro = recognize(engine, px, w, h, false);
                            res.level_ok = ro.ok;
                            res.level = (int)ro.value;
                            res.level_text = ro.text;
                        } catch (winrt::hresult_error const& e) {
                            res.error = "OCR error 0x" + std::to_string((unsigned)e.code().value);
                        } catch (...) {
                            res.error = "OCR failed on the level region";
                        }
                    }
                }
                if (!res.money_ok && !res.level_ok && res.error.empty()) {
                    res.error = "No text found in the capture regions";
                }
            }

            {
                std::lock_guard<std::mutex> lk(mu);
                result = std::move(res);
                has_result = true;
            }
            busy = false;
        }

        engine = nullptr;
        if (com_ok) {
            try {
                winrt::uninit_apartment();
            } catch (...) {
            }
        }
    }
};

// ---------------------------------------------------------------------------

ScreenOcr::ScreenOcr() : impl_(new Impl()) {}
ScreenOcr::~ScreenOcr()
{
    if (impl_) {
        impl_->stop();
        delete impl_;
        impl_ = nullptr;
    }
}

bool ScreenOcr::start() { return impl_ && impl_->start(); }
void ScreenOcr::stop() { if (impl_) impl_->stop(); }
void ScreenOcr::request(const Region& money, const Region& level)
{
    if (impl_) impl_->request(money, level);
}
bool ScreenOcr::busy() const { return impl_ && impl_->busy.load(); }
bool ScreenOcr::take(Result& out) { return impl_ && impl_->take(out); }
bool ScreenOcr::available() const { return impl_ && impl_->engine_ok.load(); }
std::string ScreenOcr::engine_error() const
{
    if (!impl_) return {};
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->engine_error;
}

} // namespace af
