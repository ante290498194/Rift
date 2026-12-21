#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <windows.h>

#include "core/config.h"

namespace af {

// Latest session/overlay values that the UI thread publishes for the webhook
// worker. A copy is stored under the webhook's mutex on every call.
struct DiscordStatus {
    bool running = false;
    int kills = 0;
    std::string uptime = "00:00:00";
    std::string action = "Idle";
    std::string version;
    std::string island;
    std::string tool;

    // Screen OCR state (same data shown in the Overlay page and the overlay card).
    bool has_ocr = false;          // reading enabled and both regions configured
    bool money_ok = false;
    long long money = 0;
    bool level_ok = false;
    int level = 0;
    std::string ocr_time;          // local HH:MM:SS of the last OCR read

    // Session baseline (first successful read of the session) and display values.
    bool base_money_ok = false;
    long long base_money = 0;
    bool base_level_ok = false;
    int base_level = 0;
    bool has_money = false;        // any value to show (OCR or stored overlay value)
    long long shown_money = 0;
    bool has_level = false;
    int shown_level = 0;
};

enum class DiscordEventType {
    SessionStart,
    BaselineLocked,
    LevelUp,
    SessionStop,
    OcrFailed,
    Test,
};

// An event card queued by the UI thread and posted by the worker as its own
// embed. The status snapshot is frozen at the moment the event happens.
struct DiscordEvent {
    DiscordEventType type = DiscordEventType::Test;
    DiscordStatus status;
    std::string time;              // local HH:MM:SS
    std::string detail;            // OcrFailed: error detail
    int old_level = 0;
    int new_level = 0;
};

// Posts rich Discord embed cards (with screenshots) for the farming session.
// Best-effort: network failures never interrupt the macro. The UI thread owns
// the configuration; the worker reads snapshots under a mutex.
class DiscordWebhook {
public:
    DiscordWebhook();
    ~DiscordWebhook();

    // Reconfigure from af::Config. Starts/stops/restarts the worker as needed.
    void apply(const Config& cfg);
    void stop();

    // Publish the latest status (called every frame on the UI thread).
    void set_snapshot(const DiscordStatus& status);
    // Queue an event card; wakes the worker immediately.
    void push_event(DiscordEvent event);
    // Queue/send a test card using the configured URL, even if the webhook is
    // currently disabled. Returns false when there is no URL or a test is busy.
    bool send_test();

    bool is_running() const { return running_.load(); }
    bool last_post_ok() const { return last_ok_.load(); }
    int last_post_result() const { return last_result_.load(); }

private:
    struct Shared;
    Shared* shared_ = nullptr;

    std::mutex apply_mu_;          // protects creating/destroying worker threads
    HANDLE worker_ = nullptr;
    HANDLE test_worker_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> last_ok_{false};
    std::atomic<int> last_result_{0};

    static DWORD WINAPI worker_entry(LPVOID self);
    static DWORD WINAPI test_entry(LPVOID self);
    void worker();
    void test_once();
    void stop_worker_locked();
    bool post_request(const std::string& url, const std::string& content_type,
                      const std::string& body);
};

} // namespace af
