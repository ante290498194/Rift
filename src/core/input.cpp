#include "core/input.h"

#include <windows.h>
#include <process.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <unordered_map>

namespace af {

namespace {

constexpr DWORD kInputMouse = 0;
constexpr DWORD kInputKeyboard = 1;
constexpr DWORD kKeyeventfKeyup = 0x0002;
constexpr DWORD kKeyeventfUnicode = 0x0004;
constexpr DWORD kKeyeventfScancode = 0x0008;
constexpr DWORD kMouseeventfLeftdown = 0x0002;
constexpr DWORD kMouseeventfLeftup = 0x0004;
constexpr DWORD kMouseeventfMove = 0x0001;
constexpr UINT kMapvkVkToVsc = 0;

constexpr unsigned short kVkShift = 0x10;
constexpr unsigned short kVkControl = 0x11;
constexpr unsigned short kVkRmenu = 0xA5;

const std::unordered_map<std::string, unsigned short>& vk_map() {
    // Keys the macro presses by name. Punctuation is NOT listed here: those are
    // resolved through the keyboard layout (see press_key), so "\\", ";" or
    // "ç" land on the physical key this PC actually uses for them.
    static const std::unordered_map<std::string, unsigned short> map = {
        {"a", 0x41}, {"b", 0x42}, {"c", 0x43}, {"d", 0x44}, {"e", 0x45},
        {"f", 0x46}, {"g", 0x47}, {"h", 0x48}, {"i", 0x49}, {"j", 0x4A},
        {"k", 0x4B}, {"l", 0x4C}, {"m", 0x4D}, {"n", 0x4E}, {"o", 0x4F},
        {"p", 0x50}, {"q", 0x51}, {"r", 0x52}, {"s", 0x53}, {"t", 0x54},
        {"u", 0x55}, {"v", 0x56}, {"w", 0x57}, {"x", 0x58}, {"y", 0x59},
        {"z", 0x5A},
        {"0", 0x30}, {"1", 0x31}, {"2", 0x32}, {"3", 0x33}, {"4", 0x34},
        {"5", 0x35}, {"6", 0x36}, {"7", 0x37}, {"8", 0x38}, {"9", 0x39},
        {"esc", 0x1B}, {"escape", 0x1B}, {"enter", 0x0D}, {"space", 0x20},
        {"tab", 0x09}, {"backspace", 0x08}, {"delete", 0x2E}, {"insert", 0x2D},
        {"home", 0x24}, {"end", 0x23}, {"pageup", 0x21}, {"pagedown", 0x22},
        {"leftarrow", 0x25}, {"uparrow", 0x26}, {"rightarrow", 0x27},
        {"downarrow", 0x28}, {"capslock", 0x14}, {"numlock", 0x90},
        {"printscreen", 0x2C}, {"pause", 0x13},
        {"shift", 0x10}, {"ctrl", 0x11}, {"alt", 0x12},
        {"f1", 0x70}, {"f2", 0x71}, {"f3", 0x72}, {"f4", 0x73}, {"f5", 0x74},
        {"f6", 0x75}, {"f7", 0x76}, {"f8", 0x77}, {"f9", 0x78}, {"f10", 0x79},
        {"f11", 0x7A}, {"f12", 0x7B},
    };
    return map;
}

unsigned short vk_of(const std::string& key) {
    std::string lower = key;
    for (char& c : lower) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    const auto it = vk_map().find(lower);
    return it == vk_map().end() ? 0 : it->second;
}

void send_input(const INPUT& inp) {
    SendInput(1, const_cast<INPUT*>(&inp), sizeof(INPUT));
}

void sleep_ms(int ms) {
    if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// UTF-8 decode of the first character. bytes receives how many bytes it takes,
// so the caller can tell a single character from a word.
char32_t utf8_first(const std::string& text, size_t& bytes) {
    bytes = 0;
    if (text.empty()) return 0;
    const unsigned char c = static_cast<unsigned char>(text[0]);
    char32_t cp = c;
    size_t extra = 0;
    if (c >= 0xF0) { cp = c & 0x07; extra = 3; }
    else if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
    else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
    bytes = std::min(extra + 1, text.size());
    for (size_t k = 1; k < bytes; ++k) {
        cp = (cp << 6) | (static_cast<unsigned char>(text[k]) & 0x3F);
    }
    return cp;
}

} // namespace

Input::Input() {
    held_ = {{"w", false}, {"a", false}, {"s", false}, {"d", false}};
}

void Input::key_event(unsigned short vk, bool up) {
    const UINT scan = MapVirtualKeyW(vk, kMapvkVkToVsc) & 0xFF;
    INPUT inp{};
    inp.type = kInputKeyboard;
    inp.ki.wVk = 0;
    inp.ki.wScan = static_cast<WORD>(scan);
    inp.ki.dwFlags = kKeyeventfScancode | (up ? kKeyeventfKeyup : 0);
    send_input(inp);
}

void Input::unicode_char(char32_t ch) {
    INPUT down{};
    down.type = kInputKeyboard;
    down.ki.wScan = static_cast<WORD>(ch);
    down.ki.dwFlags = kKeyeventfUnicode;
    send_input(down);

    INPUT up{};
    up.type = kInputKeyboard;
    up.ki.wScan = static_cast<WORD>(ch);
    up.ki.dwFlags = kKeyeventfUnicode | kKeyeventfKeyup;
    send_input(up);
}

void Input::down(const std::string& key) { key_event(vk_of(key), false); }
void Input::up(const std::string& key) { key_event(vk_of(key), true); }

void Input::press(const std::string& key, int hold_ms) {
    down(key);
    sleep_ms(hold_ms);
    up(key);
}

void Input::tap(const std::string& key, int hold_ms) { press(key, hold_ms); }

void Input::set_held(const std::string& key, bool on) {
    auto it = held_.find(key);
    if (it != held_.end() && it->second == on) return;
    key_event(vk_of(key), !on);
    held_[key] = on;
}

void Input::release_move_keys() {
    for (const char* key : {"w", "a", "s", "d"}) set_held(key, false);
}

void Input::reassert_held() {
    for (const auto& entry : held_) {
        if (entry.second) key_event(vk_of(entry.first), false);
    }
}

void Input::click_down() {
    INPUT inp{};
    inp.type = kInputMouse;
    inp.mi.dwFlags = kMouseeventfLeftdown;
    send_input(inp);
    click_down_state_ = true;
}

void Input::click_up() {
    INPUT inp{};
    inp.type = kInputMouse;
    inp.mi.dwFlags = kMouseeventfLeftup;
    send_input(inp);
    click_down_state_ = false;
}

void Input::click() {
    click_down();
    sleep_ms(20);
    click_up();
}

void Input::mouse_move(int dx, int dy) {
    INPUT inp{};
    inp.type = kInputMouse;
    inp.mi.dx = dx;
    inp.mi.dy = dy;
    inp.mi.dwFlags = kMouseeventfMove;
    send_input(inp);
}

void Input::type_char(char32_t ch) {
    const short r = VkKeyScanW(static_cast<wchar_t>(ch));
    if (r == -1) {
        unicode_char(ch);
        sleep_ms(10);
        return;
    }
    const auto vk = static_cast<unsigned short>(r & 0xFF);
    const auto state = static_cast<unsigned char>((r >> 8) & 0xFF);
    const bool shift = (state & 1) != 0;
    const bool ctrl = (state & 2) != 0;
    const bool altgr = (state & 4) != 0;
    if (shift) key_event(kVkShift, false);
    if (ctrl) key_event(kVkControl, false);
    if (altgr) key_event(kVkRmenu, false);
    key_event(vk, false);
    sleep_ms(20);
    key_event(vk, true);
    if (altgr) key_event(kVkRmenu, true);
    if (ctrl) key_event(kVkControl, true);
    if (shift) key_event(kVkShift, true);
    sleep_ms(10);
}

void Input::type_text(const std::string& text) {
    // UTF-8 decode so the "ç" navigation key works.
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        char32_t cp = c;
        size_t extra = 0;
        if (c >= 0xF0) { cp = c & 0x07; extra = 3; }
        else if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
        else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
        for (size_t k = 1; k <= extra && i + k < text.size(); ++k) {
            cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        }
        i += extra + 1;
        type_char(cp);
    }
}

void Input::press_key(const std::string& spec) {
    std::string trimmed;
    for (char c : spec) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') trimmed.push_back(c);
    }
    if (trimmed.empty()) return;
    if (vk_of(trimmed) != 0) {
        tap(trimmed);
        return;
    }
    // A single character ("\\", ";", "ç") is pressed as the physical key the
    // layout puts it on, not typed as text. Keys behind AltGr on layouts such
    // as the Spanish one go through the modifier dance of type_char, and the
    // game receives the same key code the player bound. Without this, a key
    // saved as "backslash" was sent to the game as the literal word.
    size_t bytes = 0;
    const char32_t ch = utf8_first(trimmed, bytes);
    if (ch != 0 && bytes == trimmed.size()) {
        type_char(ch);
        return;
    }
    type_text(trimmed);
}

void Input::stop() {
    for (auto& entry : held_) set_held(entry.first, false);
    if (click_down_state_) click_up();
    click_down_state_ = false;
}

bool Input::held(const std::string& key) const {
    const auto it = held_.find(key);
    return it != held_.end() && it->second;
}

} // namespace af
