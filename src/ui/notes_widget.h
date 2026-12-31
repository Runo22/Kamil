#pragma once

// The next tasks on the desktop (notes.widget): a small window that is moved by its head and resized at its edges,
// a row at a time, never larger than a part of the screen. A click on a circle finishes the task, on a row opens
// it in the notes page, + starts a new one.
//
// On the desktop it stands behind every program and never takes the focus. Win+D lifts the desktop over all
// windows; the widget is lifted with it, so that it is there when the desktop is looked at.

#include <d2d1.h>
#include <dwrite.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/notes.h"
#include "platform/win.h"
#include "ui/launcher_window.h"
#include "ui/note_art.h"

namespace kamil {

// Where the user put it. It is moved into the screen when it would lie outside, but goes back when that monitor returns.
struct WidgetSpot {
    bool set = false;  // false: at the top right of the main monitor
    int x = 0, y = 0;  // top left corner, physical pixels
    int width = 300;   // DIPs
    int rows = 6;
};

class NotesWidget {
public:
    enum class Place { Off, Desktop, Top };
    struct Callbacks {
        std::function<void(uint64_t id)> finish;          // the circle of a task
        std::function<void(uint64_t id)> open;            // a row; 0: the page
        std::function<void()> add;                        // +
        std::function<void(uint64_t id, POINT at)> menu;  // right click on a row; 0: elsewhere
        std::function<void(const WidgetSpot& spot)> moved;
    };

    ~NotesWidget();
    bool create(HINSTANCE instance, Callbacks callbacks);
    void destroy();
    void set_place(Place place);
    Place place() const { return place_; }
    void set_spot(const WidgetSpot& spot);
    void set_look(bool dark, uint32_t accent_rgb, int font_size, bool animations);
    void set_notes(const NotesView& view);
    // The row of this note is on the screen and nothing covers it.
    bool in_sight(uint64_t id) const;
    void glow(uint64_t id);

private:
    enum class Part : uint8_t { None, Head, Add, Row, Mark, More, Left, Right, Bottom, BottomLeft, BottomRight };
    struct Row {
        Note note;
        NoteGroup group = NoteGroup::Next;
        bool held = false;
    };
    struct Size {
        float head, row, foot;
    };

    static LRESULT CALLBACK wndproc(HWND, UINT, WPARAM, LPARAM);
    static void CALLBACK on_event(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    Size size() const;
    float height(int rows) const;
    int max_rows(const RECT& work, float dpi) const;
    int max_width(const RECT& work, float dpi) const;
    void arrange();          // shows, sizes and places the window
    void order();            // behind everything, or on top
    void look_soon();        // something moved: check_desktop() a few times from now on
    void check_desktop();    // Win+D
    void follow_order(bool on);
    Part part_at(float x, float y, int* row) const;
    static bool moves(Part p) { return p == Part::Head || p >= Part::Left; }  // moves or resizes the window
    void drag_step();
    void drag(POINT screen);
    void end_drag();
    void render();
    void formats();
    bool motion() const;

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND base_ = nullptr;  // never shown, at the bottom: the desktop is above it only while Win+D lifts it
    HWINEVENTHOOK hook_ = nullptr;        // another window comes to the front, or one is minimized
    HWINEVENTHOOK order_hook_ = nullptr;  // the order of the windows changes; only while the desktop is in front
    ULONGLONG raised_at_ = 0;             // over the desktop that was lifted once more
    Callbacks cb_;
    Place place_ = Place::Off;
    WidgetSpot spot_;
    bool dark_ = true, animations_ = true, lifted_ = false, covered_ = false;
    uint32_t accent_ = 0x0078D4;
    float scale_ = 1.f, dpi_ = 96.f;

    std::vector<Row> rows_;
    std::unordered_map<uint64_t, double> struck_at_;
    size_t today_ = 0, done_today_ = 0, open_ = 0;
    bool any_ = false;       // there is a note at all
    size_t first_ = 0;       // scrolled
    int shown_rows_ = 6;     // that fit now
    size_t look_ = 0;        // of the looks after something moved
    uint64_t glow_ = 0;
    double glow_at_ = 0;
    float ring_from_ = 0, ring_to_ = 0;
    double ring_at_ = 0;

    // Mouse
    Part hot_ = Part::None, pressed_ = Part::None;
    int hot_row_ = -1, pressed_row_ = -1;
    bool tracking_ = false, dragging_ = false;
    int wheel_ = 0;
    POINT grab_{}, dragged_to_{};  // where the drag began and is now, on the screen
    RECT start_{};           // the window then

    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<ID2D1HwndRenderTarget> target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<IDWriteTextFormat> fmt_title_, fmt_text_, fmt_small_;
    NoteArt art_;
};

}  // namespace kamil
