#pragma once

// The small drawings of a note, shared by the notes page of the launcher and the desktop widget: the state
// mark at the left of a row (a circle that is ticked when the note is done) and one-colour icons.

#include <d2d1.h>

#include <unordered_map>

#include "core/notes.h"
#include "platform/win.h"

namespace kamil {

// Codes of src/ui/fluent_icons.h
inline constexpr wchar_t kMarkFlag = 0xF701, kMarkCalendar = 0xF702, kMarkClock = 0xF703, kMarkTag = 0xF704, kMarkText = 0xF705, kMarkMore = 0xF706,
                         kMarkAdd = 0xF707, kMarkNote = 0xF708, kMarkNotes = 0xF709, kMarkCopy = 0xF70A;

struct NoteColors {
    D2D1_COLOR_F surface, text, text_secondary, text_tertiary, accent, green, orange, red;
};

class NoteArt {
public:
    // The Fluent icon `glyph` in one colour, its top left at (x, y).
    void icon(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, wchar_t glyph, float x, float y, float size, D2D1_COLOR_F color);

    // The state of `note` around (cx, cy), `size` wide (20 in a list row). `hot`: the mouse is over it, so the tick
    // shows what a click does. `tick`: 0..1, how far the tick of a note that was just finished is drawn.
    void state(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const Note& note, float cx, float cy, float size, const NoteColors& c, bool hot = false,
               float tick = 1.f);

private:
    ID2D1StrokeStyle* round(ID2D1RenderTarget* rt);

    std::unordered_map<wchar_t, ComPtr<ID2D1PathGeometry>> icons_;  // factory resources: they survive a lost device
    ComPtr<ID2D1PathGeometry> half_;                                // the right half of a circle of radius 1
    ComPtr<ID2D1StrokeStyle> round_;
};

}  // namespace kamil
