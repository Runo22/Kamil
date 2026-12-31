#pragma once

// Helpers shared by the launcher's source files (launcher_window.cpp, launcher_settings.cpp).

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>

#include "platform/system_theme.h"
#include "ui/launcher_window.h"
#include "ui/renderer.h"

namespace kamil::lw {

inline constexpr UINT_PTR kCaretTimer = 1;
// Alt hints appear only when Alt is held a moment: a quick Alt+B must not flash them.
inline constexpr UINT_PTR kAltTimer = 2;
inline constexpr UINT kAltDelayMs = 200;
// Frames of the small animations (selection glide, action panel): rounded up to the system timer.
inline constexpr UINT_PTR kMotionTimer = 3;
inline constexpr UINT_PTR kSettingsSendTimer = 4;  // a stepped number is sent once the key rests
inline constexpr UINT_PTR kFlashTimer = 5;         // a short message in the footer
inline constexpr UINT_PTR kFrontTimer = 6;         // until the Start menu lets go of the keyboard
inline constexpr UINT kFrontMs = 25;
inline constexpr UINT kFlashMs = 1800, kFlashUndoMs = 4200;
inline constexpr UINT kFrameMs = 10;
inline constexpr double kGlideMs = 110, kPanelInMs = 150;
inline constexpr float kPanelSlide = 12.f;

inline double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
inline double ease_out(double t) { return 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t); }

inline D2D1_COLOR_F rgb(uint32_t rgb, float a = 1.f) {
    return D2D1::ColorF(static_cast<float>((rgb >> 16) & 0xFF) / 255.f, static_cast<float>((rgb >> 8) & 0xFF) / 255.f,
                        static_cast<float>(rgb & 0xFF) / 255.f, a);
}

inline D2D1_COLOR_F mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

inline D2D1_COLOR_F with_alpha(D2D1_COLOR_F c, float a) {
    c.a = a;
    return c;
}

inline bool parse_hex_color(const std::string& s, uint32_t* out) {
    if (s.size() != 7 && s.size() != 4 && s.size() != 9) return false;
    if (s[0] != '#') return false;
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    uint32_t v = 0;
    if (s.size() == 4) {
        for (int i = 1; i <= 3; ++i) {
            const int h = hex(s[i]);
            if (h < 0) return false;
            v = (v << 8) | static_cast<uint32_t>(h * 17);
        }
    } else {
        for (int i = 1; i <= 6; ++i) {
            const int h = hex(s[i]);
            if (h < 0) return false;
            v = (v << 4) | static_cast<uint32_t>(h);
        }
    }
    *out = v;
    return true;
}

inline bool key_down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

inline const wchar_t* font_family() {
    static const wchar_t* family = is_windows11() ? L"Segoe UI Variable Text" : L"Segoe UI";
    return family;
}

inline float text_width(IDWriteTextLayout* tl) {
    DWRITE_TEXT_METRICS m{};
    if (tl) tl->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

inline float baseline_of(IDWriteTextLayout* tl) {
    DWRITE_LINE_METRICS lm{};
    UINT32 count = 0;
    if (tl && SUCCEEDED(tl->GetLineMetrics(&lm, 1, &count)) && count) return lm.baseline;
    return 0.f;
}


// Lays out section headings and rows one below the other; returns the total height.
inline float build_list(size_t count, const std::vector<ListSection>& sections, float row_h, float first_section_h, float section_h,
                 std::vector<LauncherEntry>& entries, std::vector<size_t>& row_entry, float card_h = 0.f, size_t card_row = 0) {
    entries.clear();
    row_entry.assign(count, 0);
    float y = 0;
    size_t next = 0;  // sections are ordered by `first`
    for (size_t i = 0; i < count; ++i) {
        while (next < sections.size() && sections[next].first <= i) {
            if (sections[next].first == i) {
                const float h = entries.empty() ? first_section_h : section_h;
                entries.push_back(LauncherEntry{-1, static_cast<int>(next), y, h});
                y += h;
            }
            ++next;
        }
        row_entry[i] = entries.size();
        const float h = i == card_row && card_h > 0.f ? card_h : row_h;  // a card is taller
        entries.push_back(LauncherEntry{static_cast<int>(i), -1, y, h});
        y += h;
    }
    return y;
}

// Scrolls so that row `selected` (and the heading right above it) is visible. `fade`: the height at the bottom
// that fades out while there is more below; the row stays above it.
inline void scroll_into_view(const std::vector<LauncherEntry>& entries, const std::vector<size_t>& row_entry, size_t selected, float view_h,
                      float content_h, float* scroll_y, float fade = 0.f) {
    if (selected >= row_entry.size() || view_h <= 0) return;
    const size_t ei = row_entry[selected];
    const LauncherEntry& e = entries[ei];
    float top = e.y;
    if (ei > 0 && entries[ei - 1].section >= 0) top = entries[ei - 1].y;
    if (top < *scroll_y) *scroll_y = top;
    if (e.y + e.h > *scroll_y + view_h - fade) *scroll_y = e.y + e.h - view_h + fade;
    *scroll_y = std::clamp(*scroll_y, 0.f, std::max(0.f, content_h - view_h));
}

inline size_t first_visible(const std::vector<LauncherEntry>& entries, float scroll_y) {
    for (const auto& e : entries)
        if (e.hit >= 0 && e.y >= scroll_y - 0.5f) return static_cast<size_t>(e.hit);
    return 0;
}

inline int entry_at(const std::vector<LauncherEntry>& entries, float content_y) {
    for (const auto& e : entries)
        if (e.hit >= 0 && content_y >= e.y && content_y < e.y + e.h) return e.hit;
    return -1;
}

}  // namespace kamil::lw
