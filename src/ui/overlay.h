#pragma once

#include <windows.h>
#include <cstddef>
#include <string>

namespace af { struct Config; }

// Session overlay shown while the macro runs. It is a small top-most glass
// card (Direct2D/DirectWrite on a per-pixel translucent layered window) that
// mirrors the Rift UI style: time, kills, editable money/level values and the
// amount earned for each one since the session started.
class SessionOverlay {
public:
    struct Fonts {
        const unsigned char* inter_medium = nullptr;
        size_t inter_medium_size = 0;
        const unsigned char* inter_semibold = nullptr;
        size_t inter_semibold_size = 0;
    };

    struct Frame {
        bool running = false;
        int kills = 0;
        std::string time;    // uptime, e.g. "00:02"
        std::string action;  // current bot step, e.g. "Starting in 1s..."
        bool light = false;  // follow the UI appearance (0 dark, 1 light)
        float accent[3] = { 0.02f, 0.48f, 1.0f };
        bool reduce_motion = false;
    };

    SessionOverlay();
    ~SessionOverlay();
    SessionOverlay(const SessionOverlay&) = delete;
    SessionOverlay& operator=(const SessionOverlay&) = delete;

    // font paths are the resolved asset paths for Font Awesome and the Rift logo.
    bool create(HINSTANCE inst, af::Config* cfg, const Fonts& fonts,
                const std::wstring& icon_font_path, const std::wstring& logo_path);
    void destroy();

    // Call once per UI frame. Shows/hides the card as the bot starts/stops,
    // processes pending input and repaints (throttled) while visible.
    void update(const Frame& frame);

    // Applies values read from the screen by OCR. The first successful read of
    // a session sets the "earned" baseline, so the card starts at +0.
    void set_detected(bool money_ok, long long money, bool level_ok, int level);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};
