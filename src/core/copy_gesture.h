#pragma once

// The copy gesture that opens Spell check: Ctrl+C pressed twice quickly ("double"), held down
// ("hold"), or either of them ("both"). The keyboard hook feeds it every physical key event; it
// decides whether the event is passed on, swallowed, and whether the gesture is complete. No
// Win32 here, so it is unit tested.
//
// Ctrl+C itself is never swallowed: the program copies as usual. While Ctrl+C is held only the
// key repeats are swallowed (one copy, not twenty), and only where the gesture is allowed.

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

namespace kamil {

enum class CopyGestureMode { Off, Double, Hold, Both };

std::optional<CopyGestureMode> parse_copy_gesture(std::string_view text);  // "off" | "double" | "hold" | "both"

class CopyGesture {
public:
    static constexpr uint32_t kDoubleMs = 400;  // the second Ctrl+C within this
    static constexpr uint32_t kHoldMs = 450;    // Ctrl+C held at least this long

    struct Event {
        uint32_t vk = 0;
        bool down = false;   // key down (or key repeat); false: key up
        uint32_t mods = 0;   // kModCtrl | kModAlt | ... held at the time
        uint32_t time = 0;   // milliseconds, wrapping (KBDLLHOOKSTRUCT::time)
    };
    struct Verdict {
        bool swallow = false;
        bool fire = false;
        bool held = false;  // fired by holding (the program copied at the first press)
    };

    void set_mode(CopyGestureMode mode);
    CopyGestureMode mode() const { return mode_; }

    // `allowed` is asked once per fresh Ctrl+C press: false (e.g. a terminal is in front) makes
    // that press count for nothing.
    Verdict feed(const Event& e, const std::function<bool()>& allowed);

private:
    void reset();

    CopyGestureMode mode_ = CopyGestureMode::Off;
    bool c_down_ = false;      // C is down (later downs are key repeats)
    bool tapped_ = false;      // double: one Ctrl+C counted, waiting for the second
    uint32_t tap_time_ = 0;
    bool holding_ = false;     // hold: an allowed Ctrl+C is held, its repeats are swallowed
    bool fired_ = false;       // hold: already fired for this press
    uint32_t press_time_ = 0;
};

}  // namespace kamil
