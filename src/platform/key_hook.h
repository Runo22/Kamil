#pragma once

// Global hotkeys that contain the Windows key (Win+Space, Win+K ...). Windows keeps many Win
// combinations for itself (Win+Space switches the keyboard layout) and RegisterHotKey cannot
// take them over, so these are caught by a low-level keyboard hook. The hook runs on its own
// thread with its own message loop, so a busy UI thread never delays typing system-wide.
//
// A matching key press is swallowed and posted to the target window as WM_HOTKEY (wParam: id),
// exactly like RegisterHotKey would. Note: like every hook, it does not see keys while a window
// of a program running as administrator has the focus (unless Kamil runs as administrator too).
//
// Windows drops a keyboard hook without a word when it answers too late a few times, which
// happens while every core is compiling. So the thread runs at a high priority and installs the
// hook afresh every half minute: a dropped one is back before it is missed for long.
//
// It also watches for the Spell check copy gesture (Ctrl+C twice, or held; core/copy_gesture.h)
// and posts WM_HOTKEY with its id when it is complete; Ctrl+C itself still reaches the program.

#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "core/copy_gesture.h"
#include "platform/win.h"

namespace kamil {

class KeyHook {
public:
    struct Binding {
        uint32_t mods = 0;  // kModAlt | kModCtrl | kModShift | kModWin
        uint32_t vk = 0;
        WPARAM id = 0;
    };

    struct Copy {
        CopyGestureMode mode = CopyGestureMode::Off;
        WPARAM id = 0;                // WM_HOTKEY id; lParam: GetClipboardSequenceNumber() after a double tap, 0 after holding
        std::function<bool()> allowed;  // called on the hook thread: may the foreground window use it?
    };

    ~KeyHook();
    // Replaces all bindings and the copy gesture; runs the hook thread while there is something
    // to watch. Returns false if the hook could not be installed.
    bool set(std::vector<Binding> bindings, Copy copy, HWND target);

private:
    static LRESULT CALLBACK proc(int code, WPARAM wp, LPARAM lp);
    LRESULT handle(int code, WPARAM wp, LPARAM lp);
    bool idle();  // no shortcut is being pressed: the hook may be replaced now
    void stop();

    std::mutex mutex_;
    std::vector<Binding> bindings_;
    std::vector<bool> held_;  // per binding: its key is down (key repeat and key up are swallowed)
    CopyGesture gesture_;
    Copy copy_;
    HWND target_ = nullptr;
    std::thread thread_;
    DWORD thread_id_ = 0;
    bool installed_ = false;
};

}  // namespace kamil
