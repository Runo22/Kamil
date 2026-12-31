#include "ui/notes_widget.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/i18n.h"
#include "core/log.h"
#include "platform/local_time.h"
#include "ui/launcher_common.h"

namespace kamil {

using namespace lw;

namespace {

constexpr wchar_t kWidgetClass[] = L"Kamil.NotesWidget";
constexpr wchar_t kBaseClass[] = L"Kamil.NotesWidgetBase";
constexpr UINT_PTR kTimerMotion = 1, kTimerDesktop = 2, kTimerLifted = 3, kTimerDrag = 4;
constexpr int kMinWidth = 230, kMaxWidth = 520, kMinRows = 2, kMaxRows = 24;
constexpr float kEdge = 6.f, kMargin = 12.f;  // of the resize zones, and to the edge of the screen it snaps to
constexpr double kStrikeMs = 240, kGlowMs = 1500, kRingMs = 400;

// Win+D is over at once on one computer and takes a second of animations on another, and nothing says when it is done:
// after something moved the widget looks that long after each look before.
constexpr UINT kLooksMs[] = {40, 60, 100, 200, 400, 800, 1200};

NotesWidget* g_widget = nullptr;  // for the event hook, which has no other way to it

struct Look {
    D2D1_COLOR_F surface, border, text, second, third, accent, green, orange, red;
};
Look look(bool dark, uint32_t accent) {
    const D2D1_COLOR_F text = dark ? rgb(0xF2F2F2) : rgb(0x1A1A1A);
    return {dark ? rgb(0x1F1F1F) : rgb(0xF9F9F9),
            dark ? rgb(0x3A3A3A) : rgb(0xD6D6D6),
            text,
            with_alpha(text, dark ? 0.62f : 0.64f),
            with_alpha(text, dark ? 0.40f : 0.44f),
            mix(rgb(accent), dark ? rgb(0xFFFFFF) : rgb(0x000000), dark ? 0.45f : 0.15f),
            dark ? rgb(0x6CCB5F) : rgb(0x0F7B0F),
            dark ? rgb(0xFFB455) : rgb(0x9D5D00),
            dark ? rgb(0xFF8A80) : rgb(0xC42B1C)};
}

RECT work_area(HMONITOR monitor) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    return mi.rcWork;
}

float monitor_dpi(HMONITOR monitor) {
    UINT x = 96, y = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y))) x = 96;
    return static_cast<float>(x);
}

int to_px(float dip, float dpi) { return static_cast<int>(std::lround(dip * dpi / 96.f)); }

// The window with the desktop's icons: Progman, or a WorkerW after the wallpaper was animated.
HWND desktop_host() {
    const HWND shell = GetShellWindow();
    if (shell && FindWindowExW(shell, nullptr, L"SHELLDLL_DefView", nullptr)) return shell;
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"WorkerW", nullptr)) != nullptr;)
        if (FindWindowExW(w, nullptr, L"SHELLDLL_DefView", nullptr)) return w;
    return nullptr;
}

// The desktop, the taskbar or nothing at all has the keyboard, no program.
bool desktop_in_front() {
    const HWND front = GetForegroundWindow(), shell = GetShellWindow();
    DWORD of_front = 0, of_shell = 0;
    if (front) GetWindowThreadProcessId(front, &of_front);
    if (shell) GetWindowThreadProcessId(shell, &of_shell);
    return !front || (of_shell && of_front == of_shell);
}

ComPtr<IDWriteTextLayout> layout_of(IDWriteFactory* dw, const std::wstring& text, IDWriteTextFormat* format, float max_w) {
    ComPtr<IDWriteTextLayout> tl;
    if (dw && format) dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, std::max(1.f, max_w), 100.f, &tl);
    return tl;
}

DWRITE_TEXT_METRICS metrics_of(IDWriteTextLayout* tl) {
    DWRITE_TEXT_METRICS m{};
    if (tl) tl->GetMetrics(&m);
    return m;
}

}  // namespace

NotesWidget::~NotesWidget() { destroy(); }

bool NotesWidget::create(HINSTANCE instance, Callbacks callbacks) {
    instance_ = instance;
    cb_ = std::move(callbacks);
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) return false;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &NotesWidget::wndproc;
    wc.hInstance = instance;
    wc.lpszClassName = kWidgetClass;
    RegisterClassExW(&wc);
    WNDCLASSEXW base{};
    base.cbSize = sizeof(base);
    base.lpfnWndProc = &DefWindowProcW;
    base.hInstance = instance;
    base.lpszClassName = kBaseClass;
    RegisterClassExW(&base);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kWidgetClass, L"Kamil: Notes", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, instance, this);
    if (!hwnd_) return false;
    const DWORD round = 2;  // DWMWCP_ROUND (Windows 11; ignored on Windows 10)
    DwmSetWindowAttribute(hwnd_, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    const BOOL no_peek = TRUE;  // "Peek at desktop" keeps it as it is
    DwmSetWindowAttribute(hwnd_, DWMWA_EXCLUDED_FROM_PEEK, &no_peek, sizeof(no_peek));
    formats();
    g_widget = this;
    return true;
}

void NotesWidget::destroy() {
    if (g_widget == this) g_widget = nullptr;
    if (hook_) UnhookWinEvent(hook_);
    hook_ = nullptr;
    follow_order(false);
    if (base_) DestroyWindow(base_);
    base_ = nullptr;
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void NotesWidget::formats() {
    auto make = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>* out) {
        out->Reset();
        dwrite_->CreateTextFormat(font_family(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size * scale_, L"tr-TR", out->GetAddressOf());
        if (!*out) return;
        (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> dots;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(out->Get(), &dots))) (*out)->SetTrimming(&trim, dots.Get());
    };
    make(14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmt_title_);
    make(13.5f, DWRITE_FONT_WEIGHT_NORMAL, &fmt_text_);
    make(12.f, DWRITE_FONT_WEIGHT_NORMAL, &fmt_small_);
}

bool NotesWidget::motion() const {
    BOOL client_animation = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &client_animation, 0);
    return animations_ && client_animation;
}

// ---------------------------------------------------------------------------------------------
// Place and size

NotesWidget::Size NotesWidget::size() const { return {std::round(52.f * scale_), std::round(36.f * scale_), std::round(36.f * scale_)}; }

float NotesWidget::height(int rows) const {
    const Size z = size();
    return z.head + static_cast<float>(rows) * z.row + z.foot;
}

// It never takes the screen: at most two thirds of its height and a third of its width.
int NotesWidget::max_rows(const RECT& work, float dpi) const {
    const Size z = size();
    const float room = static_cast<float>(work.bottom - work.top) * 96.f / dpi * 0.66f - z.head - z.foot;
    return std::clamp(static_cast<int>(room / z.row), kMinRows, kMaxRows);
}

int NotesWidget::max_width(const RECT& work, float dpi) const {
    const float room = static_cast<float>(work.right - work.left) * 96.f / dpi * 0.33f;
    return std::clamp(static_cast<int>(room), kMinWidth, static_cast<int>(kMaxWidth * scale_));
}

void NotesWidget::set_spot(const WidgetSpot& spot) {
    spot_ = spot;
    arrange();
}

void NotesWidget::set_place(Place place) {
    if (place == place_) return;
    place_ = place;
    lifted_ = covered_ = false;
    if (place_ != Place::Off && !hook_)  // tells when another window comes to the front or is minimized: Win+D, a full-screen program
        hook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, nullptr, &NotesWidget::on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (place_ == Place::Off && hook_) {
        UnhookWinEvent(hook_);
        hook_ = nullptr;
    }
    if (place_ == Place::Desktop && !base_) {
        base_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kBaseClass, L"", WS_POPUP | WS_DISABLED, 0, 0, 0, 0, nullptr, nullptr, instance_, nullptr);
        SetWindowPos(base_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    KillTimer(hwnd_, kTimerLifted);
    if (place_ != Place::Desktop) follow_order(false);
    order();
    arrange();
    if (place_ != Place::Off) look_soon();  // what is in front already
}

void NotesWidget::set_look(bool dark, uint32_t accent_rgb, int font_size, bool animations) {
    const float scale = static_cast<float>(font_size) / 14.f;
    const bool resized = scale != scale_;
    dark_ = dark;
    accent_ = accent_rgb;
    scale_ = scale;
    animations_ = animations;
    if (!hwnd_) return;
    const BOOL on = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof(on));
    const COLORREF border = dark ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xD6, 0xD6, 0xD6);
    DwmSetWindowAttribute(hwnd_, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
    if (resized) {
        formats();
        arrange();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void NotesWidget::arrange() {
    if (!hwnd_ || dragging_) return;
    if (place_ == Place::Off || !any_ || covered_) {
        ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    HMONITOR monitor = spot_.set ? MonitorFromPoint({spot_.x + 40, spot_.y + 20}, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const RECT work = work_area(monitor);
    dpi_ = monitor_dpi(monitor);
    const int width = std::clamp(spot_.width, kMinWidth, max_width(work, dpi_));
    shown_rows_ = std::clamp(spot_.rows, kMinRows, max_rows(work, dpi_));
    const int w = to_px(static_cast<float>(width), dpi_), h = to_px(height(shown_rows_), dpi_), margin = to_px(kMargin, dpi_);
    int x = spot_.set ? spot_.x : work.right - w - margin, y = spot_.set ? spot_.y : work.top + margin;
    x = std::clamp<int>(x, work.left, std::max<int>(work.left, work.right - w));
    y = std::clamp<int>(y, work.top, std::max<int>(work.top, work.bottom - h));
    first_ = std::min(first_, rows_.size() > static_cast<size_t>(shown_rows_) ? rows_.size() - static_cast<size_t>(shown_rows_) : 0);
    SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (target_) {
        target_->SetDpi(dpi_, dpi_);
        target_->Resize(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)));
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void NotesWidget::order() {
    if (!hwnd_) return;
    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    if (place_ == Place::Top || lifted_) {
        std::vector<HWND> above{hwnd_};  // the launcher and the cards: they stay over it
        EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM list) -> BOOL {
            auto& v = *reinterpret_cast<std::vector<HWND>*>(list);
            if (h != v.front() && IsWindowVisible(h) && (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST)) v.insert(v.begin() + 1, h);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&above));
        for (const HWND h : above) SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, flags);  // the lowest first
    } else if (place_ == Place::Desktop) {
        SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0, flags);
        if (base_) SetWindowPos(base_, HWND_BOTTOM, 0, 0, 0, 0, flags);
    }
}

void CALLBACK NotesWidget::on_event(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    NotesWidget* w = g_widget;
    if (!w || !w->hwnd_) return;
    if (event == EVENT_OBJECT_REORDER) {
        if (hwnd == GetDesktopWindow()) w->check_desktop();
    } else if (event == EVENT_SYSTEM_FOREGROUND || event == EVENT_SYSTEM_MINIMIZESTART || event == EVENT_SYSTEM_MINIMIZEEND) {
        if (w->place_ == Place::Desktop) w->check_desktop();  // often it is lifted by now: the sooner the less it blinks
        w->look_soon();
    }
}

// With the desktop in front already, Win+D neither brings a window there nor minimizes one: Windows 11 only says that the
// order of the windows changed. It says so for each menu and each hint too, so it is asked for no longer than needed.
void NotesWidget::follow_order(bool on) {
    if (on == (order_hook_ != nullptr)) return;
    if (on) {
        order_hook_ = SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, nullptr, &NotesWidget::on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    } else {
        UnhookWinEvent(order_hook_);
        order_hook_ = nullptr;
    }
}

void NotesWidget::look_soon() {
    look_ = 0;
    SetTimer(hwnd_, kTimerDesktop, kLooksMs[0], nullptr);
}

void NotesWidget::check_desktop() {
    if (place_ == Place::Top) {  // out of the way of a presentation, a film or a game
        QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
        const bool busy = SUCCEEDED(SHQueryUserNotificationState(&state)) && (state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE);
        if (busy != covered_) {
            covered_ = busy;
            arrange();
        }
        return;
    }
    if (place_ != Place::Desktop || !base_ || dragging_) return;
    follow_order(desktop_in_front());
    // Newer builds of Windows 11 minimize even a window that has no button for it.
    if (IsIconic(hwnd_)) {
        log_line("[notes] widget: it was minimized, shown again");
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        arrange();
        order();
    }
    // Normally the desktop is below every window. Win+D puts it above them, the base window included.
    const HWND host = desktop_host();
    const bool lifted = host && IsWindowVisible(host) && FindWindowExW(nullptr, host, kBaseClass, nullptr) != nullptr;
    if (lifted == lifted_) {
        // Lifted once more, over the widget. Not again and again, should it not get above it: order() itself is an event.
        if (const ULONGLONG now = GetTickCount64(); lifted && now - raised_at_ > 250 && FindWindowExW(nullptr, host, kWidgetClass, nullptr)) {
            raised_at_ = now;
            order();
        }
        return;
    }
    lifted_ = lifted;
    wchar_t name[32] = {};
    if (host) GetClassNameW(host, name, 32);
    log_line(std::wstring(lifted ? L"[notes] widget: the desktop is shown (" : L"[notes] widget: the desktop is behind again (") + name + L")");
    order();
    if (lifted_) SetTimer(hwnd_, kTimerLifted, 1000, nullptr);  // only while the desktop is lifted: until it goes back
    else KillTimer(hwnd_, kTimerLifted);
}

// ---------------------------------------------------------------------------------------------
// Content

void NotesWidget::set_notes(const NotesView& view) {
    const Moment now = local_now();
    const std::vector<Note> notes = with_held(view.notes, view.held);
    std::vector<Row> rows;
    today_ = done_today_ = open_ = 0;
    any_ = !notes.empty();
    for (const Note& n : view.notes)
        if (!n.info && n.state == NoteState::Done && n.done_day == now.day) ++done_today_;
    const double t = now_ms();
    for (const NoteSection& s : note_sections(notes, now)) {
        if (s.group == NoteGroup::Waiting) {  // nothing to do about them now
            open_ += s.notes.size();
            continue;
        }
        for (const size_t i : s.notes) {
            const bool held = view.is_held(notes[i].id);
            rows.push_back({held ? *view.find(notes[i].id) : notes[i], s.group, held});
            if (held) {
                struck_at_.try_emplace(notes[i].id, t);
                continue;
            }
            ++open_;
            if (s.group == NoteGroup::Late || s.group == NoteGroup::Today) ++today_;
        }
    }
    std::erase_if(struck_at_, [&](const auto& kv) { return std::none_of(rows.begin(), rows.end(), [&](const Row& r) { return r.held && r.note.id == kv.first; }); });
    rows_ = std::move(rows);
    const size_t all = today_ + done_today_;
    const float ring = all ? static_cast<float>(done_today_) / static_cast<float>(all) : 0.f;
    if (ring != ring_to_) {
        ring_from_ = ring_to_;
        ring_to_ = ring;
        ring_at_ = t;
    }
    first_ = std::min(first_, rows_.size() > static_cast<size_t>(shown_rows_) ? rows_.size() - static_cast<size_t>(shown_rows_) : 0);
    if (!hwnd_) return;
    if ((IsWindowVisible(hwnd_) != FALSE) != (place_ != Place::Off && any_ && !covered_)) arrange();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool NotesWidget::in_sight(uint64_t id) const {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) return false;
    const Size z = size();
    for (size_t i = first_; i < rows_.size() && i < first_ + static_cast<size_t>(shown_rows_); ++i) {
        if (rows_[i].note.id != id) continue;
        RECT r{};
        GetWindowRect(hwnd_, &r);
        const int y = r.top + to_px(z.head + (static_cast<float>(i - first_) + 0.5f) * z.row, dpi_);
        for (const int x : {r.left + (r.right - r.left) / 4, r.left + (r.right - r.left) * 3 / 4})
            if (WindowFromPoint({x, y}) != hwnd_) return false;
        return true;
    }
    return false;
}

void NotesWidget::glow(uint64_t id) {
    glow_ = id;
    glow_at_ = now_ms();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------------------------------------
// Mouse

NotesWidget::Part NotesWidget::part_at(float x, float y, int* row) const {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const float w = static_cast<float>(rc.right) * 96.f / dpi_, h = static_cast<float>(rc.bottom) * 96.f / dpi_;
    const Size z = size();
    *row = -1;
    const bool left = x < kEdge, right = x >= w - kEdge, bottom = y >= h - kEdge;
    const bool corner = y >= h - 2.f * kEdge;
    if ((bottom && x < 3.f * kEdge) || (left && corner)) return Part::BottomLeft;
    if ((bottom && x >= w - 3.f * kEdge) || (right && corner)) return Part::BottomRight;
    if (left) return Part::Left;
    if (right) return Part::Right;
    if (bottom) return Part::Bottom;
    if (y < z.head) return x >= w - 10.f - 32.f * scale_ && x < w - 10.f && std::abs(y - z.head / 2.f) <= 16.f * scale_ ? Part::Add : Part::Head;
    if (y >= h - z.foot) return Part::More;
    const size_t i = first_ + static_cast<size_t>((y - z.head) / z.row);
    if (i >= rows_.size()) return Part::None;
    *row = static_cast<int>(i);
    return x < 6.f + 36.f * scale_ ? Part::Mark : Part::Row;
}

// While the button is down on the head or an edge. A window that is never activated cannot count on the mouse
// capture, so the pointer and the button are looked at directly.
void NotesWidget::drag_step() {
    const int button = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    if (!(GetAsyncKeyState(button) & 0x8000)) {
        end_drag();
        return;
    }
    POINT at{};
    GetCursorPos(&at);
    if (!dragging_ && std::abs(at.x - grab_.x) + std::abs(at.y - grab_.y) < 4) return;
    if (dragging_ && at.x == dragged_to_.x && at.y == dragged_to_.y) return;
    dragging_ = true;
    dragged_to_ = at;
    drag(at);
}

void NotesWidget::end_drag() {
    KillTimer(hwnd_, kTimerDrag);
    pressed_ = Part::None;
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (!std::exchange(dragging_, false)) return;
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (cb_.moved) cb_.moved(spot_);
}

void NotesWidget::drag(POINT at) {
    const int dx = at.x - grab_.x, dy = at.y - grab_.y;
    HMONITOR monitor = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
    const RECT work = work_area(monitor);
    const float dpi = monitor_dpi(monitor);
    RECT r = start_;
    if (pressed_ == Part::Head) {
        const int w = to_px(static_cast<float>(std::clamp(spot_.width, kMinWidth, max_width(work, dpi))), dpi);
        const int rows = std::clamp(spot_.rows, kMinRows, max_rows(work, dpi)), h = to_px(height(rows), dpi);
        const int margin = to_px(kMargin, dpi), snap = to_px(10.f, dpi);
        int x = start_.left + dx, y = start_.top + dy;
        auto pull = [&](int value, int to) { return std::abs(value - to) <= snap ? to : value; };
        x = pull(pull(x, work.left + margin), work.right - margin - w);
        y = pull(pull(y, work.top + margin), work.bottom - margin - h);
        x = std::clamp<int>(x, work.left, std::max<int>(work.left, work.right - w));
        y = std::clamp<int>(y, work.top, std::max<int>(work.top, work.bottom - h));
        r = {x, y, x + w, y + h};
        shown_rows_ = rows;
    } else {
        const bool left = pressed_ == Part::Left || pressed_ == Part::BottomLeft, right = pressed_ == Part::Right || pressed_ == Part::BottomRight;
        const bool bottom = pressed_ == Part::Bottom || pressed_ == Part::BottomLeft || pressed_ == Part::BottomRight;
        if (left || right) {
            const float wanted = static_cast<float>(start_.right - start_.left + (left ? -dx : dx)) * 96.f / dpi_;
            const int room = static_cast<int>(static_cast<float>(left ? start_.right - work.left : work.right - start_.left) * 96.f / dpi_);  // to the edge of the screen
            spot_.width = std::clamp(static_cast<int>(std::lround(wanted)), kMinWidth, std::max(kMinWidth, std::min(room, max_width(work, dpi_))));
            const int w = to_px(static_cast<float>(spot_.width), dpi_);
            if (left) r.left = start_.right - w;
            else r.right = start_.left + w;
        }
        if (bottom) {  // a whole row at a time
            const Size z = size();
            const float wanted = static_cast<float>(start_.bottom - start_.top + dy) * 96.f / dpi_ - z.head - z.foot;
            const int room = static_cast<int>((static_cast<float>(work.bottom - start_.top) * 96.f / dpi_ - z.head - z.foot) / z.row);
            spot_.rows = std::clamp(static_cast<int>(std::lround(wanted / z.row)), kMinRows, std::max(kMinRows, std::min(room, max_rows(work, dpi_))));
            shown_rows_ = spot_.rows;
            r.bottom = r.top + to_px(height(spot_.rows), dpi_);
        }
    }
    if (pressed_ == Part::Head) dpi_ = dpi;
    spot_.set = true;
    spot_.x = r.left;
    spot_.y = r.top;
    first_ = std::min(first_, rows_.size() > static_cast<size_t>(shown_rows_) ? rows_.size() - static_cast<size_t>(shown_rows_) : 0);
    SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    if (target_) {
        target_->SetDpi(dpi_, dpi_);
        target_->Resize(D2D1::SizeU(static_cast<UINT32>(r.right - r.left), static_cast<UINT32>(r.bottom - r.top)));
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
}

LRESULT CALLBACK NotesWidget::wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<NotesWidget*>(cs->lpCreateParams)->hwnd_ = hwnd;
    }
    auto* self = reinterpret_cast<NotesWidget*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT NotesWidget::handle(UINT msg, WPARAM wp, LPARAM lp) {
    const float x = static_cast<float>(GET_X_LPARAM(lp)) * 96.f / dpi_, y = static_cast<float>(GET_Y_LPARAM(lp)) * 96.f / dpi_;
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_WINDOWPOSCHANGING:  // nothing brings it to the front of the programs
            if (auto* pos = reinterpret_cast<WINDOWPOS*>(lp); place_ == Place::Desktop && !lifted_ && !(pos->flags & SWP_NOZORDER) && pos->hwndInsertAfter != HWND_NOTOPMOST)
                pos->hwndInsertAfter = HWND_BOTTOM;
            break;
        case WM_TIMER:
            if (wp == kTimerMotion) {
                KillTimer(hwnd_, kTimerMotion);
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (wp == kTimerDesktop) {
                if (++look_ < std::size(kLooksMs)) SetTimer(hwnd_, kTimerDesktop, kLooksMs[look_], nullptr);
                else KillTimer(hwnd_, kTimerDesktop);
                check_desktop();
            } else if (wp == kTimerDrag) {
                if (moves(pressed_)) drag_step();
                else KillTimer(hwnd_, kTimerDrag);
            } else if (wp == kTimerLifted) {
                check_desktop();
            }
            return 0;
        case WM_SIZE:
            if (wp == SIZE_MINIMIZED && place_ != Place::Off) look_soon();
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            arrange();
            return 0;
        case WM_SETTINGCHANGE:
            if (wp == SPI_SETWORKAREA) arrange();
            return 0;
        case WM_MOUSEMOVE: {
            if (moves(pressed_)) {
                drag_step();
                return 0;
            }
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd_, 0};
                tracking_ = TrackMouseEvent(&t) != FALSE;
            }
            int row = -1;
            const Part part = part_at(x, y, &row);
            if (part != hot_ || row != hot_row_) {
                hot_ = part;
                hot_row_ = row;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            hot_ = Part::None;
            hot_row_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                const wchar_t* id = IDC_ARROW;
                switch (dragging_ ? pressed_ : hot_) {
                    case Part::Left:
                    case Part::Right: id = IDC_SIZEWE; break;
                    case Part::Bottom: id = IDC_SIZENS; break;
                    case Part::BottomLeft: id = IDC_SIZENESW; break;
                    case Part::BottomRight: id = IDC_SIZENWSE; break;
                    case Part::Add:
                    case Part::Mark:
                    case Part::Row:
                    case Part::More: id = IDC_HAND; break;
                    default: break;
                }
                SetCursor(LoadCursorW(nullptr, id));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            pressed_ = part_at(x, y, &pressed_row_);
            GetCursorPos(&grab_);
            GetWindowRect(hwnd_, &start_);
            SetCapture(hwnd_);
            if (moves(pressed_)) SetTimer(hwnd_, kTimerDrag, 10, nullptr);
            return 0;
        case WM_CAPTURECHANGED:
            if (!moves(pressed_)) pressed_ = Part::None;
            return 0;
        case WM_LBUTTONUP: {
            if (moves(pressed_)) {
                end_drag();
                return 0;
            }
            const Part pressed = std::exchange(pressed_, Part::None);
            const int pressed_row = pressed_row_;
            if (GetCapture() == hwnd_) ReleaseCapture();
            int row = -1;
            if (part_at(x, y, &row) != pressed || row != pressed_row) return 0;
            const uint64_t id = row >= 0 && static_cast<size_t>(row) < rows_.size() ? rows_[static_cast<size_t>(row)].note.id : 0;
            if (pressed == Part::Mark && id && cb_.finish) cb_.finish(id);
            else if (pressed == Part::Row && id && cb_.open) cb_.open(id);
            else if (pressed == Part::More && cb_.open) cb_.open(0);
            else if (pressed == Part::Add && cb_.add) cb_.add();
            return 0;
        }
        case WM_RBUTTONUP: {
            int row = -1;
            part_at(x, y, &row);
            POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ClientToScreen(hwnd_, &at);
            if (cb_.menu) cb_.menu(row >= 0 && static_cast<size_t>(row) < rows_.size() && !rows_[static_cast<size_t>(row)].held ? rows_[static_cast<size_t>(row)].note.id : 0, at);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if ((delta > 0) != (wheel_ > 0)) wheel_ = 0;
            wheel_ += delta;
            const int steps = wheel_ / WHEEL_DELTA;
            wheel_ -= steps * WHEEL_DELTA;
            const int last = std::max(0, static_cast<int>(rows_.size()) - shown_rows_);
            const size_t first = static_cast<size_t>(std::clamp(static_cast<int>(first_) - steps, 0, last));
            if (first != first_) {
                first_ = first;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        default: break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---------------------------------------------------------------------------------------------
// Drawing

void NotesWidget::render() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    if (!target_) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
        props.dpiX = props.dpiY = dpi_;
        props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;  // small and rarely drawn: not worth the memory of a graphics device
        if (FAILED(factory_->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(static_cast<UINT32>(rc.right), static_cast<UINT32>(rc.bottom))),
                                                    target_.GetAddressOf())))
            return;
        target_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), brush_.ReleaseAndGetAddressOf());
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    ID2D1HwndRenderTarget* t = target_.Get();
    ID2D1SolidColorBrush* b = brush_.Get();
    const Look c = look(dark_, accent_);
    const NoteColors colors{c.surface, c.text, c.second, c.third, c.accent, c.green, c.orange, c.red};
    const float w = static_cast<float>(rc.right) * 96.f / dpi_, h = static_cast<float>(rc.bottom) * 96.f / dpi_, s = scale_;
    const Size z = size();
    const double now = now_ms();
    const bool anim = motion();
    bool moving = false;
    const Moment today = local_now();
    auto text = [&](const std::wstring& str, IDWriteTextFormat* f, float x, float mid, float max_w, D2D1_COLOR_F color, bool right = false, bool bold = false) {
        auto tl = layout_of(dwrite_.Get(), str, f, max_w);
        if (!tl) return 0.f;
        if (bold) tl->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(str.size())});
        const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
        const float tw = std::min(m.widthIncludingTrailingWhitespace, max_w);
        b->SetColor(color);
        t->DrawTextLayout(D2D1::Point2F(right ? x - tw : x, std::round(mid - m.height / 2.f)), tl.Get(), b);
        return tw;
    };
    auto fill = [&](D2D1_RECT_F r, float radius, D2D1_COLOR_F color) {
        b->SetColor(color);
        t->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), b);
    };

    t->BeginDraw();
    t->Clear(c.surface);
    if (!is_windows11()) {  // Windows 11 draws the border itself, around the round corners
        b->SetColor(c.border);
        t->DrawRectangle(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), b, 1.f);
    }

    // ---- head: how much of today is done, as a ring; the number of tasks and the day
    const float hm = z.head / 2.f, ring_r = 10.f * s, rx = 16.f + ring_r;
    b->SetColor(with_alpha(c.text, 0.13f));
    t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rx, hm), ring_r, ring_r), b, 3.f * s);
    float ring = ring_to_;
    if (anim && now - ring_at_ < kRingMs) {
        ring = ring_from_ + (ring_to_ - ring_from_) * static_cast<float>(ease_out((now - ring_at_) / kRingMs));
        moving = true;
    }
    if (ring >= 0.999f) {
        b->SetColor(c.green);
        t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rx, hm), ring_r, ring_r), b, 3.f * s);
    } else if (ring > 0.001f) {
        ComPtr<ID2D1PathGeometry> arc;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory_->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink))) {
            // Curves of at most an eighth of the circle, from the top on.
            const float total = ring * 6.2831853f;
            const int parts = std::max(1, static_cast<int>(std::ceil(total / 0.7854f)));
            const float step = total / static_cast<float>(parts), k = 4.f / 3.f * std::tan(step / 4.f);
            auto at = [&](float a, float along) {  // a point of the circle, moved along its tangent
                return D2D1::Point2F(rx + ring_r * (std::sin(a) + along * std::cos(a)), hm - ring_r * (std::cos(a) - along * std::sin(a)));
            };
            sink->BeginFigure(at(0, 0), D2D1_FIGURE_BEGIN_HOLLOW);
            for (int i = 0; i < parts; ++i) {
                const float a = static_cast<float>(i) * step;
                sink->AddBezier(D2D1::BezierSegment(at(a, k), at(a + step, -k), at(a + step, 0)));
            }
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            b->SetColor(c.green);
            t->DrawGeometry(arc.Get(), b, 3.f * s);
        }
    }
    const float tx = rx + ring_r + 12.f, add_l = w - 10.f - 32.f * s;
    const std::wstring title = today_                 ? fmt(loc(L"{} for today", L"Bugün {} iş"), std::to_wstring(today_))
                               : !open_               ? std::wstring(loc(L"All done", L"Hepsi bitti"))
                               : done_today_          ? std::wstring(loc(L"Today is done", L"Bugünün işleri bitti"))
                                                      : fmt(loc(L"{} to do", L"{} iş sırada"), std::to_wstring(open_));  // nothing was meant for today
    text(title, fmt_title_.Get(), tx, hm - 8.f * s, add_l - 6.f - tx, c.text);
    text(date_label(today.day, true, today), fmt_small_.Get(), tx, hm + 9.f * s, add_l - 6.f - tx, c.second);
    if (hot_ == Part::Add) fill(D2D1::RectF(add_l, hm - 16.f * s, w - 10.f, hm + 16.f * s), 7.f, with_alpha(c.text, 0.08f));
    art_.icon(t, b, kMarkAdd, add_l + 8.f * s, hm - 8.f * s, 16.f * s, hot_ == Part::Add ? c.text : c.second);

    // ---- rows
    const size_t end = std::min(rows_.size(), first_ + static_cast<size_t>(shown_rows_));
    for (size_t i = first_; i < end; ++i) {
        const Row& r = rows_[i];
        const float y = z.head + static_cast<float>(i - first_) * z.row, mid = y + z.row / 2.f;
        const D2D1_RECT_F box = D2D1::RectF(6.f, y, w - 6.f, y + z.row);
        const bool hot = static_cast<int>(i) == hot_row_ && !dragging_;
        if (glow_ == r.note.id && glow_) {
            const double g = (now - glow_at_) / kGlowMs;
            if (g < 1.0) {
                fill(box, 7.f, with_alpha(rgb(accent_), (dark_ ? 0.24f : 0.16f) * (g < 0.35 ? 1.f : static_cast<float>(1.0 - (g - 0.35) / 0.65))));
                moving = true;
            } else {
                glow_ = 0;
            }
        }
        if (hot) fill(box, 7.f, with_alpha(c.text, 0.05f));
        float struck = r.held ? 1.f : 0.f;
        if (r.held && anim)
            if (const auto it = struck_at_.find(r.note.id); it != struck_at_.end() && now - it->second < kStrikeMs) {
                struck = static_cast<float>(ease_out((now - it->second) / kStrikeMs));
                moving = true;
            }
        art_.state(t, b, r.note, 6.f + 20.f * s, mid, 18.f * s, colors, hot && hot_ == Part::Mark && !r.held, r.held ? struck : 1.f);
        float right = w - 16.f;
        std::wstring when;
        if (r.note.due != kNoDay) when = r.group == NoteGroup::Today && r.note.due == today.day ? time_text(r.note.time) : due_label(r.note.due, r.note.time, today);
        if (!when.empty()) right -= text(when, fmt_small_.Get(), right, mid, w * 0.45f, r.group == NoteGroup::Late ? c.red : c.second, true) + 8.f;
        const float x = 6.f + 38.f * s;
        const float tw = text(r.note.text, fmt_text_.Get(), x, mid, right - x, r.held ? c.second : c.text, false, r.note.priority && !r.held);
        if (struck > 0.f) {
            b->SetColor(c.second);
            t->FillRectangle(D2D1::RectF(x, std::round(mid), x + tw * struck, std::round(mid) + 1.f), b);
        }
    }
    if (rows_.empty()) {
        const float cy = z.head + (h - z.head - z.foot) / 2.f;
        const std::wstring line = open_ ? loc(L"The rest is waiting for someone", L"Kalanlar başkasını bekliyor") : loc(L"Press + for a new task", L"Yeni iş için + düğmesine bas");
        auto tl = layout_of(dwrite_.Get(), line, fmt_small_.Get(), w - 24.f);
        const float lw = metrics_of(tl.Get()).widthIncludingTrailingWhitespace;
        text(line, fmt_small_.Get(), (w - std::min(lw, w - 24.f)) / 2.f, cy, w - 24.f, c.third);
    }

    // ---- foot
    const float fy = h - z.foot, fm = fy + (z.foot - 4.f) / 2.f;
    if (hot_ == Part::More) fill(D2D1::RectF(6.f, fy + 1.f, w - 6.f, h - 6.f), 7.f, with_alpha(c.text, 0.05f));
    size_t shown_open = 0;
    for (size_t i = first_; i < end; ++i) shown_open += !rows_[i].held;
    const size_t more = open_ > shown_open ? open_ - shown_open : 0;
    text(more ? fmt(more == 1 ? loc(L"{} more task", L"{} iş daha") : loc(L"{} more tasks", L"{} iş daha"), std::to_wstring(more)) : std::wstring(loc(L"Open the notes", L"Notları aç")),
         fmt_small_.Get(), 18.f, fm, w - 40.f, c.second);
    // The corner that is pulled: three small dots, while the mouse is over the widget.
    if (tracking_ || dragging_) {
        b->SetColor(c.third);
        for (const auto& [dx, dy] : {std::pair{8.f, 8.f}, std::pair{13.f, 8.f}, std::pair{8.f, 13.f}})
            t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(w - dx, h - dy), 1.2f, 1.2f), b);
    }

    if (t->EndDraw() == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
        target_.Reset();
        brush_.Reset();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (moving) {
        SetTimer(hwnd_, kTimerMotion, kFrameMs, nullptr);
    }
}

}  // namespace kamil
