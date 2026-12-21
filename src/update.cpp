#include <windows.h>
#include "update.h"
#include <wininet.h>
#include <string>
#include <shlobj.h>

#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "shell32.lib")

std::wstring g_updVersion;
std::wstring g_updUrl;
bool g_updAvailable = false;
bool g_updChecked = false;
bool g_updChecking = false;
bool g_updDownloading = false;
bool g_updDownloaded = false;
bool g_updError = false;
std::wstring g_updInstallerPath;

static std::string StripV(const std::string& s) {
    if (!s.empty() && s[0] == 'v') return s.substr(1);
    return s;
}

static int VersionCompare(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        long long na = 0, nb = 0;
        while (i < a.size() && a[i] >= '0' && a[i] <= '9') { na = na * 10 + (a[i] - '0'); i++; }
        while (j < b.size() && b[j] >= '0' && b[j] <= '9') { nb = nb * 10 + (b[j] - '0'); j++; }
        if (na < nb) return -1;
        if (na > nb) return 1;
        if (i < a.size()) i++;
        if (j < b.size()) j++;
    }
    return 0;
}

static std::wstring Utf8ToW(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static bool JsonFind(const std::string& json, const char* key, std::string& out) {
    size_t pos = json.find(key);
    if (pos == std::string::npos) return false;
    size_t qs = json.find('"', pos + strlen(key));
    if (qs == std::string::npos) return false;
    size_t qe = json.find('"', qs + 1);
    if (qe == std::string::npos) return false;
    out = json.substr(qs + 1, qe - qs - 1);
    return true;
}

static bool FindExeUrl(const std::string& json, std::string& outUrl) {
    size_t pos = 0;
    const char* key = "\"browser_download_url\"";
    size_t keylen = strlen(key);
    while ((pos = json.find(key, pos)) != std::string::npos) {
        size_t qs = json.find('"', pos + keylen);
        if (qs == std::string::npos) return false;
        qs = json.find('"', qs + 1);
        if (qs == std::string::npos) return false;
        size_t qe = json.find('"', qs + 1);
        if (qe == std::string::npos) return false;
        std::string url = json.substr(qs + 1, qe - qs - 1);
        if (url.size() >= 4 && url.compare(url.size() - 4, 4, ".exe") == 0) {
            outUrl = url;
            return true;
        }
        pos = qe + 1;
    }
    return false;
}

static bool DownloadFile(const std::wstring& url, const std::wstring& outPath) {
    HINTERNET hInt = InternetOpenW(L"RiftUpdater/1.0", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!hInt) return false;
    HINTERNET hUrl = InternetOpenUrlW(hInt, url.c_str(), nullptr, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE, 0);
    if (!hUrl) { InternetCloseHandle(hInt); return false; }
    HANDLE hFile = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) { InternetCloseHandle(hUrl); InternetCloseHandle(hInt); return false; }
    char buf[8192];
    DWORD rd = 0, wr = 0;
    bool ok = true;
    while (InternetReadFile(hUrl, buf, sizeof(buf), &rd) && rd > 0) {
        if (!WriteFile(hFile, buf, rd, &wr, nullptr) || wr != rd) { ok = false; break; }
    }
    CloseHandle(hFile);
    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInt);
    return ok;
}

static DWORD WINAPI UpdateDownloadThread(LPVOID) {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    std::wstring installerPath = std::wstring(temp) + L"Rift_Setup_Update.exe";

    if (!DownloadFile(g_updUrl, installerPath)) {
        g_updError = true;
        g_updDownloading = false;
        return 0;
    }

    g_updInstallerPath = installerPath;
    g_updDownloaded = true;
    g_updDownloading = false;
    return 0;
}

static DWORD WINAPI UpdateCheckThread(LPVOID) {
    HINTERNET hInt = InternetOpenW(L"RiftUpdater/1.0", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!hInt) { g_updChecked = true; return 0; }
    HINTERNET hUrl = InternetOpenUrlW(hInt, L"https://api.github.com/repos/ante290498194/Rift/releases/latest",
        nullptr, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE, 0);
    if (!hUrl) { InternetCloseHandle(hInt); g_updChecked = true; return 0; }
    char buf[8192];
    std::string resp;
    DWORD rd = 0;
    while (InternetReadFile(hUrl, buf, sizeof(buf), &rd) && rd > 0)
        resp.append(buf, rd);
    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInt);

    std::string tag, url;
    if (JsonFind(resp, "\"tag_name\"", tag) && FindExeUrl(resp, url)) {
        std::string cur = StripV(APP_VERSION);
        std::string newest = StripV(tag);
        if (VersionCompare(newest, cur) > 0) {
            g_updVersion = Utf8ToW(tag);
            g_updUrl = Utf8ToW(url);
            g_updAvailable = true;
        }
    }
    g_updChecked = true;
    return 0;
}

void CheckForUpdate() {
    if (g_updChecked || g_updChecking) return;
    g_updChecking = true;
    CreateThread(nullptr, 0, UpdateCheckThread, nullptr, 0, nullptr);
}

bool DownloadUpdate(const std::wstring& url, std::wstring& outPath) {
    return DownloadFile(url, outPath);
}
