#include "core/memory.h"

#include <windows.h>
#include <tlhelp32.h>

#include <chrono>
#include <cstring>

namespace af {

namespace {

constexpr DWORD kProcessVmRead = 0x0010;
constexpr DWORD kProcessQueryInformation = 0x0400;

// Read-only: the macro never asks for PROCESS_VM_WRITE or PROCESS_VM_OPERATION.
constexpr DWORD kReadMask = kProcessVmRead | kProcessQueryInformation;

} // namespace

std::string to_utf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

long long now_ms() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration_cast<milliseconds>(steady_clock::now() - start).count();
}

uint32_t find_process(const std::string& name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    std::string target = name;
    for (char& c : target) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    uint32_t pid = 0;
    if (Process32FirstW(snap, &entry)) {
        do {
            std::string exe = to_utf8(std::wstring(entry.szExeFile));
            for (char& c : exe) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
            if (exe == target) {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return pid;
}

uint64_t get_module_base(uint32_t pid) {
    for (DWORD flags : {static_cast<DWORD>(TH32CS_SNAPMODULE),
                        static_cast<DWORD>(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32)}) {
        HANDLE snap = CreateToolhelp32Snapshot(flags, pid);
        if (snap == INVALID_HANDLE_VALUE) continue;
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        uint64_t base = 0;
        uint64_t fallback = 0;
        if (Module32FirstW(snap, &entry)) {
            do {
                if (!fallback) fallback = reinterpret_cast<uint64_t>(entry.modBaseAddr);
                std::string mod = to_utf8(std::wstring(entry.szModule));
                for (char& c : mod) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                if (mod == "robloxplayerbeta.exe") {
                    base = reinterpret_cast<uint64_t>(entry.modBaseAddr);
                    break;
                }
            } while (Module32NextW(snap, &entry));
        }
        CloseHandle(snap);
        if (base) return base;
        if (fallback) return fallback;
    }
    return 0;
}

uint32_t foreground_pid() {
    HWND hwnd = GetForegroundWindow();
    if (!hwnd) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

Memory::Memory(std::string process_name) : process_name_(std::move(process_name)) {
}

Memory::~Memory() { close(); }

bool Memory::attach() {
    const uint32_t pid = pinned_pid_ ? pinned_pid_ : find_process(process_name_);
    if (!pid) return false;
    if (pid != pid_ || !handle_) {
        close();
        // Plain Win32 open, same as the macro always did: no syscall stubs,
        // no write rights.
        handle_ = OpenProcess(kReadMask, FALSE, pid);
        pid_ = pid;
        base_ = handle_ ? get_module_base(pid) : 0;
    }
    return handle_ != nullptr && base_ != 0;
}

bool Memory::attach(uint32_t pid) {
    if (!pid) return false;
    pinned_pid_ = pid;
    return attach();
}

void Memory::close() {
    if (handle_) CloseHandle(reinterpret_cast<HANDLE>(handle_));
    handle_ = nullptr;
    pid_ = 0;
    base_ = 0;
}

bool Memory::read(uint64_t addr, void* out, size_t size) const {
    if (!out) return false;
    std::memset(out, 0, size);
    if (!handle_ || addr == 0 || size == 0) return false;

    SIZE_T got = 0;
    if (!ReadProcessMemory(reinterpret_cast<HANDLE>(handle_),
                           reinterpret_cast<LPCVOID>(addr), out, size, &got))
        return false;
    return got == size;
}

uint64_t Memory::u64(uint64_t addr) const {
    uint64_t v = 0;
    read(addr, &v, sizeof(v));
    return v;
}

uint32_t Memory::u32(uint64_t addr) const {
    uint32_t v = 0;
    read(addr, &v, sizeof(v));
    return v;
}

int32_t Memory::i32(uint64_t addr) const {
    int32_t v = 0;
    read(addr, &v, sizeof(v));
    return v;
}

float Memory::f32(uint64_t addr) const {
    float v = 0.0f;
    read(addr, &v, sizeof(v));
    return v;
}

uint16_t Memory::u16(uint64_t addr) const {
    uint16_t v = 0;
    read(addr, &v, sizeof(v));
    return v;
}

uint8_t Memory::u8(uint64_t addr) const {
    uint8_t v = 0;
    read(addr, &v, sizeof(v));
    return v;
}

std::string Memory::string(uint64_t addr) const {
    if (!addr) return {};
    const int32_t length = i32(addr + 0x10);
    if (length <= 0 || length > 2000) return {};
    uint64_t pos = addr;
    if (length >= 16) {
        pos = u64(addr);
        if (!pos) return {};
    }
    std::vector<char> buffer(static_cast<size_t>(length) + 1, '\0');
    read(pos, buffer.data(), static_cast<size_t>(length));
    buffer.back() = '\0';
    std::string out(buffer.data());
    const auto zero = out.find('\0');
    if (zero != std::string::npos) out.resize(zero);
    return out;
}

} // namespace af
