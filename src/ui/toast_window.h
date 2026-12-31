#pragma once

// Kamil's own notifications, instead of the Windows tray balloon: small cards above the tray
// (bottom right of the primary work area), newest at the bottom, at most four. Each card has a
// coloured bar on the left (green success, red error, orange warning, accent info), a title, an
// optional line of text, an optional monospaced box (the first build error) and up to two buttons.
// Cards never take the focus (WS_EX_NOACTIVATE). They close after a few seconds, but not while the
// mouse is over them. They slide in from the right and fade out (appearance.animations).
// The cards stack above the card of ARSS (the Gitea feed notifier) when it is at the same corner.

#include <d2d1.h>
#include <dwrite.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "platform/win.h"

namespace kamil {

struct ToastSpec {
    enum class Level { Info, Success, Warning, Error };
    Level level = Level::Info;
    std::wstring title;
    std::wstring text;  // may be empty
    std::wstring code;  // shown in Cascadia Mono in a box; may be empty
    struct Button {
        std::wstring label;
        std::function<void()> run;
    };
    std::vector<Button> buttons;  // the first one is the primary one
    int seconds = 0;              // how long it stays; 0: by level (5, 7 or 10)
    bool wait_for_user = false;   // only the time somebody is at the computer counts
    std::wstring topic;           // for close_topic: a card about something that is still going on
};

class Toasts {
public:
    ~Toasts();
    bool create(HINSTANCE instance);
    void set_theme(bool dark, uint32_t accent_rgb);
    void set_animations(bool on) { animations_ = on; }
    void show(ToastSpec spec);
    void close_topic(const std::wstring& topic);
    void close_all();

private:
    struct Hit {
        D2D1_RECT_F rect;
        int button;  // -1: the close button
    };
    struct Card {
        Toasts* owner = nullptr;
        HWND hwnd = nullptr;
        ToastSpec spec;
        float height = 60.f, text_h = 0.f, code_h = 0.f;
        std::vector<float> button_w;
        int left_ms = 5000;
        bool hover = false, nobody = false;  // nobody: is at the computer (wait_for_user)
        int hot = -2;  // hit under the mouse: -2 none, -1 close, n button
        std::vector<Hit> hits;
        // Motion: the window slides from `from` to `to` and fades from a_from to a_to.
        bool placed = false, closing = false;
        POINT pos{}, from{}, to{};
        int alpha = 255, a_from = 255, a_to = 255;
        double anim_start = 0, anim_ms = 0;
        ComPtr<ID2D1HwndRenderTarget> target;
        ComPtr<ID2D1SolidColorBrush> brush;
    };

    static LRESULT CALLBACK wndproc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(Card& c, UINT msg, WPARAM wp, LPARAM lp);
    void measure(Card& c);
    void render(Card& c);
    void restack();
    void close(Card* c);
    void destroy(Card* c);
    void animate(Card& c, POINT to, int alpha, double ms);
    void step(Card& c);  // one frame of the motion
    bool motion() const;
    float text_height(const std::wstring& s, IDWriteTextFormat* f, float width, int max_lines) const;
    float text_width(const std::wstring& s, IDWriteTextFormat* f) const;

    HINSTANCE instance_ = nullptr;
    bool dark_ = true;
    uint32_t accent_ = 0x0078D4;
    float dpi_ = 96.f;
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<IDWriteTextFormat> fmt_title_, fmt_text_, fmt_code_, fmt_button_, fmt_glyph_, fmt_close_;
    bool animations_ = true;
    std::vector<std::unique_ptr<Card>> cards_;    // oldest first
    std::vector<std::unique_ptr<Card>> closing_;  // fading out; no longer in the stack
    std::vector<RECT> arss_;                      // ARSS cards at the last restack
};

}  // namespace kamil
