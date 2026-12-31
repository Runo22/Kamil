#include "ui/toast_window.h"

#include <dwmapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string_view>

namespace kamil {

namespace {

constexpr wchar_t kToastClass[] = L"Kamil.Toast";
constexpr UINT_PTR kTimerLife = 1;
constexpr UINT kTickMs = 200, kNobodyTickMs = 2000, kNobodyAfterMs = 30'000;
constexpr UINT_PTR kTimerMotion = 2;
constexpr UINT kFrameMs = 10;  // rounded up to the system timer (~15 ms)
// Motion, in ms: a new card slides in 24 DIP from the right, a closing one fades out and drifts
// 12 DIP right, the others glide into their new place.
constexpr double kInMs = 220, kOutMs = 140, kMoveMs = 200;
constexpr float kSlideIn = 24.f, kSlideOut = 12.f;

double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
double ease_out(double t) { return 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t); }
constexpr size_t kMaxCards = 4;

bool somebody_here() {
    LASTINPUTINFO last{sizeof(last), 0};
    return !GetLastInputInfo(&last) || GetTickCount() - last.dwTime < kNobodyAfterMs;
}

// ARSS (the Gitea feed notifier) keeps its card at the same corner until it is read. The cards
// stack above it instead of under it; the property on each card tells ARSS that it does not have
// to move its card out of the way (versions before this one did).
constexpr wchar_t kArssTitle[] = L"ARSS Notification";
constexpr wchar_t kAvoidsArssProp[] = L"Kamil.AvoidsArss";

BOOL CALLBACK collect_arss(HWND hwnd, LPARAM lp) {
    wchar_t title[32] = {};
    if (!IsWindowVisible(hwnd) || GetWindowTextW(hwnd, title, static_cast<int>(std::size(title))) == 0) return TRUE;
    RECT r{};
    if (std::wstring_view(title) == kArssTitle && GetWindowRect(hwnd, &r)) reinterpret_cast<std::vector<RECT>*>(lp)->push_back(r);
    return TRUE;
}

std::vector<RECT> arss_cards() {
    std::vector<RECT> rects;
    EnumWindows(&collect_arss, reinterpret_cast<LPARAM>(&rects));
    return rects;
}

bool same_rects(const std::vector<RECT>& a, const std::vector<RECT>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const RECT& x, const RECT& y) { return EqualRect(&x, &y) != 0; });
}

// The bottom edge for a w x h card at x, above every rect it would cover (with `gap` between).
// With no room left above `top_limit` the card keeps `bottom`.
int bottom_above(const std::vector<RECT>& rects, int x, int w, int h, int bottom, int gap, int top_limit) {
    int b = bottom;
    for (int pass = 0; pass < 8; ++pass) {
        bool moved = false;
        for (const RECT& r : rects) {
            if (x < r.right && x + w > r.left && b - h < r.bottom + gap && b + gap > r.top) {
                b = r.top - gap;
                moved = true;
            }
        }
        if (!moved) break;
    }
    return b - h < top_limit ? bottom : b;
}

// Sizes in DIPs (Stitch review, 2026-12-08): 344 wide, coloured bar 3, content from x 44.
constexpr float kWidth = 344.f, kBar = 3.f, kPadTop = 12.f, kPadBottom = 12.f, kContentX = 44.f, kPadRight = 16.f;
constexpr float kHeader = 20.f, kButtonH = 28.f, kMargin = 12.f, kGap = 8.f;

constexpr wchar_t kGlyphCheck = 0xE73E, kGlyphCancel = 0xE711, kGlyphWarning = 0xE7BA, kGlyphInfo = 0xE946;

D2D1_COLOR_F rgb(uint32_t v, float a = 1.f) {
    return D2D1::ColorF(((v >> 16) & 0xFF) / 255.f, ((v >> 8) & 0xFF) / 255.f, (v & 0xFF) / 255.f, a);
}
uint32_t mix(uint32_t a, uint32_t b, float t) {  // a towards b
    auto ch = [&](int s) {
        const float x = ((a >> s) & 0xFF) * (1.f - t) + ((b >> s) & 0xFF) * t;
        return static_cast<uint32_t>(std::lround(x)) << s;
    };
    return ch(16) | ch(8) | ch(0);
}

struct Palette {
    uint32_t surface, border, text;
    float secondary;  // text opacity
};
Palette palette(bool dark) { return dark ? Palette{0x2B2B2B, 0x3D3D3D, 0xF2F2F2, .62f} : Palette{0xFFFFFF, 0xD6D6D6, 0x1A1A1A, .64f}; }

uint32_t level_color(ToastSpec::Level l, bool dark, uint32_t accent) {
    switch (l) {
        case ToastSpec::Level::Success: return dark ? 0x6CCB5F : 0x0F7B0F;
        case ToastSpec::Level::Error: return dark ? 0xFF8A80 : 0xC42B1C;
        case ToastSpec::Level::Warning: return dark ? 0xFFB455 : 0x9D5D00;
        default: return dark ? mix(accent, 0xFFFFFF, .45f) : accent;
    }
}
wchar_t level_glyph(ToastSpec::Level l) {
    switch (l) {
        case ToastSpec::Level::Success: return kGlyphCheck;
        case ToastSpec::Level::Error: return kGlyphCancel;
        case ToastSpec::Level::Warning: return kGlyphWarning;
        default: return kGlyphInfo;
    }
}
UINT lifetime_ms(ToastSpec::Level l) {
    switch (l) {
        case ToastSpec::Level::Error: return 10'000;
        case ToastSpec::Level::Warning: return 7'000;
        default: return 5'000;
    }
}

}  // namespace

Toasts::~Toasts() { close_all(); }

bool Toasts::create(HINSTANCE instance) {
    instance_ = instance;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()))))
        return false;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &Toasts::wndproc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kToastClass;
    RegisterClassExW(&wc);

    auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, bool wrap, ComPtr<IDWriteTextFormat>* out) {
        dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", out->GetAddressOf());
        if (!*out) return;
        (*out)->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!wrap) {
            (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ComPtr<IDWriteInlineObject> dots;
            dwrite_->CreateEllipsisTrimmingSign(out->Get(), &dots);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            (*out)->SetTrimming(&trim, dots.Get());
        }
    };
    make(L"Segoe UI Variable Text", 14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, &fmt_title_);
    make(L"Segoe UI Variable Text", 12.5f, DWRITE_FONT_WEIGHT_NORMAL, true, &fmt_text_);
    make(L"Cascadia Mono", 12.f, DWRITE_FONT_WEIGHT_NORMAL, true, &fmt_code_);
    make(L"Segoe UI Variable Text", 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, &fmt_button_);
    make(L"Segoe MDL2 Assets", 11.f, DWRITE_FONT_WEIGHT_NORMAL, false, &fmt_glyph_);
    make(L"Segoe MDL2 Assets", 9.f, DWRITE_FONT_WEIGHT_NORMAL, false, &fmt_close_);
    for (auto* f : {fmt_button_.Get(), fmt_glyph_.Get(), fmt_close_.Get()})
        if (f) f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    return fmt_title_ && fmt_text_ && fmt_code_ && fmt_button_ && fmt_glyph_ && fmt_close_;
}

void Toasts::set_theme(bool dark, uint32_t accent_rgb) {
    dark_ = dark;
    accent_ = accent_rgb;
    for (auto& c : cards_) {
        const BOOL on = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(c->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof(on));
        const uint32_t b = palette(dark).border;
        const COLORREF border = RGB((b >> 16) & 0xFF, (b >> 8) & 0xFF, b & 0xFF);
        DwmSetWindowAttribute(c->hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
        InvalidateRect(c->hwnd, nullptr, FALSE);
    }
}

void Toasts::show(ToastSpec spec) {
    if (!factory_) return;
    while (cards_.size() >= kMaxCards) close(cards_.front().get());
    auto card = std::make_unique<Card>();
    card->owner = this;
    card->spec = std::move(spec);
    card->left_ms = card->spec.seconds > 0 ? card->spec.seconds * 1000 : static_cast<int>(lifetime_ms(card->spec.level));
    card->hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED, kToastClass, card->spec.title.c_str(), WS_POPUP, 0, 0, 10,
                                 10, nullptr, nullptr, instance_, card.get());
    if (!card->hwnd) return;
    SetPropW(card->hwnd, kAvoidsArssProp, reinterpret_cast<HANDLE>(1));
    card->alpha = motion() ? 0 : 255;
    SetLayeredWindowAttributes(card->hwnd, 0, static_cast<BYTE>(card->alpha), LWA_ALPHA);
    // Our own motion only: no DWM show/hide transition on top (it left a fading ghost frame).
    const BOOL no_transitions = TRUE;
    DwmSetWindowAttribute(card->hwnd, 3 /* DWMWA_TRANSITIONS_FORCEDISABLED */, &no_transitions, sizeof(no_transitions));
    const DWORD round = 2;  // DWMWCP_ROUND (Windows 11; ignored on Windows 10)
    DwmSetWindowAttribute(card->hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    cards_.push_back(std::move(card));
    set_theme(dark_, accent_);
    restack();
    SetTimer(cards_.back()->hwnd, kTimerLife, kTickMs, nullptr);
}

void Toasts::close_topic(const std::wstring& topic) {
    for (size_t i = cards_.size(); i-- > 0;)
        if (cards_[i]->spec.topic == topic) close(cards_[i].get());
}

void Toasts::close_all() {
    while (!cards_.empty()) destroy(cards_.front().get());
    while (!closing_.empty()) destroy(closing_.front().get());
}

bool Toasts::motion() const {
    BOOL client_animation = TRUE;  // Settings → Accessibility → Visual effects → Animation effects
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &client_animation, 0);
    return animations_ && client_animation;
}

void Toasts::close(Card* c) {
    auto it = std::find_if(cards_.begin(), cards_.end(), [&](const auto& p) { return p.get() == c; });
    if (it == cards_.end()) return;
    if (!motion() || !c->placed) {
        destroy(c);
        return;
    }
    // Out of the stack at once (the others move up), the window fades out on its own.
    c->closing = true;
    c->hover = false;
    KillTimer(c->hwnd, kTimerLife);
    closing_.push_back(std::move(*it));
    cards_.erase(it);
    const LONG dx = std::lround(kSlideOut * dpi_ / 96.f);
    animate(*c, POINT{c->pos.x + dx, c->pos.y}, 0, kOutMs);
    restack();
}

void Toasts::destroy(Card* c) {
    std::unique_ptr<Card> keep;
    for (auto* list : {&cards_, &closing_}) {
        auto it = std::find_if(list->begin(), list->end(), [&](const auto& p) { return p.get() == c; });
        if (it == list->end()) continue;
        keep = std::move(*it);
        list->erase(it);
        break;
    }
    if (!keep) return;
    const bool was_stacked = !keep->closing;
    if (keep->hwnd) {
        SetWindowLongPtrW(keep->hwnd, GWLP_USERDATA, 0);
        RemovePropW(keep->hwnd, kAvoidsArssProp);
        DestroyWindow(keep->hwnd);
    }
    if (was_stacked) restack();
}

void Toasts::animate(Card& c, POINT to, int alpha, double ms) {
    c.from = c.pos;
    c.to = to;
    c.a_from = c.alpha;
    c.a_to = alpha;
    c.anim_start = now_ms();
    c.anim_ms = ms;
    SetTimer(c.hwnd, kTimerMotion, kFrameMs, nullptr);
    step(c);
}

void Toasts::step(Card& c) {
    const double t = c.anim_ms > 0 ? std::clamp((now_ms() - c.anim_start) / c.anim_ms, 0.0, 1.0) : 1.0;
    const double e = ease_out(t);
    c.pos.x = c.from.x + static_cast<LONG>(std::lround((c.to.x - c.from.x) * e));
    c.pos.y = c.from.y + static_cast<LONG>(std::lround((c.to.y - c.from.y) * e));
    // Fading in follows the curve; fading out is linear, so the card does not linger half-visible.
    const double ta = c.a_to < c.a_from ? t : e;
    c.alpha = c.a_from + static_cast<int>(std::lround((c.a_to - c.a_from) * ta));
    SetWindowPos(c.hwnd, nullptr, c.pos.x, c.pos.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetLayeredWindowAttributes(c.hwnd, 0, static_cast<BYTE>(c.alpha), LWA_ALPHA);
    if (t < 1.0) return;
    KillTimer(c.hwnd, kTimerMotion);
    if (c.closing) destroy(&c);  // destroys the window: nothing after this
}

float Toasts::text_width(const std::wstring& s, IDWriteTextFormat* f) const {
    ComPtr<IDWriteTextLayout> layout;
    if (!f || FAILED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), f, 4000.f, 100.f, &layout))) return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

float Toasts::text_height(const std::wstring& s, IDWriteTextFormat* f, float width, int max_lines) const {
    ComPtr<IDWriteTextLayout> layout;
    if (s.empty() || !f || FAILED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), f, width, 4000.f, &layout))) return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    if (m.lineCount > static_cast<UINT32>(max_lines) && m.lineCount > 0) return m.height * max_lines / m.lineCount;
    return m.height;
}

void Toasts::measure(Card& c) {
    const float w = kWidth - kContentX - kPadRight;
    c.text_h = text_height(c.spec.text, fmt_text_.Get(), w, 3);
    c.code_h = text_height(c.spec.code, fmt_code_.Get(), w - 20.f, 4);
    c.button_w.clear();
    for (const auto& b : c.spec.buttons) c.button_w.push_back(std::ceil(text_width(b.label, fmt_button_.Get())) + 26.f);
    float y = kPadTop + kHeader;
    if (c.text_h > 0) y += 4.f + c.text_h;
    if (c.code_h > 0) y += 8.f + c.code_h + 16.f;
    if (!c.spec.buttons.empty()) y += 12.f + kButtonH;
    c.height = y + kPadBottom;
}

void Toasts::restack() {
    if (cards_.empty()) return;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);  // the primary monitor: where the tray is
    UINT dx = 96, dy = 96;
    if (FAILED(GetDpiForMonitor(MonitorFromPoint({work.right - 1, work.bottom - 1}, MONITOR_DEFAULTTOPRIMARY), MDT_EFFECTIVE_DPI, &dx, &dy))) dx = 96;
    const float dpi = static_cast<float>(dx);
    const bool dpi_changed = dpi != dpi_;
    dpi_ = dpi;
    const float s = dpi_ / 96.f;
    const int gap = static_cast<int>(std::lround(kGap * s));
    arss_ = arss_cards();
    int bottom = work.bottom - static_cast<int>(std::lround(kMargin * s));
    for (auto it = cards_.rbegin(); it != cards_.rend(); ++it) {  // newest at the bottom
        Card& c = **it;
        if (dpi_changed) c.target.Reset();
        measure(c);
        const int w = static_cast<int>(std::lround(kWidth * s)), h = static_cast<int>(std::lround(c.height * s));
        const int x = work.right - static_cast<int>(std::lround(kMargin * s)) - w;
        bottom = bottom_above(arss_, x, w, h, bottom, gap, work.top);
        bottom -= h;
        if (c.target) c.target->Resize(D2D1::SizeU(w, h));
        const POINT target{x, bottom};
        const bool moving = motion();
        if (!c.placed) {  // new: starts a little to the right, transparent
            c.pos = moving ? POINT{x + static_cast<LONG>(std::lround(kSlideIn * s)), bottom} : target;
            c.to = c.pos;
        }
        SetWindowPos(c.hwnd, HWND_TOPMOST, c.pos.x, c.pos.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(c.hwnd, nullptr, FALSE);
        if (!moving) {
            c.pos = c.to = target;
            c.alpha = 255;
            KillTimer(c.hwnd, kTimerMotion);
            SetWindowPos(c.hwnd, nullptr, x, bottom, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            SetLayeredWindowAttributes(c.hwnd, 0, 255, LWA_ALPHA);
        } else if (!c.placed) {
            animate(c, target, 255, kInMs);
        } else if (c.to.x != target.x || c.to.y != target.y) {
            animate(c, target, 255, kMoveMs);
        }
        c.placed = true;
        bottom -= gap;
    }
}

void Toasts::render(Card& c) {
    if (!c.target) {
        RECT rc{};
        GetClientRect(c.hwnd, &rc);
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
        props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;  // drawn once or twice: not worth the memory of a graphics device
        props.dpiX = props.dpiY = dpi_;
        if (FAILED(factory_->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(c.hwnd, D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top)),
                                                    c.target.GetAddressOf())))
            return;
        c.target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), c.brush.GetAddressOf());
        c.target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    const Palette p = palette(dark_);
    const uint32_t lc = level_color(c.spec.level, dark_, accent_);
    ID2D1HwndRenderTarget* t = c.target.Get();
    ID2D1SolidColorBrush* b = c.brush.Get();
    auto fill = [&](const D2D1_RECT_F& r, uint32_t color, float a, float radius) {
        b->SetColor(rgb(color, a));
        if (radius > 0) t->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), b);
        else t->FillRectangle(r, b);
    };
    auto stroke = [&](const D2D1_RECT_F& r, uint32_t color, float a, float radius) {
        b->SetColor(rgb(color, a));
        t->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + .5f, r.top + .5f, r.right - .5f, r.bottom - .5f), radius, radius), b, 1.f);
    };
    auto text = [&](const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r, uint32_t color, float a) {
        b->SetColor(rgb(color, a));
        t->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    c.hits.clear();
    t->BeginDraw();
    t->Clear(rgb(p.surface));
    fill(D2D1::RectF(0, 0, kBar, c.height), lc, 1.f, 0);

    // Header: level badge, title, close button.
    const D2D1_RECT_F badge = D2D1::RectF(16.f, kPadTop, 36.f, kPadTop + kHeader);
    fill(badge, lc, dark_ ? .20f : .14f, 5.f);
    const wchar_t g[2] = {level_glyph(c.spec.level), 0};
    text(g, fmt_glyph_.Get(), badge, lc, 1.f);
    text(c.spec.title, fmt_title_.Get(), D2D1::RectF(kContentX, kPadTop - 2.f, kWidth - 44.f, kPadTop + kHeader + 2.f), p.text, 1.f);
    const D2D1_RECT_F close_r = D2D1::RectF(kWidth - 36.f, kPadTop - 2.f, kWidth - 12.f, kPadTop + kHeader + 2.f);
    if (c.hot == -1) fill(close_r, p.text, .08f, 4.f);
    const wchar_t x[2] = {kGlyphCancel, 0};
    text(x, fmt_close_.Get(), close_r, p.text, c.hover ? .80f : .45f);
    c.hits.push_back({close_r, -1});

    float y = kPadTop + kHeader;
    const float right = kWidth - kPadRight;
    if (c.text_h > 0) {
        y += 4.f;
        text(c.spec.text, fmt_text_.Get(), D2D1::RectF(kContentX, y, right, y + c.text_h), p.text, p.secondary);
        y += c.text_h;
    }
    if (c.code_h > 0) {
        y += 8.f;
        const D2D1_RECT_F box = D2D1::RectF(kContentX, y, right, y + c.code_h + 16.f);
        fill(box, dark_ ? 0x000000 : 0x000000, dark_ ? .22f : .035f, 6.f);
        stroke(box, p.text, .08f, 6.f);
        text(c.spec.code, fmt_code_.Get(), D2D1::RectF(box.left + 10.f, box.top + 8.f, box.right - 10.f, box.bottom - 8.f), p.text, .92f);
        y = box.bottom;
    }
    if (!c.spec.buttons.empty()) {
        y += 12.f;
        float bx = kContentX;
        for (size_t i = 0; i < c.spec.buttons.size(); ++i) {
            const D2D1_RECT_F r = D2D1::RectF(bx, y, bx + c.button_w[i], y + kButtonH);
            const bool hot = c.hot == static_cast<int>(i);
            uint32_t label = p.text;
            if (i == 0) {  // primary: the accent (the third place the accent is used, after matches and the active filter)
                if (dark_) {
                    fill(r, accent_, hot ? .36f : .24f, 5.f);
                    stroke(r, accent_, .55f, 5.f);
                    label = mix(accent_, 0xFFFFFF, .55f);
                } else {
                    fill(r, hot ? mix(accent_, 0x000000, .12f) : accent_, 1.f, 5.f);
                    label = 0xFFFFFF;
                }
            } else {
                if (hot) fill(r, p.text, .07f, 5.f);
                stroke(r, p.text, .20f, 5.f);
            }
            text(c.spec.buttons[i].label, fmt_button_.Get(), r, label, 1.f);
            c.hits.push_back({r, static_cast<int>(i)});
            bx = r.right + 8.f;
        }
    }
    if (t->EndDraw() == D2DERR_RECREATE_TARGET) {
        c.target.Reset();
        c.brush.Reset();
    }
}

LRESULT CALLBACK Toasts::wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        reinterpret_cast<Card*>(cs->lpCreateParams)->hwnd = hwnd;
    }
    auto* c = reinterpret_cast<Card*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!c) return DefWindowProcW(hwnd, msg, wp, lp);
    return c->owner->handle(*c, msg, wp, lp);
}

LRESULT Toasts::handle(Card& c, UINT msg, WPARAM wp, LPARAM lp) {
    auto hit_at = [&](LPARAM l) {
        const float px = GET_X_LPARAM(l) * 96.f / dpi_, py = GET_Y_LPARAM(l) * 96.f / dpi_;
        for (const auto& h : c.hits)
            if (px >= h.rect.left && px < h.rect.right && py >= h.rect.top && py < h.rect.bottom) return h.button;
        return -2;
    };
    if (c.closing && msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) return 0;  // fading out: clicks go nowhere
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(c.hwnd, &ps);
            render(c);
            EndPaint(c.hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_TIMER:
            if (wp == kTimerMotion) {
                step(c);  // may destroy the window: nothing after this
                return 0;
            }
            if (wp == kTimerLife) {
                // The ARSS card came, moved or went: make room or take the room back.
                if (!same_rects(arss_cards(), arss_)) restack();
                if (c.spec.wait_for_user && c.nobody == somebody_here()) {
                    c.nobody = !c.nobody;
                    SetTimer(c.hwnd, kTimerLife, c.nobody ? kNobodyTickMs : kTickMs, nullptr);
                }
                if (!c.hover && !c.nobody) {
                    c.left_ms -= static_cast<int>(kTickMs);
                    if (c.left_ms <= 0) {
                        close(&c);  // destroys the window: nothing after this
                        return 0;
                    }
                }
            }
            return 0;
        case WM_MOUSEMOVE: {
            if (!c.hover) {
                c.hover = true;
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, c.hwnd, 0};
                TrackMouseEvent(&tme);
            }
            const int hot = hit_at(lp);
            if (hot != c.hot || c.hits.empty()) {
                c.hot = hot;
                InvalidateRect(c.hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            c.hover = false;
            c.hot = -2;
            c.left_ms = std::max(c.left_ms, 2000);  // a moment to read it again after the mouse left
            InvalidateRect(c.hwnd, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && c.hot >= -1) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_LBUTTONUP: {
            const int hot = hit_at(lp);
            std::function<void()> run;
            if (hot >= 0 && hot < static_cast<int>(c.spec.buttons.size())) run = c.spec.buttons[hot].run;
            close(&c);  // a click anywhere else closes it too
            if (run) {
                // The card never takes the focus, but the click was ours: pass the right to come to
                // the front on to what the button opens (Visual Studio, the console, Explorer).
                AllowSetForegroundWindow(ASFW_ANY);
                run();
            }
            return 0;
        }
        case WM_RBUTTONUP:
            close(&c);
            return 0;
    }
    return DefWindowProcW(c.hwnd, msg, wp, lp);
}

}  // namespace kamil
