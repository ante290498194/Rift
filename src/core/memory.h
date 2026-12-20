#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace af {

// Milliseconds monotonic clock (same role as Python's perf_counter based now_ms).
long long now_ms();

// Converts a wide (UTF-16) Windows path to UTF-8 so accented paths keep working.
std::string to_utf8(const std::wstring& wide);

inline std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

// Process memory access of the macro: OpenProcess with PROCESS_VM_READ and
// ReadProcessMemory. The handle is read-only (no VM_WRITE / VM_OPERATION), so
// nothing in the macro can modify Roblox even by mistake.
class Memory {
public:
    explicit Memory(std::string process_name);
    ~Memory();

    bool attach();
    // Attach to one exact client (the picker lists several) and keep it: the
    // following attach() calls stay on this pid instead of the first one in
    // the process list.
    bool attach(uint32_t pid);
    void pin_pid(uint32_t pid) { pinned_pid_ = pid; }
    void close();

    bool handle() const { return handle_ != nullptr; }
    uint32_t pid() const { return pid_; }
    uint64_t base() const { return base_; }

    bool read(uint64_t addr, void* out, size_t size) const;

    uint64_t u64(uint64_t addr) const;
    uint32_t u32(uint64_t addr) const;
    int32_t i32(uint64_t addr) const;
    float f32(uint64_t addr) const;
    uint16_t u16(uint64_t addr) const;
    uint8_t u8(uint64_t addr) const;
    std::string string(uint64_t addr) const;

private:
    std::string process_name_;
    uint32_t pinned_pid_ = 0;
    void* handle_ = nullptr;
    uint32_t pid_ = 0;
    uint64_t base_ = 0;
};

uint32_t find_process(const std::string& name);
uint64_t get_module_base(uint32_t pid);
uint32_t foreground_pid();

} // namespace af
