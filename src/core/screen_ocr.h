#pragma once

#include <string>

namespace af {

// Reads the money and level values shown by the game with Windows.Media.Ocr.
// A worker thread captures the configured screen regions with GDI and extracts
// the text-coloured pixels first, so the game background behind the HUD text
// does not matter.
class ScreenOcr {
public:
    struct Region {
        int x = 0, y = 0, w = 0, h = 0;
        bool valid() const { return w >= 8 && h >= 8; }
    };

    struct Result {
        bool money_ok = false;
        long long money = 0;
        bool level_ok = false;
        int level = 0;
        std::string money_text;  // OCR text read from the money crop
        std::string level_text;  // OCR text read from the level crop
        std::string error;       // engine/capture failure, empty on success
    };

    ScreenOcr();
    ~ScreenOcr();
    ScreenOcr(const ScreenOcr&) = delete;
    ScreenOcr& operator=(const ScreenOcr&) = delete;

    // Starts the worker thread. The OCR engine is created in the background.
    bool start();
    void stop();

    // Queues a capture+OCR job. Ignored while another job is still running.
    void request(const Region& money, const Region& level);
    bool busy() const;
    // Fetches the newest finished result, if any, and clears it.
    bool take(Result& out);
    // True once the OCR engine is ready.
    bool available() const;
    std::string engine_error() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace af
