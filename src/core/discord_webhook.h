#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <windows.h>

#include "core/config.h"

namespace af {

// Posts the macro status to a Discord webhook on a fixed interval.
// Best-effort: failures do not interrupt the macro. The UI thread owns the
// public configuration; the worker thread reads it under a mutex.
class DiscordWebhook {
public:
    DiscordWebhook();
    ~DiscordWebhook();

    // Reconfigure from af::Config. Starts/stops/restarts the worker as needed.
    void apply(const Config& cfg);
    // Supplies a thread-safe getter that returns the current macro status text.
    void set_status_getter(std::function<std::string()> getter);
    void stop();

    bool is_running() const { return running_.load(); }
    bool last_post_ok() const { return last_ok_.load(); }
    int last_post_result() const { return last_result_.load(); }

private:
    static DWORD WINAPI worker_entry(LPVOID self);
    void worker();
    bool post_message(const std::string& url, const std::string& content);

    Config cfg_;
    std::function<std::string()> status_getter_;
    mutable std::mutex mu_;
    std::mutex apply_mu_;      // protects creating/destroying the worker: avoids duplicate threads
    std::condition_variable cv_;
    HANDLE worker_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> last_ok_{false};
    std::atomic<int> last_result_{0};
};

} // namespace af
