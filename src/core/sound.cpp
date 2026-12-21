#include "core/sound.h"

#include "core/memory.h"

#include <windows.h>
#include <mmsystem.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace af {
namespace sound {

namespace {

constexpr int kRate = 44100;

std::string base_dir() {
    wchar_t buffer[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    std::wstring path(buffer, len);
    const auto slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash);
    return af::to_utf8(path);
}

void append_note(std::vector<double>& out, double freq, double dur, double vol) {
    const int n = (std::max)(1, static_cast<int>(kRate * dur));
    const int atk = (std::max)(1, static_cast<int>(kRate * 0.006));
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kRate;
        double env;
        if (i < atk) env = static_cast<double>(i) / atk;
        else env = n > atk ? static_cast<double>(n - i) / (n - atk) : 0.0;
        env *= env;
        out.push_back(std::sin(2.0 * 3.14159265358979323846 * freq * t) * vol * env);
    }
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void put_tag(std::vector<uint8_t>& out, const char* tag) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(tag[i]));
}

std::vector<uint8_t> make_wav(const std::vector<double>& samples) {
    std::vector<uint8_t> frames;
    for (double s : samples) {
        const double clamped = (std::max)(-1.0, (std::min)(1.0, s));
        put_u16(frames, static_cast<uint16_t>(static_cast<int16_t>(clamped * 32767)));
    }
    std::vector<uint8_t> wav;
    const uint32_t n = static_cast<uint32_t>(frames.size());
    put_tag(wav, "RIFF");
    put_u32(wav, 36 + n);
    put_tag(wav, "WAVE");
    put_tag(wav, "fmt ");
    put_u32(wav, 16);
    put_u16(wav, 1);
    put_u16(wav, 1);
    put_u32(wav, kRate);
    put_u32(wav, kRate * 2);
    put_u16(wav, 2);
    put_u16(wav, 16);
    put_tag(wav, "data");
    put_u32(wav, n);
    wav.insert(wav.end(), frames.begin(), frames.end());
    return wav;
}

std::string fallback(const std::string& name) {
    std::vector<double> samples;
    if (name == "tab") {
        append_note(samples, 1180.0, 0.045, 0.20);
        append_note(samples, 1560.0, 0.040, 0.16);
    } else if (name == "on") {
        append_note(samples, 523.25, 0.075, 0.26);
        append_note(samples, 659.25, 0.075, 0.26);
        append_note(samples, 783.99, 0.110, 0.28);
    } else if (name == "off") {
        append_note(samples, 783.99, 0.075, 0.26);
        append_note(samples, 659.25, 0.075, 0.26);
        append_note(samples, 523.25, 0.110, 0.26);
    } else {
        return {};
    }
    const std::vector<uint8_t> wav = make_wav(samples);
    char temp[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, temp);
    const std::string path = std::string(temp) + "autofarm_" + name + ".wav";
    HANDLE file = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    DWORD written = 0;
    WriteFile(file, wav.data(), static_cast<DWORD>(wav.size()), &written, nullptr);
    CloseHandle(file);
    return path;
}

} // namespace

void play(const std::string& name) {
    if (name != "tab" && name != "on" && name != "off") return;
    std::string path = base_dir() + "\\assets\\sounds\\" + name + ".wav";
    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        path = fallback(name);
    }
    if (path.empty()) return;
    PlaySoundA(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}

} // namespace sound
} // namespace af
