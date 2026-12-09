#include "core/copy_gesture.h"

#include "core/hotkey.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr uint32_t kVkC = 'C';

// Shift, Ctrl, Alt (generic, left and right) and the Windows keys: pressing or releasing one
// between the two taps does not break the gesture (Ctrl may be let go in between).
bool is_modifier(uint32_t vk) {
    return (vk >= 0x10 && vk <= 0x12) || (vk >= 0xA0 && vk <= 0xA5) || vk == 0x5B || vk == 0x5C;
}

}  // namespace

std::optional<CopyGestureMode> parse_copy_gesture(std::string_view text) {
    const std::string t = to_lower_ascii(text);
    if (t == "off") return CopyGestureMode::Off;
    if (t == "double") return CopyGestureMode::Double;
    if (t == "hold") return CopyGestureMode::Hold;
    if (t == "both") return CopyGestureMode::Both;
    return std::nullopt;
}

void CopyGesture::set_mode(CopyGestureMode mode) {
    mode_ = mode;
    reset();
}

void CopyGesture::reset() {
    tapped_ = false;
    holding_ = false;
    fired_ = false;
}

CopyGesture::Verdict CopyGesture::feed(const Event& e, const std::function<bool()>& allowed) {
    if (mode_ == CopyGestureMode::Off) return {};
    if (is_modifier(e.vk)) return {};
    if (e.vk != kVkC) {
        if (e.down) reset();  // another key in between: not the gesture
        return {};
    }
    if (!e.down) {
        c_down_ = false;
        holding_ = false;
        return {};
    }
    const bool taps = mode_ == CopyGestureMode::Double || mode_ == CopyGestureMode::Both;
    const bool holds = mode_ == CopyGestureMode::Hold || mode_ == CopyGestureMode::Both;
    if (c_down_) {  // key repeat
        tapped_ = false;  // holding is not tapping
        if (!holding_) return {};
        if (e.mods != kModCtrl) {  // Ctrl let go (or Shift added): plain repeats again
            holding_ = false;
            return {};
        }
        Verdict v{true, false, false};
        if (!fired_ && e.time - press_time_ >= kHoldMs) {
            fired_ = true;
            v.fire = v.held = true;
        }
        return v;
    }

    c_down_ = true;
    if (e.mods != kModCtrl || (allowed && !allowed())) {  // Ctrl+Shift+C, Alt+C, a terminal ...
        reset();
        return {};
    }
    if (taps && tapped_ && e.time - tap_time_ <= kDoubleMs) {
        tapped_ = false;  // a third press starts over instead of firing again
        holding_ = false;
        return {false, true, false};
    }
    if (taps) {
        tapped_ = true;
        tap_time_ = e.time;
    }
    if (holds) {
        holding_ = true;
        fired_ = false;
        press_time_ = e.time;
    }
    return {};
}

}  // namespace kamil
