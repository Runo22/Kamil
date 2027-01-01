#include "ui/launcher_window.h"

#include <commctrl.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "core/fuzzy.h"
#include "core/pixels.h"
#include "core/help.h"
#include "core/hotkey.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/text.h"
#include "platform/local_time.h"
#include "platform/system_theme.h"
#include "platform/window_focus.h"
#include "ui/fluent_geometry.h"
#include "ui/launcher_common.h"

namespace kamil {

// The ⚙ menu: Kamil's own commands. An empty id is a divider; "@shortcuts" opens the F1 page.
namespace {

struct AppMenuEntry {
    const wchar_t* id;
    const wchar_t* en;
    const wchar_t* tr;
    std::vector<std::wstring> keys;
};

const std::vector<AppMenuEntry>& app_menu_entries() {
    static const std::vector<AppMenuEntry> entries = {
        {L"notes", L"Notes", L"Notlar", {L"Ctrl", L"N"}},
        {L"settings-page", L"Settings", L"Ayarlar", {L"Ctrl", L","}},
        {L"settings", L"Edit settings.yaml", L"settings.yaml'ı düzenle", {}},
        {L"", L"", L"", {}},
        {L"@shortcuts", L"Shortcuts", L"Kısayollar", {L"F1"}},
        {L"help", L"Help page", L"Yardım sayfası", {}},
        {L"", L"", L"", {}},
        {L"console", L"Console", L"Konsol", {}},
        {L"log", L"Log", L"Günlük", {}},
        {L"rescan", L"Rescan", L"Yeniden tara", {}},
        {L"", L"", L"", {}},
        {L"quit", L"Quit Kamil", L"Kamil'den çık", {}},
    };
    return entries;
}

}  // namespace

using namespace lw;

namespace {

const wchar_t* kind_label(ItemKind kind) {
    switch (kind) {
        case ItemKind::App: return loc(L"Application", L"Uygulama");
        case ItemKind::Repo: return loc(L"Project", L"Proje");
        case ItemKind::File: return loc(L"File", L"Dosya");
        case ItemKind::Folder: return loc(L"Folder", L"Klasör");
        case ItemKind::Command: return loc(L"Command", L"Komut");
        case ItemKind::Action: return L"";
        case ItemKind::Conversion: return loc(L"Conversion", L"Dönüşüm");
        case ItemKind::Note: return loc(L"Note", L"Not");
    }
    return L"";
}

// "Ctrl+K" -> "Ctrl" "K"; Enter is drawn as its arrow.
std::vector<std::wstring> key_caps(const std::wstring& key) {
    std::vector<std::wstring> caps;
    for (size_t at = 0; at <= key.size();) {
        const size_t plus = std::min(key.find(L'+', at), key.size());
        const std::wstring cap = key.substr(at, plus - at);
        caps.push_back(cap == L"Enter" ? L"↵" : cap);
        at = plus + 1;
    }
    return caps;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Creation

bool LauncherWindow::create(HINSTANCE instance, Callbacks callbacks) {
    cb_ = std::move(callbacks);
    wchar_t home[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    if (n > 3 && n < MAX_PATH) home_.assign(home, n);  // not a bare drive: "C:\x" -> "~x" would mislead

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &LauncherWindow::wndproc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kLauncherWindowClass;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kLauncherWindowClass, L"Kamil",
                            WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
    if (!hwnd_) return false;
    if (!renderer_.init(hwnd_)) return false;
    update_dpi(static_cast<float>(GetDpiForWindow(hwnd_)));
    update_palette();
    layout();
    return true;
}

void LauncherWindow::destroy() {
    if (hwnd_) DestroyWindow(hwnd_);
    hwnd_ = nullptr;
}

LRESULT CALLBACK LauncherWindow::wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<LauncherWindow*>(cs->lpCreateParams)->hwnd_ = hwnd;
    }
    auto* self = reinterpret_cast<LauncherWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------------------------
// Style, palette, metrics

void LauncherWindow::apply_style(const LauncherStyle& style) {
    const bool fonts_changed = style.font_size != style_.font_size;
    if (!fmt_input_ || style.preview != style_.preview) preview_on_ = style.preview;  // the setting changed: it wins over Ctrl+I
    style_ = style;
    if (fonts_changed || !fmt_input_) create_text_formats();
    if (fonts_changed) clear_icons();
    update_palette();
    layout();
    if (notes_page_) {  // its rows have the new height
        nt_.still = true;
        notes_build();
        layout();
    }
    if (visible()) {
        place_window();
        render();
    }
}

void LauncherWindow::on_system_theme_changed() {
    update_palette();
    if (visible()) render();
}

void LauncherWindow::update_palette() {
    const SystemTheme sys = read_system_theme();
    dark_ = style_.theme == "dark" || (style_.theme == "auto" && sys.apps_dark);
    uint32_t accent_rgb = sys.accent_rgb;
    if (style_.accent != "auto") parse_hex_color(style_.accent, &accent_rgb);
    const D2D1_COLOR_F accent = rgb(accent_rgb);
    const D2D1_COLOR_F white = D2D1::ColorF(1, 1, 1, 1), black = D2D1::ColorF(0, 0, 0, 1);

    // Neutral greys as foreground opacities (UI v2): the accent colour only marks matched letters
    // and the active filter, never the selection.
    if (dark_) {
        pal_.surface = rgb(0x1F1F1F);
        pal_.raised = rgb(0x2A2A2A);
        pal_.border = D2D1::ColorF(1, 1, 1, 0.09f);
        pal_.text = rgb(0xF2F2F2);
        pal_.text_secondary = with_alpha(pal_.text, 0.62f);
        pal_.text_tertiary = with_alpha(pal_.text, 0.40f);
        pal_.accent_text = mix(accent, white, 0.45f);
        pal_.green = rgb(0x6CCB5F);
        pal_.orange = rgb(0xFFB455);
        pal_.red = rgb(0xFF8A80);
        pal_.shadow_alpha = 0.055f;
    } else {
        pal_.surface = rgb(0xF9F9F9);
        pal_.raised = rgb(0xFFFFFF);
        pal_.border = D2D1::ColorF(0, 0, 0, 0.10f);
        pal_.text = rgb(0x1A1A1A);
        pal_.text_secondary = with_alpha(pal_.text, 0.64f);
        pal_.text_tertiary = with_alpha(pal_.text, 0.44f);
        pal_.accent_text = mix(accent, black, 0.15f);
        pal_.green = rgb(0x0F7B0F);
        pal_.orange = rgb(0x9D5D00);
        pal_.red = rgb(0xC42B1C);
        pal_.shadow_alpha = 0.035f;
    }
    // The path after a row title: a step quieter than other secondary text, so the title leads.
    pal_.text_path = with_alpha(pal_.text, dark_ ? 0.50f : 0.55f);
    pal_.divider = with_alpha(pal_.text, 0.10f);
    pal_.selection = with_alpha(pal_.text, 0.10f);
    pal_.hover = with_alpha(pal_.text, 0.05f);
    pal_.fill = with_alpha(pal_.text, 0.08f);
    pal_.caret = pal_.text;
    pal_.text_selection = with_alpha(accent, 0.40f);
    pal_.accent_tint = with_alpha(accent, dark_ ? 0.20f : 0.12f);
    pal_.accent = accent;
}

void LauncherWindow::create_text_formats() {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw) return;
    const float base = static_cast<float>(style_.font_size);
    auto make = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>* out) {
        out->Reset();
        dw->CreateTextFormat(font_family(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"tr-TR",
                             out->GetAddressOf());
        if (*out) {
            (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
    };
    // Sizes at the default font_size 14: search 20, title 14, subtitle 13, kind 12.5, tags 12.
    make(std::round(base * 1.43f), DWRITE_FONT_WEIGHT_NORMAL, &fmt_input_);
    make(base, DWRITE_FONT_WEIGHT_NORMAL, &fmt_title_);
    make(std::round(base * 13.f / 14.f), DWRITE_FONT_WEIGHT_NORMAL, &fmt_subtitle_);
    make(base * 12.5f / 14.f, DWRITE_FONT_WEIGHT_NORMAL, &fmt_kind_);
    make(base * 13.5f / 14.f, DWRITE_FONT_WEIGHT_NORMAL, &fmt_action_);
    make(std::round(base * 12.f / 14.f), DWRITE_FONT_WEIGHT_NORMAL, &fmt_tag_);
    fmt_alias_.Reset();
    dw->CreateTextFormat(L"Cascadia Mono", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                         std::round(base * 12.f / 14.f), L"", &fmt_alias_);
    if (fmt_alias_) {  // Windows 10 without Cascadia: Consolas has the same metrics role
        ComPtr<IDWriteFontCollection> fonts;
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(dw->GetSystemFontCollection(&fonts)) && fonts) fonts->FindFamilyName(L"Cascadia Mono", &index, &exists);
        if (!exists) {
            fmt_alias_.Reset();
            dw->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                 std::round(base * 12.f / 14.f), L"", &fmt_alias_);
        }
        if (fmt_alias_) fmt_alias_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    fmt_code_.Reset();
    if (fmt_alias_) {  // preview of text files: the same monospace family, 1.55 line height
        wchar_t family[64] = {};
        fmt_alias_->GetFontFamilyName(family, 64);
        const float size = std::round(base * 12.f / 14.f);
        dw->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"",
                             &fmt_code_);
        if (fmt_code_) {
            fmt_code_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            fmt_code_->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, std::round(size * 1.55f), std::round(size * 1.55f) * 0.8f);
        }
    }
    make(std::round(base * 16.f / 14.f), DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmt_pv_title_);
    make(std::round(base * 26.f / 14.f), DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmt_card_);  // conversion card; 17 beside the preview
    make(std::round(base * 17.f / 14.f), DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmt_card_small_);
    make(std::round(base * 0.86f), DWRITE_FONT_WEIGHT_NORMAL, &fmt_hint_);
    make(std::round(base * 1.15f), DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmt_letter_);
    make(std::round(base * 0.86f), DWRITE_FONT_WEIGHT_NORMAL, &fmt_footer_);
    make(std::round(base * 0.78f), DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmt_key_);
    fmt_glyph_.Reset();
    dw->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                         DWRITE_FONT_STRETCH_NORMAL, std::round(base * 1.3f), L"", &fmt_glyph_);
    if (fmt_glyph_) {
        fmt_glyph_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_glyph_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    // Symbols outside the icon font (⎇ ◎ ⇄): Segoe MDL2 Assets draws them as empty boxes.
    fmt_symbol_.Reset();
    dw->CreateTextFormat(L"Segoe UI Symbol", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                         DWRITE_FONT_STRETCH_NORMAL, std::round(base * 1.3f), L"", &fmt_symbol_);
    if (fmt_symbol_) {
        fmt_symbol_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_symbol_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (fmt_footer_) {
        DWRITE_TRIMMING trim_footer{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt_footer_.Get(), &ellipsis))) fmt_footer_->SetTrimming(&trim_footer, ellipsis.Get());
    }
    if (fmt_hint_) fmt_hint_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    for (IDWriteTextFormat* f : {fmt_action_.Get(), fmt_kind_.Get(), fmt_pv_title_.Get(), fmt_subtitle_.Get(), fmt_card_.Get(), fmt_card_small_.Get()}) {  // rows end in "…"
        DWRITE_TRIMMING trim_row{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (f && SUCCEEDED(dw->CreateEllipsisTrimmingSign(f, &ellipsis))) f->SetTrimming(&trim_row, ellipsis.Get());
    }
    if (fmt_letter_) {
        fmt_letter_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_letter_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    ellipsis_title_.Reset();
    ellipsis_subtitle_.Reset();
    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (fmt_title_ && SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt_title_.Get(), &ellipsis_title_)))
        fmt_title_->SetTrimming(&trimming, ellipsis_title_.Get());
    if (fmt_subtitle_ && SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt_subtitle_.Get(), &ellipsis_subtitle_)))
        fmt_subtitle_->SetTrimming(&trimming, ellipsis_subtitle_.Get());
    settings_formats();
}

void LauncherWindow::update_dpi(float dpi) {
    if (dpi <= 0) dpi = 96.f;
    if (dpi == dpi_ && fmt_input_) return;
    dpi_ = dpi;
    renderer_.set_dpi(dpi_);
    create_text_formats();
    clear_icons();
}

void LauncherWindow::clear_icons() {
    icons_.clear();
    icon_pending_.clear();
}

void LauncherWindow::layout() {
    sel_glide_.valid = false;  // new rows: the selection box starts where it belongs
    margin_ = 18.f;
    panel_w_ = static_cast<float>(style_.width) + (preview_on_ ? 170.f : 0.f);  // 750 -> 920
    list_w_ = preview_shown() ? std::round(s(340.f)) : panel_w_;
    // The action pane takes the right side of the window; the results keep their place at the left.
    if (mode_ == Mode::Actions && !preview_shown()) list_w_ = panel_w_ - std::round(std::min(s(480.f), panel_w_ * 0.62f));
    input_h_ = std::round(s(60.f));
    const float full_row = std::round(s(44.f));
    row_h_ = scope_ ? std::round(s(34.f)) : full_row;  // lines of code stand closer together
    pad_ = 8.f;
    section_h_ = std::round(s(32.f));
    const size_t max_rows = static_cast<size_t>(std::max(1, style_.max_rows));
    card_h_ = card_ && !hits_.empty() && hits_.front().item->kind == ItemKind::Conversion ? std::round(s(96.f)) : 0.f;
    card_row_ = 0;
    if (note_card_)  // programs with this very name may come before it ("not defteri")
        for (size_t i = 0; i < hits_.size(); ++i)
            if (hits_[i].item->key == kNewNoteKey) card_row_ = i, card_h_ = std::round(s(80.f));
    content_h_ = build_list(hits_.size(), sections_, row_h_, section_h_, section_h_, entries_, row_entry_, card_h_, card_row_);
    // At most max_rows rows plus two section headings are visible; the rest scrolls.
    const float max_view = static_cast<float>(max_rows) * full_row + 2.f * section_h_ + (card_h_ > 0.f ? card_h_ - row_h_ : 0.f);
    footer_h_ = style_.footer ? std::round(s(44.f)) : 0.f;
    // The window never reaches below the work area (1280x720 DIP, i.e. 1080p at 150%, cannot hold
    // 8 rows and the headings): the list gets shorter and scrolls; the window does not move.
    float fit_view = max_view;
    const float pane_max = std::max(max_view + 2.f * pad_, std::round(s(430.f)));
    float pane_fit = pane_max;  // the tallest action pane that fits
    if (work_px_.bottom > work_px_.top) {
        const float room = static_cast<float>(work_px_.bottom - origin_px_.y) / px(1.f) - margin_ - 8.f - input_h_ - 1.f - footer_h_;
        fit_view = std::clamp(room - 2.f * pad_, row_h_, max_view);
        pane_fit = std::clamp(room, std::round(s(200.f)), pane_max);
    }
    view_h_ = empty_notice() ? row_h_ + (empty_hint_.empty() ? 0.f : std::round(s(22.f))) : std::min(content_h_, fit_view);
    visible_rows_ = hits_.empty() ? 0 : std::max<size_t>(1, static_cast<size_t>(view_h_ / row_h_));
    scroll_y_ = std::clamp(scroll_y_, 0.f, std::max(0.f, content_h_ - view_h_));
    panel_h_ = input_h_ + (view_h_ > 0 ? 1.f + 2.f * pad_ + view_h_ : 0.f) + footer_h_;
    // The preview needs room even for a single result. A search in files comes in piece by piece: the window keeps its size.
    if (preview_shown() || scope_) panel_h_ = std::max(panel_h_, input_h_ + 1.f + 2.f * pad_ + fit_view + footer_h_);
    if (mode_ == Mode::Help) {
        // The prototype's spacing when it fits the monitor's work area, else tighter rows
        // (1280x720 DIP, i.e. 1080p at 150%, cannot hold the full page otherwise).
        const float avail = static_cast<float>(work_px_.bottom - work_px_.top) / px(1.f) - 8.f;
        help_compact_ = work_px_.bottom > work_px_.top && input_h_ + 1.f + help_height(help_blocks_) + footer_h_ > avail;
        panel_h_ = input_h_ + 1.f + help_height(help_blocks_, 0, help_compact_) + footer_h_;
    }
    if (mode_ == Mode::Settings) {
        const float avail = work_px_.bottom > work_px_.top ? static_cast<float>(work_px_.bottom - work_px_.top) / px(1.f) - 8.f : 0.f;
        settings_layout(avail);
    }
    if (notes_page_ && mode_ != Mode::Help)
        notes_layout(work_px_.bottom > work_px_.top ? static_cast<float>(work_px_.bottom - work_px_.top) / px(1.f) - 8.f : 0.f);

    // Action pane (Ctrl+K and every pick list): from the search box to the footer, in the place of the
    // preview when that is on. It covers neither the item it is for nor the other results' names.
    ap_.row_h = std::round(s(34.f));
    ap_.filter_h = std::round(s(42.f));
    if (mode_ == Mode::Actions) {
        const float ap_section = std::round(s(28.f));
        const float pane_w = panel_w_ - list_w_ - 2.f;
        // The item's name on top: beside the preview (where it already stood), and when no selected row says it.
        const bool in_list = notes_page_ || (selected_ < hits_.size() && hits_[selected_].item->key == action_parent_.key);
        ap_.head_h = preview_shown() || !in_list ? 14.f + item_head(nullptr, nullptr, action_parent_.code ? code_head(action_parent_) : action_parent_, 0.f, 0.f, pane_w - 32.f) + 12.f : 0.f;
        const float above = ap_.head_h + ap_.filter_h + 1.f + 4.f;
        // As tall as all the actions need, at most as a full result list: typing in the filter does not resize the window.
        const float all = build_list(ap_.items.size(), ap_.sections, ap_.row_h, ap_section, ap_section + 9.f, ap_.entries, ap_.row_entry);
        const float pane = above + std::max(all, ap_.row_h) + 6.f;
        if (!notes_page_) {
            panel_h_ = std::max(panel_h_, input_h_ + 1.f + std::min(pane, pane_fit) + footer_h_);
        } else if (work_px_.bottom > work_px_.top) {
            // Over the notes page it stands below the tabs. The page grows downwards as far as there is room, and its list
            // with it: nothing moves under the mouse.
            const float room = static_cast<float>(work_px_.bottom - window_y()) / px(1.f) - margin_ - 8.f;
            if (const float add = std::min(input_h_ + 1.f + nt_.tabs_h + pane + footer_h_, room) - panel_h_; add > 0.f) {
                panel_h_ += add;
                nt_.view_h += add;
            }
        }
        const float ap_top = margin_ + input_h_ + 1.f + (notes_page_ ? nt_.tabs_h : 0.f);
        ap_.rect = D2D1::RectF(margin_ + list_w_ + 1.f, ap_top, margin_ + panel_w_ - 1.f, margin_ + panel_h_ - footer_h_);
        ap_.list_top = ap_.rect.top + above;
        ap_.view_h = std::max(ap_.row_h, ap_.rect.bottom - 6.f - ap_.list_top);
        ap_.content_h = build_list(ap_.hits.size(), ap_.hit_sections, ap_.row_h, ap_section, ap_section + 9.f, ap_.entries, ap_.row_entry);
        ap_.scroll_y = std::clamp(ap_.scroll_y, 0.f, std::max(0.f, ap_.content_h - ap_.view_h));
    }
    // Type filter menu below its button; the window grows to fit it.
    const float menu_h = 12.f + static_cast<float>(kTypeFilters + 1) * std::round(s(32.f)) + 7.f + std::round(s(34.f));
    if (type_menu_open_) {
        panel_h_ = std::max(panel_h_, input_h_ - 6.f + menu_h + 10.f + footer_h_);
        // Under its button, which stands left of the ⚙ button.
        const float right = margin_ + panel_w_ - 12.f - std::round(s(30.f)) - 6.f;
        type_menu_ = D2D1::RectF(right - std::round(s(220.f)), margin_ + input_h_ - 6.f, right, margin_ + input_h_ - 6.f + menu_h);
    }
    const float app_menu_h = app_menu_height();
    if (app_menu_open_) {
        panel_h_ = std::max(panel_h_, input_h_ - 6.f + app_menu_h + 10.f + footer_h_);
        const float right = margin_ + panel_w_ - 12.f;
        app_menu_ = D2D1::RectF(right - std::round(s(250.f)), margin_ + input_h_ - 6.f, right, margin_ + input_h_ - 6.f + app_menu_h);
    }

    // Swap chain sized for the largest window, so result changes never reallocate buffers.
    static const std::vector<HelpBlock> no_blocks;
    const float help_max = help_height(help_blocks_.empty() ? no_blocks : help_blocks_, 8) +
                           (help_blocks_.empty() ? help_height(const_cast<LauncherWindow*>(this)->build_help(nullptr)) : 0.f);
    const float max_h =
        std::max({input_h_ + 1.f + std::round(s(48.f)) + 2.f * pad_ + max_view, input_h_ + 1.f + std::round(s(48.f)) + pane_max, input_h_ + 4.f + menu_h, input_h_ + 4.f + app_menu_h, input_h_ + 1.f + help_max,
                  mode_ == Mode::Settings || notes_page_ ? panel_h_ - footer_h_ : 0.f, input_h_ + 1.f + 2.f * pad_ + 7.f * std::round(s(54.f)) + 1.5f * std::round(s(36.f)) + std::round(s(72.f))}) +
        footer_h_;
    renderer_.ensure_size(static_cast<UINT>(std::ceil(px(static_cast<float>(style_.width) + 170.f + 2 * margin_))),
                          static_cast<UINT>(std::ceil(px(max_h + 2 * margin_))));
}

size_t LauncherWindow::first_visible_row() const { return first_visible(entries_, scroll_y_); }

// Row that Alt+1 opens: the conversion card has no number, so Alt+1 stays the first search result.
size_t LauncherWindow::first_numbered_row() const {
    const size_t first = first_visible_row();
    return first == card_row_ && card_h_ > 0.f ? first + 1 : first;
}

int LauncherWindow::window_y() const {
    const int h = static_cast<int>(std::ceil(px(panel_h_ + 2 * margin_)));
    // The F1 page moves up so it stays inside the work area. Nothing else moves: the search box
    // must not jump while typing (a long list scrolls instead).
    int y = origin_px_.y;
    // An open menu taller than the room below also moves the window up (only while it is open).
    if ((mode_ == Mode::Help || mode_ == Mode::Settings || notes_page_ || app_menu_open_ || type_menu_open_) && work_px_.bottom > work_px_.top) {
        const int m = static_cast<int>(std::round(px(margin_)));
        y = std::max(std::min(y, static_cast<int>(work_px_.bottom) - h + m), static_cast<int>(work_px_.top) - m);
    }
    return y;
}

void LauncherWindow::place_window() {
    const int w = static_cast<int>(std::ceil(px(panel_w_ + 2 * margin_)));
    const int h = static_cast<int>(std::ceil(px(panel_h_ + 2 * margin_)));
    SetWindowPos(hwnd_, HWND_TOPMOST, origin_px_.x, window_y(), w, h, SWP_NOACTIVATE);
}

// ---------------------------------------------------------------------------------------------
// Show / hide

void LauncherWindow::show() {
    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR mon = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    UINT dx = 96, dy = 96;
    if (FAILED(GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy))) dx = 96;
    update_dpi(static_cast<float>(dx));

    if (scope_ && cb_.hidden) cb_.hidden();  // asked for while it was open: as if it had been closed in between
    bool stale = type_filter_ != TypeFilter::All;  // the list was built for another filter
    type_filter_ = TypeFilter::All;  // a filter left on would hide what the user looks for next time
    if (mode_ == Mode::Help) {
        mode_ = Mode::Results;
        help_blocks_.clear();
    }
    st_.from_notes = false;  // it opens with the search
    type_menu_open_ = false;
    app_menu_open_ = false;
    app_menu_mouse_ = gear_hover_ = type_button_hover_ = false;
    if (mode_ != Mode::Results) {  // never reopen inside the action panel
        mode_ = Mode::Results;
        ap_ = ActionPanel{};
        backdrop_items_.clear();
        prompt_items_.clear();
        hits_.clear();
        sections_.clear();
        edit_.set_text(saved_query_);
        stale = true;
    }
    if (style_.remember_query) {
        edit_.select_all();
        if (stale && cb_.query_changed) cb_.query_changed(edit_.text());
    } else if (!edit_.text().empty()) {
        edit_.clear();
        input_scroll_ = 0;
        if (cb_.query_changed) cb_.query_changed(edit_.text());
    } else if (cb_.query_changed) {
        cb_.query_changed(edit_.text());  // refresh "frequent" list
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    const RECT& work = mi.rcWork;
    work_px_ = work;
    // The top edge first: layout() keeps the list above the bottom of the work area.
    origin_px_.y = work.top + (work.bottom - work.top) * style_.position / 100 - static_cast<int>(std::round(px(margin_)));
    selected_ = 0;
    scroll_y_ = 0;
    layout();

    const int panel_w = static_cast<int>(std::round(px(panel_w_)));
    origin_px_.x = work.left + ((work.right - work.left) - panel_w) / 2 - static_cast<int>(std::round(px(margin_)));

    place_window();
    renderer_.animate_in(false);
    render();
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    take_keyboard();
    SetFocus(hwnd_);  // without it the keys of a window in front come as Alt+key
    renderer_.animate_in(style_.animations);

    GetCursorPos(&last_mouse_);
    hover_armed_ = false;
    restart_caret();
}

// When Windows keeps another window in front, what is typed goes there although this window is open.
void LauncherWindow::take_keyboard() {
    KillTimer(hwnd_, kFrontTimer);
    front_ticks_ = front_closing_ = 0;
    const HWND front = GetForegroundWindow();
    if (front == hwnd_) return;
    if (is_windows_flyout(front)) {
        log_line(L"[ui] " + window_exe_name(front) + L" has the keyboard: closing it");
        SetTimer(hwnd_, kFrontTimer, kFrontMs, nullptr);
        return;
    }
    force_foreground(hwnd_);
    log_line(L"[ui] " + window_exe_name(front) + L" stayed in front" + (GetForegroundWindow() == hwnd_ ? L" at first" : L""));
}

void LauncherWindow::wait_for_keyboard() {
    HWND front = GetForegroundWindow();
    if (front != hwnd_ && is_windows_flyout(front)) {
        // The keys of the hotkey first: with Ctrl still held Escape would open the Start menu.
        auto held = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        if (!held(VK_CONTROL) && !held(VK_MENU) && !held(VK_SHIFT) && !held(VK_LWIN) && !held(VK_RWIN) && front_closing_++ % 8 == 0) press_key(VK_ESCAPE);
    } else if (front != hwnd_) {
        SetForegroundWindow(hwnd_);
        front = GetForegroundWindow();
    }
    const bool there = front == hwnd_;
    if (!there && ++front_ticks_ < 80 && front_closing_ < 40) return;
    KillTimer(hwnd_, kFrontTimer);
    if (there) SetFocus(hwnd_);
    log_line(L"[ui] " + (there ? L"has the keyboard after " + std::to_wstring(front_ticks_ * kFrontMs) + L" ms" : window_exe_name(front) + L" kept it"));
}

void LauncherWindow::hide() {
    if (!hwnd_) return;
    settings_flush();  // a number still being stepped is saved
    const bool notes = notes_page_;
    if (notes) {  // the page is gone once hidden; what was being typed is kept
        notes_reset();
        mode_ = Mode::Results;
        ap_ = ActionPanel{};
        edit_.clear();
    }
    notes_button_hover_ = false;
    st_.capturing = false;
    st_.list_open = false;
    // The page is gone once hidden (show() comes back to the results): App drops its history.
    if (mode_ == Mode::Settings && cb_.settings_closed) cb_.settings_closed();
    st_.mouse_in = false;
    alt_held_ = false;
    type_menu_open_ = false;
    app_menu_open_ = false;
    app_menu_mouse_ = gear_hover_ = type_button_hover_ = false;
    KillTimer(hwnd_, kCaretTimer);
    KillTimer(hwnd_, kAltTimer);
    KillTimer(hwnd_, kMotionTimer);
    KillTimer(hwnd_, kFlashTimer);
    KillTimer(hwnd_, kFrontTimer);
    flash_.clear();
    wheel_ = 0;
    const bool was_visible = IsWindowVisible(hwnd_);
    if (was_visible) hidden_at_ = GetTickCount64();
    ShowWindow(hwnd_, SW_HIDE);
    if (notes && cb_.query_changed) cb_.query_changed(edit_.text());  // the results again, for the next time
    if (was_visible && cb_.hidden) cb_.hidden();
}

bool LauncherWindow::motion() const {
    BOOL client_animation = TRUE;  // Settings → Accessibility → Visual effects → Animation effects
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &client_animation, 0);
    return style_.animations && client_animation;
}

float LauncherWindow::Glide::at(size_t idx, float target, float row_h, bool animate, double now, bool* moving) {
    const double t0 = start > 0 ? std::clamp((now - start) / kGlideMs, 0.0, 1.0) : 1.0;
    const float current = from + (to - from) * static_cast<float>(ease_out(t0));
    // A jump of more than a few rows (wrapping around, Page Down) is not a glide: it would sweep
    // across the whole list.
    if (!valid || !animate || std::abs(target - current) > 6.f * row_h) {
        valid = true;
        index = idx;
        from = to = target;
        start = 0;
        return target;
    }
    if (idx != index || target != to) {
        from = current;
        to = target;
        index = idx;
        start = now;
    }
    const double t = start > 0 ? std::clamp((now - start) / kGlideMs, 0.0, 1.0) : 1.0;
    if (t < 1.0) *moving = true;
    return from + (to - from) * static_cast<float>(ease_out(t));
}

void LauncherWindow::restart_caret() {
    caret_on_ = true;
    SetTimer(hwnd_, kCaretTimer, GetCaretBlinkTime(), nullptr);
}

// ---------------------------------------------------------------------------------------------
// Results

void LauncherWindow::set_results(std::vector<Hit> hits, std::vector<ListSection> sections, std::optional<Conversion> card, bool extended) {
    if (mode_ == Mode::Actions && scope_ && !notes_page_) {  // what is left out is being chosen in the pane: its effect is seen at once
        std::vector<Item> items;
        items.reserve(hits.size());
        for (const Hit& h : hits) items.push_back(*h.item);
        for (size_t i = 0; i < hits.size(); ++i) hits[i].item = &items[i];
        backdrop_items_ = std::move(items);  // its elements stay where they are
        backdrop_hits_ = std::move(hits);
        backdrop_sections_ = std::move(sections);
        hits_ = backdrop_hits_;
        sections_ = backdrop_sections_;
        selected_ = saved_selected_ = std::min(saved_selected_, hits_.empty() ? 0 : hits_.size() - 1);
        layout();
        saved_scroll_ = scroll_y_;
        render();
        return;
    }
    if (mode_ == Mode::Actions || mode_ == Mode::Input || notes_page_) return;  // refreshed when the action panel or the page closes
    if (!note_card_) nt_.body.clear();  // lines pasted into a quick note that was given up do not go to the next one
    // A list that grew: the selected row stays in view if it was (a new heading may push it down), but nobody who
    // scrolled away with the wheel is taken back to it.
    float in_view = scroll_y_;
    if (extended) scroll_into_view(entries_, row_entry_, selected_, view_h_, content_h_, &in_view);
    const bool follow = extended && in_view == scroll_y_;
    hits_ = std::move(hits);
    sections_ = std::move(sections);
    card_ = std::move(card);
    // A weak conversion ("20 c", a bare 10-digit number) leaves the first search result selected.
    if (extended) {
        selected_ = std::min(selected_, hits_.empty() ? 0 : hits_.size() - 1);
    } else {
        selected_ = card_ && !card_->strong && hits_.size() > 1 && hits_.front().item->kind == ItemKind::Conversion ? 1 : 0;
        scroll_y_ = 0;
    }
    layout();
    if (follow) ensure_visible();
    if (visible()) {
        place_window();
        render();
    }
}

std::wstring LauncherWindow::moved_key() const {
    if (mode_ != Mode::Results || !visible() || selected_ == 0 || selected_ >= hits_.size()) return {};
    return hits_[selected_].item->key;
}

void LauncherWindow::select_key(const std::wstring& key) {
    if (key.empty() || mode_ != Mode::Results) return;
    for (size_t i = 0; i < hits_.size(); ++i) {
        if (hits_[i].item->key != key) continue;
        if (i == selected_) return;
        selected_ = i;
        ensure_visible();
        render();
        return;
    }
}

void LauncherWindow::flash(std::wstring text, bool ok, bool undo) {
    if (!visible()) return;
    flash_ = std::move(text);
    flash_ok_ = ok;
    flash_undo_ = undo;
    SetTimer(hwnd_, kFlashTimer, undo ? kFlashUndoMs : kFlashMs, nullptr);
    render();
}

void LauncherWindow::move_selection(int delta, bool wrap) {
    const bool panel = mode_ == Mode::Actions;
    const size_t count = panel ? ap_.hits.size() : hits_.size();
    if (count == 0) return;
    size_t& sel = panel ? ap_.selected : selected_;
    const int n = static_cast<int>(count);
    int next = static_cast<int>(sel) + delta;
    if (wrap && delta == 1 && next >= n) next = 0;  // wrap with single steps only
    else if (wrap && delta == -1 && next < 0) next = n - 1;
    sel = static_cast<size_t>(std::clamp(next, 0, n - 1));
    ensure_visible();
    render();
}

void LauncherWindow::ensure_visible() {
    if (mode_ == Mode::Actions) scroll_into_view(ap_.entries, ap_.row_entry, ap_.selected, ap_.view_h, ap_.content_h, &ap_.scroll_y, 22.f);
    else scroll_into_view(entries_, row_entry_, selected_, view_h_, content_h_, &scroll_y_);
}

LaunchMode LauncherWindow::mode_from_keyboard() const {
    if (key_down(VK_SHIFT) && key_down(VK_CONTROL)) return LaunchMode::Admin;
    if (key_down(VK_SHIFT)) return LaunchMode::Admin;
    if (key_down(VK_CONTROL)) return LaunchMode::OpenLocation;
    return LaunchMode::Normal;
}

void LauncherWindow::activate(size_t index, LaunchMode mode) {
    // `index`: a row of the action panel while it is open, else a result row.
    if (mode_ == Mode::Input) {
        auto done = input_done_;
        const std::wstring text = edit_.text();
        if (done) done(text);
        return;
    }
    if (mode_ == Mode::Actions) {
        if (index >= ap_.hits.size()) return;
        const Item action = *ap_.hits[index].item;  // the callback may open another list
        const Item parent = action_parent_;
        if (cb_.run_action) cb_.run_action(parent, action);
        return;
    }
    if (index >= hits_.size()) return;
    const Item item = *hits_[index].item;  // the callback may rebuild the item list
    if (item.key == kNewNoteKey && note_card_) {
        const NoteCard card = *note_card_;
        if (card.draft.text.empty()) {
            flash(loc(L"First write what there is to do", L"Önce ne yapılacağını yaz"), false);
            return;
        }
        const std::wstring body = std::exchange(nt_.body, {});
        const bool stay = mode == LaunchMode::Admin;  // Shift+Enter: the next one
        if (stay) {
            edit_.set_text(edit_.text().substr(0, card.offset));
            input_scroll_ = 0;
        }
        if (cb_.note_add) cb_.note_add(card.draft, card.info, body, stay, false);
        if (stay) text_changed();
        return;
    }
    if (cb_.activate) cb_.activate(item, mode);
}

// ---------------------------------------------------------------------------------------------
// Input

LineEdit& LauncherWindow::active_edit() { return mode_ == Mode::Actions ? ap_.edit : edit_; }

void LauncherWindow::text_changed() {
    restart_caret();
    if (mode_ == Mode::Actions) {
        filter_actions();
    } else if (mode_ == Mode::Input) {
        layout();
    } else if (cb_.query_changed) {
        if (edit_.text().empty()) nt_.body.clear();
        cb_.query_changed(edit_.text());  // calls set_results()
    }
    render();
}

void LauncherWindow::type(std::wstring text, size_t caret) {
    st_.from_notes = false;
    if (notes_page_) leave_notes(true);
    nt_.body.clear();
    if (mode_ == Mode::Help) leave_help();
    if (mode_ == Mode::Settings) leave_settings();
    if (mode_ != Mode::Results) close_actions();
    edit_.set_text(std::move(text));
    edit_.set_caret(caret);
    text_changed();
}

// ---------------------------------------------------------------------------------------------
// Action panel and completion

void LauncherWindow::open_actions() {
    if (mode_ != Mode::Results || selected_ >= hits_.size() || !cb_.actions_for) return;
    if (cb_.own_list && cb_.own_list(*hits_[selected_].item)) return;
    reopen_actions(*hits_[selected_].item);
}

void LauncherWindow::reopen_actions(const Item& parent_ref) {
    if (!cb_.actions_for) return;
    const Item parent = parent_ref;  // may point into the list that show_list replaces
    std::vector<Item> actions = cb_.actions_for(parent);
    if (actions.empty()) return;
    std::vector<ListSection> sections;
    if (cb_.group_actions) sections = cb_.group_actions(parent, actions);
    show_list(parent, std::move(actions), loc(L"Search actions…", L"Eylem ara…"), std::move(sections));
}

void LauncherWindow::enter_overlay() {
    app_menu_open_ = type_menu_open_ = false;  // a panel or prompt replaces them
    if (mode_ != Mode::Results) return;  // the notes page has its own rows
    // The results stay visible behind the panel, but App may rebuild its item list meanwhile:
    // keep copies, not pointers into it.
    saved_query_ = edit_.text();
    saved_selected_ = selected_;
    saved_scroll_ = scroll_y_;
    backdrop_items_.clear();
    backdrop_items_.reserve(hits_.size());
    for (const auto& h : hits_) backdrop_items_.push_back(*h.item);
    backdrop_hits_ = hits_;
    for (size_t i = 0; i < backdrop_hits_.size(); ++i) backdrop_hits_[i].item = &backdrop_items_[i];
    backdrop_sections_ = sections_;
}

void LauncherWindow::show_list(const Item& parent_ref, std::vector<Item> items, std::wstring placeholder, std::vector<ListSection> sections, TypedRow typed, size_t selected) {
    const Item parent = parent_ref;  // may point into a list replaced below
    for (auto& a : items) a.prepare();
    if (mode_ != Mode::Actions) actions_opened_at_ = now_ms();  // a list replacing the panel does not rise again
    enter_overlay();
    if (!notes_page_) {
        if (mode_ == Mode::Input) edit_.set_text(saved_query_);  // a list opened from a prompt
        hits_ = backdrop_hits_;
        sections_ = backdrop_sections_;
        selected_ = saved_selected_;
        scroll_y_ = saved_scroll_;
    }
    prompt_items_.clear();
    action_parent_ = parent;
    typed_row_ = std::move(typed);
    typed_item_.reset();
    ap_ = ActionPanel{};
    ap_.items = std::move(items);
    ap_.sections = std::move(sections);
    placeholder_ = std::move(placeholder);
    input_done_ = nullptr;
    mode_ = Mode::Actions;
    filter_actions();
    if (selected < ap_.hits.size()) ap_.selected = selected;
    restart_caret();
    render();
}

void LauncherWindow::update_list(std::vector<Item> items, std::vector<ListSection> sections, const std::wstring& select) {
    if (mode_ != Mode::Actions) return;
    const size_t index = ap_.selected;
    const std::wstring target = !select.empty() ? select : index < ap_.hits.size() ? ap_.hits[index].item->target : std::wstring();
    const float scroll = ap_.scroll_y;
    for (auto& a : items) a.prepare();
    ap_.hits.clear();
    ap_.items = std::move(items);
    ap_.sections = std::move(sections);
    ap_.edit.clear();
    ap_.edit_scroll = 0;
    filter_actions();
    // The same row; when it has gone to another place, the one that is now where it was (under the mouse).
    size_t at = std::min(index, ap_.hits.empty() ? 0 : ap_.hits.size() - 1);
    for (size_t i = 0; i < ap_.hits.size(); ++i)
        if (ap_.hits[i].item->target == target) at = i;
    ap_.selected = at;
    ap_.scroll_y = std::clamp(scroll, 0.f, std::max(0.f, ap_.content_h - ap_.view_h));
    ensure_visible();
    restart_caret();
    render();
}

void LauncherWindow::set_scope(std::optional<SearchScope> scope) {
    if (scope.has_value() != scope_.has_value()) {
        type_menu_open_ = false;
        type_filter_ = TypeFilter::All;
        scope_hover_ = ScopePart::None;
    }
    scope_ = std::move(scope);
    if (!visible()) return;
    layout();
    place_window();
    render();
}

void LauncherWindow::set_chip(std::wstring label, std::wstring placeholder) {
    if (label == chip_) return;
    chip_ = std::move(label);
    chip_placeholder_ = std::move(placeholder);
    scope_hover_ = ScopePart::None;
    if (visible()) render();
}

void LauncherWindow::scope_action(ScopeAction action) {
    if (!cb_.scope) return;
    const std::optional<Item> item = selected_ < hits_.size() ? std::optional<Item>(*hits_[selected_].item) : std::nullopt;  // the list may be built anew
    cb_.scope(action, item ? &*item : nullptr);
}

void LauncherWindow::prompt(const Item& parent_ref, std::wstring placeholder, std::wstring initial, std::wstring help,
                            std::function<void(const std::wstring&)> done) {
    const Item parent = parent_ref;
    enter_overlay();
    action_parent_ = parent;
    Item hint;
    hint.kind = ItemKind::Action;
    hint.key = L"action:prompt";
    hint.target = L"prompt";
    hint.title = loc(L"Press Enter to save", L"Enter ile kaydet");
    hint.subtitle = std::move(help);
    hint.glyph = 0xE70F;  // MDL2 Edit
    hint.prepare();
    prompt_items_ = {std::move(hint)};
    ap_ = ActionPanel{};
    hits_ = {Hit{&prompt_items_.front(), 0, {}}};
    sections_.clear();
    placeholder_ = std::move(placeholder);
    input_done_ = std::move(done);
    mode_ = Mode::Input;
    edit_.set_text(std::move(initial));
    input_scroll_ = 0;
    selected_ = 0;
    scroll_y_ = 0;
    layout();
    if (visible()) place_window();
    restart_caret();
    render();
}

void LauncherWindow::close_actions() {
    if (mode_ == Mode::Results) return;
    input_done_ = nullptr;
    if (notes_page_) {
        if (mode_ != Mode::Actions) return;
        mode_ = Mode::Notes;
        ap_ = ActionPanel{};
        notes_refresh();
        restart_caret();
        return;
    }
    mode_ = Mode::Results;
    hits_.clear();
    sections_.clear();
    ap_ = ActionPanel{};
    prompt_items_.clear();
    edit_.set_text(saved_query_);
    if (cb_.query_changed) cb_.query_changed(edit_.text());  // fresh pointers: set_results()
    backdrop_hits_ = {};  // two thousand of them, after a search inside files
    backdrop_items_ = {};
    if (saved_selected_ < hits_.size()) {
        selected_ = saved_selected_;
        ensure_visible();
    }
    layout();
    if (visible()) place_window();
    restart_caret();
    render();
}

void LauncherWindow::filter_actions() {
    std::vector<Hit> hits;
    const FuzzyMatcher matcher(ap_.edit.text());
    for (const auto& a : ap_.items) {
        if (matcher.empty()) {
            hits.push_back(Hit{&a, 0, {}});
            continue;
        }
        std::vector<uint16_t> pos;
        if (auto sc = matcher.match(a.title, a.title_folded, &pos)) hits.push_back(Hit{&a, *sc, std::move(pos)});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });
    typed_item_.reset();
    if (typed_row_ && !matcher.empty()) typed_item_ = typed_row_(ap_.edit.text());
    if (typed_item_) {  // what the text itself means; not a second time as a row of the list
        typed_item_->prepare();
        std::erase_if(hits, [&](const Hit& h) { return h.item->target == typed_item_->target; });
        hits.insert(hits.begin(), Hit{&*typed_item_, 0, {}});
    }
    ap_.hits = std::move(hits);
    // Headings only for the whole list: a filtered list is ordered by score.
    if (matcher.empty()) ap_.hit_sections = ap_.sections;
    else ap_.hit_sections.clear();
    ap_.selected = 0;
    ap_glide_.valid = false;
    ap_.scroll_y = 0;
    layout();
    if (visible()) place_window();
}

void LauncherWindow::complete() {
    if (mode_ == Mode::Input) return;
    if (mode_ == Mode::Results && scope_) {
        if (!scope_->other.empty()) scope_action(ScopeAction::Switch);
        return;
    }
    if (mode_ == Mode::Results && note_card_) {  // Tab on a quick note: task or plain note
        if (cb_.note_kind) cb_.note_kind(!note_card_->info);
        return;
    }
    LineEdit& e = active_edit();
    const Hit* hit = mode_ == Mode::Actions ? (ap_.selected < ap_.hits.size() ? &ap_.hits[ap_.selected] : nullptr)
                                            : (selected_ < hits_.size() ? &hits_[selected_] : nullptr);
    if (!hit) return;
    std::wstring text = hit->item->completion.empty() ? hit->item->title : hit->item->completion;
    if (text == e.text()) return;
    e.set_text(std::move(text));
    text_changed();
}

void LauncherWindow::on_char(wchar_t ch) {
    if (ch < 0x20 || ch == 0x7F) return;  // control characters are handled in on_key
    if (key_down(VK_CONTROL) && !key_down(VK_MENU)) return;  // Ctrl+letter shortcuts (AltGr = Ctrl+Alt is text)
    if (mode_ == Mode::Settings) {
        settings_char(ch);
        return;
    }
    if (mode_ == Mode::Help) leave_help();  // typing on the F1 page goes back to the search
    if (mode_ == Mode::Notes) {
        notes_char(ch);
        return;
    }
    // '\' at the end of the search steps into the selected folder (its contents are listed).
    if (ch == L'\\' && mode_ == Mode::Results && !scope_ && cb_.step_into && selected_ < hits_.size() && !edit_.has_selection() &&
        edit_.caret() == edit_.text().size()) {
        if (auto text = cb_.step_into(*hits_[selected_].item, edit_.text())) {
            if (*text != edit_.text()) {
                edit_.set_text(std::move(*text));
                text_changed();
            }
            return;
        }
    }
    if (active_edit().insert(std::wstring_view(&ch, 1))) text_changed();
}

bool LauncherWindow::on_key(WPARAM vk, bool alt) {
    // AltGr arrives as Ctrl+Alt: it types characters (@, \, |, # on a Turkish Q keyboard),
    // so it must not trigger Ctrl shortcuts.
    const bool ctrl = key_down(VK_CONTROL) && !key_down(VK_MENU);
    const bool shift = key_down(VK_SHIFT);
    const bool panel = mode_ == Mode::Actions;
    LineEdit& edit = active_edit();
    const size_t count = panel ? ap_.hits.size() : hits_.size();
    const size_t sel = panel ? ap_.selected : selected_;

    if (mode_ == Mode::Help) {  // F1 page: F1, Esc or Enter go back; Ctrl and Alt keys still work
        if (vk == VK_F1 || vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_BACK) {
            const bool to_panel = help_from_actions_ && vk != VK_RETURN;
            leave_help();
            if (to_panel) open_actions();
            return true;
        }
        if (alt && vk != VK_MENU) leave_help();  // Alt+B, Alt+1 ... act on the results
        else if (!(ctrl && vk != VK_CONTROL)) return vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU;
    }

    if (mode_ == Mode::Settings) return settings_key(vk, alt, ctrl, shift);
    if (mode_ == Mode::Notes) return notes_key(vk, alt, ctrl, shift);

    if (app_menu_open_) {  // the ⚙ menu takes the arrows, Enter and Esc; other keys close it
        const auto& entries = app_menu_entries();
        const int n = static_cast<int>(entries.size());
        switch (vk) {
            case VK_UP:
            case VK_DOWN: {
                const int step = vk == VK_UP ? -1 : 1;
                int i = app_menu_sel_ < 0 ? (step > 0 ? -1 : n) : app_menu_sel_;
                do i = (i + step + n) % n;
                while (!*entries[static_cast<size_t>(i)].id);
                app_menu_sel_ = i;
                render();
                return true;
            }
            case VK_RETURN:
                if (app_menu_sel_ >= 0) run_app_menu(app_menu_sel_);
                else set_app_menu(false);
                return true;
            case VK_ESCAPE:
                set_app_menu(false);
                return true;
            default:
                set_app_menu(false);
                break;
        }
    }
    // The user's command shortcuts (settings.yaml → commands: hotkey) work only here, in the window.
    if (cb_.command_hotkey && mode_ == Mode::Results && vk != VK_CONTROL && vk != VK_MENU && vk != VK_SHIFT && vk != VK_LWIN && vk != VK_RWIN) {
        uint32_t mods = 0;
        if (alt || key_down(VK_MENU)) mods |= kModAlt;
        if (key_down(VK_CONTROL)) mods |= kModCtrl;
        if (shift) mods |= kModShift;
        if (key_down(VK_LWIN) || key_down(VK_RWIN)) mods |= kModWin;
        const bool fkey = vk >= VK_F1 && vk <= VK_F24;
        if (fkey || (mods & (kModAlt | kModCtrl | kModWin))) {
            const Item* s = selected_ < hits_.size() ? hits_[selected_].item : nullptr;
            const Item copy = s ? *s : Item{};  // the command may rebuild the result list
            if (cb_.command_hotkey(mods, static_cast<uint32_t>(vk), s ? &copy : nullptr)) return true;
        }
    }

    if (alt) {
        if (vk >= '1' && vk <= '9') {
            // The n-th fully visible row (of the action panel while it is open).
            const auto& entries = panel ? ap_.entries : entries_;
            const auto& row_entry = panel ? ap_.row_entry : row_entry_;
            const float scroll = panel ? ap_.scroll_y : scroll_y_;
            const float view = panel ? ap_.view_h : view_h_;
            const size_t index = (panel ? first_visible(entries, scroll) : first_numbered_row()) + static_cast<size_t>(vk - '1');
            if (index < row_entry.size()) {
                const LauncherEntry& e = entries[row_entry[index]];
                if (e.y + e.h <= scroll + view + 0.5f) activate(index, LaunchMode::Normal);
            }
            return true;
        }
        if (vk == VK_F4) {
            hide();
            return true;
        }
        if (scope_ && vk == 'X' && (panel || (mode_ == Mode::Results && selected_ >= hits_.size()))) {  // else it is about the selected line
            scope_action(ScopeAction::Ignore);
            return true;
        }
        if (mode_ == Mode::Results && vk >= 'A' && vk <= 'Z' && selected_ < hits_.size() && cb_.quick_action) {
            const Item item = *hits_[selected_].item;
            if (cb_.quick_action(item, static_cast<wchar_t>(vk))) return true;
        }
        return false;
    }

    if (type_menu_open_) {  // the menu takes the arrows, Enter and Esc; other keys close it
        switch (vk) {
            case VK_UP:
            case VK_DOWN:
                cycle_type_filter(vk == VK_UP ? -1 : 1);
                return true;
            case VK_RETURN:
            case VK_ESCAPE:
                set_type_menu(false);
                return true;
            default:
                if (!(ctrl && vk == 'P')) set_type_menu(false);
                break;
        }
    }
    switch (vk) {
        case VK_TAB:
            complete();
            return true;
        case VK_ESCAPE:
            if (mode_ != Mode::Results) {
                close_actions();
            } else if (scope_) {
                scope_action(ScopeAction::Leave);
            } else if (edit_.has_selection() && style_.remember_query) {
                edit_.end(false);
                render();
            } else {
                hide();
            }
            return true;
        case VK_RETURN:
            activate(sel, mode_from_keyboard());
            return true;
        case VK_UP:
            move_selection(-1);
            return true;
        case VK_DOWN:
            move_selection(1);
            return true;
        case VK_PRIOR:
        case VK_NEXT: {
            const float view = panel ? ap_.view_h : view_h_;
            const float row = panel ? ap_.row_h : row_h_;
            const int page = std::max(1, static_cast<int>(view / std::max(1.f, row)));
            move_selection(vk == VK_PRIOR ? -page : page);
            return true;
        }
        case VK_LEFT:
            if (panel && edit.text().empty()) {  // ← on an empty filter goes back
                close_actions();
                return true;
            }
            edit.move_left(ctrl, shift);
            restart_caret();
            render();
            return true;
        case VK_RIGHT:
            if (mode_ == Mode::Results && !shift && !edit_.has_selection() && edit_.caret() == edit_.text().size() &&
                !hits_.empty()) {
                open_actions();  // → at the end of the text opens the actions, like Alfred
                return true;
            }
            edit.move_right(ctrl, shift);
            restart_caret();
            render();
            return true;
        case VK_HOME:
            if (ctrl) {
                move_selection(-static_cast<int>(count));
            } else {
                edit.home(shift);
                restart_caret();
                render();
            }
            return true;
        case VK_END:
            if (ctrl) {
                move_selection(static_cast<int>(count));
            } else {
                edit.end(shift);
                restart_caret();
                render();
            }
            return true;
        case VK_BACK:
            if (mode_ == Mode::Results && scope_ && edit.text().empty()) scope_action(ScopeAction::Leave);  // as if the chip was a letter
            else if (mode_ == Mode::Results && !chip_.empty() && edit.text().empty() && cb_.chip_closed) cb_.chip_closed();
            else if (edit.backspace(ctrl)) text_changed();
            return true;
        case VK_DELETE:
            if (edit.del(ctrl)) text_changed();
            return true;
        default:
            break;
    }

    if (ctrl) {
        // Ctrl+I: on a Turkish Q keyboard the key that types "i" is not VK 'I' (that one types "ı").
        if (vk != 'I' && towlower(static_cast<wchar_t>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_CHAR) & 0xFFFF)) == L'i') vk = 'I';
        // Ctrl+, : the key that types "," (on Turkish Q it is not VK_OEM_COMMA everywhere).
        if (vk != VK_OEM_COMMA && (MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_CHAR) & 0xFFFF) == L',') vk = VK_OEM_COMMA;
        switch (vk) {
            case 'A':
                edit.select_all();
                render();
                return true;
            case 'V':
                if (mode_ == Mode::Results && note_card_) {  // several lines: the rest goes below the note
                    notes_paste(edit);
                    text_changed();
                } else if (edit.insert(read_clipboard_text(hwnd_))) {
                    text_changed();
                }
                return true;
            case 'F':  // what the files say, and not what they are called: of the selected project, of all
                if (panel) close_actions();
                if (mode_ != Mode::Results) return true;
                if (scope_) {
                    edit_.select_all();
                    render();
                } else {
                    scope_action(ScopeAction::Enter);
                }
                return true;
            case 'N':  // the notes; what is typed becomes one
                if (mode_ != Mode::Results) return true;
                if (scope_) {  // what is typed is looked for
                    if (cb_.open_notes) cb_.open_notes(NoteTab::Tasks);
                } else if (note_card_) {
                    activate(card_row_, LaunchMode::Normal);
                } else if (const std::wstring_view typed = trim(std::wstring_view(edit_.text())); !typed.empty()) {
                    if (cb_.note_add) cb_.note_add(read_note(typed, local_now(), nt_.view.projects), false, {}, false, false);
                } else if (cb_.open_notes) {
                    cb_.open_notes(NoteTab::Tasks);
                }
                return true;
            case 'Z':
                if (flash_undo_ && !flash_.empty() && cb_.note_undo) cb_.note_undo();
                return true;
            case 'X':
                if (edit.has_selection()) {
                    copy_to_clipboard(hwnd_, edit.selected_text());
                    edit.insert(L"");
                    text_changed();
                }
                return true;
            case 'C':
                if (edit.has_selection()) copy_to_clipboard(hwnd_, edit.selected_text());
                else if (panel && cb_.copy_item) cb_.copy_item(action_parent_);  // the item behind the panel
                else if (!panel && selected_ < hits_.size() && cb_.copy_item) cb_.copy_item(*hits_[selected_].item);
                return true;
            case 'J':
                move_selection(1);
                return true;
            case 'P':
                if (mode_ == Mode::Results && !scope_) cycle_type_filter(shift ? -1 : 1);
                return true;
            case 'I':
                toggle_preview();
                return true;
            case VK_OEM_COMMA:  // Ctrl+, : settings, as in VS Code and most apps
                if (cb_.open_settings) cb_.open_settings();
                return true;
            case 'K':
                if (mode_ == Mode::Results || mode_ == Mode::Help) {
                    leave_help();
                    open_actions();
                } else {
                    close_actions();
                }
                return true;
            default:
                break;
        }
    }
    if (vk == VK_F1 && !ctrl && !shift) {
        enter_help();
        return true;
    }
    return false;
}

int LauncherWindow::row_at(int x_px, int y_px) const {
    if (mode_ == Mode::Help || mode_ == Mode::Settings || notes_page_) return -1;
    const float x = static_cast<float>(x_px) * 96.f / dpi_ - margin_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_ - margin_;
    if (x < 0 || x > list_w_) return -1;
    const float list_top = input_h_ + 1.f + pad_;
    if (y < list_top || y >= list_top + view_h_) return -1;
    return entry_at(entries_, y - list_top + scroll_y_);
}

uint64_t LauncherWindow::mark_at(int x_px, int y_px) const {
    const int row = mode_ == Mode::Results ? row_at(x_px, y_px) : -1;
    if (row < 0 || static_cast<size_t>(row) >= hits_.size()) return 0;
    const Item& item = *hits_[static_cast<size_t>(row)].item;
    const float x = static_cast<float>(x_px) * 96.f / dpi_ - margin_;
    if (item.kind != ItemKind::Note || item.glyph || x < 8.f || x > 8.f + 42.f) return 0;
    for (const Note& n : nt_.view.notes)
        if (!n.info && item.key == L"note:" + std::to_wstring(n.id)) return n.id;
    return 0;
}

int LauncherWindow::panel_row_at(int x_px, int y_px) const {
    if (mode_ != Mode::Actions) return -1;
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    const D2D1_RECT_F& r = ap_.rect;
    if (x < r.left || x > r.right || y < ap_.list_top || y >= ap_.list_top + ap_.view_h) return -1;
    return entry_at(ap_.entries, y - ap_.list_top + ap_.scroll_y);
}

bool LauncherWindow::in_panel(int x_px, int y_px) const {
    if (mode_ != Mode::Actions) return false;
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    return x >= ap_.rect.left && x <= ap_.rect.right && y >= ap_.rect.top && y <= ap_.rect.bottom;
}

// ---------------------------------------------------------------------------------------------
// Window procedure

LRESULT LauncherWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                KillTimer(hwnd_, kAltTimer);
                alt_held_ = false;
                if (st_.capturing) {  // keys pressed in another window are not for the page
                    st_.capturing = false;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                if (style_.hide_on_focus_loss) hide();
            }
            return 0;
        case WM_CHAR:
            key_repeat_ = (lp & (1 << 30)) != 0;
            on_char(static_cast<wchar_t>(wp));
            return 0;
        case WM_KEYDOWN:
            key_repeat_ = (lp & (1 << 30)) != 0;
            KillTimer(hwnd_, kAltTimer);
            nt_.by_mouse = false;
            if (on_key(wp, false)) return 0;
            break;
        case WM_SYSKEYDOWN:
            // Alt held alone (not AltGr = Ctrl+Alt): row numbers and the item's Alt+letter keys appear.
            if (wp == VK_MENU) {
                if (!(lp & (1 << 30)) && !key_down(VK_CONTROL)) SetTimer(hwnd_, kAltTimer, kAltDelayMs, nullptr);
                return 0;
            }
            key_repeat_ = (lp & (1 << 30)) != 0;
            KillTimer(hwnd_, kAltTimer);  // Alt+key pressed right away: no hints
            nt_.by_mouse = false;
            if (on_key(wp, true)) return 0;
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (wp == VK_MENU) {
                KillTimer(hwnd_, kAltTimer);
                set_alt_held(false);
            }
            break;
        case WM_SYSCHAR:
            return 0;  // no beep for Alt+digit
        case WM_SYSCOMMAND:
            if ((wp & 0xFFF0) == SC_KEYMENU) return 0;  // a lone Alt must not enter (invisible) menu mode
            break;
        case WM_TIMER:
            if (wp == kAltTimer) {
                KillTimer(hwnd_, kAltTimer);
                if (key_down(VK_MENU) && !key_down(VK_CONTROL)) set_alt_held(true);
                return 0;
            }
            if (wp == kCaretTimer) {
                caret_on_ = !caret_on_;
                render();
            }
            if (wp == kMotionTimer) {
                KillTimer(hwnd_, kMotionTimer);
                render();  // sets it again while something still moves
            }
            if (wp == kSettingsSendTimer) settings_flush();
            if (wp == kFrontTimer) wait_for_keyboard();
            if (wp == kFlashTimer) {
                KillTimer(hwnd_, kFlashTimer);
                flash_.clear();
                render();
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            POINT screen = p;
            ClientToScreen(hwnd_, &screen);
            if (!hover_armed_) {  // ignore the cursor that happens to be over the window when it opens
                if (std::abs(screen.x - last_mouse_.x) + std::abs(screen.y - last_mouse_.y) < 4) return 0;
                hover_armed_ = true;
            }
            if (mode_ == Mode::Settings) {
                const int hint = hint_at(p.x, p.y);
                if (hint != hover_hint_) {
                    hover_hint_ = hint;
                    render();
                }
                settings_mouse_move(p.x, p.y);
                return 0;
            }
            if (mode_ == Mode::Notes) {
                if (const int hint = nt_.dragging ? -1 : hint_at(p.x, p.y); hint != hover_hint_) {
                    hover_hint_ = hint;
                    render();
                }
                notes_mouse_move(p.x, p.y);
                return 0;
            }
            const bool on_button = on_type_button(p.x, p.y);
            const int menu_row = type_menu_row_at(p.x, p.y);
            const bool on_gear = on_gear_button(p.x, p.y);
            const int app_row = app_menu_row_at(p.x, p.y);
            if (const bool on_notes = on_notes_button(p.x, p.y); on_notes != notes_button_hover_) {
                notes_button_hover_ = on_notes;
                render();
            }
            if (on_button != type_button_hover_ || menu_row != type_menu_hover_ || on_gear != gear_hover_ ||
                (app_menu_open_ && app_row >= 0 && app_row != app_menu_sel_)) {
                type_button_hover_ = on_button;
                type_menu_hover_ = menu_row;
                gear_hover_ = on_gear;
                if (app_row >= 0) app_menu_sel_ = app_row;  // the mouse and the arrows share one highlight
                app_menu_mouse_ = app_row >= 0;
                render();
            }
            if (type_menu_open_ || app_menu_open_) return 0;  // the list under the menu keeps its selection
            if (const ScopePart part = scope_part_at(p.x, p.y); part != scope_hover_) {
                scope_hover_ = part;
                render();
            }
            const int hint = hint_at(p.x, p.y);
            if (hint != hover_hint_) {
                hover_hint_ = hint;
                render();
            }
            if (mode_ == Mode::Actions) {  // the results behind the panel keep their selection
                const int row = panel_row_at(p.x, p.y);
                if (row >= 0 && static_cast<size_t>(row) != ap_.selected) {
                    ap_.selected = static_cast<size_t>(row);
                    render();
                }
                return 0;
            }
            if (const uint64_t task = mark_at(p.x, p.y); task != mark_hover_) {
                mark_hover_ = task;
                render();
            }
            const int row = row_at(p.x, p.y);
            if (row >= 0 && static_cast<size_t>(row) != selected_) {
                selected_ = static_cast<size_t>(row);
                render();
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && (hover_hint_ >= 0 || scope_hover_ != ScopePart::None || type_button_hover_ || type_menu_hover_ >= 0 || gear_hover_ ||
                                           app_menu_mouse_ || notes_button_hover_ || (mode_ == Mode::Results && mark_hover_) || (mode_ == Mode::Settings && st_.hand) ||
                                           (mode_ == Mode::Notes && nt_.hand && !nt_.dragging))) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN: {
            const float x = static_cast<float>(GET_X_LPARAM(lp)) * 96.f / dpi_ - margin_;
            const float y = static_cast<float>(GET_Y_LPARAM(lp)) * 96.f / dpi_ - margin_;
            if (x < 0 || y < 0 || x > panel_w_ || y > panel_h_) hide();  // click on the shadow = outside
            else if (mode_ == Mode::Notes) notes_press(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (nt_.dragging) {  // another window took the mouse: the note stays where it was
                nt_.dragging = false;
                nt_.press = 0;
                notes_refresh();
            }
            return 0;
        case WM_LBUTTONUP: {
            nt_.by_mouse = true;
            if (nt_.dragging) {
                notes_release(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                return 0;
            }
            if (nt_.press && hint_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)) >= 0) {  // let go over a button of the footer: no drag begins later
                nt_.press = 0;
                ReleaseCapture();
            }
            if (on_notes_button(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)) && !app_menu_open_ && !type_menu_open_) {
                if (mode_ == Mode::Actions) close_actions();
                if (cb_.open_notes) cb_.open_notes(NoteTab::Tasks);
                return 0;
            }
            if (on_gear_button(GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) {
                if (mode_ == Mode::Actions) close_actions();
                set_app_menu(!app_menu_open_);
                return 0;
            }
            if (app_menu_open_) {  // a command, or anywhere else: the menu closes
                const int row = app_menu_row_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                if (row >= 0) run_app_menu(row);
                else set_app_menu(false);
                return 0;
            }
            if (on_type_button(GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) {
                if (mode_ == Mode::Actions) close_actions();
                set_type_menu(!type_menu_open_);
                return 0;
            }
            if (type_menu_open_) {
                const int row = type_menu_row_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                if (row >= 0 && row < static_cast<int>(kTypeFilters)) set_type_filter(static_cast<TypeFilter>(row));
                set_type_menu(false);
                if (row == static_cast<int>(kTypeFilters)) scope_action(ScopeAction::Enter);  // "Inside files"
                return 0;
            }
            if (const ScopePart part = scope_part_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); part != ScopePart::None) {
                if (part == ScopePart::Ignore) {
                    scope_action(ScopeAction::Ignore);
                } else if (!scope_) {
                    if (part == ScopePart::Close && cb_.chip_closed) cb_.chip_closed();
                } else {
                    if (mode_ == Mode::Actions) close_actions();
                    scope_action(part == ScopePart::Close ? ScopeAction::Leave : ScopeAction::Pick);
                }
                return 0;
            }
            if (const int hint = hint_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); hint >= 0) {
                const FooterHint h = clickables_[static_cast<size_t>(hint)].second;  // the action may redraw the footer
                run_hint(h);
                return 0;
            }
            const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (mode_ == Mode::Settings) {
                settings_click(x, y);
                return 0;
            }
            if (mode_ == Mode::Notes) {
                notes_release(x, y);
                return 0;
            }
            if (mode_ == Mode::Actions) {
                if (const int row = panel_row_at(x, y); row >= 0) activate(static_cast<size_t>(row), LaunchMode::Normal);
                else if (!in_panel(x, y)) close_actions();  // a click beside the panel closes it
                return 0;
            }
            if (const uint64_t task = mark_at(x, y)) {  // its circle, as on the notes page: the task is done
                if (cb_.note_action) cb_.note_action(task, L"note-done");
                return 0;
            }
            const int row = row_at(x, y);
            if (row >= 0) activate(static_cast<size_t>(row), mode_from_keyboard());
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (app_menu_open_ || type_menu_open_) return 0;  // the list under a menu stays put
            if (mode_ == Mode::Settings) {
                settings_wheel(GET_WHEEL_DELTA_WPARAM(wp));
                return 0;
            }
            if (mode_ == Mode::Notes) {
                notes_wheel(GET_WHEEL_DELTA_WPARAM(wp));
                return 0;
            }
            {
                // One row per notch. Touchpads and fine wheels send many small steps: they add up.
                const int delta = GET_WHEEL_DELTA_WPARAM(wp);
                if ((delta > 0) != (wheel_ > 0)) wheel_ = 0;
                wheel_ += delta;
                const int rows = wheel_ / WHEEL_DELTA;
                wheel_ -= rows * WHEEL_DELTA;
                if (rows) move_selection(-rows, false);
            }
            return 0;
        case WM_RBUTTONUP: {  // the actions of the row under the mouse, like Ctrl+K
            const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (app_menu_open_ || type_menu_open_) {
                set_app_menu(false);
                set_type_menu(false);
                return 0;
            }
            if (mode_ == Mode::Actions) {
                if (in_panel(x, y)) return 0;
                close_actions();
            }
            if (mode_ == Mode::Notes) {
                const NoteHit* hit = note_hit_at(static_cast<float>(x) * 96.f / dpi_, static_cast<float>(y) * 96.f / dpi_);
                if (!hit || nt_.editing || hit->index >= nt_.rows.size() || hit->part == NoteHit::Part::Back || hit->part == NoteHit::Part::Tab ||
                    hit->part == NoteHit::Part::Filter || nt_.rows[hit->index].kind != NoteRow::Kind::Note)
                    return 0;
                notes_select(hit->index);
                notes_key('K', false, true, false);
                return 0;
            }
            if (const int row = mode_ == Mode::Results ? row_at(x, y) : -1; row >= 0) {
                selected_ = static_cast<size_t>(row);
                open_actions();
            }
            return 0;
        }
        case WM_DPICHANGED:
            update_dpi(static_cast<float>(HIWORD(wp)));
            layout();
            if (visible()) {
                place_window();
                render();
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd_, &ps);
            EndPaint(hwnd_, &ps);
            render();
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---------------------------------------------------------------------------------------------
// Drawing

void LauncherWindow::on_icon(const IconResult& r) {
    icon_pending_.erase(r.key);
    Icon& icon = icons_[r.key];
    icon.failed = r.bgra.empty();
    icon.size = r.size;
    icon.pixels = r.bgra;
    icon.pale = is_pale_icon(r.bgra);
    icon.bitmap.Reset();
    if (visible()) render();
}

ID2D1PathGeometry* LauncherWindow::icon_geometry(wchar_t glyph, float* view, uint32_t* rgb) {
    const FluentIcon* icon = find_fluent_icon(glyph);
    if (!icon) return nullptr;
    *view = icon->view;
    *rgb = icon->rgb;
    auto& slot = icon_geometry_[glyph];
    if (!slot) slot = build_fluent_geometry(renderer_.d2d_factory(), *icon);
    return slot.Get();
}

ID2D1Bitmap1* LauncherWindow::icon_for(const Item& item) {
    const uint32_t want = static_cast<uint32_t>(std::lround(px(s(24.f))));
    const std::wstring& key = item.icon_cache_key();
    auto it = icons_.find(key);
    if (it == icons_.end() || (!it->second.failed && it->second.size != want)) {
        if (!icon_pending_.count(key) && cb_.need_icon) {
            icon_pending_.insert(key);
            cb_.need_icon(item, want);
        }
        return nullptr;
    }
    Icon& icon = it->second;
    if (icon.failed) return nullptr;
    if (!icon.bitmap || icon.generation != renderer_.generation()) {
        icon.bitmap = renderer_.create_bitmap(icon.pixels.data(), icon.size, icon.size);
        icon.generation = renderer_.generation();
    }
    return icon.bitmap.Get();
}

ID2D1StrokeStyle* LauncherWindow::round_cap() {
    if (!round_cap_ && renderer_.d2d_factory()) {
        const D2D1_STROKE_STYLE_PROPERTIES p = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                           D2D1_LINE_JOIN_ROUND);
        renderer_.d2d_factory()->CreateStrokeStyle(p, nullptr, 0, &round_cap_);
    }
    return round_cap_.Get();
}

void LauncherWindow::render() {
    if (!hwnd_) return;
    ID2D1DeviceContext* dc = renderer_.begin_draw();
    if (!dc) return;
    const uint64_t gen = renderer_.generation();
    const double frame_now = now_ms();
    bool moving = false;  // something animates: draw the next frame soon

    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    dc->SetTransform(D2D1::Matrix3x2F::Identity());

    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.surface, &brush);
    if (!brush) {
        renderer_.end_draw();
        return;
    }

    const float x0 = margin_, y0 = margin_;
    const float radius = 10.f;

    // Soft shadow: concentric rounded rectangles with decreasing alpha.
    constexpr int kLayers = 14;
    for (int i = kLayers; i >= 1; --i) {
        const float k = static_cast<float>(i);
        const float t = 1.f - k / (kLayers + 1.f);
        brush->SetColor(D2D1::ColorF(0, 0, 0, pal_.shadow_alpha * t * t));
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
            D2D1::RectF(x0 - k, y0 - k + 3.f, x0 + panel_w_ + k, y0 + panel_h_ + k + 3.f), radius + k, radius + k);
        dc->FillRoundedRectangle(rr, brush.Get());
    }

    const D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(D2D1::RectF(x0, y0, x0 + panel_w_, y0 + panel_h_), radius, radius);
    brush->SetColor(pal_.surface);
    dc->FillRoundedRectangle(panel, brush.Get());
    brush->SetColor(pal_.border);
    const D2D1_ROUNDED_RECT border =
        D2D1::RoundedRect(D2D1::RectF(x0 + 0.5f, y0 + 0.5f, x0 + panel_w_ - 0.5f, y0 + panel_h_ - 0.5f), radius, radius);
    dc->DrawRoundedRectangle(border, brush.Get(), 1.f);

    // ---- search box
    IDWriteFactory* dw = renderer_.dwrite();
    // Leading icon (22 DIP box): a magnifier; on the F1 page a back arrow and the page title
    // (typing there goes back to the search).
    const bool help = mode_ == Mode::Help;
    if (mode_ == Mode::Settings && fmt_rail_glyph_) {  // a gear: the search box searches the settings
        brush->SetColor(pal_.text_tertiary);
        const float lx = x0 + 18.f, cy = y0 + input_h_ / 2.f;
        dc->DrawText(L"\uE713", 1, fmt_rail_glyph_.Get(), D2D1::RectF(lx - 1.f, cy - 12.f, lx + 21.f, cy + 12.f), brush.Get());
    } else if (help || notes_page_) {
        const float lx = x0 + 18.f, cy = y0 + input_h_ / 2.f;
        if (notes_page_ && nt_.hover_part && nt_.hover_part->part == NoteHit::Part::Back && mode_ == Mode::Notes) {
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lx - 4.f, cy - 15.f, lx + 26.f, cy + 15.f), 6.f, 6.f), brush.Get());
        }
        brush->SetColor(pal_.text_secondary);
        dc->DrawLine(D2D1::Point2F(lx + 3.f, cy), D2D1::Point2F(lx + 19.f, cy), brush.Get(), 1.8f, round_cap());
        dc->DrawLine(D2D1::Point2F(lx + 3.f, cy), D2D1::Point2F(lx + 10.f, cy - 7.f), brush.Get(), 1.8f, round_cap());
        dc->DrawLine(D2D1::Point2F(lx + 3.f, cy), D2D1::Point2F(lx + 10.f, cy + 7.f), brush.Get(), 1.8f, round_cap());
    } else {
        const float lx = x0 + 18.f, cy = y0 + input_h_ / 2.f;
        brush->SetColor(pal_.text_tertiary);
        const float r = 6.2f, cx = lx + 9.5f, ccy = cy - 1.5f;
        dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, ccy), r, r), brush.Get(), 1.8f);
        dc->DrawLine(D2D1::Point2F(cx + r * 0.72f, ccy + r * 0.72f), D2D1::Point2F(lx + 19.f, cy + 8.f), brush.Get(), 2.f,
                     round_cap());
    }
    float text_x = x0 + 52.f;
    scope_chip_ = scope_close_ = ignore_button_ = {};
    float header_right = x0 + panel_w_ - 12.f;  // right end of the header's own controls
    if (mode_ != Mode::Input && mode_ != Mode::Help && mode_ != Mode::Settings && !notes_page_) {
        header_right = draw_gear_button(dc, brush.Get(), header_right, y0 + input_h_ / 2.f) - 6.f;
        if (scope_) {
            type_button_ = {};
            notes_button_ = {};
            header_right = draw_ignore_button(dc, brush.Get(), header_right, y0 + input_h_ / 2.f) - 4.f;
            text_x = draw_scope_chip(dc, brush.Get(), scope_->label, x0 + 48.f, y0 + input_h_ / 2.f) + 10.f;
        } else {
            header_right = draw_type_button(dc, brush.Get(), header_right, y0 + input_h_ / 2.f);
            const float notes = draw_notes_button(dc, brush.Get(), header_right - 6.f, y0 + input_h_ / 2.f);
            header_right = (nt_.view.notes.empty() ? header_right : notes) - 4.f;  // no button before the first note
            if (!chip_.empty()) text_x = draw_scope_chip(dc, brush.Get(), chip_, x0 + 48.f, y0 + input_h_ / 2.f) + 10.f;
        }
    } else {
        type_button_ = {};
        gear_button_ = {};
        notes_button_ = {};
    }
    // Context hint at the right: "Complete [Tab]" / "Browse [\]".
    std::vector<std::wstring> hint_keys;
    const bool hint_hot = hover_hint_ == 0 && header_click_.action != FooterHint::Do::None;  // of the frame before
    header_click_ = {};
    if (const std::wstring hint = header_hint(&hint_keys); !hint.empty() && dw && fmt_kind_) {
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(hint.c_str(), static_cast<UINT32>(hint.size()), fmt_kind_.Get(), 300.f, input_h_, &tl);
        if (tl) {
            const float mid = y0 + input_h_ / 2.f;
            const float kw = keys_width(hint_keys);
            const float w = text_width(tl.Get()) + 6.f + kw;
            const float hx = header_right - 6.f - w;
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            // A click does what the key does, as in the footer.
            const bool browse = hint_keys.front() == L"\\";
            header_click_ = FooterHint{hint_keys.front(), hint, browse ? FooterHint::Do::Key : FooterHint::Do::Complete};
            if (browse) header_click_.vk = L'\\';
            header_click_at_ = D2D1::RectF(hx - 7.f, mid - 14.f, hx + w + 5.f, mid + 14.f);
            if (hint_hot) {
                brush->SetColor(pal_.hover);
                dc->FillRoundedRectangle(D2D1::RoundedRect(header_click_at_, 7.f, 7.f), brush.Get());
            }
            brush->SetColor(hint_hot ? pal_.text_secondary : pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(hx, mid - m.height / 2.f), tl.Get(), brush.Get());
            draw_keys(dc, brush.Get(), hint_keys, hx + text_width(tl.Get()) + 6.f, mid, false);
            header_right = hx - 10.f;
        }
    }
    const float text_w = std::max(40.f, header_right - text_x);
    {
        // In Input mode the search box edits the prompt's text; with the action panel open it
        // shows the search behind the panel (the panel has its own filter field).
        const std::wstring hint = mode_ == Mode::Input      ? placeholder_
                                  : scope_ && !notes_page_ && mode_ != Mode::Settings ? scope_->placeholder
                                  : mode_ == Mode::Settings ? std::wstring(loc(L"Search settings…", L"Ayarlarda ara…"))
                                  : notes_page_             ? std::wstring(nt_.tab == NoteTab::Tasks  ? loc(L"New task, or search…", L"Yeni iş ya da ara…")
                                                                           : nt_.tab == NoteTab::Info ? loc(L"New note, or search…", L"Yeni bilgi notu ya da ara…")
                                                                                                      : loc(L"Search what is done…", L"Bitenlerde ara…"))
                                  : !chip_.empty()          ? chip_placeholder_
                                                            : std::wstring(loc(L"Search apps, projects, files or commands…",
                                                                               L"Uygulama, proje, dosya veya komut ara…"));
        if (help) {
            const std::wstring title = loc(L"Shortcuts", L"Kısayollar");
            ComPtr<IDWriteTextLayout> tl;
            if (dw) dw->CreateTextLayout(title.c_str(), static_cast<UINT32>(title.size()), fmt_input_.Get(), text_w, input_h_, &tl);
            if (tl) {
                DWRITE_TEXT_METRICS m{};
                tl->GetMetrics(&m);
                brush->SetColor(pal_.text);
                dc->DrawTextLayout(D2D1::Point2F(text_x, y0 + (input_h_ - m.height) / 2.f), tl.Get(), brush.Get());
            }
        } else {
            // The words of a note that were understood are coloured as they are typed.
            const NoteCard* note = notes_page_ ? (nt_.card ? &*nt_.card : nullptr) : mode_ != Mode::Settings && mode_ != Mode::Input && note_card_ ? &*note_card_ : nullptr;
            std::vector<NoteSpan> marks;
            if (note)
                for (NoteSpan span : note->draft.spans) {
                    span.begin += note->offset;
                    span.end += note->offset;
                    marks.push_back(span);
                }
            draw_line_edit(dc, brush.Get(), edit_, &input_scroll_, fmt_input_.Get(), D2D1::RectF(text_x, y0, text_x + text_w, y0 + input_h_),
                           hint, mode_ != Mode::Actions && !(mode_ == Mode::Settings && st_.editing) && !(notes_page_ && nt_.editing), &marks,
                           note ? note->offset : 0);
        }
    }

    // ---- results
    if (view_h_ > 0) {
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(x0 + 1.f, y0 + input_h_, x0 + panel_w_ - 1.f, y0 + input_h_ + 1.f), brush.Get());
    }
    if (mode_ == Mode::Help) {
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(x0 + 1.f, y0 + input_h_, x0 + panel_w_ - 1.f, y0 + input_h_ + 1.f), brush.Get());
        draw_help(dc, y0 + input_h_ + 1.f);
    }
    const bool notes = notes_page_ && mode_ != Mode::Help;
    const bool page = mode_ == Mode::Help || mode_ == Mode::Settings || notes;  // drawn in place of the results
    if (notes) {
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(x0 + 1.f, y0 + input_h_, x0 + panel_w_ - 1.f, y0 + input_h_ + 1.f), brush.Get());
        draw_notes(dc, y0 + input_h_ + 1.f, y0 + panel_h_ - footer_h_, frame_now, &moving);
    }
    if (mode_ == Mode::Settings) {
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(x0 + 1.f, y0 + input_h_, x0 + panel_w_ - 1.f, y0 + input_h_ + 1.f), brush.Get());
        draw_settings(dc, y0 + input_h_ + 1.f, y0 + panel_h_ - footer_h_, frame_now, &moving);
    }
    const float list_top = y0 + input_h_ + 1.f + pad_;
    if (!page && empty_notice() && !(scope_ && mode_ == Mode::Actions) && fmt_title_ && dw) {
        std::wstring msg = !empty_title_.empty() ? empty_title_ : loc(L"No results", L"Sonuç yok");
        if (type_filter_ != TypeFilter::All)
            msg += fmt(loc(L"  ·  filter: {} (Ctrl+P changes it)", L"  ·  filtre: {} (Ctrl+P ile değiştir)"), type_filter_name(type_filter_));
        brush->SetColor(pal_.text_secondary);
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(msg.c_str(), static_cast<UINT32>(msg.size()), fmt_title_.Get(), list_w_, row_h_, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            dc->DrawTextLayout(D2D1::Point2F(text_x, list_top + (row_h_ - m.height) / 2.f), tl.Get(), brush.Get());
        }
        if (!empty_hint_.empty() && fmt_subtitle_) {
            const std::wstring hint = short_path(empty_hint_);
            ComPtr<IDWriteTextLayout> hl;
            dw->CreateTextLayout(hint.c_str(), static_cast<UINT32>(hint.size()), fmt_subtitle_.Get(), x0 + list_w_ - 16.f - text_x, std::round(s(22.f)), &hl);
            if (hl) {
                DWRITE_TEXT_METRICS m{};
                hl->GetMetrics(&m);
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(text_x, list_top + row_h_ - 4.f + (std::round(s(22.f)) - m.height) / 2.f), hl.Get(), brush.Get());
            }
        }
    }
    if (!page && !entries_.empty()) {
        dc->PushAxisAlignedClip(D2D1::RectF(x0, list_top, x0 + list_w_, list_top + view_h_), D2D1_ANTIALIAS_MODE_ALIASED);
        // The selection box, drawn under the rows so it can glide from the previous row.
        glide_drawn_ = false;
        if (selected_ < hits_.size() && selected_ < row_entry_.size() && row_entry_[selected_] < entries_.size()) {
            const LauncherEntry& se = entries_[row_entry_[selected_]];
            if (card_h_ > 0.f && static_cast<size_t>(se.hit) == card_row_) {
                sel_glide_.valid = false;  // a card draws its own
            } else {
                const float gy = list_top + sel_glide_.at(selected_, se.y, row_h_, motion() && mode_ == Mode::Results, frame_now, &moving) - scroll_y_;
                brush->SetColor(pal_.selection);
                dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0 + 8.f, gy, x0 + list_w_ - 8.f, gy + row_h_), 8.f, 8.f), brush.Get());
                glide_drawn_ = true;
            }
        }
        for (const auto& e : entries_) {
            const float ey = list_top + e.y - scroll_y_;
            if (ey + e.h <= list_top || ey >= list_top + view_h_) continue;
            if (e.section >= 0) draw_section(dc, sections_[static_cast<size_t>(e.section)], ey);
            else if (card_h_ > 0.f && static_cast<size_t>(e.hit) == card_row_) {
                if (hits_[card_row_].item->key == kNewNoteKey && note_card_)
                    draw_note_card(dc, brush.Get(), *note_card_, nt_.body, x0 + 8.f, x0 + list_w_ - 8.f, ey, selected_ == card_row_);
                else draw_card(dc, 0, ey);
            } else draw_row(dc, static_cast<size_t>(e.hit), ey);
        }
        dc->PopAxisAlignedClip();
        // More results below: the bottom edge of the list fades out.
        if (scroll_y_ + view_h_ < content_h_ - 0.5f)
            draw_fade(dc, D2D1::RectF(x0 + 1.f, list_top + view_h_ + pad_ - 28.f, x0 + list_w_ - 1.f, list_top + view_h_ + pad_), pal_.surface);
    }
    // The action pane slides in from the right, over the preview if that is on.
    float pane = 0.f;
    if (mode_ == Mode::Actions) {
        const double t = motion() ? std::clamp((frame_now - actions_opened_at_) / kPanelInMs, 0.0, 1.0) : 1.0;
        pane = static_cast<float>(ease_out(t));
        if (t < 1.0) moving = true;
    }
    if (preview_shown() && !page) {
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(x0 + list_w_, y0 + input_h_ + 1.f, x0 + list_w_ + 1.f, y0 + panel_h_ - footer_h_), brush.Get());
        if (pane < 1.f) draw_preview(dc, y0 + input_h_ + 1.f, y0 + panel_h_ - footer_h_);
    }
    if (footer_h_ > 0) draw_footer(dc);
    if (mode_ == Mode::Actions) {
        // The other results step back; the row the actions are for stays as it is.
        const float top = ap_.rect.top, bottom = y0 + panel_h_ - footer_h_;
        float sel_top = bottom, sel_bottom = bottom;
        if (notes_page_) {
            if (nt_.selected < nt_.row_entry.size()) {
                const LauncherEntry& e = nt_.entries[nt_.row_entry[nt_.selected]];
                sel_top = std::clamp(top + pad_ + e.y - nt_.scroll.at(frame_now, 230, nullptr), top, bottom);
                sel_bottom = std::clamp(sel_top + e.h, top, bottom);
            }
        } else if (selected_ < row_entry_.size() && row_entry_[selected_] < entries_.size()) {
            const LauncherEntry& e = entries_[row_entry_[selected_]];
            sel_top = std::clamp(list_top + e.y - scroll_y_, top, bottom);
            sel_bottom = std::clamp(sel_top + e.h, top, bottom);
        }
        auto cover = [&](float left, float from, float right, float to, D2D1_COLOR_F color) {  // inside the window's rounded shape
            if (to <= from) return;
            dc->PushAxisAlignedClip(D2D1::RectF(left, from, right, to), D2D1_ANTIALIAS_MODE_ALIASED);
            brush->SetColor(color);
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0 + 1.f, y0, x0 + panel_w_ - 1.f, y0 + panel_h_ - 1.f), radius, radius), brush.Get());
            dc->PopAxisAlignedClip();
        };
        const D2D1_COLOR_F veil = with_alpha(pal_.surface, (dark_ ? 0.45f : 0.40f) * pane);
        cover(x0, top, x0 + list_w_, sel_top, veil);
        cover(x0, sel_bottom, x0 + list_w_, bottom, veil);
        if (pane < 1.f) {
            dc->SetTransform(D2D1::Matrix3x2F::Translation(kPanelSlide * (1.f - pane), 0.f));
            dc->PushLayer(D2D1::LayerParameters1(ap_.rect, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), pane), nullptr);
        }
        cover(ap_.rect.left, top, ap_.rect.right, bottom, pal_.surface);
        cover(ap_.rect.left, top, ap_.rect.right, bottom, with_alpha(pal_.text, dark_ ? 0.025f : 0.02f));  // as the rail of the settings page
        if (!preview_shown()) {
            brush->SetColor(pal_.divider);
            dc->FillRectangle(D2D1::RectF(x0 + list_w_, top, x0 + list_w_ + 1.f, bottom), brush.Get());
        }
        moving |= draw_panel(dc, frame_now);
        if (pane < 1.f) {
            dc->PopLayer();
            dc->SetTransform(D2D1::Matrix3x2F::Identity());
        }
    }
    if (type_menu_open_) draw_type_menu(dc);
    if (app_menu_open_) draw_app_menu(dc);

    if (!renderer_.end_draw() || renderer_.generation() != gen) {
        // Device lost: everything device-dependent is gone; draw again with fresh resources.
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (moving) {
        SetTimer(hwnd_, kMotionTimer, kFrameMs, nullptr);
    }
}


void LauncherWindow::draw_icon(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const Item& item, float ix, float iy, float size) {
    // Everything is laid out for the row icon (24 DIP, on whole device pixels); smaller icons
    // (the action panel's 18) are the same drawing scaled down.
    const float base = std::round(px(s(24.f))) * 96.f / dpi_;
    ID2D1Bitmap1* bmp = item.glyph && item.icon_source.empty() ? nullptr : icon_for(item);
    if (bmp) {
        const bool exact = std::abs(size - base) < 0.01f;  // 1:1, no resampling blur
        const auto it = icons_.find(item.icon_cache_key());
        const bool pale = it != icons_.end() && it->second.pale;
        if (pale && !dark_) {  // a white page on white: a light grey tile gives it an edge
            brush->SetColor(pal_.fill);
            const float r = 6.f * size / base;
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(ix, iy, ix + size, iy + size), r, r), brush);
        }
        dc->DrawBitmap(bmp, D2D1::RectF(ix, iy, ix + size, iy + size), pale && dark_ ? 0.78f : 1.f,
                       exact ? D2D1_INTERPOLATION_MODE_LINEAR : D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        return;
    }
    D2D1_MATRIX_3X2_F old;
    dc->GetTransform(&old);
    const float k = size / base;
    dc->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(ix, iy) * old);
    const D2D1_RECT_F box = D2D1::RectF(0, 0, base, base);
    const float tile_r = 6.f;
    float view = 0;
    uint32_t rgb_value = 0;
    ID2D1PathGeometry* geometry = item.glyph ? icon_geometry(item.glyph, &view, &rgb_value) : nullptr;
    IDWriteFactory* dw = renderer_.dwrite();
    if (geometry) {
        // A Fluent icon in its category colour on a very light tile of the same colour.
        D2D1_COLOR_F c = D2D1::ColorF(rgb_value);
        if (dark_) c = D2D1::ColorF(c.r + (1.f - c.r) * 0.3f, c.g + (1.f - c.g) * 0.3f, c.b + (1.f - c.b) * 0.3f);
        brush->SetColor(with_alpha(c, dark_ ? 0.22f : 0.13f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, tile_r, tile_r), brush);
        const float g = base * 16.f / 24.f;
        const float o = (base - g) / 2.f;
        D2D1_MATRIX_3X2_F tile;
        dc->GetTransform(&tile);
        dc->SetTransform(D2D1::Matrix3x2F::Scale(g / view, g / view) * D2D1::Matrix3x2F::Translation(o, o) * tile);
        brush->SetColor(c);
        dc->FillGeometry(geometry, brush);
    } else if (IDWriteTextFormat* glyph_fmt = item.glyph >= 0xE000 && item.glyph <= 0xF8FF ? fmt_glyph_.Get() : fmt_symbol_.Get();
               item.glyph && glyph_fmt) {  // no program icon (or it could not be extracted)
        brush->SetColor(pal_.fill);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, tile_r, tile_r), brush);
        const wchar_t g[2] = {item.glyph, 0};
        brush->SetColor(pal_.text);
        dc->DrawText(g, 1, glyph_fmt, box, brush);
    } else {
        brush->SetColor(pal_.fill);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, tile_r, tile_r), brush);
        if (fmt_letter_ && dw && !item.title.empty()) {
            const wchar_t letter[2] = {item.title[0], 0};
            brush->SetColor(pal_.text_secondary);
            dc->DrawText(letter, 1, fmt_letter_.Get(), box, brush);
        }
    }
    dc->SetTransform(old);
}

void LauncherWindow::draw_line_edit(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const LineEdit& edit, float* scroll,
                                    IDWriteTextFormat* format, D2D1_RECT_F box, const std::wstring& placeholder, bool focused,
                                    const std::vector<NoteSpan>* marks, size_t quiet) {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !format) return;
    const std::wstring& text = edit.text();
    const bool empty = text.empty();
    const std::wstring& shown = empty ? placeholder : text;
    const float box_w = std::max(10.f, box.right - box.left), box_h = box.bottom - box.top;
    ComPtr<IDWriteTextLayout> tl;
    dw->CreateTextLayout(shown.c_str(), static_cast<UINT32>(shown.size()), format, 10000.f, box_h, &tl);
    if (!tl) return;
    if (!empty && (quiet || (marks && !marks->empty()))) {
        ComPtr<ID2D1SolidColorBrush> accent, faint;
        dc->CreateSolidColorBrush(pal_.accent_text, &accent);
        dc->CreateSolidColorBrush(pal_.text_tertiary, &faint);
        if (quiet && faint) tl->SetDrawingEffect(faint.Get(), DWRITE_TEXT_RANGE{0, static_cast<UINT32>(std::min(quiet, text.size()))});
        if (marks && accent)
            for (const NoteSpan& span : *marks)
                if (span.end <= text.size()) tl->SetDrawingEffect(accent.Get(), DWRITE_TEXT_RANGE{static_cast<UINT32>(span.begin), static_cast<UINT32>(span.end - span.begin)});
    }
    DWRITE_TEXT_METRICS m{};
    tl->GetMetrics(&m);
    const float ty = box.top + (box_h - m.height) / 2.f;

    float caret_x = 0, caret_y = 0;
    DWRITE_HIT_TEST_METRICS hm{};
    if (!empty) tl->HitTestTextPosition(static_cast<UINT32>(edit.caret()), FALSE, &caret_x, &caret_y, &hm);
    if (caret_x - *scroll > box_w) *scroll = caret_x - box_w;
    if (caret_x < *scroll) *scroll = caret_x;
    if (empty) *scroll = 0;

    dc->PushAxisAlignedClip(D2D1::RectF(box.left - 2.f, box.top, box.right + 2.f, box.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    const float ox = box.left - *scroll;
    if (!empty && edit.has_selection()) {
        const UINT32 start = static_cast<UINT32>(edit.selection_start());
        const UINT32 len = static_cast<UINT32>(edit.selection_end() - edit.selection_start());
        UINT32 count = 0;
        tl->HitTestTextRange(start, len, 0, 0, nullptr, 0, &count);
        std::vector<DWRITE_HIT_TEST_METRICS> ranges(count);
        if (count && SUCCEEDED(tl->HitTestTextRange(start, len, 0, 0, ranges.data(), count, &count))) {
            brush->SetColor(pal_.text_selection);
            for (const auto& r : ranges)
                dc->FillRectangle(D2D1::RectF(ox + r.left, ty + r.top, ox + r.left + r.width, ty + r.top + r.height), brush);
        }
    }
    brush->SetColor(empty ? pal_.text_tertiary : pal_.text);
    dc->DrawTextLayout(D2D1::Point2F(ox, ty), tl.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
    if (focused && caret_on_ && GetForegroundWindow() == hwnd_) {
        brush->SetColor(pal_.caret);
        const float cx = std::round(ox + caret_x) + 0.5f;
        const float ch = empty ? m.height : hm.height;
        dc->DrawLine(D2D1::Point2F(cx, ty + caret_y), D2D1::Point2F(cx, ty + caret_y + ch), brush, 1.5f);
    }
    dc->PopAxisAlignedClip();
}

bool LauncherWindow::draw_panel(ID2D1DeviceContext* dc, double now) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush, accent;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    dc->CreateSolidColorBrush(pal_.accent_text, &accent);
    if (!brush || !accent || !dw || !fmt_action_ || !fmt_tag_) return false;
    bool moving = false;
    const D2D1_RECT_F r = ap_.rect;
    if (ap_.head_h > 0.f) item_head(dc, brush.Get(), action_parent_.code ? code_head(action_parent_) : action_parent_, r.left + 16.f, r.top + 14.f, r.right - r.left - 32.f);

    // The filter above the actions, as the search box is above the results.
    const float ftop = r.top + ap_.head_h;
    brush->SetColor(pal_.divider);
    if (ap_.head_h > 0.f) dc->FillRectangle(D2D1::RectF(r.left, ftop, r.right, ftop + 1.f), brush.Get());
    dc->FillRectangle(D2D1::RectF(r.left, ftop + ap_.filter_h, r.right, ftop + ap_.filter_h + 1.f), brush.Get());
    draw_line_edit(dc, brush.Get(), ap_.edit, &ap_.edit_scroll, fmt_action_.Get(), D2D1::RectF(r.left + 16.f, ftop + 1.f, r.right - 16.f, ftop + ap_.filter_h),
                   placeholder_, true);

    const float list_top = ap_.list_top;
    if (ap_.hits.empty()) {
        const std::wstring msg = ap_.edit.text().empty() ? loc(L"Nothing here yet", L"Henüz bir şey yok") : loc(L"No matching action", L"Eylem bulunamadı");
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(msg.c_str(), static_cast<UINT32>(msg.size()), fmt_action_.Get(), r.right - r.left, ap_.row_h, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(r.left + 16.f, list_top + (ap_.row_h - m.height) / 2.f), tl.Get(), brush.Get());
        }
    }
    dc->PushAxisAlignedClip(D2D1::RectF(r.left, list_top, r.right, list_top + ap_.view_h), D2D1_ANTIALIAS_MODE_ALIASED);
    if (ap_.selected < ap_.hits.size() && ap_.selected < ap_.row_entry.size() && ap_.row_entry[ap_.selected] < ap_.entries.size()) {
        const LauncherEntry& se = ap_.entries[ap_.row_entry[ap_.selected]];
        const float gy = list_top + ap_glide_.at(ap_.selected, se.y, se.h, motion(), now, &moving) - ap_.scroll_y;
        brush->SetColor(pal_.selection);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 6.f, gy, r.right - 6.f, gy + se.h), 6.f, 6.f), brush.Get());
    }
    for (const auto& e : ap_.entries) {
        const float ey = list_top + e.y - ap_.scroll_y;
        if (ey + e.h <= list_top || ey >= list_top + ap_.view_h) continue;
        if (e.section >= 0) {
            // Heading: a separator above every group but the first, 4 DIP above its first row.
            if (e.y > 0.f) {
                brush->SetColor(pal_.divider);
                dc->FillRectangle(D2D1::RectF(r.left + 16.f, ey + 6.f, r.right - 16.f, ey + 7.f), brush.Get());
            }
            const std::wstring& title = ap_.hit_sections[static_cast<size_t>(e.section)].title;
            ComPtr<IDWriteTextLayout> tl;
            dw->CreateTextLayout(title.c_str(), static_cast<UINT32>(title.size()), fmt_tag_.Get(), r.right - r.left - 32.f, e.h, &tl);
            if (tl) {
                DWRITE_TEXT_METRICS m{};
                tl->GetMetrics(&m);
                brush->SetColor(pal_.text_secondary);
                dc->DrawTextLayout(D2D1::Point2F(r.left + 16.f, ey + e.h - 4.f - m.height), tl.Get(), brush.Get());
            }
            continue;
        }
        const size_t index = static_cast<size_t>(e.hit);
        const Hit& hit = ap_.hits[index];
        const Item& item = *hit.item;
        const float row_l = r.left + 6.f, row_r = r.right - 6.f, mid = ey + e.h / 2.f;
        const float icon = std::round(s(18.f));
        draw_icon(dc, brush.Get(), item, row_l + 8.f, std::round(mid - icon / 2.f), icon);

        float right = row_r - 8.f;
        if (cb_.action_keys) {
            const std::vector<std::wstring> keys = cb_.action_keys(action_parent_, item);
            if (!keys.empty()) {
                const float kw = keys_width(keys);
                draw_keys(dc, brush.Get(), keys, right - kw, mid, false);
                right -= kw + 10.f;
            }
        }
        const float tx = row_l + 8.f + icon + 10.f;
        const float avail = std::max(10.f, right - tx);
        ComPtr<IDWriteTextLayout> title, sub;
        dw->CreateTextLayout(item.title.c_str(), static_cast<UINT32>(item.title.size()), fmt_action_.Get(), avail, e.h, &title);
        if (!title) continue;
        for (size_t i = 0; i < hit.positions.size();) {
            size_t j = i + 1;
            while (j < hit.positions.size() && hit.positions[j] == hit.positions[j - 1] + 1) ++j;
            title->SetDrawingEffect(accent.Get(), DWRITE_TEXT_RANGE{hit.positions[i], static_cast<UINT32>(j - i)});
            title->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{hit.positions[i], static_cast<UINT32>(j - i)});
            i = j;
        }
        float title_w = text_width(title.Get());
        if (!item.subtitle.empty()) {  // pick lists: the subtitle follows the title
            const std::wstring text = short_path(item.subtitle);
            dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt_kind_.Get(), avail, e.h, &sub);
            // The title gets 60% of the room, and what the subtitle leaves free.
            title_w = std::min(title_w, std::max(avail * 0.6f, avail - 8.f - (sub ? text_width(sub.Get()) : 0.f)));
            const float sub_w = avail - title_w - 8.f;
            if (sub && sub_w >= 24.f) {
                sub->SetMaxWidth(sub_w);
            } else {
                sub.Reset();
                title_w = avail;
            }
        }
        title->SetMaxWidth(std::max(1.f, title_w));
        DWRITE_TEXT_METRICS tm{};
        title->GetMetrics(&tm);
        const float ty = std::round(mid - tm.height / 2.f);
        brush->SetColor(pal_.text);
        dc->DrawTextLayout(D2D1::Point2F(tx, ty), title.Get(), brush.Get());
        if (sub) {
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(tx + std::min(title_w, text_width(title.Get())) + 8.f,
                                             ty + baseline_of(title.Get()) - baseline_of(sub.Get())),
                               sub.Get(), brush.Get());
        }
    }
    dc->PopAxisAlignedClip();
    if (ap_.scroll_y + ap_.view_h < ap_.content_h - 0.5f) {  // more actions below
        const D2D1_COLOR_F ground = mix(pal_.surface, with_alpha(pal_.text, 1.f), dark_ ? 0.025f : 0.02f);
        draw_fade(dc, D2D1::RectF(r.left, r.bottom - 26.f, r.right, r.bottom), ground);
    }
    return moving;
}

const wchar_t* type_filter_name(TypeFilter filter) {
    switch (filter) {
        case TypeFilter::All: return loc(L"All", L"Tümü");
        case TypeFilter::App: return loc(L"Application", L"Uygulama");
        case TypeFilter::Project: return loc(L"Project", L"Proje");
        case TypeFilter::File: return loc(L"File", L"Dosya");
        case TypeFilter::Folder: return loc(L"Folder", L"Klasör");
        case TypeFilter::Command: return loc(L"Command", L"Komut");
    }
    return L"";
}

void LauncherWindow::set_type_filter(TypeFilter filter) {
    if (filter == type_filter_) return;
    type_filter_ = filter;
    if (mode_ == Mode::Results && cb_.query_changed) cb_.query_changed(edit_.text());  // calls set_results()
    render();
}

void LauncherWindow::cycle_type_filter(int delta) {
    const int n = static_cast<int>(kTypeFilters);
    set_type_filter(static_cast<TypeFilter>((static_cast<int>(type_filter_) + delta + n) % n));
}

void LauncherWindow::set_type_menu(bool open) {
    if (open == type_menu_open_) return;
    type_menu_open_ = open;
    type_menu_hover_ = -1;
    layout();
    if (visible()) {
        place_window();
        render();
    }
}

bool LauncherWindow::on_type_button(int x_px, int y_px) const {
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    const D2D1_RECT_F& r = type_button_;
    return r.right > r.left && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

int LauncherWindow::type_menu_row_at(int x_px, int y_px) const {
    if (!type_menu_open_) return -1;
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    const D2D1_RECT_F& r = type_menu_;
    const float row_h = std::round(s(32.f));
    if (x < r.left + 6.f || x > r.right - 6.f || y < r.top + 6.f) return -1;
    const int row = static_cast<int>((y - r.top - 6.f) / row_h);
    if (row < static_cast<int>(kTypeFilters)) return row;
    const float below = y - r.top - 6.f - static_cast<float>(kTypeFilters) * row_h - 7.f;  // behind a line: "Inside files"
    return below >= 0.f && below < row_h ? static_cast<int>(kTypeFilters) : -1;
}

// The lower edge of a list that goes on below: from transparent at the top of `r` to `color` at its bottom.
void LauncherWindow::draw_fade(ID2D1DeviceContext* dc, D2D1_RECT_F r, D2D1_COLOR_F color) {
    const D2D1_GRADIENT_STOP stops[2] = {{0.f, with_alpha(color, 0.f)}, {1.f, color}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> fade;
    dc->CreateGradientStopCollection(stops, 2, &collection);
    if (collection)
        dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, r.top), D2D1::Point2F(0, r.bottom)), collection.Get(), &fade);
    if (fade) dc->FillRectangle(r, fade.Get());
}

void LauncherWindow::draw_raised(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, D2D1_RECT_F r) {
    // Shadow (12 down, 40 blur in the prototype): rounded rectangles with growing size and fading alpha.
    const float radius = 10.f;
    constexpr int kLayers = 16;
    for (int i = kLayers; i >= 1; --i) {
        const float k = static_cast<float>(i) * 1.25f;
        const float t = 1.f - static_cast<float>(i) / (kLayers + 1.f);
        brush->SetColor(D2D1::ColorF(0, 0, 0, (dark_ ? 0.07f : 0.025f) * t * t));
        dc->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(r.left - k, r.top - k + 8.f, r.right + k, r.bottom + k + 8.f), radius + k, radius + k), brush);
    }
    brush->SetColor(pal_.raised);
    dc->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush);
    brush->SetColor(pal_.border);
    dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), radius, radius),
                             brush, 1.f);
}

float LauncherWindow::draw_type_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid) {
    // [≡ Projects ▾]: outlined while All, accent-tinted while a filter is on.
    IDWriteFactory* dw = renderer_.dwrite();
    type_button_ = {};
    if (!dw || !fmt_subtitle_) return right;
    const std::wstring label = type_filter_name(type_filter_);
    ComPtr<IDWriteTextLayout> tl;
    dw->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), fmt_subtitle_.Get(), 300.f, 40.f, &tl);
    if (!tl) return right;
    DWRITE_TEXT_METRICS m{};
    tl->GetMetrics(&m);
    const float h = std::round(s(30.f)), icon = 14.f, chevron = 12.f;
    const float w = 10.f + icon + 6.f + m.widthIncludingTrailingWhitespace + 6.f + chevron + 8.f;
    const D2D1_RECT_F r = D2D1::RectF(right - w, std::round(mid - h / 2.f), right, std::round(mid - h / 2.f) + h);
    type_button_ = r;
    const bool active = type_filter_ != TypeFilter::All;
    if (active) {
        brush->SetColor(pal_.accent_tint);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), brush);
    } else {
        if (type_button_hover_ || type_menu_open_) {
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), brush);
        }
        brush->SetColor(pal_.divider);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.f, 8.f), brush,
                                 1.f);
    }
    const D2D1_COLOR_F color = active ? pal_.accent_text : pal_.text_secondary;
    // Filter icon: three bars getting shorter (24-unit box drawn at 14).
    const float k = icon / 24.f, ix = r.left + 10.f, iy = mid - icon / 2.f;
    brush->SetColor(with_alpha(color, color.a * 0.8f));
    dc->FillRectangle(D2D1::RectF(ix + 3 * k, iy + 6 * k, ix + 21 * k, iy + 8 * k), brush);
    dc->FillRectangle(D2D1::RectF(ix + 6 * k, iy + 11 * k, ix + 18 * k, iy + 13 * k), brush);
    dc->FillRectangle(D2D1::RectF(ix + 10 * k, iy + 16 * k, ix + 14 * k, iy + 18 * k), brush);
    brush->SetColor(color);
    const float tx = ix + icon + 6.f;
    dc->DrawTextLayout(D2D1::Point2F(tx, mid - m.height / 2.f), tl.Get(), brush);
    // Chevron.
    const float cx = tx + m.widthIncludingTrailingWhitespace + 6.f + chevron / 2.f;
    brush->SetColor(with_alpha(color, color.a * 0.8f));
    dc->DrawLine(D2D1::Point2F(cx - 3.f, mid - 1.5f), D2D1::Point2F(cx, mid + 1.5f), brush, 1.4f, round_cap());
    dc->DrawLine(D2D1::Point2F(cx, mid + 1.5f), D2D1::Point2F(cx + 3.f, mid - 1.5f), brush, 1.4f, round_cap());
    return r.left;
}

// ---------------------------------------------------------------------------------------------
// Search inside: where (a chip before the text), and what is left out (a button behind it)

LauncherWindow::ScopePart LauncherWindow::scope_part_at(int x_px, int y_px) const {
    if (!scope_ && chip_.empty()) return ScopePart::None;
    const float x = static_cast<float>(x_px) * 96.f / dpi_, y = static_cast<float>(y_px) * 96.f / dpi_;
    auto in = [&](const D2D1_RECT_F& r) { return r.right > r.left && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; };
    return in(scope_close_) ? ScopePart::Close : in(scope_chip_) ? ScopePart::Chip : in(ignore_button_) ? ScopePart::Ignore : ScopePart::None;
}

float LauncherWindow::draw_scope_chip(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const std::wstring& label, float left, float mid) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<IDWriteTextLayout> tl;
    if (dw && fmt_subtitle_) dw->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), fmt_subtitle_.Get(), s(170.f), 40.f, &tl);
    if (!tl) return left;
    DWRITE_TEXT_METRICS m{};
    tl->GetMetrics(&m);
    const float h = std::round(s(28.f)), close = 24.f, top = std::round(mid - h / 2.f);
    const float w = 11.f + m.widthIncludingTrailingWhitespace + 2.f + close;
    scope_chip_ = D2D1::RectF(left, top, left + w, top + h);
    scope_close_ = D2D1::RectF(left + w - close, top, left + w, top + h);
    brush->SetColor(pal_.accent_tint);
    dc->FillRoundedRectangle(D2D1::RoundedRect(scope_chip_, 8.f, 8.f), brush);
    if (scope_ && scope_hover_ == ScopePart::Chip) {
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(scope_chip_, 8.f, 8.f), brush);
    }
    brush->SetColor(pal_.accent_text);
    dc->DrawTextLayout(D2D1::Point2F(left + 11.f, mid - m.height / 2.f), tl.Get(), brush);
    brush->SetColor(with_alpha(pal_.accent_text, scope_hover_ == ScopePart::Close ? 1.f : 0.6f));
    const float cx = (scope_close_.left + scope_close_.right) / 2.f - 1.f, k = 3.6f;
    dc->DrawLine(D2D1::Point2F(cx - k, mid - k), D2D1::Point2F(cx + k, mid + k), brush, 1.4f, round_cap());
    dc->DrawLine(D2D1::Point2F(cx - k, mid + k), D2D1::Point2F(cx + k, mid - k), brush, 1.4f, round_cap());
    return scope_chip_.right;
}

float LauncherWindow::draw_ignore_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid) {
    // [⊘ Left out 3 ▾]: like the type filter's, tinted while something is left out.
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<IDWriteTextLayout> tl;
    if (dw && fmt_subtitle_) dw->CreateTextLayout(scope_->ignore.c_str(), static_cast<UINT32>(scope_->ignore.size()), fmt_subtitle_.Get(), 300.f, 40.f, &tl);
    if (!tl) return right;
    DWRITE_TEXT_METRICS m{};
    tl->GetMetrics(&m);
    const float h = std::round(s(30.f)), icon = 14.f, chevron = 12.f, top = std::round(mid - h / 2.f);
    const float w = 10.f + icon + 6.f + m.widthIncludingTrailingWhitespace + 6.f + chevron + 8.f;
    const D2D1_RECT_F r = ignore_button_ = D2D1::RectF(right - w, top, right, top + h);
    if (scope_->ignoring) {
        brush->SetColor(pal_.accent_tint);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), brush);
    }
    if (scope_hover_ == ScopePart::Ignore) {
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), brush);
    }
    if (!scope_->ignoring) {
        brush->SetColor(pal_.divider);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.f, 8.f), brush, 1.f);
    }
    const D2D1_COLOR_F color = scope_->ignoring ? pal_.accent_text : pal_.text_secondary;
    brush->SetColor(with_alpha(color, color.a * 0.85f));
    const float cx = r.left + 10.f + icon / 2.f, k = 5.6f;
    dc->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, mid), k, k), brush, 1.4f);
    dc->DrawLine(D2D1::Point2F(cx - k * 0.7f, mid - k * 0.7f), D2D1::Point2F(cx + k * 0.7f, mid + k * 0.7f), brush, 1.4f, round_cap());
    brush->SetColor(color);
    const float tx = r.left + 10.f + icon + 6.f;
    dc->DrawTextLayout(D2D1::Point2F(tx, mid - m.height / 2.f), tl.Get(), brush);
    const float vx = tx + m.widthIncludingTrailingWhitespace + 6.f + chevron / 2.f;
    brush->SetColor(with_alpha(color, color.a * 0.8f));
    dc->DrawLine(D2D1::Point2F(vx - 3.f, mid - 1.5f), D2D1::Point2F(vx, mid + 1.5f), brush, 1.4f, round_cap());
    dc->DrawLine(D2D1::Point2F(vx, mid + 1.5f), D2D1::Point2F(vx + 3.f, mid - 1.5f), brush, 1.4f, round_cap());
    return r.left;
}

// ---------------------------------------------------------------------------------------------
// ⚙ button and its menu

float LauncherWindow::app_menu_height() const {
    float h = 12.f;
    for (const auto& e : app_menu_entries()) h += *e.id ? std::round(s(32.f)) : 9.f;
    if (!version_text_.empty()) h += std::round(s(32.f));  // the version, below a full-width line
    return h;
}

float LauncherWindow::draw_gear_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid) {
    // Outlined like the type button beside it; filled while hovered or open.
    const float h = std::round(s(30.f));
    const D2D1_RECT_F r = D2D1::RectF(right - h, std::round(mid - h / 2.f), right, std::round(mid - h / 2.f) + h);
    gear_button_ = r;
    if (gear_hover_ || app_menu_open_) {
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, 8.f, 8.f), brush);
    }
    brush->SetColor(pal_.divider);
    dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.f, 8.f), brush, 1.f);
    if (fmt_rail_glyph_) {
        brush->SetColor(app_menu_open_ || gear_hover_ ? pal_.text : pal_.text_secondary);
        const float cx = (r.left + r.right) / 2.f;
        dc->DrawText(L"\uE713", 1, fmt_rail_glyph_.Get(), D2D1::RectF(cx - 12.f, mid - 12.f, cx + 12.f, mid + 12.f), brush);
    }
    return r.left;
}

void LauncherWindow::set_app_menu(bool open) {
    if (open == app_menu_open_) return;
    app_menu_open_ = open;
    app_menu_sel_ = -1;
    app_menu_mouse_ = false;
    if (open) type_menu_open_ = false;
    layout();
    if (visible()) {
        place_window();
        render();
    }
}

void LauncherWindow::run_app_menu(int row) {
    const auto& entries = app_menu_entries();
    if (row < 0 || static_cast<size_t>(row) >= entries.size() || !*entries[static_cast<size_t>(row)].id) return;
    const std::wstring id = entries[static_cast<size_t>(row)].id;
    set_app_menu(false);
    if (id == L"@shortcuts") enter_help();
    else if (cb_.run_command) cb_.run_command(id);
}

bool LauncherWindow::on_notes_button(int x_px, int y_px) const {
    const float x = static_cast<float>(x_px) * 96.f / dpi_, y = static_cast<float>(y_px) * 96.f / dpi_;
    return x >= notes_button_.left && x < notes_button_.right && y >= notes_button_.top && y < notes_button_.bottom;
}

bool LauncherWindow::on_gear_button(int x_px, int y_px) const {
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    const D2D1_RECT_F& r = gear_button_;
    return r.right > r.left && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

int LauncherWindow::app_menu_row_at(int x_px, int y_px) const {
    if (!app_menu_open_) return -1;
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    const D2D1_RECT_F& r = app_menu_;
    if (x < r.left + 6.f || x > r.right - 6.f) return -1;
    float top = r.top + 6.f;
    const auto& entries = app_menu_entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const float h = *entries[i].id ? std::round(s(32.f)) : 9.f;
        if (y >= top && y < top + h) return *entries[i].id ? static_cast<int>(i) : -1;
        top += h;
    }
    return -1;
}

void LauncherWindow::draw_app_menu(ID2D1DeviceContext* dc) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!brush || !dw || !fmt_action_) return;
    const D2D1_RECT_F r = app_menu_;
    draw_raised(dc, brush.Get(), r);
    const float row_h = std::round(s(32.f));
    float y = r.top + 6.f;
    const auto& entries = app_menu_entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const AppMenuEntry& e = entries[i];
        if (!*e.id) {  // divider
            brush->SetColor(pal_.divider);
            dc->FillRectangle(D2D1::RectF(r.left + 12.f, y + 4.f, r.right - 12.f, y + 5.f), brush.Get());
            y += 9.f;
            continue;
        }
        const D2D1_RECT_F row = D2D1::RectF(r.left + 6.f, y, r.right - 6.f, y + row_h);
        if (app_menu_sel_ == static_cast<int>(i)) {
            brush->SetColor(pal_.selection);
            dc->FillRoundedRectangle(D2D1::RoundedRect(row, 6.f, 6.f), brush.Get());
        }
        const float mid = y + row_h / 2.f;
        float right = row.right - 10.f;
        if (!e.keys.empty()) {
            const float kw = keys_width(e.keys);
            draw_keys(dc, brush.Get(), e.keys, right - kw, mid, false);
            right -= kw + 10.f;
        }
        const std::wstring label = loc(e.en, e.tr);
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), fmt_action_.Get(), std::max(1.f, right - row.left - 10.f), row_h, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(row.left + 10.f, mid - m.height / 2.f), tl.Get(), brush.Get());
        }
        y += row_h;
    }
    // The version: quiet, not a command (as the type menu's "Ctrl P next type" line).
    if (!version_text_.empty() && fmt_tag_) {
        const float ftop = r.bottom - std::round(s(32.f)) - 4.f;
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(r.left + 1.f, ftop, r.right - 1.f, ftop + 1.f), brush.Get());
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(version_text_.c_str(), static_cast<UINT32>(version_text_.size()), fmt_tag_.Get(), r.right - r.left - 32.f, 40.f, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            brush->SetColor(pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(r.left + 16.f, (ftop + r.bottom) / 2.f - m.height / 2.f), tl.Get(), brush.Get());
        }
    }
}

void LauncherWindow::draw_type_menu(ID2D1DeviceContext* dc) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!brush || !dw || !fmt_action_ || !fmt_tag_) return;
    const D2D1_RECT_F r = type_menu_;
    draw_raised(dc, brush.Get(), r);
    const float row_h = std::round(s(32.f));
    for (size_t i = 0; i < kTypeFilters; ++i) {
        const float y = r.top + 6.f + static_cast<float>(i) * row_h;
        const D2D1_RECT_F row = D2D1::RectF(r.left + 6.f, y, r.right - 6.f, y + row_h);
        const bool current = static_cast<size_t>(type_filter_) == i;
        if (current || type_menu_hover_ == static_cast<int>(i)) {
            brush->SetColor(current ? pal_.selection : pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(row, 6.f, 6.f), brush.Get());
        }
        const wchar_t* name = type_filter_name(static_cast<TypeFilter>(i));
        ComPtr<IDWriteTextLayout> tl, count;
        dw->CreateTextLayout(name, static_cast<UINT32>(wcslen(name)), fmt_action_.Get(), r.right - r.left, row_h, &tl);
        const std::wstring n = std::to_wstring(type_counts_[i]);
        dw->CreateTextLayout(n.c_str(), static_cast<UINT32>(n.size()), fmt_tag_.Get(), 100.f, row_h, &count);
        const float mid = y + row_h / 2.f;
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(row.left + 10.f, mid - m.height / 2.f), tl.Get(), brush.Get());
        }
        if (count) {
            DWRITE_TEXT_METRICS m{};
            count->GetMetrics(&m);
            brush->SetColor(pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(row.right - 10.f - m.widthIncludingTrailingWhitespace, mid - m.height / 2.f), count.Get(),
                               brush.Get());
        }
    }
    {  // behind a line: not what the files are called, but what they say
        const float line = r.top + 6.f + static_cast<float>(kTypeFilters) * row_h + 3.f, y = line + 4.f;
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(r.left + 1.f, line, r.right - 1.f, line + 1.f), brush.Get());
        const D2D1_RECT_F row = D2D1::RectF(r.left + 6.f, y, r.right - 6.f, y + row_h);
        if (type_menu_hover_ == static_cast<int>(kTypeFilters)) {
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(row, 6.f, 6.f), brush.Get());
        }
        const std::wstring label = loc(L"Inside files", L"Dosyaların içinde");
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), fmt_action_.Get(), r.right - r.left, row_h, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(row.left + 10.f, y + (row_h - m.height) / 2.f), tl.Get(), brush.Get());
        }
        const std::vector<std::wstring> keys{L"Ctrl", L"F"};
        draw_keys(dc, brush.Get(), keys, row.right - 10.f - keys_width(keys), y + row_h / 2.f, false);
    }
    // Footer: "[Ctrl][P] next type".
    const float ftop = r.top + 6.f + static_cast<float>(kTypeFilters + 1) * row_h + 7.f + 6.f;
    brush->SetColor(pal_.divider);
    dc->FillRectangle(D2D1::RectF(r.left + 1.f, ftop, r.right - 1.f, ftop + 1.f), brush.Get());
    const float mid = (ftop + r.bottom) / 2.f;
    const float after = draw_keys(dc, brush.Get(), {L"Ctrl", L"P"}, r.left + 12.f, mid, false);
    const std::wstring label = loc(L"next type", L"sonraki tür");
    ComPtr<IDWriteTextLayout> tl;
    dw->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), fmt_tag_.Get(), 200.f, 40.f, &tl);
    if (tl) {
        DWRITE_TEXT_METRICS m{};
        tl->GetMetrics(&m);
        brush->SetColor(pal_.text_tertiary);
        dc->DrawTextLayout(D2D1::Point2F(after + 6.f, mid - m.height / 2.f), tl.Get(), brush.Get());
    }
}

bool LauncherWindow::empty_notice() const {
    return hits_.empty() && (scope_ || !trim(std::wstring_view(edit_.text())).empty() || type_filter_ != TypeFilter::All);
}

void LauncherWindow::toggle_preview() {
    const float old_w = panel_w_;
    preview_on_ = !preview_on_;
    if (cb_.preview_toggled) cb_.preview_toggled(preview_on_);
    layout();
    // Stay centred where the window was opened.
    origin_px_.x -= static_cast<int>(std::lround(px(panel_w_ - old_w) / 2.f));
    ensure_visible();
    if (visible()) {
        place_window();
        render();
    }
}

// Icon, title and subtitle (a path may take two lines): the top of the preview, and of the action pane
// that takes its place. Returns the height; without a `dc` it only measures.
float LauncherWindow::item_head(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const Item& item, float left, float y, float width) {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !fmt_pv_title_ || !fmt_kind_) return 0.f;
    const float icon = std::round(px(s(24.f))) * 96.f / dpi_, text_w = std::max(1.f, width - icon - 12.f);
    ComPtr<IDWriteTextLayout> title, sub;
    dw->CreateTextLayout(item.title.c_str(), static_cast<UINT32>(item.title.size()), fmt_pv_title_.Get(), text_w, 200.f, &title);
    if (!item.subtitle.empty())
        dw->CreateTextLayout(item.subtitle.c_str(), static_cast<UINT32>(item.subtitle.size()), fmt_kind_.Get(), text_w, 200.f, &sub);
    auto height = [](IDWriteTextLayout* tl) {
        DWRITE_TEXT_METRICS m{};
        if (tl) tl->GetMetrics(&m);
        return m.height;
    };
    if (sub) {
        sub->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
        sub->SetMaxHeight(2.f * std::round(s(17.f)));
    }
    const float head_h = std::max(icon, height(title.Get()) + 2.f + height(sub.Get()));
    if (!dc) return head_h;
    const float first = std::min(head_h, s(40.f));  // the icon stands beside the first two lines
    const float ix = std::round(px(left)) * 96.f / dpi_;
    draw_icon(dc, brush, item, ix, std::round(px(y + (first - icon) / 2.f)) * 96.f / dpi_, icon);
    const float tx = left + icon + 12.f;
    float ty = y + std::max(0.f, (first - height(title.Get()) - 2.f - height(sub.Get())) / 2.f);
    if (title) {
        brush->SetColor(pal_.text);
        dc->DrawTextLayout(D2D1::Point2F(tx, ty), title.Get(), brush);
        ty += height(title.Get()) + 2.f;
    }
    if (sub) {
        brush->SetColor(pal_.text_secondary);
        dc->DrawTextLayout(D2D1::Point2F(tx, ty), sub.Get(), brush);
    }
    return head_h;
}

void LauncherWindow::draw_preview(ID2D1DeviceContext* dc, float top, float bottom) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!brush || !dw || !fmt_pv_title_ || !fmt_kind_ || !fmt_subtitle_) return;
    const float left = margin_ + list_w_ + 1.f + 16.f, right = margin_ + panel_w_ - 16.f, width = right - left;
    auto make = [&](const std::wstring& text, IDWriteTextFormat* format, float max_w) {
        ComPtr<IDWriteTextLayout> tl;
        if (!text.empty()) dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, std::max(1.f, max_w), 200.f, &tl);
        return tl;
    };
    auto height = [](IDWriteTextLayout* tl) {
        DWRITE_TEXT_METRICS m{};
        if (tl) tl->GetMetrics(&m);
        return m.height;
    };

    const Item* item = mode_ != Mode::Input && selected_ < hits_.size() ? hits_[selected_].item : nullptr;
    if (!item) {
        if (auto tl = make(loc(L"Nothing to preview", L"Önizlenecek öğe yok"), fmt_kind_.Get(), width)) {
            brush->SetColor(pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(left, top + 16.f), tl.Get(), brush.Get());
        }
        return;
    }
    const Preview pv = cb_.preview ? cb_.preview(*item) : Preview{};
    dc->PushAxisAlignedClip(D2D1::RectF(margin_ + list_w_ + 1.f, top, margin_ + panel_w_ - 1.f, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    float y = top + 14.f;

    y += item_head(dc, brush.Get(), item->code ? code_head(*item) : *item, left, y, width) + 12.f;

    // Status strip: a coloured bar at the left, the job in semibold, the counts below, the first
    // error in the monospaced font.
    if (pv.status.state != PreviewStatus::State::None) {
        using St = PreviewStatus::State;
        const D2D1_COLOR_F tone = pv.status.state == St::Success   ? pal_.green
                                  : pv.status.state == St::Failure ? pal_.red
                                  : pv.status.state == St::Running ? pal_.accent_text
                                                                   : pal_.text_secondary;
        const float inner_l = left + 3.f + 12.f, inner_w = width - 3.f - 24.f;
        auto st_title = make(pv.status.title, fmt_subtitle_.Get(), inner_w);
        if (st_title) st_title->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(pv.status.title.size())});
        auto st_detail = make(pv.status.detail, fmt_kind_.Get(), inner_w);
        ComPtr<IDWriteTextLayout> st_code;
        if (fmt_code_ && !pv.status.code.empty()) {
            st_code = make(pv.status.code, fmt_code_.Get(), inner_w);
            if (st_code) {  // one line, ending in "…"
                st_code->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                ComPtr<IDWriteInlineObject> dots;
                if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt_code_.Get(), &dots))) st_code->SetTrimming(&trim, dots.Get());
            }
        }
        float h = 10.f + height(st_title.Get());
        if (st_detail) h += 2.f + height(st_detail.Get());
        if (st_code) h += 6.f + height(st_code.Get());
        h += 10.f;
        const D2D1_RECT_F box = D2D1::RectF(left, y, right, y + h);
        brush->SetColor(with_alpha(tone, dark_ ? 0.10f : 0.08f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush.Get());
        dc->PushAxisAlignedClip(D2D1::RectF(box.left, box.top, box.left + 3.f, box.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
        brush->SetColor(tone);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush.Get());
        dc->PopAxisAlignedClip();
        float sy = y + 10.f;
        if (st_title) {
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(inner_l, sy), st_title.Get(), brush.Get());
            sy += height(st_title.Get());
        }
        if (st_detail) {
            sy += 2.f;
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(inner_l, sy), st_detail.Get(), brush.Get());
            sy += height(st_detail.Get());
        }
        if (st_code) {
            sy += 6.f;
            brush->SetColor(with_alpha(pal_.text, 0.88f));
            dc->DrawTextLayout(D2D1::Point2F(inner_l, sy), st_code.Get(), brush.Get());
        }
        y += h + 10.f;
    }

    // The lines around one that was found, as many as there is room for, with their numbers; the one itself is tinted.
    if (pv.around && fmt_code_ && !pv.around->lines.empty()) {
        const PreviewCode& c = *pv.around;
        auto probe = make(L"0", fmt_code_.Get(), 100.f);
        const float line_h = std::max(8.f, height(probe.Get()));
        const int room = std::max(1, static_cast<int>((bottom - y - 14.f - 16.f) / line_h));
        const int count = static_cast<int>(c.lines.size()), at = std::clamp(c.line - c.first, 0, count - 1);
        const int from = std::clamp(at - room / 2, 0, std::max(0, count - room)), to = std::min(count, from + room);
        const D2D1_RECT_F box = D2D1::RectF(left, y, right, y + static_cast<float>(to - from) * line_h + 16.f);
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush.Get());
        dc->PushAxisAlignedClip(D2D1::RectF(box.left + 1.f, box.top, box.right - 1.f, box.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
        const float numbers = text_width(make(std::to_wstring(c.first + to), fmt_code_.Get(), 200.f).Get());
        // Code that lies deep inside blocks is moved to the left: its beginning is seen.
        size_t indent = std::wstring::npos;
        for (int i = from; i < to; ++i)
            if (const size_t n = c.lines[static_cast<size_t>(i)].find_first_not_of(L' '); n != std::wstring::npos) indent = std::min(indent, n);
        if (indent == std::wstring::npos) indent = 0;
        ComPtr<ID2D1SolidColorBrush> accent;
        dc->CreateSolidColorBrush(pal_.accent_text, &accent);
        for (int i = from; i < to; ++i) {
            const float ly = box.top + 8.f + static_cast<float>(i - from) * line_h;
            if (i == at) {
                brush->SetColor(pal_.accent_tint);
                dc->FillRectangle(D2D1::RectF(box.left, ly, box.right, ly + line_h), brush.Get());
            }
            if (auto n = make(std::to_wstring(c.first + i), fmt_code_.Get(), 200.f)) {
                brush->SetColor(i == at ? pal_.accent_text : pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(box.left + 10.f + numbers - text_width(n.Get()), ly), n.Get(), brush.Get());
            }
            const std::wstring& line = c.lines[static_cast<size_t>(i)];
            auto tl = make(line.size() > indent ? line.substr(indent, 400) : std::wstring(), fmt_code_.Get(), 10000.f);
            if (!tl) continue;
            if (i == at && accent)
                for (const uint16_t p : c.positions)
                    if (p >= indent) {
                        const DWRITE_TEXT_RANGE one{static_cast<UINT32>(p - indent), 1};
                        tl->SetDrawingEffect(accent.Get(), one);
                        tl->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, one);
                    }
            brush->SetColor(with_alpha(pal_.text, i == at ? 1.f : 0.82f));
            dc->DrawTextLayout(D2D1::Point2F(box.left + 10.f + numbers + 12.f, ly), tl.Get(), brush.Get());
        }
        dc->PopAxisAlignedClip();
        dc->PopAxisAlignedClip();
        return;
    }

    // First lines of a text file: monospace on a light fill, at most 190 high, fading out.
    if (!pv.code.empty() && fmt_code_) {
        auto code = make(pv.code, fmt_code_.Get(), 10000.f);
        if (code) {
            const float inner = height(code.Get());
            const float box_h = std::min(inner + 20.f, std::round(s(190.f)));
            const D2D1_RECT_F box = D2D1::RectF(left, y, right, y + box_h);
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush.Get());
            dc->PushAxisAlignedClip(D2D1::RectF(box.left + 1.f, box.top, box.right - 1.f, box.bottom - 1.f), D2D1_ANTIALIAS_MODE_ALIASED);
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(box.left + 12.f, box.top + 10.f), code.Get(), brush.Get());
            dc->PopAxisAlignedClip();
            if (inner + 20.f > box_h) {  // more below: fade into the box's own colour
                const D2D1_COLOR_F fill = mix(pal_.surface, D2D1::ColorF(pal_.text.r, pal_.text.g, pal_.text.b, 1.f), pal_.hover.a);
                const D2D1_GRADIENT_STOP stops[2] = {{0.f, with_alpha(fill, 0.f)}, {1.f, fill}};
                ComPtr<ID2D1GradientStopCollection> collection;
                ComPtr<ID2D1LinearGradientBrush> fade;
                dc->CreateGradientStopCollection(stops, 2, &collection);
                const float f0 = box.bottom - box_h * 0.25f;
                if (collection)
                    dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, f0), D2D1::Point2F(0, box.bottom - 6.f)),
                                                  collection.Get(), &fade);
                if (fade) dc->FillRectangle(D2D1::RectF(box.left + 1.f, f0, box.right - 1.f, box.bottom - 6.f), fade.Get());
                brush->SetColor(fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left, box.bottom - 8.f, box.right, box.bottom), 6.f, 6.f), brush.Get());
            }
            y += box_h + 12.f;
        }
    }

    auto heading = [&](const std::wstring& text) {
        if (auto tl = make(text, fmt_kind_.Get(), width)) {
            y += 6.f;
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(left, y), tl.Get(), brush.Get());
            y += height(tl.Get()) + 4.f;
        }
    };
    // Details: key at the left, value at the right, thin lines between the rows. The heading only
    // when there is something else in the pane (file content, a list).
    if (!pv.meta.empty()) {
        if (!pv.code.empty() || !pv.list.empty()) heading(loc(L"Details", L"Ayrıntılar"));
        else y += 4.f;
        const float row_h = std::round(s(29.f));
        for (size_t i = 0; i < pv.meta.size() && y < bottom; ++i) {
            const PreviewMeta& m = pv.meta[i];
            if (i > 0) {
                brush->SetColor(pal_.divider);
                dc->FillRectangle(D2D1::RectF(left + 8.f, y, right - 8.f, y + 1.f), brush.Get());
            }
            const float mid = y + row_h / 2.f;
            auto key = make(m.key, fmt_subtitle_.Get(), width * 0.45f);
            float key_w = 0;
            if (key) {
                key_w = text_width(key.Get());
                brush->SetColor(pal_.text_secondary);
                dc->DrawTextLayout(D2D1::Point2F(left + 8.f, mid - height(key.Get()) / 2.f), key.Get(), brush.Get());
            }
            auto value = make(m.value, fmt_subtitle_.Get(), std::max(10.f, width - 16.f - key_w - 16.f));
            if (value) {
                brush->SetColor(m.tone == RowTag::Tone::Green ? pal_.green : m.tone == RowTag::Tone::Orange ? pal_.orange : pal_.text);
                dc->DrawTextLayout(D2D1::Point2F(right - 8.f - text_width(value.Get()), mid - height(value.Get()) / 2.f), value.Get(), brush.Get());
            }
            y += row_h;
        }
        y += 6.f;
    }
    // A list: folder contents, recent commits ...
    if (!pv.list.empty()) {
        heading(pv.list_title);
        const float row_h = std::round(s(26.f));
        for (const auto& line : pv.list) {
            if (y >= bottom) break;
            const float mid = y + row_h / 2.f;
            float x = left + 8.f;
            float view = 0;
            uint32_t rgb_value = 0;
            if (ID2D1PathGeometry* geometry = line.glyph ? icon_geometry(line.glyph, &view, &rgb_value) : nullptr) {
                const float g = 16.f;  // Fluent outline in the secondary text colour
                D2D1_MATRIX_3X2_F old;
                dc->GetTransform(&old);
                dc->SetTransform(D2D1::Matrix3x2F::Scale(g / view, g / view) * D2D1::Matrix3x2F::Translation(x, mid - g / 2.f) * old);
                brush->SetColor(pal_.text_secondary);
                dc->FillGeometry(geometry, brush.Get());
                dc->SetTransform(old);
                x += g + 8.f;
            } else if (line.glyph && fmt_glyph_) {
                const float g = 16.f;
                D2D1_MATRIX_3X2_F old;
                dc->GetTransform(&old);
                const float base = std::round(px(s(24.f))) * 96.f / dpi_;
                const float k = g / base;
                dc->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, mid - g / 2.f) * old);
                const wchar_t glyph[2] = {line.glyph, 0};
                brush->SetColor(pal_.text_secondary);
                dc->DrawText(glyph, 1, fmt_glyph_.Get(), D2D1::RectF(0, 0, base, base), brush.Get());
                dc->SetTransform(old);
                x += g + 8.f;
            }
            if (auto mono = make(line.mono, fmt_code_ ? fmt_code_.Get() : fmt_tag_.Get(), 120.f)) {
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(x, mid - height(mono.Get()) / 2.f), mono.Get(), brush.Get());
                x += text_width(mono.Get()) + 8.f;
            }
            auto note = make(line.note, fmt_tag_.Get(), width * 0.4f);
            const float note_w = note ? text_width(note.Get()) + 8.f : 0.f;
            if (auto text = make(line.text, fmt_subtitle_.Get(), std::max(10.f, right - 8.f - note_w - x))) {
                brush->SetColor(pal_.text);
                dc->DrawTextLayout(D2D1::Point2F(x, mid - height(text.Get()) / 2.f), text.Get(), brush.Get());
            }
            if (note) {
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(right - 8.f - text_width(note.Get()), mid - height(note.Get()) / 2.f), note.Get(), brush.Get());
            }
            y += row_h;
        }
    }
    if (auto note = make(pv.note, fmt_kind_.Get(), width)) {
        brush->SetColor(pal_.text_tertiary);
        dc->DrawTextLayout(D2D1::Point2F(left, y + 8.f), note.Get(), brush.Get());
    }
    dc->PopAxisAlignedClip();
}

std::vector<LauncherWindow::HelpBlock> LauncherWindow::build_help(const Item* item) {
    std::vector<HelpBlock> blocks;
    auto split = [](std::string_view keys) {
        std::vector<std::wstring> out;
        while (!keys.empty()) {
            const size_t sp = keys.find(' ');
            out.push_back(widen(keys.substr(0, sp)));
            keys = sp == std::string_view::npos ? std::string_view() : keys.substr(sp + 1);
        }
        return out;
    };
    // The selected result's own keys first (Alt+B Build, '\' browse ...), in the accent colour.
    if (item) {
        HelpBlock ctx;
        ctx.title = fmt(loc(L"Selected: {}", L"Seçili öğe: {}"), item->title);
        if (cb_.footer) {
            const Footer f = cb_.footer(item, nullptr);
            for (const auto& h : f.hints)
                if (h.action == FooterHint::Do::Quick) ctx.rows.push_back({h.label, {L"Alt", std::wstring(1, h.letter)}, true});
        }
        if (item->kind == ItemKind::Folder || item->kind == ItemKind::Repo)
            ctx.rows.push_back({loc(L"Browse", L"Göz at"), {L"\\"}, true});
        if (!ctx.rows.empty()) blocks.push_back(std::move(ctx));
    }
    const auto groups = shortcut_groups();
    for (size_t g = 0; g < groups.size(); ++g) {
        if ((g == kNoteShortcuts) != notes_page_) continue;  // each page shows its own keys
        HelpBlock b;
        b.title = widen(loc(groups[g].title_en, groups[g].title_tr));
        for (const auto& k : shortcuts())
            if (k.group == g) b.rows.push_back({widen(loc(k.label_en, k.label_tr)), split(k.keys), false});
        blocks.push_back(std::move(b));
    }
    // The user's own command keys (settings.yaml → commands:); they win over Kamil's keys.
    if (cb_.user_shortcuts && !notes_page_) {
        HelpBlock mine;
        mine.title = loc(L"Your commands", L"Komutlarınız");
        for (auto& [label, keys] : cb_.user_shortcuts()) mine.rows.push_back({label, keys, false});
        if (!mine.rows.empty()) blocks.push_back(std::move(mine));
    }
    return blocks;
}

LauncherWindow::HelpMetrics LauncherWindow::help_metrics(bool compact) const {
    // Prototype: 10 above a heading, rows 28 high with 6 between them. Compact: 24 and 2.
    if (compact) return {6.f, std::round(s(17.f)), 2.f, std::round(s(24.f)), 2.f};
    return {10.f, std::round(s(18.f)), 4.f, std::round(s(28.f)), 6.f};
}

float LauncherWindow::help_height(const std::vector<HelpBlock>& blocks, size_t extra_rows, bool compact) const {
    // Two columns; a heading spans both.
    const HelpMetrics hm = help_metrics(compact);
    const float heading = hm.heading_top + hm.heading_h + hm.heading_gap, pitch = hm.row_h + hm.row_gap;
    float h = 4.f + (compact ? 10.f : 16.f);
    for (const auto& b : blocks) h += heading + static_cast<float>((b.rows.size() + 1) / 2) * pitch;
    if (extra_rows) h += heading + static_cast<float>((extra_rows + 1) / 2) * pitch;
    return h;
}

void LauncherWindow::enter_help() {
    if (mode_ == Mode::Input) return;
    help_from_actions_ = mode_ == Mode::Actions;
    if (mode_ == Mode::Actions) close_actions();
    if (nt_.editing) notes_commit_edit(true);
    type_menu_open_ = false;
    app_menu_open_ = false;
    app_menu_mouse_ = gear_hover_ = type_button_hover_ = false;
    const Item* item = !notes_page_ && selected_ < hits_.size() ? hits_[selected_].item : nullptr;
    help_blocks_ = build_help(item);
    help_item_title_ = item ? item->title : std::wstring();
    mode_ = Mode::Help;
    layout();
    if (visible()) {
        place_window();
        render();
    }
}

void LauncherWindow::leave_help() {
    if (mode_ != Mode::Help) return;
    mode_ = notes_page_ ? Mode::Notes : Mode::Results;
    help_from_actions_ = false;
    help_blocks_.clear();
    layout();
    if (!notes_page_) ensure_visible();
    if (visible()) {
        place_window();
        render();
    }
}

void LauncherWindow::draw_help(ID2D1DeviceContext* dc, float top) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!brush || !dw || !fmt_kind_ || !fmt_action_) return;
    const float left = margin_ + 20.f, right = margin_ + panel_w_ - 20.f, gap = 28.f;
    const float col_w = (right - left - gap) / 2.f;
    const HelpMetrics hm = help_metrics(help_compact_);
    const float heading_h = hm.heading_h, row_h = hm.row_h, pitch = row_h + hm.row_gap;
    float y = top + 4.f;
    for (const auto& b : help_blocks_) {
        y += hm.heading_top;
        ComPtr<IDWriteTextLayout> title;
        dw->CreateTextLayout(b.title.c_str(), static_cast<UINT32>(b.title.size()), fmt_kind_.Get(), right - left, heading_h, &title);
        if (title) {
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(left, y), title.Get(), brush.Get());
        }
        y += heading_h + hm.heading_gap;
        for (size_t i = 0; i < b.rows.size(); ++i) {
            const HelpRow& r = b.rows[i];
            const float x = left + static_cast<float>(i % 2) * (col_w + gap);
            const float mid = y + static_cast<float>(i / 2) * pitch + row_h / 2.f;
            const float kw = keys_width(r.keys);
            draw_keys(dc, brush.Get(), r.keys, x + col_w - kw, mid, false);
            ComPtr<IDWriteTextLayout> label;
            dw->CreateTextLayout(r.label.c_str(), static_cast<UINT32>(r.label.size()), fmt_action_.Get(), std::max(10.f, col_w - kw - 12.f), row_h,
                                 &label);
            if (label) {
                DWRITE_TEXT_METRICS m{};
                label->GetMetrics(&m);
                brush->SetColor(r.context ? pal_.accent_text : pal_.text);
                dc->DrawTextLayout(D2D1::Point2F(x, mid - m.height / 2.f), label.Get(), brush.Get());
            }
        }
        y += static_cast<float>((b.rows.size() + 1) / 2) * pitch;
    }
}

void LauncherWindow::draw_section(ID2D1DeviceContext* dc, const ListSection& section, float y) {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !fmt_kind_ || !fmt_tag_) return;
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text_secondary, &brush);
    if (!brush) return;
    // Bottom-aligned, 6 DIP above the first row, 20 DIP from the window edges.
    const float base = y + section_h_ - 6.f;
    ComPtr<IDWriteTextLayout> title, note;
    dw->CreateTextLayout(section.title.c_str(), static_cast<UINT32>(section.title.size()), fmt_kind_.Get(), list_w_ * 0.7f, section_h_, &title);
    if (!section.note.empty())
        dw->CreateTextLayout(section.note.c_str(), static_cast<UINT32>(section.note.size()), fmt_tag_.Get(), 200.f, section_h_, &note);
    if (title) {
        DWRITE_TEXT_METRICS m{};
        title->GetMetrics(&m);
        dc->DrawTextLayout(D2D1::Point2F(margin_ + 20.f, base - m.height), title.Get(), brush.Get());
    }
    if (note) {
        DWRITE_TEXT_METRICS m{};
        note->GetMetrics(&m);
        brush->SetColor(pal_.text_tertiary);
        dc->DrawTextLayout(D2D1::Point2F(margin_ + list_w_ - 20.f - m.widthIncludingTrailingWhitespace, base - m.height), note.Get(), brush.Get());
    }
}

float LauncherWindow::draw_chip(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const std::wstring& text, IDWriteTextFormat* format,
                                float right, float mid, D2D1_COLOR_F fill, D2D1_COLOR_F color, float pad, float radius, float max_w) {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !format || text.empty()) return right;
    ComPtr<IDWriteTextLayout> tl;
    const float text_max = max_w > 0.f ? std::max(8.f, max_w - 2.f * pad) : 400.f;
    dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, text_max, 40.f, &tl);
    if (!tl) return right;
    if (max_w > 0.f) {  // long branch names end in "…"
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(format, &ellipsis))) tl->SetTrimming(&trim, ellipsis.Get());
    }
    DWRITE_TEXT_METRICS m{};
    tl->GetMetrics(&m);
    const float h = std::round(s(20.f));
    const float w = std::min(m.widthIncludingTrailingWhitespace, text_max) + 2.f * pad;
    const D2D1_RECT_F r = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
    if (fill.a > 0.f) {
        brush->SetColor(fill);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush);
    }
    brush->SetColor(color);
    dc->DrawTextLayout(D2D1::Point2F(r.left + pad, mid - m.height / 2.f), tl.Get(), brush);
    return r.left;
}

// Conversion card: "120 kt  →  222,24 km/h", each side centred with its unit name below.
void LauncherWindow::draw_card(ID2D1DeviceContext* dc, size_t index, float y) {
    IDWriteFactory* dw = renderer_.dwrite();
    IDWriteTextFormat* big = split() ? fmt_card_small_.Get() : fmt_card_.Get();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!card_ || !brush || !dw || !big || !fmt_kind_ || !fmt_title_) return;
    const float l = margin_ + 8.f, r = margin_ + list_w_ - 8.f, h = card_h_;
    if (index == selected_) {
        brush->SetColor(pal_.selection);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(l, y, r, y + h), 8.f, 8.f), brush.Get());
    }
    const float arrow_w = split() ? 28.f : 44.f, side_w = (r - l - arrow_w) / 2.f;
    auto layout_of = [&](const std::wstring& text, IDWriteTextFormat* format) {
        ComPtr<IDWriteTextLayout> tl;
        if (!text.empty()) dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, 10'000.f, h, &tl);
        if (tl && format == fmt_card_.Get() && fmt_card_small_ && text_width(tl.Get()) > side_w - 16.f) {  // "(1024-16)/4 + 0x1F00"
            tl.Reset();
            dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt_card_small_.Get(), side_w - 16.f, h, &tl);
        }
        if (tl) tl->SetMaxWidth(side_w - 16.f);
        if (tl) tl->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        return tl;
    };
    auto height = [](IDWriteTextLayout* tl) {
        DWRITE_TEXT_METRICS m{};
        if (tl) tl->GetMetrics(&m);
        return m.height;
    };
    auto side = [&](const std::wstring& value, const std::wstring& unit, float x) {
        auto v = layout_of(value, big), u = layout_of(unit, fmt_kind_.Get());
        const float total = height(v.Get()) + (u ? 4.f + height(u.Get()) : 0.f);
        const float top = y + (h - total) / 2.f;
        if (v) {
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(x + 8.f, top), v.Get(), brush.Get());
        }
        if (u) {
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(x + 8.f, top + height(v.Get()) + 4.f), u.Get(), brush.Get());
        }
    };
    side(card_->input, card_->input_name, l);
    side(card_->result, card_->result_note, l + side_w + arrow_w);
    if (card_->color) {  // the colour itself in place of the arrow
        const float size = arrow_w - 8.f, sx = l + side_w + 4.f, sy = y + (h - size) / 2.f;
        const D2D1_ROUNDED_RECT swatch = D2D1::RoundedRect(D2D1::RectF(sx, sy, sx + size, sy + size), 6.f, 6.f);
        const uint32_t v = *card_->color;
        brush->SetColor(D2D1::ColorF(static_cast<float>(v >> 16) / 255.f, static_cast<float>(v >> 8 & 255) / 255.f, static_cast<float>(v & 255) / 255.f));
        dc->FillRoundedRectangle(swatch, brush.Get());
        brush->SetColor(with_alpha(pal_.text, 0.25f));
        dc->DrawRoundedRectangle(swatch, brush.Get(), 1.f);
        return;
    }
    ComPtr<IDWriteTextLayout> arrow;
    dw->CreateTextLayout(L"→", 1, split() ? fmt_pv_title_.Get() : fmt_card_.Get(), arrow_w, h, &arrow);
    if (arrow) {
        arrow->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush->SetColor(pal_.text_secondary);
        dc->DrawTextLayout(D2D1::Point2F(l + side_w, y + (h - height(arrow.Get())) / 2.f), arrow.Get(), brush.Get());
    }
}

Item LauncherWindow::code_head(const Item& item) {
    Item head = item;
    const size_t slash = item.path.find_last_of(L"\\/") + 1;
    head.title = item.path.substr(slash) + L":" + std::to_wstring(item.line);
    head.subtitle = item.path.substr(0, slash ? slash - 1 : 0);
    return head;
}

// A line that was found: [icon] uart.c   48   uart_init(&huart2, 115200); the name of the file only where it begins.
void LauncherWindow::draw_code_row(ID2D1DeviceContext* dc, size_t index, float y) {
    const Hit& hit = hits_[index];
    const Item& item = *hit.item;
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush, accent;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    dc->CreateSolidColorBrush(pal_.accent_text, &accent);
    if (!brush || !accent || !dw || !fmt_subtitle_ || !fmt_code_) return;
    const float row_l = margin_ + 8.f, row_r = margin_ + list_w_ - 8.f, mid = y + row_h_ / 2.f;
    if (index == selected_ && !glide_drawn_) {
        brush->SetColor(pal_.selection);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(row_l, y, row_r, y + row_h_), 8.f, 8.f), brush.Get());
    }
    const Item* above = index > 0 ? hits_[index - 1].item : nullptr;
    const bool heads = !above || !above->code || above->path != item.path || index == first_visible_row();
    const bool narrow = split();  // beside a pane: the name once, then what the lines say

    const float to_dip = 96.f / dpi_;
    const float icon = std::round(px(s(20.f))) * to_dip;
    const float ix = std::round(px(row_l + 10.f)) * to_dip;
    if (heads) draw_icon(dc, brush.Get(), item, ix, std::round(px(mid - icon / 2.f)) * to_dip, icon);

    float right = row_r - 10.f;
    const size_t first = first_numbered_row();
    if (alt_held_ && mode_ == Mode::Results && index >= first && index - first < 9) {
        const std::vector<std::wstring> keys{L"Alt", std::to_wstring(index - first + 1)};
        const float kw = keys_width(keys);
        draw_keys(dc, brush.Get(), keys, right - kw, mid, false);
        right -= kw + 10.f;
    } else if (heads && !narrow && cb_.row_info && fmt_kind_) {
        if (const std::wstring kind = cb_.row_info(item).kind; !kind.empty()) {  // its project, when all are searched
            ComPtr<IDWriteTextLayout> tl;
            dw->CreateTextLayout(kind.c_str(), static_cast<UINT32>(kind.size()), fmt_kind_.Get(), s(140.f), row_h_, &tl);
            if (tl) {
                DWRITE_TEXT_METRICS m{};
                tl->GetMetrics(&m);
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(right - m.widthIncludingTrailingWhitespace, mid - m.height / 2.f), tl.Get(), brush.Get());
                right -= m.widthIncludingTrailingWhitespace + 12.f;
            }
        }
    }

    const float name_x = ix + icon + 10.f, number_w = s(40.f);
    const float code_x = narrow ? right : name_x + s(150.f) + 6.f + number_w + 12.f;
    const float number_r = narrow ? right : code_x - 12.f;
    float base = mid;  // all three stand on one line
    auto baseline = [](IDWriteTextLayout* tl) { return baseline_of(tl); };
    if (heads) {
        const std::wstring_view path = item.path;
        const std::wstring_view name = path.substr(path.find_last_of(L"\\/") + 1);
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(name.data(), static_cast<UINT32>(name.size()), fmt_subtitle_.Get(), std::max(10.f, number_r - number_w - 6.f - name_x), row_h_, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            const float top = std::round(mid - m.height / 2.f);
            base = top + baseline(tl.Get());
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(name_x, top), tl.Get(), brush.Get());
        }
    } else {
        ComPtr<IDWriteTextLayout> tl;  // where the name would stand
        dw->CreateTextLayout(L"x", 1, fmt_subtitle_.Get(), 100.f, row_h_, &tl);
        DWRITE_TEXT_METRICS m{};
        if (tl) tl->GetMetrics(&m);
        base = std::round(mid - m.height / 2.f) + baseline(tl.Get());
    }
    const std::wstring number = std::to_wstring(item.line);
    ComPtr<IDWriteTextLayout> nl;
    dw->CreateTextLayout(number.c_str(), static_cast<UINT32>(number.size()), fmt_code_.Get(), 200.f, row_h_, &nl);
    if (nl) {
        brush->SetColor(pal_.text_tertiary);
        dc->DrawTextLayout(D2D1::Point2F(number_r - text_width(nl.Get()), base - baseline(nl.Get())), nl.Get(), brush.Get());
    }
    if (narrow && heads) return;
    const float cx = narrow ? name_x : code_x, cw = narrow ? number_r - number_w - 4.f - name_x : right - code_x;
    ComPtr<IDWriteTextLayout> code;
    dw->CreateTextLayout(item.title.c_str(), static_cast<UINT32>(item.title.size()), fmt_code_.Get(), std::max(10.f, cw), row_h_, &code);
    if (!code) return;
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> dots;
    if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt_code_.Get(), &dots))) code->SetTrimming(&trim, dots.Get());
    for (size_t i = 0; i < hit.positions.size();) {
        size_t j = i + 1;
        while (j < hit.positions.size() && hit.positions[j] == hit.positions[j - 1] + 1) ++j;
        const DWRITE_TEXT_RANGE range{hit.positions[i], static_cast<UINT32>(j - i)};
        code->SetDrawingEffect(accent.Get(), range);
        code->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range);
        i = j;
    }
    brush->SetColor(with_alpha(pal_.text, narrow ? 0.6f : 0.86f));
    dc->DrawTextLayout(D2D1::Point2F(cx, base - baseline(code.Get())), code.Get(), brush.Get());
}

void LauncherWindow::draw_row(ID2D1DeviceContext* dc, size_t index, float y) {
    if (index >= hits_.size()) return;
    const Hit& hit = hits_[index];
    const Item& item = *hit.item;
    if (item.code) {
        draw_code_row(dc, index, y);
        return;
    }
    IDWriteFactory* dw = renderer_.dwrite();
    const float x0 = margin_;
    const bool selected = index == selected_;

    ComPtr<ID2D1SolidColorBrush> brush, accent;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    dc->CreateSolidColorBrush(pal_.accent_text, &accent);
    if (!brush || !accent) return;

    // Row box: 8 DIP from the window edges, corner 8, neutral fill when selected.
    const float row_l = x0 + 8.f, row_r = x0 + list_w_ - 8.f;
    if (selected && !glide_drawn_) {  // otherwise render() drew it (gliding)
        brush->SetColor(pal_.selection);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(row_l, y, row_r, y + row_h_), 8.f, 8.f), brush.Get());
    }

    // icon
    // Icons are drawn 1:1 on whole device pixels: no resampling blur at fractional DPI scales.
    const float to_dip = 96.f / dpi_;
    const float icon = std::round(px(s(scope_ ? 20.f : 24.f))) * to_dip;
    const float ix = std::round(px(row_l + 10.f)) * to_dip;
    const float iy = std::round(px(y + (row_h_ - icon) / 2.f)) * to_dip;
    const Note* note = nullptr;  // its state in place of an icon
    if (item.kind == ItemKind::Note && !item.glyph)
        for (const Note& nn : nt_.view.notes)
            if (item.key == L"note:" + std::to_wstring(nn.id)) note = &nn;
    if (note) art_.state(dc, brush.Get(), *note, ix + icon / 2.f, iy + icon / 2.f, s(20.f), note_colors(), mark_hover_ == note->id && mode_ == Mode::Results && note->state != NoteState::Done);
    else draw_icon(dc, brush.Get(), item, ix, iy, icon);
    if (!dw || !fmt_title_ || !fmt_subtitle_) return;

    // Right side, drawn from the right edge leftwards: item kind, tags, alias chip. The icon
    // already tells the kind: with tags or an alias the kind label is left out.
    const float mid = y + row_h_ / 2.f;
    float right = row_r - 10.f;
    RowInfo info;
    if (cb_.row_info && !split()) info = cb_.row_info(item);  // beside the preview or the action pane: icon and title only
    const bool chips = !info.tags.empty() || !info.alias.empty();
    // While Alt is held: Alt+n of the visible rows in place of the kind.
    const size_t first = first_numbered_row();
    if (alt_held_ && mode_ == Mode::Results && index >= first && index - first < 9) {
        const std::vector<std::wstring> keys{L"Alt", std::to_wstring(index - first + 1)};
        const float kw = keys_width(keys);
        draw_keys(dc, brush.Get(), keys, right - kw, mid, false);
        right -= std::max(kw, 64.f) + 8.f;
    } else if (const wchar_t* kind = info.kind.empty() ? kind_label(item.kind) : info.kind.c_str(); *kind && fmt_kind_ && !split() && (!chips || item.kind == ItemKind::Note)) {
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(kind, static_cast<UINT32>(wcslen(kind)), fmt_kind_.Get(), 300.f, row_h_, &tl);
        if (tl) {
            DWRITE_TEXT_METRICS m{};
            tl->GetMetrics(&m);
            const float w = std::max(m.widthIncludingTrailingWhitespace, 64.f);  // aligned column
            brush->SetColor(pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(right - m.widthIncludingTrailingWhitespace, mid - m.height / 2.f), tl.Get(), brush.Get());
            right -= w + 8.f;
        }
    }
    if (chips && fmt_tag_) {
        // Tags: no border, a faint fill; they support the title rather than compete with it.
        const D2D1_COLOR_F tag_fill = with_alpha(pal_.text, dark_ ? 0.06f : 0.05f);
        for (auto it = info.tags.rbegin(); it != info.tags.rend(); ++it) {
            const D2D1_COLOR_F color = it->tone == RowTag::Tone::Green    ? pal_.green
                                       : it->tone == RowTag::Tone::Orange ? pal_.orange
                                                                          : pal_.text_secondary;
            right = draw_chip(dc, brush.Get(), it->text, fmt_tag_.Get(), right, mid, tag_fill, color, 6.f, 4.f, s(160.f)) - 8.f;
        }
        if (!info.alias.empty())
            right = draw_chip(dc, brush.Get(), info.alias, fmt_alias_ ? fmt_alias_.Get() : fmt_tag_.Get(), right, mid, pal_.selection, pal_.text,
                              7.f, 5.f) -
                    8.f;
    }

    // Title and subtitle on one line, sharing a baseline: the title takes up to 62% of the room, and
    // what the subtitle leaves free.
    const float tx = ix + icon + 12.f;
    const float avail = std::max(10.f, right - 4.f - tx);
    ComPtr<IDWriteTextLayout> title, sub;
    dw->CreateTextLayout(item.title.c_str(), static_cast<UINT32>(item.title.size()), fmt_title_.Get(), avail, row_h_, &title);
    if (!title) return;
    title->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(item.title.size())});
    // Highlight matched characters: consecutive positions become one range.
    for (size_t i = 0; i < hit.positions.size();) {
        size_t j = i + 1;
        while (j < hit.positions.size() && hit.positions[j] == hit.positions[j - 1] + 1) ++j;
        title->SetDrawingEffect(accent.Get(), DWRITE_TEXT_RANGE{hit.positions[i], static_cast<UINT32>(j - i)});
        title->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{hit.positions[i], static_cast<UINT32>(j - i)});
        i = j;
    }
    float title_w = text_width(title.Get());
    const float sub_gap = 8.f;
    // The narrow list beside a pane keeps only the folder name of a file ("README.md  Kamil"):
    // enough to tell two files of the same name apart.
    const bool in_folder = item.kind == ItemKind::File || item.kind == ItemKind::Folder;
    if (!item.subtitle.empty() && (!split() || in_folder)) {
        std::wstring text = short_path(item.subtitle);
        if (split()) {
            const size_t slash = text.find_last_of(L"\\/", text.size() >= 2 ? text.size() - 2 : 0);
            if (slash != std::wstring::npos && slash + 1 < text.size()) text = text.substr(slash + 1);
        }
        dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt_subtitle_.Get(), avail, row_h_, &sub);
        if (sub) sub->SetFontSize(static_cast<float>(style_.font_size) * 12.5f / 14.f, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(text.size())});
        title_w = std::min(title_w, std::max(avail * 0.62f, avail - sub_gap - (sub ? text_width(sub.Get()) : 0.f)));
        const float sub_w = avail - title_w - sub_gap;
        if (sub && sub_w >= 24.f) {
            sub->SetMaxWidth(sub_w);
        } else {
            sub.Reset();
            title_w = avail;
        }
    }
    title->SetMaxWidth(std::max(1.f, title_w));
    DWRITE_TEXT_METRICS tm{};
    title->GetMetrics(&tm);
    const float ty = std::round(mid - tm.height / 2.f);
    brush->SetColor(pal_.text);
    dc->DrawTextLayout(D2D1::Point2F(tx, ty), title.Get(), brush.Get());
    if (sub) {
        const float sy = ty + baseline_of(title.Get()) - baseline_of(sub.Get());
        brush->SetColor(pal_.text_path);
        dc->DrawTextLayout(D2D1::Point2F(tx + std::min(title_w, text_width(title.Get())) + sub_gap, sy), sub.Get(), brush.Get());
    }
}

}  // namespace kamil

namespace kamil {

void LauncherWindow::refresh_footer() {
    if (visible()) render();
}

int LauncherWindow::hint_at(int x_px, int y_px) const {
    const float x = static_cast<float>(x_px) * 96.f / dpi_;
    const float y = static_cast<float>(y_px) * 96.f / dpi_;
    for (size_t i = 0; i < clickables_.size(); ++i) {
        const auto& r = clickables_[i].first;
        if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom && clickables_[i].second.action != FooterHint::Do::None)
            return static_cast<int>(i);
    }
    return -1;
}

void LauncherWindow::run_hint(const FooterHint& hint) {
    switch (hint.action) {
        case FooterHint::Do::Activate:
            if (mode_ == Mode::Settings) {
                settings_key(VK_RETURN, false, false, false);  // as the key: saves a typed value, opens or edits a list item
            } else if (mode_ == Mode::Notes) {
                notes_activate(false);
            } else if (mode_ == Mode::Actions) activate(ap_.selected, LaunchMode::Normal);
            else if (selected_ < hits_.size() || mode_ == Mode::Input) activate(selected_, LaunchMode::Normal);
            break;
        case FooterHint::Do::Actions:
            if (mode_ == Mode::Results) open_actions();
            else if (mode_ == Mode::Notes) notes_key('K', false, true, false);
            break;
        case FooterHint::Do::Key:
            if (mode_ == Mode::Notes && hint.vk == VK_SPACE) {
                if (const Note* note = selected_note(); note && cb_.note_action) cb_.note_action(note->id, L"note-done");
            } else if (mode_ == Mode::Notes) {
                notes_key(hint.vk, hint.alt, hint.ctrl, hint.shift);
            } else if (hint.vk == 'Z') {
                if (cb_.note_undo) cb_.note_undo();
            } else if (hint.vk == L'\\') {  // steps into the folder, as the key at the end of the text
                edit_.end(false);
                on_char(L'\\');
            } else if (hint.vk == VK_RETURN && mode_ == Mode::Results) {
                activate(selected_, hint.shift ? LaunchMode::Admin : LaunchMode::Normal);
            }
            break;
        case FooterHint::Do::Back:
            on_key(VK_ESCAPE, false);
            break;
        case FooterHint::Do::Complete:
            complete();
            break;
        case FooterHint::Do::Quick:
            if (mode_ == Mode::Notes) {
                notes_key(hint.letter, true, false, false);
            } else if (mode_ == Mode::Results && selected_ < hits_.size() && cb_.quick_action) {
                const Item item = *hits_[selected_].item;
                cb_.quick_action(item, hint.letter);
            }
            break;
        case FooterHint::Do::None:
            break;
    }
}

float LauncherWindow::keys_width(const std::vector<std::wstring>& keys) {
    IDWriteFactory* dw = renderer_.dwrite();
    float w = 0;
    for (size_t i = 0; i < keys.size(); ++i) {
        ComPtr<IDWriteTextLayout> tl;
        if (dw && fmt_key_) dw->CreateTextLayout(keys[i].c_str(), static_cast<UINT32>(keys[i].size()), fmt_key_.Get(), 200.f, 40.f, &tl);
        w += std::max(std::round(s(20.f)), text_width(tl.Get()) + 10.f) + (i ? 3.f : 0.f);
    }
    return w;
}

float LauncherWindow::draw_keys(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const std::vector<std::wstring>& keys, float x,
                                float mid, bool prominent) {
    // One box per key: 20 high, at least 20 wide, corner 4. Prominent (the Enter of the primary
    // button): filled, no border.
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !fmt_key_) return x;
    const float h = std::round(s(20.f));
    for (size_t i = 0; i < keys.size(); ++i) {
        ComPtr<IDWriteTextLayout> tl;
        dw->CreateTextLayout(keys[i].c_str(), static_cast<UINT32>(keys[i].size()), fmt_key_.Get(), 200.f, 40.f, &tl);
        if (!tl) continue;
        DWRITE_TEXT_METRICS m{};
        tl->GetMetrics(&m);
        if (i) x += 3.f;
        const float w = std::max(h, m.widthIncludingTrailingWhitespace + 10.f);
        const D2D1_RECT_F r = D2D1::RectF(x, std::round(mid - h / 2.f), x + w, std::round(mid - h / 2.f) + h);
        if (prominent) {  // on the tinted Enter button: a little more of the same tint
            brush->SetColor(with_alpha(pal_.accent_tint, dark_ ? 0.24f : 0.16f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(r, 4.f, 4.f), brush);
        } else {
            brush->SetColor(with_alpha(pal_.text, 0.20f));
            dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 4.f, 4.f),
                                     brush, 1.f);
        }
        brush->SetColor(prominent ? pal_.accent_text : pal_.text_secondary);
        dc->DrawTextLayout(D2D1::Point2F(r.left + (w - m.widthIncludingTrailingWhitespace) / 2.f, mid - m.height / 2.f), tl.Get(), brush);
        x += w;
    }
    return x;
}

// "C:\Users\onur\Desktop\Kamil" -> "~\Desktop\Kamil" in the rows (the preview shows the full path).
// Only a path at the start or after spaces ("This folder   C:\Users\...").
std::wstring LauncherWindow::short_path(const std::wstring& text) const {
    if (home_.empty() || text.size() < home_.size()) return text;
    for (size_t at = 0; at + home_.size() <= text.size(); ++at) {
        if (at > 0 && text[at - 1] != L' ') continue;
        if (_wcsnicmp(text.c_str() + at, home_.c_str(), home_.size()) != 0) continue;
        const size_t end = at + home_.size();
        if (end < text.size() && text[end] != L'\\') continue;  // "C:\Users\onur2"
        return text.substr(0, at) + L"~" + text.substr(end);
    }
    return text;
}

void LauncherWindow::set_alt_held(bool held) {
    if (held == alt_held_) return;
    alt_held_ = held;
    if (visible()) render();
}

std::wstring LauncherWindow::header_hint(std::vector<std::wstring>* keys) const {
    if (scope_ && mode_ == Mode::Results) {
        if (scope_->other.empty() || (scope_->other_of_row && (selected_ >= hits_.size() || hits_[selected_].item->path.empty()))) return {};
        *keys = {L"Tab"};
        return scope_->other;
    }
    // What Tab or '\' would do with the selected result.
    if (mode_ != Mode::Results || selected_ >= hits_.size()) return {};
    if (note_card_) {  // the other kind of note
        *keys = {L"Tab"};
        return note_card_->info ? loc(L"Task", L"Yapılacak") : loc(L"Note", L"Bilgi notu");
    }
    const Item& item = *hits_[selected_].item;
    if (item.kind == ItemKind::Conversion || item.kind == ItemKind::Note) return {};  // Tab has nothing to complete there
    const std::wstring& completion = item.completion.empty() ? item.title : item.completion;
    const std::wstring& text = edit_.text();
    if (item.kind == ItemKind::Folder || item.kind == ItemKind::Repo) {
        // Not on "This folder" while browsing: the search already shows its contents.
        const bool inside = !text.empty() && (text.back() == L'\\' || text.back() == L'/') && fold(completion) == fold(text);
        if (inside) return {};
        *keys = {L"\\"};
        return loc(L"Browse", L"Göz at");
    }
    if (!edit_.text().empty() && fold(completion) != fold(edit_.text())) {
        *keys = {L"Tab"};
        return loc(L"Complete", L"Tamamla");
    }
    return {};
}

ID2D1Bitmap1* LauncherWindow::app_logo(UINT size) {
    if (logo_ && logo_px_ == size && logo_dark_ == dark_ && logo_generation_ == renderer_.generation()) return logo_.Get();
    logo_.Reset();
    logo_px_ = size;
    logo_dark_ = dark_;
    logo_generation_ = renderer_.generation();
    // The icon resource at exactly this size (Windows scales the nearest one down), read back as
    // premultiplied BGRA: slate in the dark theme, ice blue in the light one.
    HICON icon = nullptr;
    const WORD id = dark_ ? 101 /* IDI_KAMIL */ : 102 /* IDI_KAMIL_LIGHT */;
    if (FAILED(LoadIconWithScaleDown(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), static_cast<int>(size),
                                     static_cast<int>(size), &icon)) ||
        !icon)
        return nullptr;
    ICONINFO info{};
    if (GetIconInfo(icon, &info) && info.hbmColor) {
        std::vector<uint32_t> pixels(static_cast<size_t>(size) * size);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = static_cast<LONG>(size);
        bi.bmiHeader.biHeight = -static_cast<LONG>(size);  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        HDC screen = GetDC(nullptr);
        const bool ok = GetDIBits(screen, info.hbmColor, 0, size, pixels.data(), &bi, DIB_RGB_COLORS) == static_cast<int>(size);
        ReleaseDC(nullptr, screen);
        if (ok) {
            for (auto& p : pixels) {  // straight alpha -> premultiplied
                const uint32_t a = p >> 24;
                auto ch = [&](int shift) { return (((p >> shift) & 0xFF) * a / 255) << shift; };
                p = (a << 24) | ch(16) | ch(8) | ch(0);
            }
            logo_ = renderer_.create_bitmap(pixels.data(), size, size);
        }
    }
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    DestroyIcon(icon);
    return logo_.Get();
}

void LauncherWindow::draw_footer(ID2D1DeviceContext* dc) {
    using Do = FooterHint::Do;
    if (cb_.footer) {
        const Item* sel = mode_ == Mode::Actions ? (ap_.selected < ap_.hits.size() ? ap_.hits[ap_.selected].item : nullptr)
                                                 : (selected_ < hits_.size() ? hits_[selected_].item : nullptr);
        footer_ = cb_.footer(sel, mode_ == Mode::Actions || mode_ == Mode::Input ? &action_parent_ : nullptr);
        if (mode_ == Mode::Help) {
            footer_.left = help_item_title_.empty() ? std::wstring(L"Kamil") : fmt(loc(L"Selected: {}", L"Seçili öğe: {}"), help_item_title_);
            footer_.hints = {{L"Esc", loc(L"Back", L"Geri"), Do::Back}};
        }
        if (mode_ == Mode::Input)
            footer_.hints = {{L"Enter", loc(L"Save", L"Kaydet"), Do::Activate}, {L"Esc", loc(L"Cancel", L"İptal"), Do::Back}};
        if (mode_ == Mode::Settings) settings_footer();
        if (mode_ == Mode::Notes) notes_footer();
    }
    clickables_.clear();
    if (header_click_.action != FooterHint::Do::None) clickables_.push_back({header_click_at_, header_click_});  // always the first
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !fmt_footer_ || !fmt_key_) return;
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.divider, &brush);
    if (!brush) return;
    const float x0 = margin_, top = margin_ + panel_h_ - footer_h_;
    dc->FillRectangle(D2D1::RectF(x0 + 1.f, top, x0 + panel_w_ - 1.f, top + 1.f), brush.Get());
    const float mid = top + footer_h_ / 2.f;
    auto layout_text = [&](const std::wstring& text, float max_w) {
        ComPtr<IDWriteTextLayout> tl;
        if (!text.empty()) dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt_footer_.Get(), max_w, footer_h_, &tl);
        return tl;
    };
    auto height_of = [](IDWriteTextLayout* tl) {
        DWRITE_TEXT_METRICS m{};
        if (tl) tl->GetMetrics(&m);
        return m.height;
    };
    auto hovered = [&](size_t index) { return hover_hint_ == static_cast<int>(index); };

    // ---- right: one pill with the primary action (Enter) and Actions (Ctrl+K) or Back (Esc)
    struct Button {
        FooterHint hint;
        std::vector<std::wstring> keys;
        bool primary = false;
        ComPtr<IDWriteTextLayout> label;
        float w = 0;
    };
    std::vector<Button> buttons;
    if (footer_.all) {
        for (const auto& h : footer_.hints)
            if (h.action != Do::Quick && h.action != Do::None) buttons.push_back({h, key_caps(h.key), h.action == Do::Activate, {}, 0.f});
    } else {
        for (const auto& h : footer_.hints)
            if (h.action == Do::Activate) {
                buttons.push_back({h, {L"↵"}, true, {}, 0.f});
                break;
            }
        for (const auto& h : footer_.hints)
            if (h.action == Do::Quick && h.button) buttons.push_back({h, {}, false, {}, 0.f});
        for (const auto& h : footer_.hints)
            if (h.action == Do::Actions || h.action == Do::Back) {
                buttons.push_back({h, h.action == Do::Actions ? std::vector<std::wstring>{L"Ctrl", L"K"} : std::vector<std::wstring>{L"Esc"}, false, {}, 0.f});
                break;
            }
    }
    const float btn_h = std::round(s(30.f));
    float pill_w = 4.f;
    for (auto& b : buttons) {
        b.label = layout_text(b.hint.label, panel_w_ * 0.4f);
        b.w = 10.f + std::min(text_width(b.label.Get()), panel_w_ * 0.4f) + 8.f + keys_width(b.keys) + 6.f;
        pill_w += b.w;
    }
    if (buttons.size() > 1) pill_w += 5.f * static_cast<float>(buttons.size() - 1);  // 2 + separator + 2
    const float pill_r = x0 + panel_w_ - 8.f, pill_l = pill_r - pill_w;
    if (!buttons.empty()) {
        const D2D1_RECT_F pill = D2D1::RectF(pill_l, mid - btn_h / 2.f - 2.f, pill_r, mid + btn_h / 2.f + 2.f);
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(pill, 9.f, 9.f), brush.Get());
        brush->SetColor(pal_.fill);
        dc->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(pill.left + 0.5f, pill.top + 0.5f, pill.right - 0.5f, pill.bottom - 0.5f), 9.f, 9.f), brush.Get(), 1.f);
        float x = pill_l + 2.f;
        for (size_t i = 0; i < buttons.size(); ++i) {
            const Button& b = buttons[i];
            if (i) {  // separator
                brush->SetColor(pal_.divider);
                dc->FillRectangle(D2D1::RectF(x + 2.f, mid - 8.f, x + 3.f, mid + 8.f), brush.Get());
                x += 5.f;
            }
            const D2D1_RECT_F r = D2D1::RectF(x, mid - btn_h / 2.f, x + b.w, mid + btn_h / 2.f);
            clickables_.push_back({r, b.hint});
            const bool hot = hovered(clickables_.size() - 1);
            if (b.primary) {
                // The default action: a light accent tint and the matched-letters colour, so Enter
                // reads as "this happens" (the accent's third place, after matches and the filter).
                brush->SetColor(with_alpha(pal_.accent_tint, hot ? (dark_ ? 0.22f : 0.16f) : (dark_ ? 0.14f : 0.10f)));
                dc->FillRoundedRectangle(D2D1::RoundedRect(r, 7.f, 7.f), brush.Get());
            } else if (hot) {
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(r, 7.f, 7.f), brush.Get());
            }
            if (b.label) {
                b.label->SetMaxWidth(panel_w_ * 0.4f);
                brush->SetColor(b.primary ? pal_.accent_text : pal_.text_secondary);
                dc->DrawTextLayout(D2D1::Point2F(x + 10.f, mid - height_of(b.label.Get()) / 2.f), b.label.Get(), brush.Get());
            }
            draw_keys(dc, brush.Get(), b.keys, r.right - 6.f - keys_width(b.keys), mid, b.primary);
            x += b.w;
        }
    }

    // ---- left: context, or the item's Alt+letter keys while Alt is held
    const float left_x = x0 + 14.f;
    const float left_r = (buttons.empty() ? x0 + panel_w_ - 14.f : pill_l - 10.f);
    std::vector<const FooterHint*> quick;
    if (mode_ == Mode::Results || mode_ == Mode::Notes)
        for (const auto& h : footer_.hints)
            if (h.action == Do::Quick) quick.push_back(&h);
    if (alt_held_ && mode_ != Mode::Input && mode_ != Mode::Help) {
        float x = left_x;
        if (quick.empty()) {
            if (auto tl = layout_text(loc(L"Alt+1…9: open that row", L"Alt+1…9: satırı doğrudan aç"), std::max(10.f, left_r - x))) {
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(x, mid - height_of(tl.Get()) / 2.f), tl.Get(), brush.Get());
            }
        }
        for (size_t i = 0; i < quick.size(); ++i) {
            const FooterHint& h = *quick[i];
            const std::vector<std::wstring> keys{L"Alt", std::wstring(1, h.letter)};
            auto label = layout_text(h.label, 300.f);
            const float w = keys_width(keys) + 6.f + text_width(label.Get());
            if (x + w > left_r) break;
            const D2D1_RECT_F r = D2D1::RectF(x - 4.f, mid - btn_h / 2.f, x + w + 4.f, mid + btn_h / 2.f);
            clickables_.push_back({r, h});
            if (hovered(clickables_.size() - 1)) {
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(r, 6.f, 6.f), brush.Get());
            }
            const float after = draw_keys(dc, brush.Get(), keys, x, mid, false);
            brush->SetColor(pal_.text);
            if (label) dc->DrawTextLayout(D2D1::Point2F(after + 6.f, mid - height_of(label.Get()) / 2.f), label.Get(), brush.Get());
            x += w + 8.f;
            if (i + 1 < quick.size()) {
                brush->SetColor(pal_.text_tertiary);
                if (auto dot = layout_text(L"·", 40.f)) dc->DrawTextLayout(D2D1::Point2F(x, mid - height_of(dot.Get()) / 2.f), dot.Get(), brush.Get());
                x += 12.f;
            }
        }
    } else {
        // Kamil mark: the app icon itself, 16 DIP on whole device pixels.
        const float logo = std::round(px(16.f)) * 96.f / dpi_;
        const float ly = std::round(px(mid - logo / 2.f)) * 96.f / dpi_, lx = std::round(px(left_x)) * 96.f / dpi_;
        if (ID2D1Bitmap1* bmp = app_logo(static_cast<UINT>(std::lround(px(16.f)))))
            dc->DrawBitmap(bmp, D2D1::RectF(lx, ly, lx + logo, ly + logo), 1.f, D2D1_INTERPOLATION_MODE_LINEAR);
        float x = left_x + logo + 8.f;
        // "· [Alt] shortcuts" at the end when the item has Alt+letter keys (holding Alt shows them),
        // "· [F1] shortcuts" (the whole list) otherwise.
        const std::wstring suffix_key = quick.empty() ? L"F1" : L"Alt";
        ComPtr<IDWriteTextLayout> suffix;
        float suffix_w = 0;
        if ((mode_ == Mode::Results || mode_ == Mode::Actions || (mode_ == Mode::Notes && !nt_.editing)) && !footer_.quiet && !(flash_undo_ && !flash_.empty())) {
            suffix = layout_text(loc(L"shortcuts", L"kısayollar"), 200.f);
            suffix_w = (footer_.left.empty() && flash_.empty() ? 0.f : 14.f) + keys_width({suffix_key}) + 6.f + text_width(suffix.Get());
        }
        const std::wstring context = short_path(flash_.empty() ? footer_.left : flash_);
        if (suffix && quick.empty() && !context.empty()) {  // the F1 hint gives way to a long context
            auto full = layout_text(context, 4000.f);
            if (full && x + text_width(full.Get()) + suffix_w > left_r) suffix.Reset(), suffix_w = 0;
        }
        ComPtr<IDWriteTextLayout> undo;
        float undo_w = 0;
        if (flash_undo_ && !flash_.empty()) {
            undo = layout_text(loc(L"Undo", L"Geri al"), 200.f);
            undo_w = 10.f + 6.f + text_width(undo.Get()) + 6.f + keys_width({L"Ctrl", L"Z"}) + 6.f;
            suffix_w = undo_w;  // its room, in place of the shortcuts hint
        }
        float used = 0;
        if (auto left = layout_text(context, std::max(10.f, left_r - x - suffix_w))) {
            brush->SetColor(!flash_.empty()          ? (flash_ok_ ? pal_.green : pal_.orange)
                            : footer_.left.empty() ? pal_.text_tertiary
                                                   : pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(x, mid - height_of(left.Get()) / 2.f), left.Get(), brush.Get());
            used = std::min(text_width(left.Get()), std::max(10.f, left_r - x - suffix_w));
        }
        if (undo) {  // "Bitti: …  [Geri al Ctrl Z]"
            const D2D1_RECT_F r = D2D1::RectF(x + used + 10.f, mid - btn_h / 2.f, x + used + 10.f + undo_w - 10.f, mid + btn_h / 2.f);
            FooterHint h{L"Ctrl+Z", {}, Do::Key};
            h.vk = 'Z';
            h.ctrl = true;
            clickables_.push_back({r, h});
            if (hovered(clickables_.size() - 1)) {
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(r, 6.f, 6.f), brush.Get());
            }
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(r.left + 6.f, mid - height_of(undo.Get()) / 2.f), undo.Get(), brush.Get());
            draw_keys(dc, brush.Get(), {L"Ctrl", L"Z"}, r.left + 12.f + text_width(undo.Get()), mid, false);
        }
        if (suffix && x + used + suffix_w <= left_r) {
            x += used;
            brush->SetColor(pal_.text_tertiary);
            if (!context.empty()) {
                if (auto dot = layout_text(L"·", 40.f)) dc->DrawTextLayout(D2D1::Point2F(x + 4.f, mid - height_of(dot.Get()) / 2.f), dot.Get(), brush.Get());
                x += 14.f;
            }
            x = draw_keys(dc, brush.Get(), {suffix_key}, x, mid, false) + 6.f;
            brush->SetColor(pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(x, mid - height_of(suffix.Get()) / 2.f), suffix.Get(), brush.Get());
        }
    }
    if (hover_hint_ >= static_cast<int>(clickables_.size())) hover_hint_ = -1;
}

}  // namespace kamil
