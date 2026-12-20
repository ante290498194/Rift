#include "core/discord_webhook.h"

#include <windows.h>
#include <wininet.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <sstream>
#include <string>

#pragma comment(lib, "wininet.lib")

namespace af {

namespace {

// Escapes a string for inclusion as a JSON string value.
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

std::string build_payload(const std::string& status) {
    std::ostringstream oss;
    oss << R"({"content":")";
    oss << json_escape(status);
    oss << R"("})";
    return oss.str();
}

} // namespace

DiscordWebhook::DiscordWebhook() = default;

DiscordWebhook::~DiscordWebhook() {
    stop();
}

void DiscordWebhook::set_status_getter(std::function<std::string()> getter) {
    std::lock_guard<std::mutex> lock(mu_);
    status_getter_ = std::move(getter);
}

void DiscordWebhook::apply(const Config& cfg) {
    bool enabled = cfg.discord_enabled;
    std::string url = cfg.discord_webhook_url;
    int interval = cfg.discord_interval_min;
    if (interval < 1) interval = 1;

    bool need_stop = false;
    bool need_start = false;

    {
        std::lock_guard<std::mutex> lock(mu_);
        bool changed = (enabled != cfg_.discord_enabled) ||
                       (url != cfg_.discord_webhook_url) ||
                       (interval != cfg_.discord_interval_min);

        cfg_.discord_enabled = enabled;
        cfg_.discord_webhook_url = url;
        cfg_.discord_interval_min = interval;

        if (!changed) return;

        if (!enabled) need_stop = true;
        else if (!url.empty() && !running_) need_start = true;
        else if (url.empty()) running_ = false;
    }

    // Do not hold mu_ while waiting for the worker thread: the worker needs
    // mu_ to read the configuration, and holding it causes deadlock.
    if (need_stop) {
        std::lock_guard<std::mutex> alock(apply_mu_);
        stop_requested_ = true;
        cv_.notify_all();
        if (worker_) {
            WaitForSingleObject(worker_, 5000);
            CloseHandle(worker_);
            worker_ = nullptr;
        }
        stop_requested_ = false;
        running_ = false;
        return;
    }

    if (need_start) {
        std::lock_guard<std::mutex> alock(apply_mu_);
        if (running_) return;
        stop_requested_ = false;
        running_ = true;
        worker_ = CreateThread(nullptr, 0, worker_entry, this, 0, nullptr);
    }
}

void DiscordWebhook::stop() {
    {
        std::lock_guard<std::mutex> alock(apply_mu_);
        stop_requested_ = true;
        cv_.notify_all();
        if (worker_) {
            WaitForSingleObject(worker_, 5000);
            CloseHandle(worker_);
            worker_ = nullptr;
        }
        stop_requested_ = false;
        running_ = false;
    }
}

DWORD WINAPI DiscordWebhook::worker_entry(LPVOID self) {
    static_cast<DiscordWebhook*>(self)->worker();
    return 0;
}

void DiscordWebhook::worker() {
    while (!stop_requested_.load()) {
        std::string url;
        int interval_min = 5;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (!cfg_.discord_enabled) {
                running_ = false;
                return;
            }
            url = cfg_.discord_webhook_url;
            interval_min = cfg_.discord_interval_min;
            if (interval_min < 1) interval_min = 1;
        }

        if (url.empty()) {
            running_ = false;
            return;
        }

        // Primer envío inmediato al iniciar el worker.
        {
            std::string status;
            if (status_getter_) status = status_getter_();
            if (!status.empty()) {
                bool ok = post_message(url, status);
                last_ok_ = ok;
                last_result_ = ok ? 200 : -1;
            }
        }

        if (stop_requested_.load()) break;

        // Esperar el intervalo antes del próximo envío.
        auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::minutes(interval_min);
        {
            std::unique_lock<std::mutex> wlock(mu_);
            cv_.wait_until(wlock, deadline, [this] { return stop_requested_.load(); });
        }
        if (stop_requested_.load()) break;
    }
    running_ = false;
}

bool DiscordWebhook::post_message(const std::string& url, const std::string& content) {
    if (content.empty()) return false;

    std::wstring wurl(url.begin(), url.end());

    URL_COMPONENTSW comps{};
    comps.dwStructSize = sizeof(comps);
    comps.dwSchemeLength = (DWORD)-1;
    comps.dwHostNameLength = (DWORD)-1;
    comps.dwUrlPathLength = (DWORD)-1;
    comps.dwExtraInfoLength = (DWORD)-1;
    if (!InternetCrackUrlW(wurl.c_str(), 0, 0, &comps)) {
        return false;
    }

    std::wstring host(comps.lpszHostName, comps.dwHostNameLength);
    std::wstring path(comps.lpszUrlPath, comps.dwUrlPathLength);
    if (comps.dwExtraInfoLength > 0 && comps.lpszExtraInfo) {
        path += L"?";
        path.append(comps.lpszExtraInfo, comps.dwExtraInfoLength);
    }
    INTERNET_PORT port = comps.nPort ? comps.nPort : INTERNET_DEFAULT_HTTPS_PORT;

    HINTERNET hInt = InternetOpenW(L"RiftDiscord/1.0", INTERNET_OPEN_TYPE_PRECONFIG,
                                   nullptr, nullptr, 0);
    if (!hInt) return false;

    HINTERNET hConnect = InternetConnectW(hInt, host.c_str(), port, nullptr, nullptr,
                                          INTERNET_SERVICE_HTTP, 0, 0);
    if (!hConnect) { InternetCloseHandle(hInt); return false; }

    const wchar_t* accept_types[] = { L"application/json", nullptr };
    LPCWSTR content_type = L"Content-Type: application/json\r\n";
    std::string payload = build_payload(content);

    HINTERNET hReq = HttpOpenRequestW(hConnect, L"POST", path.c_str(), nullptr, nullptr,
                                      accept_types, INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD, 0);
    if (!hReq) { InternetCloseHandle(hConnect); InternetCloseHandle(hInt); return false; }

    BOOL sent = HttpSendRequestW(hReq, content_type, (DWORD)-1,
                                 (LPVOID)payload.c_str(), (DWORD)payload.size());
    bool ok = sent != FALSE;

    InternetCloseHandle(hReq);
    InternetCloseHandle(hConnect);
    InternetCloseHandle(hInt);
    return ok;
}

} // namespace af
