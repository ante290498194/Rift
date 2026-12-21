#include "core/discord_webhook.h"

#include <windows.h>
#include <wininet.h>
#include <objbase.h>
#include <ocidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace af {

namespace {

// ---- Discord colours (embed left strip) ------------------------------------
constexpr int kColBrand = 0x0A84FF; // Rift blue
constexpr int kColGreen = 0x3DDC84;
constexpr int kColGold  = 0xFFB020;
constexpr int kColRed   = 0xFF4D6D;
constexpr int kColBlue  = 0x4C9AFF;

// ---- JSON / text helpers ----------------------------------------------------

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                    out += buf;
                } else {
                    out += c;
                }
                break;
        }
    }
    return out;
}

std::string jq(const std::string& s) { return "\"" + json_escape(s) + "\""; }

std::string utf8_truncate(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    if (max_bytes <= 3) return s.substr(0, max_bytes);
    size_t n = max_bytes - 3;
    // Do not cut in the middle of a UTF-8 sequence.
    while (n > 0 && n < s.size() && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n) + "...";
}

// Collapses whitespace/newlines into single spaces.
std::string one_line(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    bool space = false;
    for (unsigned char c : in) {
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!out.empty()) space = true;
            continue;
        }
        if (c < 32) continue;
        if (space) { out.push_back(' '); space = false; }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

// Text safe inside inline code (`...`).
std::string inline_clean(const std::string& in) {
    std::string t = one_line(in);
    for (char& c : t) {
        if (c == '`' || c == '*' || c == '_' || c == '~' || c == '|' || c == '>' || c == '\\')
            c = '\'';
    }
    return t;
}

// Text safe inside a ``` code fence.
std::string block_clean(const std::string& in) {
    std::string t = one_line(in);
    size_t p = 0;
    while ((p = t.find("```", p)) != std::string::npos) {
        t.replace(p, 3, "'''");
        p += 3;
    }
    return t;
}

std::string fmt_num(long long v) {
    if (v < 0) v = 0;
    std::string s = std::to_string(v);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), ",");
    return s;
}
std::string fmt_money(long long v) { return "$" + fmt_num(v); }
std::string fmt_level(int v) { return "Lv " + fmt_num(v); }

std::string local_hms() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", (int)st.wHour, (int)st.wMinute, (int)st.wSecond);
    return buf;
}

std::string utc_iso8601() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  (int)st.wYear, (int)st.wMonth, (int)st.wDay,
                  (int)st.wHour, (int)st.wMinute, (int)st.wSecond);
    return buf;
}

// ---- Embed building ---------------------------------------------------------

std::string code_box(const std::vector<std::string>& lines) {
    std::string s = "```\n";
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) s += "\n";
        s += block_clean(lines[i]);
    }
    s += "\n```";
    return s;
}

std::string field_json(const std::string& name, const std::string& value, bool inl = true) {
    return "{\"name\":" + jq(utf8_truncate(name, 256)) +
           ",\"value\":" + jq(utf8_truncate(value, 1024)) +
           ",\"inline\":" + (inl ? "true" : "false") + "}";
}

std::string embed_json(int color, const std::string& title, const std::string& description,
                       const std::vector<std::string>& fields, const std::string& footer,
                       bool has_logo, bool has_shot) {
    std::string e = "{";
    e += "\"title\":" + jq(utf8_truncate(title, 256));
    if (!description.empty()) e += ",\"description\":" + jq(utf8_truncate(description, 4096));
    e += ",\"color\":" + std::to_string(color);
    if (!fields.empty()) {
        e += ",\"fields\":[";
        for (size_t i = 0; i < fields.size(); ++i) {
            if (i) e += ",";
            e += fields[i];
        }
        e += "]";
    }
    if (!footer.empty()) e += ",\"footer\":{\"text\":" + jq(utf8_truncate(footer, 1024)) + "}";
    e += ",\"timestamp\":" + jq(utc_iso8601());
    if (has_logo) e += ",\"thumbnail\":{\"url\":\"attachment://rift.jpg\"}";
    if (has_shot) e += ",\"image\":{\"url\":\"attachment://game.jpg\"}";
    e += "}";
    return e;
}

std::string payload_json(const std::string& embed) {
    return "{\"allowed_mentions\":{\"parse\":[]},\"embeds\":[" + embed + "]}";
}

std::string footer_text(const DiscordStatus& s, const std::string& extra = {}) {
    std::string f = "Rift v" + (s.version.empty() ? std::string("1.3.2") : s.version);
    if (!s.island.empty()) f += " • " + one_line(s.island);
    if (s.has_ocr) f += " • OCR on kill + every 30s";
    else f += " • OCR not configured";
    if (!extra.empty()) f += " • " + extra;
    return utf8_truncate(f, 240);
}

std::string plain_money(const DiscordStatus& s) {
    if (s.money_ok) return fmt_money(s.money);
    if (s.has_money) return fmt_money(s.shown_money);
    return "not detected";
}

std::string plain_level(const DiscordStatus& s) {
    if (s.level_ok) return fmt_level(s.level);
    if (s.has_level) return fmt_level(s.shown_level);
    return "not detected";
}

std::string money_field_value(const DiscordStatus& s, bool show_earned) {
    std::string value;
    if (s.money_ok) value = "`" + fmt_money(s.money) + "`";
    else if (s.has_money) value = "`" + fmt_money(s.shown_money) + "`";
    else value = "`not detected`";
    if (show_earned) {
        if (s.money_ok && s.base_money_ok) {
            const long long earned = std::max(0LL, s.money - s.base_money);
            value += "\n**+" + fmt_money(earned) + "** earned";
        } else if (s.running) {
            value += "\n_awaiting baseline_";
        }
    }
    return value;
}

std::string level_field_value(const DiscordStatus& s, bool show_gained) {
    std::string value;
    if (s.level_ok) value = "`" + fmt_level(s.level) + "`";
    else if (s.has_level) value = "`" + fmt_level(s.shown_level) + "`";
    else value = "`not detected`";
    if (show_gained) {
        if (s.level_ok && s.base_level_ok) {
            const int gained = std::max(0, s.level - s.base_level);
            value += "\n**+" + std::to_string(gained) + (gained == 1 ? " level" : " levels") + "** gained";
        } else if (s.running) {
            value += "\n_awaiting baseline_";
        }
    }
    return value;
}

std::string ocr_field_value(const DiscordStatus& s) {
    if (!s.has_ocr) return "`off`";
    std::string v = "`AUTO`";
    if (!s.ocr_time.empty()) v += "\nlast read `" + inline_clean(s.ocr_time) + "`";
    else v += "\n_read pending_";
    return v;
}

std::string route_field_value(const DiscordStatus& s) {
    std::string v = s.island.empty() ? "`default`" : "`" + inline_clean(s.island) + "`";
    if (!s.tool.empty()) v += "\ntool `" + inline_clean(s.tool) + "`";
    return v;
}

std::string build_status_embed(const DiscordStatus& s, bool has_logo, bool has_shot) {
    const std::string t = local_hms();
    const std::string desc = code_box({
        "[" + t + "] SESSION STATUS",
        "[" + t + "] " + (s.action.empty() ? std::string("Farming") : s.action),
    });
    std::vector<std::string> fields;
    fields.push_back(field_json("💰 MONEY", money_field_value(s, true), true));
    fields.push_back(field_json("⭐ LEVEL", level_field_value(s, true), true));
    fields.push_back(field_json("⏱️ TIME", "`" + inline_clean(s.uptime) + "`", true));
    fields.push_back(field_json("⚔️ KILLS", "`" + std::to_string(s.kills) + "`", true));
    fields.push_back(field_json("📡 ACTIVITY", "`" + inline_clean(s.action.empty() ? std::string("Farming") : s.action) + "`", true));
    fields.push_back(field_json("🎯 OCR", ocr_field_value(s), true));
    return embed_json(kColBrand, "📊 Rift • Session Status", desc, fields,
                      footer_text(s), has_logo, has_shot);
}

std::string build_connected_embed(const DiscordStatus& s, bool connected, bool shots_on,
                                  bool has_logo, bool has_shot) {
    const std::string t = local_hms();
    const std::string desc = code_box(connected
        ? std::vector<std::string>{ "[" + t + "] Webhook connected",
                                    "[" + t + "] Waiting for the macro to start" }
        : std::vector<std::string>{ "[" + t + "] Test post",
                                    "[" + t + "] Rift webhook is working" });
    std::vector<std::string> fields;
    fields.push_back(field_json("💰 MONEY", "`" + plain_money(s) + "`", true));
    fields.push_back(field_json("⭐ LEVEL", "`" + plain_level(s) + "`", true));
    fields.push_back(field_json("📡 STATUS", s.running ? "`Farming`" : "`Idle`", true));
    fields.push_back(field_json("🎯 OCR", s.has_ocr ? "`AUTO`" : "`off`", true));
    fields.push_back(field_json("📸 SCREENSHOTS", shots_on ? "`enabled`" : "`disabled`", true));
    fields.push_back(field_json("🗺️ ROUTE", route_field_value(s), true));
    return embed_json(kColBlue, connected ? "🔌 Rift • Webhook Connected" : "🧪 Rift • Test Post",
                      desc, fields, footer_text(s, connected ? "connected" : "test"),
                      has_logo, has_shot);
}

std::string build_start_embed(const DiscordEvent& ev, bool has_logo, bool has_shot) {
    const DiscordStatus& s = ev.status;
    const std::string t = ev.time.empty() ? local_hms() : ev.time;
    const std::string desc = code_box({
        "[" + t + "] Farming session started",
        "[" + t + "] Reading the HUD to lock the baseline...",
    });
    std::vector<std::string> fields;
    fields.push_back(field_json("📡 ACTIVITY", "`" + inline_clean(s.action.empty() ? std::string("Starting") : s.action) + "`", true));
    fields.push_back(field_json("🗺️ ROUTE", route_field_value(s), true));
    fields.push_back(field_json("🎯 OCR", ocr_field_value(s), true));
    fields.push_back(field_json("⚔️ KILLS", "`" + std::to_string(s.kills) + "`", true));
    return embed_json(kColBrand, "🚀 Rift • Session Started", desc, fields,
                      footer_text(s), has_logo, has_shot);
}

std::string build_baseline_embed(const DiscordEvent& ev, bool has_logo, bool has_shot) {
    const DiscordStatus& s = ev.status;
    const std::string t = ev.time.empty() ? local_hms() : ev.time;
    std::string line = (s.money_ok ? fmt_money(s.money) : std::string("money not detected")) +
                       " • " + (s.level_ok ? fmt_level(s.level) : std::string("level not detected"));
    const std::string desc = code_box({
        "[" + t + "] BASELINE LOCKED",
        "[" + t + "] " + line,
    });
    std::vector<std::string> fields;
    fields.push_back(field_json("💰 MONEY", "`" + plain_money(s) + "`", true));
    fields.push_back(field_json("⭐ LEVEL", "`" + plain_level(s) + "`", true));
    fields.push_back(field_json("⚔️ KILLS", "`" + std::to_string(s.kills) + "`", true));
    fields.push_back(field_json("📡 ACTIVITY", "`" + inline_clean(s.action.empty() ? std::string("Farming") : s.action) + "`", true));
    fields.push_back(field_json("🎯 OCR", ocr_field_value(s), true));
    return embed_json(kColGreen, "✅ Rift • HUD Detected", desc, fields,
                      footer_text(s, "baseline locked"), has_logo, has_shot);
}

std::string build_levelup_embed(const DiscordEvent& ev, bool has_logo, bool has_shot) {
    const DiscordStatus& s = ev.status;
    const std::string t = ev.time.empty() ? local_hms() : ev.time;
    const int gained = std::max(1, ev.new_level - ev.old_level);
    const int session_total = (s.base_level_ok && s.level_ok)
        ? std::max(0, s.level - s.base_level) : gained;
    const std::string desc = code_box({
        "[" + t + "] LEVEL UP",
        "[" + t + "] " + fmt_level(ev.old_level) + " -> " + fmt_level(ev.new_level) +
            " (+" + std::to_string(gained) + ")",
        "[" + t + "] +" + std::to_string(session_total) +
            (session_total == 1 ? " level" : " levels") + " this session",
    });
    std::vector<std::string> fields;
    fields.push_back(field_json("⭐ LEVEL", "`" + fmt_level(ev.new_level) + "`", true));
    fields.push_back(field_json("📈 LEVELS GAINED", "**+" + std::to_string(session_total) +
                                (session_total == 1 ? " level**" : " levels**"), true));
    fields.push_back(field_json("💰 MONEY", money_field_value(s, true), true));
    fields.push_back(field_json("⚔️ KILLS", "`" + std::to_string(s.kills) + "`", true));
    fields.push_back(field_json("⏱️ TIME", "`" + inline_clean(s.uptime) + "`", true));
    fields.push_back(field_json("📡 ACTIVITY", "`" + inline_clean(s.action.empty() ? std::string("Farming") : s.action) + "`", true));
    return embed_json(kColGold, "⭐ Rift • Level Up!", desc, fields,
                      footer_text(s, "level up"), has_logo, has_shot);
}

std::string build_stop_embed(const DiscordEvent& ev, bool has_logo, bool has_shot) {
    const DiscordStatus& s = ev.status;
    const std::string t = ev.time.empty() ? local_hms() : ev.time;
    std::string earned_money = "`n/a`";
    if (s.money_ok && s.base_money_ok) {
        earned_money = "`+$" + fmt_num(std::max(0LL, s.money - s.base_money)) + "`";
    }
    std::string earned_levels = "`n/a`";
    if (s.level_ok && s.base_level_ok) {
        const int g = std::max(0, s.level - s.base_level);
        earned_levels = "`+" + std::to_string(g) + (g == 1 ? " level`" : " levels`");
    }
    const std::string desc = code_box({
        "[" + t + "] SESSION REPORT",
        "[" + t + "] Session finished • " + std::to_string(s.kills) + " kills",
        "[" + t + "] Uptime " + (s.uptime.empty() ? std::string("00:00:00") : s.uptime),
    });
    std::vector<std::string> fields;
    fields.push_back(field_json("💰 MONEY EARNED", earned_money, true));
    fields.push_back(field_json("📈 LEVELS GAINED", earned_levels, true));
    fields.push_back(field_json("⚔️ KILLS", "`" + std::to_string(s.kills) + "`", true));
    fields.push_back(field_json("🏦 FINAL MONEY", "`" + plain_money(s) + "`", true));
    fields.push_back(field_json("🎖️ FINAL LEVEL", "`" + plain_level(s) + "`", true));
    fields.push_back(field_json("⏱️ SESSION TIME", "`" + inline_clean(s.uptime.empty() ? std::string("00:00:00") : s.uptime) + "`", true));
    return embed_json(kColGreen, "🏁 Rift • Session Report", desc, fields,
                      footer_text(s, "session report"), has_logo, has_shot);
}

std::string build_ocrfail_embed(const DiscordEvent& ev, bool has_logo, bool has_shot) {
    const DiscordStatus& s = ev.status;
    const std::string t = ev.time.empty() ? local_hms() : ev.time;
    const std::string detail = ev.detail.empty() ? std::string("No text found in the capture regions") : ev.detail;
    const std::string desc = code_box({
        "[" + t + "] OCR READ FAILED",
        "[" + t + "] " + detail,
    });
    std::vector<std::string> fields;
    fields.push_back(field_json("📡 ACTIVITY", "`" + inline_clean(s.action.empty() ? std::string("Farming") : s.action) + "`", true));
    fields.push_back(field_json("⚔️ KILLS", "`" + std::to_string(s.kills) + "`", true));
    fields.push_back(field_json("⏱️ TIME", "`" + inline_clean(s.uptime) + "`", true));
    fields.push_back(field_json("🛠️ FIX", "Open **Rift → Overlay → Configure on Screen** and adjust the boxes over the Money and Level text.", false));
    return embed_json(kColRed, "⚠️ Rift • OCR Read Failed", desc, fields,
                      footer_text(s, "OCR alert"), has_logo, has_shot);
}

// ---- Attachments (game screenshot + Rift logo thumbnail) --------------------

struct Attachment {
    std::string filename;
    std::string mime;
    std::vector<unsigned char> bytes;
};

constexpr int kMaxShotWidth = 960;

HWND find_game_window() {
    struct Search {
        HWND best = nullptr;
        long long best_area = 0;
        int best_score = -1;
    } st;
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        Search* s = reinterpret_cast<Search*>(lp);
        if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
        wchar_t cls[64] = {};
        if (!GetClassNameW(h, cls, 64)) return TRUE;
        wchar_t title[256] = {};
        GetWindowTextW(h, title, 256);
        const bool cls_match = _wcsicmp(cls, L"WINDOWSCLIENT") == 0;
        const bool title_match = wcsstr(title, L"Roblox") != nullptr || wcsstr(title, L"Blox Fruits") != nullptr;
        if (!cls_match && !title_match) return TRUE;
        RECT rc{};
        if (!GetClientRect(h, &rc)) return TRUE;
        const int w = rc.right - rc.left;
        const int ht = rc.bottom - rc.top;
        if (w < 320 || ht < 200) return TRUE;
        const long long area = static_cast<long long>(w) * ht;
        const int score = (cls_match ? 2 : 0) + (title_match ? 1 : 0);
        if (score > s->best_score || (score == s->best_score && area > s->best_area)) {
            s->best = h;
            s->best_area = area;
            s->best_score = score;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&st));
    return st.best;
}

bool capture_client_bgra(HWND hwnd, std::vector<unsigned char>& bgra, int& w, int& h) {
    RECT rc{};
    if (!GetClientRect(hwnd, &rc)) return false;
    w = rc.right - rc.left;
    h = rc.bottom - rc.top;
    if (w < 64 || h < 64 || w > 10000 || h > 10000) return false;

    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = mem ? CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;

    bool ok = false;
    if (mem && bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        // PrintWindow with PW_RENDERFULLCONTENT captures GPU-rendered windows
        // even when another window covers them.
        ok = PrintWindow(hwnd, mem, 0x2 /*PW_RENDERFULLCONTENT*/ | 0x1 /*PW_CLIENTONLY*/) != FALSE;
        const unsigned char* p = static_cast<const unsigned char*>(bits);
        auto looks_blank = [&]() {
            const int step_x = std::max(1, w / 40);
            const int step_y = std::max(1, h / 40);
            int bright = 0, total = 0;
            for (int y = 0; y < h; y += step_y) {
                for (int x = 0; x < w; x += step_x) {
                    const unsigned char* px = p + (static_cast<size_t>(y) * w + x) * 4;
                    ++total;
                    if (static_cast<int>(px[0]) + px[1] + px[2] > 30) ++bright;
                }
            }
            return total == 0 || bright * 100 < total * 4;
        };
        if (!ok || looks_blank()) {
            // Fallback: copy the client area straight from the screen.
            POINT pt{ 0, 0 };
            ClientToScreen(hwnd, &pt);
            ok = BitBlt(mem, 0, 0, w, h, screen, pt.x, pt.y, SRCCOPY | CAPTUREBLT) != FALSE;
        }
        if (ok) bgra.assign(p, p + static_cast<size_t>(w) * h * 4);
        SelectObject(mem, old);
    }
    if (bmp) DeleteObject(bmp);
    if (mem) DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}

bool encode_jpeg_source(IWICImagingFactory* fac, IWICBitmapSource* src,
                        float quality, std::vector<unsigned char>& out) {
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(fac->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(src, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone,
                                nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;

    ComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return false;

    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(fac->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc))) return false;
    if (FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    if (FAILED(enc->CreateNewFrame(&frame, &props))) return false;
    if (props) {
        PROPBAG2 opt{};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT v{};
        v.vt = VT_R4;
        v.fltVal = quality;
        props->Write(1, &opt, &v);
    }
    if (FAILED(frame->Initialize(props.Get()))) return false;

    UINT sw = 0, sh = 0;
    if (FAILED(src->GetSize(&sw, &sh))) return false;
    if (FAILED(frame->SetSize(sw, sh))) return false;
    WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
    if (FAILED(frame->SetPixelFormat(&pf))) return false;
    if (FAILED(frame->WriteSource(conv.Get(), nullptr))) return false;
    if (FAILED(frame->Commit())) return false;
    if (FAILED(enc->Commit())) return false;

    STATSTG st{};
    if (FAILED(stream->Stat(&st, STATFLAG_NONAME))) return false;
    const ULONGLONG size = st.cbSize.QuadPart;
    if (size == 0 || size > 8ULL * 1024 * 1024) return false;

    HGLOBAL hg = nullptr;
    if (FAILED(GetHGlobalFromStream(stream.Get(), &hg))) return false;
    void* data = GlobalLock(hg);
    if (!data) return false;
    out.assign(static_cast<const unsigned char*>(data),
               static_cast<const unsigned char*>(data) + static_cast<size_t>(size));
    GlobalUnlock(hg);
    return true;
}

// Captures the Roblox client area and encodes it as a small JPEG.
bool capture_game_jpeg(std::vector<unsigned char>& out) {
    HWND hwnd = find_game_window();
    if (!hwnd) return false;
    std::vector<unsigned char> bgra;
    int w = 0, h = 0;
    if (!capture_client_bgra(hwnd, bgra, w, h)) return false;

    ComPtr<IWICImagingFactory> fac;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&fac)))) return false;
    ComPtr<IWICBitmap> bmp;
    if (FAILED(fac->CreateBitmapFromMemory(static_cast<UINT>(w), static_cast<UINT>(h),
                                           GUID_WICPixelFormat32bppBGR, static_cast<UINT>(w * 4),
                                           static_cast<UINT>(bgra.size()), bgra.data(), &bmp)))
        return false;

    IWICBitmapSource* src = bmp.Get();
    ComPtr<IWICBitmapScaler> scaler;
    if (w > kMaxShotWidth) {
        const int th = std::max(1, static_cast<int>(std::lround(static_cast<double>(h) * kMaxShotWidth / w)));
        if (FAILED(fac->CreateBitmapScaler(&scaler))) return false;
        if (FAILED(scaler->Initialize(bmp.Get(), static_cast<UINT>(kMaxShotWidth),
                                      static_cast<UINT>(th), WICBitmapInterpolationModeFant)))
            return false;
        src = scaler.Get();
    }
    return encode_jpeg_source(fac.Get(), src, 0.72f, out);
}

std::vector<unsigned char> load_logo_thumb() {
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::wstring p(path, n);
    const size_t slash = p.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    p.resize(slash + 1);
    p += L"RiftV2.png";

    ComPtr<IWICImagingFactory> fac;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&fac)))) return {};
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(fac->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnLoad, &dec))) return {};
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) return {};
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(fac->CreateBitmapScaler(&scaler))) return {};
    if (FAILED(scaler->Initialize(frame.Get(), 128, 128, WICBitmapInterpolationModeFant))) return {};
    std::vector<unsigned char> out;
    if (!encode_jpeg_source(fac.Get(), scaler.Get(), 0.86f, out)) return {};
    return out;
}

void add_media(const Config& cfg, const std::vector<unsigned char>& logo,
               std::vector<Attachment>& files, bool& has_logo, bool& has_shot) {
    if (!logo.empty()) {
        files.push_back(Attachment{ "rift.jpg", "image/jpeg", logo });
        has_logo = true;
    }
    if (cfg.discord_screenshots) {
        std::vector<unsigned char> shot;
        if (capture_game_jpeg(shot)) {
            files.push_back(Attachment{ "game.jpg", "image/jpeg", std::move(shot) });
            has_shot = true;
        }
    }
}

void build_http_body(const std::string& json, const std::vector<Attachment>& files,
                     std::string& content_type, std::string& body) {
    if (files.empty()) {
        content_type = "application/json";
        body = json;
        return;
    }
    char bnd[64];
    std::snprintf(bnd, sizeof(bnd), "----RiftBoundary%llx",
                  static_cast<unsigned long long>(GetTickCount64()));
    const std::string boundary = bnd;
    content_type = "multipart/form-data; boundary=" + boundary;

    size_t total = json.size() + 512;
    for (const auto& f : files) total += f.bytes.size() + 384;
    body.clear();
    body.reserve(total);

    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"payload_json\"\r\n";
    body += "Content-Type: application/json\r\n\r\n";
    body += json;
    body += "\r\n";
    for (size_t i = 0; i < files.size(); ++i) {
        body += "--" + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"files[" + std::to_string(i) +
                "]\"; filename=\"" + files[i].filename + "\"\r\n";
        body += "Content-Type: " + files[i].mime + "\r\n\r\n";
        body.append(reinterpret_cast<const char*>(files[i].bytes.data()), files[i].bytes.size());
        body += "\r\n";
    }
    body += "--" + boundary + "--\r\n";
}

} // namespace

// ---- DiscordWebhook ---------------------------------------------------------

struct DiscordWebhook::Shared {
    std::mutex mu;
    std::condition_variable cv;
    Config cfg;
    DiscordStatus snapshot;
    std::vector<DiscordEvent> events;
    unsigned long long wake_gen = 0;
};

DiscordWebhook::DiscordWebhook() : shared_(new Shared()) {}

DiscordWebhook::~DiscordWebhook() {
    stop();
    delete shared_;
    shared_ = nullptr;
}

void DiscordWebhook::set_snapshot(const DiscordStatus& status) {
    std::lock_guard<std::mutex> lock(shared_->mu);
    shared_->snapshot = status;
}

void DiscordWebhook::push_event(DiscordEvent event) {
    {
        std::lock_guard<std::mutex> lock(shared_->mu);
        if (shared_->events.size() >= 64) shared_->events.erase(shared_->events.begin());
        shared_->events.push_back(std::move(event));
    }
    shared_->cv.notify_all();
}

void DiscordWebhook::apply(const Config& cfg) {
    const bool enabled = cfg.discord_enabled;
    const std::string url = cfg.discord_webhook_url;
    const int interval = std::clamp(cfg.discord_interval_min, 1, 10080);
    const bool shots = cfg.discord_screenshots;

    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(shared_->mu);
        changed = enabled != shared_->cfg.discord_enabled ||
                  url != shared_->cfg.discord_webhook_url ||
                  interval != shared_->cfg.discord_interval_min ||
                  shots != shared_->cfg.discord_screenshots;
        shared_->cfg.discord_enabled = enabled;
        shared_->cfg.discord_webhook_url = url;
        shared_->cfg.discord_interval_min = interval;
        shared_->cfg.discord_screenshots = shots;
        if (changed) ++shared_->wake_gen;
    }

    std::lock_guard<std::mutex> alock(apply_mu_);
    if (worker_ && WaitForSingleObject(worker_, 0) == WAIT_OBJECT_0) {
        CloseHandle(worker_);
        worker_ = nullptr;
        running_ = false;
    }
    if (!enabled || url.empty()) {
        if (worker_) stop_worker_locked();
        return;
    }
    if (!worker_) {
        stop_requested_ = false;
        running_ = true;
        worker_ = CreateThread(nullptr, 0, worker_entry, this, 0, nullptr);
        if (!worker_) running_ = false;
    } else if (changed) {
        shared_->cv.notify_all();
    }
}

void DiscordWebhook::stop_worker_locked() {
    stop_requested_ = true;
    shared_->cv.notify_all();
    if (worker_) {
        WaitForSingleObject(worker_, 15000);
        CloseHandle(worker_);
        worker_ = nullptr;
    }
    stop_requested_ = false;
    running_ = false;
}

void DiscordWebhook::stop() {
    std::lock_guard<std::mutex> alock(apply_mu_);
    if (worker_) stop_worker_locked();
    if (test_worker_) {
        WaitForSingleObject(test_worker_, 15000);
        CloseHandle(test_worker_);
        test_worker_ = nullptr;
    }
}

bool DiscordWebhook::send_test() {
    Config cfg;
    DiscordStatus snap;
    {
        std::lock_guard<std::mutex> lock(shared_->mu);
        cfg = shared_->cfg;
        snap = shared_->snapshot;
    }
    if (cfg.discord_webhook_url.empty()) return false;
    if (running_.load() && worker_) {
        DiscordEvent ev;
        ev.type = DiscordEventType::Test;
        ev.status = snap;
        ev.time = local_hms();
        push_event(std::move(ev));
        return true;
    }
    std::lock_guard<std::mutex> alock(apply_mu_);
    if (test_worker_) {
        if (WaitForSingleObject(test_worker_, 0) == WAIT_OBJECT_0) {
            CloseHandle(test_worker_);
            test_worker_ = nullptr;
        } else {
            return false;
        }
    }
    test_worker_ = CreateThread(nullptr, 0, test_entry, this, 0, nullptr);
    return test_worker_ != nullptr;
}

DWORD WINAPI DiscordWebhook::worker_entry(LPVOID self) {
    static_cast<DiscordWebhook*>(self)->worker();
    return 0;
}

DWORD WINAPI DiscordWebhook::test_entry(LPVOID self) {
    static_cast<DiscordWebhook*>(self)->test_once();
    return 0;
}

void DiscordWebhook::test_once() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Config cfg;
    DiscordStatus snap;
    {
        std::lock_guard<std::mutex> lock(shared_->mu);
        cfg = shared_->cfg;
        snap = shared_->snapshot;
    }
    const auto logo = load_logo_thumb();
    std::vector<Attachment> files;
    bool has_logo = false, has_shot = false;
    add_media(cfg, logo, files, has_logo, has_shot);
    const std::string embed = build_connected_embed(snap, false, cfg.discord_screenshots, has_logo, has_shot);
    std::string ctype, body;
    build_http_body(payload_json(embed), files, ctype, body);
    post_request(cfg.discord_webhook_url, ctype, body);
    CoUninitialize();
}

void DiscordWebhook::worker() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto logo = load_logo_thumb();
    using clock = std::chrono::steady_clock;
    clock::time_point next_periodic = clock::now();
    bool first = true;

    auto post_embed = [&](const Config& cfg, const std::string& embed,
                          std::vector<Attachment>& files) {
        std::string ctype, body;
        build_http_body(payload_json(embed), files, ctype, body);
        post_request(cfg.discord_webhook_url, ctype, body);
    };

    while (true) {
        Config cfg;
        DiscordStatus snap;
        std::vector<DiscordEvent> events;
        unsigned long long gen = 0;
        {
            std::lock_guard<std::mutex> lock(shared_->mu);
            if (stop_requested_.load()) break;
            cfg = shared_->cfg;
            snap = shared_->snapshot;
            events.swap(shared_->events);
            gen = shared_->wake_gen;
        }
        if (!cfg.discord_enabled || cfg.discord_webhook_url.empty()) break;

        const int interval_min = std::clamp(cfg.discord_interval_min, 1, 10080);
        const auto interval = std::chrono::minutes(interval_min);
        const auto now = clock::now();

        if (first) {
            first = false;
            next_periodic = now + interval;
            if (snap.running) {
                std::vector<Attachment> files;
                bool hl = false, hs = false;
                add_media(cfg, logo, files, hl, hs);
                post_embed(cfg, build_status_embed(snap, hl, hs), files);
            } else if (events.empty()) {
                std::vector<Attachment> files;
                bool hl = false, hs = false;
                add_media(cfg, logo, files, hl, hs);
                post_embed(cfg, build_connected_embed(snap, true, cfg.discord_screenshots, hl, hs), files);
            }
        }

        for (const auto& ev : events) {
            if (stop_requested_.load()) break;
            std::vector<Attachment> files;
            bool hl = false, hs = false;
            add_media(cfg, logo, files, hl, hs);
            std::string embed;
            switch (ev.type) {
                case DiscordEventType::SessionStart:    embed = build_start_embed(ev, hl, hs); break;
                case DiscordEventType::BaselineLocked:  embed = build_baseline_embed(ev, hl, hs); break;
                case DiscordEventType::LevelUp:         embed = build_levelup_embed(ev, hl, hs); break;
                case DiscordEventType::SessionStop:     embed = build_stop_embed(ev, hl, hs); break;
                case DiscordEventType::OcrFailed:       embed = build_ocrfail_embed(ev, hl, hs); break;
                case DiscordEventType::Test:
                default:
                    embed = build_connected_embed(ev.status, false, cfg.discord_screenshots, hl, hs);
                    break;
            }
            post_embed(cfg, embed, files);
            if (ev.type == DiscordEventType::SessionStart ||
                ev.type == DiscordEventType::SessionStop ||
                ev.type == DiscordEventType::Test) {
                next_periodic = clock::now() + interval;
            }
        }

        const auto after_events = clock::now();
        if (after_events >= next_periodic) {
            if (snap.running) {
                std::vector<Attachment> files;
                bool hl = false, hs = false;
                add_media(cfg, logo, files, hl, hs);
                post_embed(cfg, build_status_embed(snap, hl, hs), files);
            }
            next_periodic = after_events + interval;
        }

        if (stop_requested_.load()) break;
        {
            std::unique_lock<std::mutex> lock(shared_->mu);
            shared_->cv.wait_until(lock, next_periodic, [&] {
                return stop_requested_.load() || !shared_->events.empty() || shared_->wake_gen != gen;
            });
            if (stop_requested_.load()) break;
            if (shared_->wake_gen != gen) {
                // Configuration changed: adopt the new interval from now.
                const int ni = std::clamp(shared_->cfg.discord_interval_min, 1, 10080);
                next_periodic = clock::now() + std::chrono::minutes(ni);
            }
        }
    }

    running_ = false;
    CoUninitialize();
}

bool DiscordWebhook::post_request(const std::string& url, const std::string& content_type,
                                  const std::string& body) {
    bool ok = false;
    int status = 0;

    if (!url.empty()) {
        std::wstring wurl;
        const int wn = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), static_cast<int>(url.size()), nullptr, 0);
        if (wn > 0) {
            wurl.resize(static_cast<size_t>(wn));
            MultiByteToWideChar(CP_UTF8, 0, url.c_str(), static_cast<int>(url.size()), wurl.data(), wn);
        }
        URL_COMPONENTSW comps{};
        comps.dwStructSize = sizeof(comps);
        comps.dwSchemeLength = static_cast<DWORD>(-1);
        comps.dwHostNameLength = static_cast<DWORD>(-1);
        comps.dwUrlPathLength = static_cast<DWORD>(-1);
        comps.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!wurl.empty() && InternetCrackUrlW(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &comps)) {
            std::wstring host(comps.lpszHostName ? comps.lpszHostName : L"", comps.dwHostNameLength);
            std::wstring path(comps.lpszUrlPath ? comps.lpszUrlPath : L"", comps.dwUrlPathLength);
            if (comps.dwExtraInfoLength > 0 && comps.lpszExtraInfo)
                path.append(comps.lpszExtraInfo, comps.dwExtraInfoLength);
            const bool https = comps.nScheme == INTERNET_SCHEME_HTTPS;
            INTERNET_PORT port = comps.nPort;
            if (port == INTERNET_INVALID_PORT_NUMBER || port == 0)
                port = https ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;

            HINTERNET hInt = InternetOpenW(L"RiftDiscord/2.0", INTERNET_OPEN_TYPE_PRECONFIG,
                                           nullptr, nullptr, 0);
            if (hInt) {
                int timeout_ms = 6000;
                InternetSetOptionW(hInt, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout_ms, sizeof(timeout_ms));
                InternetSetOptionW(hInt, INTERNET_OPTION_SEND_TIMEOUT, &timeout_ms, sizeof(timeout_ms));
                InternetSetOptionW(hInt, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout_ms, sizeof(timeout_ms));
                HINTERNET hConn = InternetConnectW(hInt, host.c_str(), port, nullptr, nullptr,
                                                   INTERNET_SERVICE_HTTP, 0, 0);
                if (hConn) {
                    const wchar_t* accept[] = { L"application/json", nullptr };
                    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE;
                    if (https) flags |= INTERNET_FLAG_SECURE;
                    HINTERNET hReq = HttpOpenRequestW(hConn, L"POST", path.c_str(), nullptr, nullptr,
                                                      accept, flags, 0);
                    if (hReq) {
                        const std::wstring headers = L"Content-Type: " +
                            std::wstring(content_type.begin(), content_type.end()) + L"\r\n";
                        const BOOL sent = HttpSendRequestW(
                            hReq, headers.c_str(), static_cast<DWORD>(-1),
                            body.empty() ? nullptr : const_cast<char*>(body.data()),
                            static_cast<DWORD>(body.size()));
                        if (sent) {
                            DWORD sc = 0, slen = sizeof(sc);
                            if (HttpQueryInfoW(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER,
                                               &sc, &slen, nullptr))
                                status = static_cast<int>(sc);
                            ok = status >= 200 && status < 300;
                        }
                        InternetCloseHandle(hReq);
                    }
                    InternetCloseHandle(hConn);
                }
                InternetCloseHandle(hInt);
            }
        }
    }

    last_ok_ = ok;
    last_result_ = status > 0 ? status : -1;
    return ok;
}

} // namespace af
