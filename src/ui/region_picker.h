#pragma once

#include <windows.h>

namespace af { struct Config; }

// Full-screen, top-most overlay used to place the two OCR capture regions
// (money and level) over the game HUD. The screen is dimmed except for the
// two boxes, which can be dragged and resized with the mouse. Non-modal:
// the owner pumps messages as usual and calls poll() once per frame.
class RegionPicker {
public:
    RegionPicker();
    ~RegionPicker();
    RegionPicker(const RegionPicker&) = delete;
    RegionPicker& operator=(const RegionPicker&) = delete;

    // Shows the picker (creating its window on first use).
    bool open(HWND owner, af::Config* cfg, const float accent[3]);
    // Hides it without saving.
    void close();
    bool is_open() const;

    // 1 = saved (the rects have been written to cfg and saved), -1 = cancelled,
    // 0 = nothing pending. Call every frame.
    int poll(af::Config* cfg);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};
