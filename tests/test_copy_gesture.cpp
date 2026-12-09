#include "core/copy_gesture.h"
#include "core/hotkey.h"
#include "test.h"

using namespace kamil;

namespace {

constexpr uint32_t kCtrl = 0xA2;  // VK_LCONTROL
constexpr uint32_t kC = 'C';

struct Keys {
    CopyGesture g;
    bool allowed = true;
    int fired = 0;
    int swallowed = 0;

    explicit Keys(CopyGestureMode mode) { g.set_mode(mode); }
    void key(uint32_t vk, bool down, uint32_t mods, uint32_t time) {
        const auto v = g.feed({vk, down, mods, time}, [this] { return allowed; });
        fired += v.fire;
        swallowed += v.swallow;
    }
    // Ctrl is held by the caller: C down at `t`, up 60 ms later.
    void tap(uint32_t t, uint32_t mods = kModCtrl) {
        key(kC, true, mods, t);
        key(kC, false, mods, t + 60);
    }
};

}  // namespace

TEST(copy_gesture_parse) {
    CHECK(parse_copy_gesture("double") == CopyGestureMode::Double);
    CHECK(parse_copy_gesture("HOLD") == CopyGestureMode::Hold);
    CHECK(parse_copy_gesture("off") == CopyGestureMode::Off);
    CHECK(!parse_copy_gesture("triple"));
}

TEST(copy_gesture_double_tap) {
    Keys k(CopyGestureMode::Double);
    k.key(kCtrl, true, kModCtrl, 0);
    k.tap(10);
    CHECK_EQ(k.fired, 0);
    k.tap(250);
    CHECK_EQ(k.fired, 1);
    CHECK_EQ(k.swallowed, 0);  // Ctrl+C always reaches the program
    k.tap(500);                // a third press starts over
    CHECK_EQ(k.fired, 1);
    k.tap(700);
    CHECK_EQ(k.fired, 2);
}

TEST(copy_gesture_double_ctrl_released_between) {
    Keys k(CopyGestureMode::Double);
    k.tap(0);
    k.key(kCtrl, false, 0, 80);  // Ctrl let go and pressed again: still the gesture
    k.key(kCtrl, true, kModCtrl, 150);
    k.tap(200);
    CHECK_EQ(k.fired, 1);
}

TEST(copy_gesture_double_too_slow_or_interrupted) {
    Keys k(CopyGestureMode::Double);
    k.tap(0);
    k.tap(CopyGesture::kDoubleMs + 1);
    CHECK_EQ(k.fired, 0);
    k.tap(1000);
    k.key('V', true, kModCtrl, 1100);  // Ctrl+V in between
    k.key('V', false, kModCtrl, 1150);
    k.tap(1200);
    CHECK_EQ(k.fired, 0);
    k.tap(2000);
    k.tap(2100, kModCtrl | kModShift);  // Ctrl+Shift+C (copy in a terminal) does not count
    CHECK_EQ(k.fired, 0);
}

TEST(copy_gesture_double_not_allowed) {
    Keys k(CopyGestureMode::Double);
    k.allowed = false;  // a terminal: two Ctrl+C stop the running program, nothing else
    k.tap(0);
    k.tap(100);
    CHECK_EQ(k.fired, 0);
}

TEST(copy_gesture_double_held_key_is_not_a_tap) {
    Keys k(CopyGestureMode::Double);
    k.key(kC, true, kModCtrl, 0);
    k.key(kC, true, kModCtrl, 300);  // key repeat
    k.key(kC, false, kModCtrl, 350);
    k.tap(400);
    CHECK_EQ(k.fired, 0);
}

TEST(copy_gesture_hold) {
    Keys k(CopyGestureMode::Hold);
    k.key(kC, true, kModCtrl, 0);  // the first press copies
    CHECK_EQ(k.swallowed, 0);
    k.key(kC, true, kModCtrl, 300);  // repeats are swallowed
    CHECK_EQ(k.fired, 0);
    k.key(kC, true, kModCtrl, 500);
    CHECK_EQ(k.fired, 1);
    k.key(kC, true, kModCtrl, 533);
    k.key(kC, false, kModCtrl, 540);
    CHECK_EQ(k.fired, 1);
    CHECK_EQ(k.swallowed, 3);
    k.tap(1000);
    k.tap(1100);  // quick taps do nothing in this mode
    CHECK_EQ(k.fired, 1);
}

TEST(copy_gesture_hold_not_allowed_passes_repeats) {
    Keys k(CopyGestureMode::Hold);
    k.allowed = false;
    k.key(kC, true, kModCtrl, 0);
    k.key(kC, true, kModCtrl, 500);
    k.key(kC, true, kModCtrl, 533);
    CHECK_EQ(k.fired, 0);
    CHECK_EQ(k.swallowed, 0);
}

TEST(copy_gesture_off) {
    Keys k(CopyGestureMode::Off);
    k.tap(0);
    k.tap(100);
    CHECK_EQ(k.fired, 0);
}

TEST(copy_gesture_both) {
    Keys k(CopyGestureMode::Both);
    CHECK(parse_copy_gesture("both") == CopyGestureMode::Both);
    k.tap(0);
    k.tap(200);  // double tap
    CHECK_EQ(k.fired, 1);
    CHECK_EQ(k.swallowed, 0);
    k.key(kC, true, kModCtrl, 2000);  // held
    k.key(kC, true, kModCtrl, 2300);
    k.key(kC, true, kModCtrl, 2500);
    k.key(kC, false, kModCtrl, 2510);
    CHECK_EQ(k.fired, 2);
    CHECK_EQ(k.swallowed, 2);
    k.tap(2600);  // the hold does not count as the first of two taps
    CHECK_EQ(k.fired, 2);
}

TEST(copy_gesture_both_reports_how) {
    CopyGesture g;
    g.set_mode(CopyGestureMode::Both);
    auto feed = [&](bool down, uint32_t t) { return g.feed({'C', down, kModCtrl, t}, nullptr); };
    feed(true, 0);
    feed(false, 50);
    const auto tap = feed(true, 150);
    CHECK(tap.fire && !tap.held);
    feed(false, 200);
    feed(true, 1000);
    const auto held = feed(true, 1500);
    CHECK(held.fire && held.held && held.swallow);
}
