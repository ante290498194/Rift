#pragma once

#include <map>
#include <string>

namespace af {

// Sends keyboard / mouse input to the focused window (same approach as the
// Python SendInput based implementation).
class Input {
public:
    Input();

    void down(const std::string& key);
    void up(const std::string& key);
    void press(const std::string& key, int hold_ms = 20);
    void tap(const std::string& key, int hold_ms = 45);

    void set_held(const std::string& key, bool on);
    void release_move_keys();
    // Sends the keydown again for the keys that are already held, without
    // touching the cached state. Used when the game may have missed an event
    // (window focus in/out) and would otherwise never see the key pressed.
    void reassert_held();

    void click_down();
    void click_up();
    void click();
    // Relative mouse movement (camera): positive dy looks down.
    void mouse_move(int dx, int dy);

    void type_char(char32_t ch);
    void type_text(const std::string& text);
    void press_key(const std::string& spec);

    void stop();

    bool held(const std::string& key) const;
    bool click_down_state() const { return click_down_state_; }

private:
    void key_event(unsigned short vk, bool up);
    void unicode_char(char32_t ch);

    std::map<std::string, bool> held_;
    bool click_down_state_ = false;
};

} // namespace af
