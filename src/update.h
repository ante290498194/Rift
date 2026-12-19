#pragma once
#include <windows.h>
#include <string>

extern std::wstring g_updVersion;
extern std::wstring g_updUrl;
extern bool g_updAvailable;
extern bool g_updChecked;
extern bool g_updChecking;
extern bool g_updDownloading;
extern bool g_updDownloaded;
extern bool g_updError;
extern std::wstring g_updInstallerPath;

void CheckForUpdate();
bool DownloadUpdate(const std::wstring& url, std::wstring& outPath);
DWORD WINAPI UpdateDownloadThread(LPVOID);
