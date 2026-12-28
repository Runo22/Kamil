// The settings page of the launcher (Kamil: Settings): a rail of sections at the left, every
// setting in one scrolling list at the right with a control each, and a strip below the list that
// explains the selected setting. Values change with ← →, Enter or a click; the controls move to
// their new state (a sliding switch knob, a gliding segment, a rolling number).

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "core/hotkey.h"
#include "core/i18n.h"
#include "core/text.h"
#include "ui/launcher_common.h"
#include "ui/launcher_window.h"

namespace kamil {

using namespace lw;

namespace {

constexpr double kToggleMs = 170, kSlideMs = 210, kRollMs = 170, kScrollMs = 230, kOpenMs = 190, kGrowMs = 200;
// A number held with ← → is written once the key rests (each write may rescan folders).
constexpr UINT kSendDelayMs = 350;

ComPtr<IDWriteTextLayout> layout_of(IDWriteFactory* dw, const std::wstring& text, IDWriteTextFormat* format, float max_w,
                                    float max_h = 200.f) {
    ComPtr<IDWriteTextLayout> tl;
    if (dw && format) dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, std::max(1.f, max_w), max_h, &tl);
    return tl;
}

DWRITE_TEXT_METRICS metrics_of(IDWriteTextLayout* tl) {
    DWRITE_TEXT_METRICS m{};
    if (tl) tl->GetMetrics(&m);
    return m;
}

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

D2D1_RECT_F lerp_rect(const D2D1_RECT_F& a, const D2D1_RECT_F& b, float t) {
    return D2D1::RectF(a.left + (b.left - a.left) * t, a.top + (b.top - a.top) * t, a.right + (b.right - a.right) * t,
                       a.bottom + (b.bottom - a.bottom) * t);
}

std::wstring number_text(int64_t v) { return std::to_wstring(v); }

}  // namespace

// ---------------------------------------------------------------------------------------------
// Motion

float LauncherWindow::Motion::at(double now, double ms, bool* moving) const {
    if (start <= 0) return to;
    const double t = std::clamp((now - start) / ms, 0.0, 1.0);
    if (t < 1.0 && moving) *moving = true;
    return from + (to - from) * static_cast<float>(ease_out(t));
}

void LauncherWindow::Motion::go(float target, double now, double ms, bool animate) {
    const float current = at(now, ms, nullptr);
    if (!animate || std::abs(current - target) < 0.001f) {
        from = to = target;
        start = 0;
        return;
    }
    from = current;
    to = target;
    start = now;
}

// ---------------------------------------------------------------------------------------------
// Entering and leaving

void LauncherWindow::show_settings(SettingsPage page, const std::string& key) {
    if (!visible()) show();
    enter_settings(std::move(page), key);
}

void LauncherWindow::enter_settings(SettingsPage page, const std::string& key) {
    if (mode_ == Mode::Help) leave_help();
    if (mode_ == Mode::Actions || mode_ == Mode::Input) close_actions();
    type_menu_open_ = app_menu_open_ = false;
    if (notes_page_) {  // back there with Esc; what was being typed waits
        notes_reset();
        mode_ = Mode::Results;
        st_.from_notes = true;
    }
    if (mode_ != Mode::Settings) {
        saved_query_ = edit_.text();  // show() puts it back if the window closes on the settings page
        edit_.clear();
        input_scroll_ = 0;
        st_.opened_at = now_ms();
        st_.scroll = Motion{};
        st_.sel.valid = false;
        st_.rail = Motion{};
        st_.knobs.clear();
        st_.rolls.clear();
    }
    st_.editing = false;
    st_.capturing = false;
    st_.list_open = false;
    st_.mouse_in = false;
    st_.pending.reset();
    mode_ = Mode::Settings;
    st_.page = std::move(page);
    settings_filter(key);
    if (!key.empty()) {  // the asked-for setting in the middle of the list, not at the edge
        if (st_.selected < st_.row_entry.size()) {
            const LauncherEntry& e = st_.entries[st_.row_entry[st_.selected]];
            settings_scroll_to(e.y - st_.view_h / 3.f);
            st_.scroll.go(st_.scroll.to, now_ms(), kScrollMs, false);
        }
    }
    st_.rail.go(static_cast<float>(settings_section_of_selection()), now_ms(), kSlideMs, false);
    place_window();
    restart_caret();
    render();
}

void LauncherWindow::leave_settings() {
    if (mode_ != Mode::Settings) return;
    settings_flush();
    mode_ = Mode::Results;
    st_.editing = false;
    st_.hits.clear();
    st_.hand = false;
    edit_.set_text(saved_query_);
    edit_.end(false);
    saved_query_.clear();
    hits_.clear();  // App answers query_changed with fresh results
    sections_.clear();
    card_.reset();
    selected_ = 0;
    scroll_y_ = 0;
    if (cb_.settings_closed) cb_.settings_closed();
    if (std::exchange(st_.from_notes, false)) {
        const uint64_t id = nt_.selected_id;
        enter_notes(nt_.tab, 0);
        for (size_t i = 0; edit_.text().empty() && i < nt_.rows.size(); ++i)
            if (nt_.rows[i].kind == NoteRow::Kind::Note && nt_.rows[i].note.id == id) notes_select(i);
        return;
    }
    if (cb_.query_changed) cb_.query_changed(edit_.text());
    layout();
    if (visible()) {
        place_window();
        render();
    }
}

void LauncherWindow::update_settings(SettingsPage page, const std::string& select) {
    if (mode_ != Mode::Settings) return;
    const SettingRow* sel = settings_row(st_.selected);
    const std::string key = !select.empty() ? select : sel ? sel->key : std::string();
    st_.page = std::move(page);
    if (st_.pending)  // still being stepped: the page keeps showing the new number
        for (auto& r : st_.page.rows)
            if (r.key == st_.pending->key) r.number = st_.pending->number;
    settings_filter(key);
    if (const SettingRow* now = settings_row(st_.selected)) st_.list_sel = std::min(st_.list_sel, now->items.size());
    if (!select.empty() && !edit_.text().empty()) {  // the search hides the setting that changed: show all
        const SettingRow* now = settings_row(st_.selected);
        if (!now || now->key != select) {
            edit_.clear();
            settings_filter(key);
        }
    }
    if (visible()) {
        place_window();
        render();
    }
}

SettingRow* LauncherWindow::settings_row(size_t index) {
    if (index >= st_.rows.size() || st_.rows[index] >= st_.page.rows.size()) return nullptr;
    return &st_.page.rows[st_.rows[index]];
}

size_t LauncherWindow::settings_section_of_selection() const {
    if (st_.selected < st_.rows.size() && st_.rows[st_.selected] < st_.page.rows.size()) return st_.page.rows[st_.rows[st_.selected]].section;
    return 0;
}

namespace {

// Every word of the query is somewhere in the text. A word of four letters or more also matches
// a word that starts with it less its last letter, for Turkish endings that soften it:
// "renk" finds "rengi", "kitap" finds "kitabı", "ağaç" finds "ağacı".
bool settings_match(const std::wstring& hay, const std::wstring& q) {
    size_t i = 0;
    while (i < q.size()) {
        while (i < q.size() && q[i] == L' ') ++i;
        size_t j = i;
        while (j < q.size() && q[j] != L' ') ++j;
        if (j == i) break;
        const std::wstring w = q.substr(i, j - i);
        i = j;
        if (hay.find(w) != std::wstring::npos) continue;
        bool found = false;
        if (w.size() >= 4) {
            const std::wstring stem = w.substr(0, w.size() - 1);
            for (size_t at = hay.find(stem); at != std::wstring::npos && !found; at = hay.find(stem, at + 1))
                found = at == 0 || !iswalnum(hay[at - 1]);
        }
        if (!found) return false;
    }
    return true;
}

}  // namespace

// The rows that match the search text (all of them when it is empty), under a heading per section.
void LauncherWindow::settings_filter(const std::string& keep_key) {
    const std::wstring q = fold(edit_.text());
    const std::string old_key = [&] {
        const SettingRow* r = settings_row(st_.selected);
        return r ? r->key : std::string();
    }();
    st_.rows.clear();
    st_.headings.clear();
    st_.heading_section.clear();
    st_.section_counts.assign(st_.page.sections.size(), 0);
    for (size_t i = 0; i < st_.page.rows.size(); ++i) {
        const SettingRow& r = st_.page.rows[i];
        if (!q.empty()) {
            const std::wstring sec = r.section < st_.page.sections.size() ? st_.page.sections[r.section].title : std::wstring();
            if (!settings_match(fold(r.title + L" " + r.description + L" " + widen(r.key) + L" " + sec), q)) continue;
        }
        if (st_.heading_section.empty() || st_.heading_section.back() != r.section) {
            ListSection h;
            h.first = st_.rows.size();
            h.title = r.section < st_.page.sections.size() ? st_.page.sections[r.section].title : std::wstring();
            st_.headings.push_back(std::move(h));
            st_.heading_section.push_back(r.section);
        }
        if (r.section < st_.section_counts.size()) ++st_.section_counts[r.section];
        st_.rows.push_back(i);
    }
    const std::string want = keep_key.empty() ? old_key : keep_key;
    st_.selected = 0;
    for (size_t i = 0; i < st_.rows.size(); ++i)
        if (st_.page.rows[st_.rows[i]].key == want) {
            st_.selected = i;
            break;
        }
    const bool typing = !q.empty() && keep_key.empty();
    if (typing) {  // typing: the first setting whose name matches, else the top
        st_.selected = 0;
        for (size_t i = 0; i < st_.rows.size(); ++i)
            if (settings_match(fold(st_.page.rows[st_.rows[i]].title), q)) {
                st_.selected = i;
                break;
            }
    }
    if (const SettingRow* now = settings_row(st_.selected); !now || now->key != old_key)
        st_.list_open = st_.capturing = false;  // another setting: an open list or a wait for keys was the old one's
    layout();
    // The list follows: to the top while typing, otherwise to the kept setting (the search was
    // cleared, or App sent a new page).
    const bool animate = motion() && mode_ == Mode::Settings && visible();
    float target = typing ? 0.f : st_.scroll.to;
    if (!st_.rows.empty() && (!typing || st_.selected > 0))
        scroll_into_view(st_.entries, st_.row_entry, st_.selected, st_.view_h, st_.content_h, &target);
    target = std::clamp(target, 0.f, std::max(0.f, st_.content_h - st_.view_h));
    if (target != st_.scroll.to) st_.scroll.go(target, now_ms(), kScrollMs, animate);
    // The rail's pill follows the selection to its section.
    st_.rail.go(static_cast<float>(settings_section_of_selection()), now_ms(), kSlideMs, motion() && mode_ == Mode::Settings && visible());
}

// ---------------------------------------------------------------------------------------------
// Layout

void LauncherWindow::settings_formats() {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw) return;
    const float base = static_cast<float>(style_.font_size);
    auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, bool wrap, ComPtr<IDWriteTextFormat>* out) {
        out->Reset();
        dw->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"tr-TR", out->GetAddressOf());
        if (!*out) return;
        (*out)->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!wrap) {
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(out->Get(), &ellipsis))) (*out)->SetTrimming(&trim, ellipsis.Get());
        }
    };
    make(font_family(), base, DWRITE_FONT_WEIGHT_NORMAL, false, &fmt_set_title_);
    make(font_family(), base * 12.f / 14.f, DWRITE_FONT_WEIGHT_NORMAL, false, &fmt_set_desc_);
    make(font_family(), base * 13.f / 14.f, DWRITE_FONT_WEIGHT_NORMAL, false, &fmt_set_value_);
    make(font_family(), base * 12.5f / 14.f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, &fmt_set_heading_);
    fmt_rail_glyph_.Reset();
    dw->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                         std::round(base * 15.f / 14.f), L"", &fmt_rail_glyph_);
    if (fmt_rail_glyph_) {
        fmt_rail_glyph_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt_rail_glyph_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

void LauncherWindow::settings_layout(float avail_h) {
    st_.row_h = std::round(s(54.f));
    st_.heading_h = std::round(s(36.f));
    st_.rail_w = std::round(std::min(s(184.f), panel_w_ * 0.3f));  // narrow windows keep room for the settings
    st_.strip_h = std::round(s(44.f));
    st_.base_content_h = build_list(st_.rows.size(), st_.headings, st_.row_h, std::round(s(30.f)), st_.heading_h, st_.base_entries, st_.row_entry);
    bool unused = false;
    settings_apply_grow(now_ms(), &unused);
    // A fixed height: the window does not jump while typing in the search box.
    const float want = 7.f * st_.row_h + 1.5f * st_.heading_h;
    float view = want;
    if (avail_h > 0) view = std::min(view, avail_h - input_h_ - 1.f - 2.f * pad_ - st_.strip_h - footer_h_);
    st_.view_h = std::max(view, 2.f * st_.row_h);
    const float max_scroll = std::max(0.f, st_.content_h - st_.view_h);
    if (st_.scroll.to > max_scroll) st_.scroll.go(max_scroll, now_ms(), kScrollMs, false);
    panel_h_ = input_h_ + 1.f + pad_ + st_.view_h + pad_ + st_.strip_h + footer_h_;
}

// The selected row grows so its whole description shows on more lines; the others shrink back.
// The rows below move with it.
void LauncherWindow::settings_apply_grow(double now, bool* moving) {
    const SettingRow* sel = settings_row(st_.selected);
    for (auto& [key, m] : st_.grow)
        if ((!sel || key != sel->key) && m.to != 0.f) m.go(0.f, now, kGrowMs, motion() && visible());
    st_.entries = st_.base_entries;
    float add = 0;
    for (auto& e : st_.entries) {
        e.y += add;
        if (e.hit < 0) continue;
        const SettingRow* r = settings_row(static_cast<size_t>(e.hit));
        if (!r) continue;
        if (const auto it = st_.grow.find(r->key); it != st_.grow.end()) {
            const float g = it->second.at(now, kGrowMs, moving);
            e.h += g;
            add += g;
        }
    }
    st_.content_h = st_.base_content_h + add;
}

// Dark surfaces: a lighter tint of the accent, as Windows does, so the dark knob and the thin
// bar still stand out with dark accent colours.
D2D1_COLOR_F LauncherWindow::accent_fg() const { return dark_ ? mix(pal_.accent, rgb(0xFFFFFF), 0.3f) : pal_.accent; }

void LauncherWindow::settings_scroll_to(float y) {
    const float max_scroll = std::max(0.f, st_.content_h - st_.view_h);
    st_.scroll.go(std::clamp(y, 0.f, max_scroll), now_ms(), kScrollMs, motion());
}

void LauncherWindow::settings_select(size_t index, bool scroll) {
    if (st_.rows.empty()) return;
    settings_flush();
    if (index != st_.selected) st_.capturing = st_.list_open = false;
    index = std::min(index, st_.rows.size() - 1);
    if (index != st_.selected) st_.editing = false;
    st_.selected = index;
    if (scroll) {
        float target = st_.scroll.to;
        scroll_into_view(st_.entries, st_.row_entry, st_.selected, st_.view_h, st_.content_h, &target);
        if (target != st_.scroll.to) settings_scroll_to(target);
    }
    st_.rail.go(static_cast<float>(settings_section_of_selection()), now_ms(), kSlideMs, motion());
    render();
}

// ---------------------------------------------------------------------------------------------
// Changing values

void LauncherWindow::settings_send(SettingRow row) {
    // Shown at once, so the motion starts on the key press; App's answer (update_settings) then
    // finds the same value, or puts the old one back if it refused it.
    for (auto& r : st_.page.rows)
        if (r.key == row.key) {
            r = row;
            break;
        }
    render();
    if (row.control == SettingRow::Control::Number) {
        if (st_.pending && st_.pending->key != row.key) settings_flush();
        st_.pending = std::move(row);
        SetTimer(hwnd_, kSettingsSendTimer, kSendDelayMs, nullptr);
        return;
    }
    settings_flush();
    if (cb_.setting_changed) cb_.setting_changed(row);
}

void LauncherWindow::capture_hotkey(uint32_t mods, uint32_t vk) {
    SettingRow* r = settings_row(st_.selected);
    if (!st_.capturing || !r) return;
    const bool fkey = vk >= VK_F1 && vk <= VK_F24;
    const Hotkey hk{mods, vk};
    const std::string text = format_hotkey(hk);
    const auto back = parse_hotkey(text);
    // Ctrl+C, Ctrl+V, Ctrl+Z... or Shift+A would be taken from every program.
    const bool editing_key = mods == kModCtrl && (vk == 'A' || vk == 'C' || vk == 'V' || vk == 'X' || vk == 'Y' || vk == 'Z');
    if (!fkey && (mods & ~kModShift) == 0) {
        r->error = loc(L"Press it together with Ctrl, Alt or Win", L"Ctrl, Alt ya da Win ile birlikte basın");
    } else if (editing_key) {
        r->error = loc(L"Programs use this key for editing: press another one", L"Bu tuşu programlar düzenleme için kullanır: başka bir tuşa basın");
    } else if (!back || !(*back == hk)) {
        r->error = loc(L"This key cannot be used for a hotkey: press another one", L"Bu tuş kısayol olamaz: başka bir tuşa basın");
    } else {
        st_.capturing = false;
        SettingRow row = *r;
        row.error.clear();
        row.text = widen(text);
        settings_send(std::move(row));
        return;
    }
    render();
}

void LauncherWindow::settings_flush() {
    if (!st_.pending) return;
    KillTimer(hwnd_, kSettingsSendTimer);
    SettingRow row = std::move(*st_.pending);
    st_.pending.reset();
    if (cb_.setting_changed) cb_.setting_changed(row);
}

void LauncherWindow::settings_step(int delta, bool big) {
    SettingRow* r = settings_row(st_.selected);
    if (!r) return;
    SettingRow row = *r;
    switch (row.control) {
        case SettingRow::Control::Toggle:
            if (row.on == (delta > 0)) return;
            row.on = delta > 0;
            break;
        case SettingRow::Control::Choice:
        case SettingRow::Control::Color: {
            const int n = static_cast<int>(row.choices.size());
            const int next = std::clamp(static_cast<int>(row.choice) + delta, 0, std::max(0, n - 1));
            if (next == static_cast<int>(row.choice)) return;
            row.choice = static_cast<size_t>(next);
            break;
        }
        case SettingRow::Control::Number: {
            const int64_t step = std::max<int64_t>(1, row.step) * (big ? 10 : 1);
            const int64_t next = std::clamp(row.number + delta * step, row.min, row.max);
            if (next == row.number) return;
            row.number = next;
            break;
        }
        default: return;
    }
    settings_send(std::move(row));
}

void LauncherWindow::settings_activate() {
    SettingRow* r = settings_row(st_.selected);
    if (!r) return;
    SettingRow row = *r;
    switch (row.control) {
        case SettingRow::Control::Toggle:
            row.on = !row.on;
            settings_send(std::move(row));
            break;
        case SettingRow::Control::Choice:
        case SettingRow::Control::Color:
            if (row.choices.empty()) return;
            row.choice = (row.choice + 1) % row.choices.size();
            settings_send(std::move(row));
            break;
        case SettingRow::Control::Number:
            st_.editing = true;
            st_.edit.set_text(number_text(row.number), true);
            st_.edit_scroll = 0;
            restart_caret();
            render();
            break;
        case SettingRow::Control::Text:
            if (row.keycaps) {  // a hotkey: pressed, not typed (Tab switches to typing)
                st_.capturing = true;
                st_.capture_start = now_ms();
                if (SettingRow* rr = settings_row(st_.selected)) rr->error.clear();
                render();
                break;
            }
            st_.editing = true;
            st_.edit.set_text(row.text, true);
            st_.edit_scroll = 0;
            restart_caret();
            render();
            break;
        case SettingRow::Control::List:
            st_.list_open = !st_.list_open;
            st_.list_sel = 0;
            st_.list_follow = st_.list_open;
            if (st_.list_open && row.items.empty()) settings_list_edit(0, {}, false);  // nothing to pick: type the first one
            render();
            break;
        case SettingRow::Control::File:
            if (cb_.setting_open) cb_.setting_open(row.key);
            break;
    }
}

// The items, then the "Add" line, then a little room.
float LauncherWindow::settings_list_height(const SettingRow& row) const {
    return static_cast<float>(row.items.size() + 1) * std::round(s(34.f)) + std::round(s(6.f));
}

void LauncherWindow::settings_list_edit(size_t item, std::wstring text, bool select_all) {
    st_.list_open = true;
    st_.list_sel = item;
    st_.list_follow = true;
    st_.editing = true;
    st_.edit.set_text(std::move(text), select_all);
    st_.edit_scroll = 0;
    restart_caret();
    render();
}

void LauncherWindow::settings_list_change(std::vector<std::wstring> items, size_t select) {
    SettingRow* r = settings_row(st_.selected);
    if (!r) return;
    SettingRow row = *r;
    row.error.clear();
    row.items = std::move(items);
    st_.list_sel = std::min(select, row.items.size());
    st_.list_follow = true;
    settings_send(std::move(row));
}

void LauncherWindow::settings_commit_edit() {
    SettingRow* r = settings_row(st_.selected);
    if (!r || !st_.editing) return;
    SettingRow row = *r;
    const std::wstring text = st_.edit.text();
    if (row.control == SettingRow::Control::List) {
        const std::wstring t(trim(std::wstring_view(text)));
        const size_t at = st_.list_sel;
        if (t.empty() || (at < row.items.size() && row.items[at] == t)) {  // nothing typed or changed (Del removes)
            st_.editing = false;
            render();
            return;
        }
        for (size_t i = 0; i < row.items.size(); ++i)
            if (i != at && fold(row.items[i]) == fold(t)) {
                r->error = loc(L"Already in the list", L"Bu öğe zaten listede");
                render();
                return;
            }
        std::vector<std::wstring> items = row.items;
        if (at < items.size()) items[at] = t;
        else items.push_back(t);
        st_.editing = false;
        const std::string key = row.key;
        // A new item: the "Add" line again, ready for the next one.
        settings_list_change(std::move(items), at < row.items.size() ? at : row.items.size() + 1);
        if (const SettingRow* now = settings_row(st_.selected); now && now->key == key && !now->error.empty()) {
            st_.editing = true;  // refused: the reason is under the title, the text stays
            st_.list_sel = std::min(at, now->items.size());
            st_.edit.set_text(text);
            restart_caret();
        }
        render();
        return;
    }
    if (row.control == SettingRow::Control::Number) {
        wchar_t* end = nullptr;
        const long long v = std::wcstoll(text.c_str(), &end, 10);
        if (text.empty() || (end && *end)) {
            r->error = fmt(loc(L"Type a whole number between {} and {}", L"{} ile {} arasında bir tam sayı yazın"), number_text(row.min),
                           number_text(row.max));
            render();
            return;
        }
        row.number = std::clamp<int64_t>(v, row.min, row.max);
    } else {
        row.text = text;
    }
    st_.editing = false;
    const std::string key = row.key;
    settings_send(std::move(row));
    settings_flush();  // typed, not stepped: no reason to wait
    // App rejected the value: keep typing, with the reason under the title.
    for (size_t i = 0; i < st_.rows.size(); ++i)
        if (st_.page.rows[st_.rows[i]].key == key && !st_.page.rows[st_.rows[i]].error.empty()) {
            st_.selected = i;
            st_.editing = true;
            st_.edit.set_text(text);
            restart_caret();
        }
    render();
}

// ---------------------------------------------------------------------------------------------
// Keyboard and mouse

bool LauncherWindow::settings_char(wchar_t ch) {
    if (st_.capturing) return true;  // the key itself was the answer (or refused): its character is not typed
    if (st_.editing) {
        if (st_.edit.insert(std::wstring_view(&ch, 1))) {
            if (SettingRow* r = settings_row(st_.selected)) r->error.clear();
            restart_caret();
            render();
        }
        return true;
    }
    if (const SettingRow* lr = settings_row(st_.selected); st_.list_open && (!lr || lr->control != SettingRow::Control::List))
        st_.list_open = false;
    if (st_.list_open) {  // typing in an open list adds an item; Space edits the one picked
        const SettingRow* r = settings_row(st_.selected);
        if (!r) return true;
        if (ch == L' ') {
            if (st_.list_sel < r->items.size()) settings_list_edit(st_.list_sel, r->items[st_.list_sel], true);
            else settings_list_edit(r->items.size(), {}, false);
        } else {
            settings_list_edit(r->items.size(), std::wstring(1, ch), false);
        }
        return true;
    }
    if (ch == L' ' && edit_.text().empty()) {  // Space on an empty search changes the value, like Enter
        settings_activate();
        return true;
    }
    if (edit_.insert(std::wstring_view(&ch, 1))) {
        settings_filter();
        settings_scroll_to(0);
        restart_caret();
        render();
    }
    return true;
}

bool LauncherWindow::settings_key(WPARAM vk, bool alt, bool ctrl, bool shift) {
    if (st_.capturing) {
        const bool any_mod = key_down(VK_CONTROL) || key_down(VK_MENU) || key_down(VK_SHIFT) || key_down(VK_LWIN) || key_down(VK_RWIN);
        switch (vk) {
            case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: case VK_MENU: case VK_LMENU: case VK_RMENU:
            case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: case VK_LWIN: case VK_RWIN:
                render();  // the held keys show in the box
                return true;
            default: break;
        }
        if (!any_mod) {
            switch (vk) {
                case VK_ESCAPE:
                    st_.capturing = false;
                    render();
                    return true;
                case VK_TAB:  // Win+... combos Windows keeps for itself can still be typed
                    if (SettingRow* r = settings_row(st_.selected)) {
                        st_.capturing = false;
                        st_.editing = true;
                        st_.edit.set_text(r->text, true);
                        st_.edit_scroll = 0;
                        restart_caret();
                        render();
                    }
                    return true;
                case VK_BACK:
                case VK_DELETE:  // no hotkey (App refuses it where one is required)
                    if (SettingRow* r = settings_row(st_.selected)) {
                        st_.capturing = false;
                        SettingRow row = *r;
                        row.text.clear();
                        settings_send(std::move(row));
                    }
                    return true;
                default: break;
            }
        }
        uint32_t mods = 0;
        if (key_down(VK_CONTROL)) mods |= kModCtrl;
        if (key_down(VK_MENU)) mods |= kModAlt;
        if (key_down(VK_SHIFT)) mods |= kModShift;
        if (key_down(VK_LWIN) || key_down(VK_RWIN)) mods |= kModWin;
        capture_hotkey(mods, static_cast<uint32_t>(vk));
        return true;
    }
    if (alt) {
        if (vk == VK_F4) hide();
        return vk != VK_MENU;
    }
    if (st_.editing) {
        LineEdit& e = st_.edit;
        bool changed = false;
        switch (vk) {
            case VK_RETURN: settings_commit_edit(); return true;
            case VK_ESCAPE:
                st_.editing = false;
                if (SettingRow* r = settings_row(st_.selected); r && !r->error.empty()) {
                    r->error.clear();
                    if (cb_.setting_error_seen) cb_.setting_error_seen(r->key);
                }
                render();
                return true;
            case VK_LEFT: e.move_left(ctrl, shift); break;
            case VK_RIGHT: e.move_right(ctrl, shift); break;
            case VK_HOME: e.home(shift); break;
            case VK_END: e.end(shift); break;
            case VK_BACK: changed = e.backspace(ctrl); break;
            case VK_DELETE: changed = e.del(ctrl); break;
            case VK_UP:
            case VK_DOWN:
            case VK_TAB: return true;
            default:
                if (ctrl && vk == 'A') e.select_all();
                else if (ctrl && vk == 'V') changed = e.insert(read_clipboard_text(hwnd_));
                else if (ctrl && vk == 'C' && e.has_selection()) copy_to_clipboard(hwnd_, e.selected_text());
                else if (ctrl && vk == 'X' && e.has_selection()) {
                    copy_to_clipboard(hwnd_, e.selected_text());
                    changed = e.insert(L"");
                } else return vk != VK_SHIFT && vk != VK_CONTROL;
                break;
        }
        if (changed)
            if (SettingRow* r = settings_row(st_.selected)) r->error.clear();
        restart_caret();
        render();
        return true;
    }

    if (st_.list_open) {
        if (const SettingRow* r = settings_row(st_.selected); r && r->control == SettingRow::Control::List) {
            const size_t count = r->items.size(), at = std::min(st_.list_sel, count);
            auto pick = [&](size_t i) {
                st_.list_sel = i;
                st_.list_follow = true;
                render();
            };
            switch (vk) {
                case VK_ESCAPE:
                    st_.list_open = false;
                    if (!r->error.empty() && cb_.setting_error_seen) {
                        const std::string key = r->key;
                        cb_.setting_error_seen(key);
                        if (SettingRow* rr = settings_row(st_.selected)) rr->error.clear();
                    }
                    render();
                    return true;
                case VK_UP:
                    if (ctrl) {  // the item moves up
                        if (at == 0 || at >= count) return true;
                        std::vector<std::wstring> items = r->items;
                        std::swap(items[at], items[at - 1]);
                        settings_list_change(std::move(items), at - 1);
                        return true;
                    }
                    if (at > 0) pick(at - 1);
                    else break;  // past the first item: the setting above
                    return true;
                case VK_DOWN:
                    if (ctrl) {
                        if (at + 1 >= count) return true;
                        std::vector<std::wstring> items = r->items;
                        std::swap(items[at], items[at + 1]);
                        settings_list_change(std::move(items), at + 1);
                        return true;
                    }
                    if (at < count) pick(at + 1);
                    else break;  // past "Add": the setting below
                    return true;
                case VK_HOME: pick(0); return true;
                case VK_END: pick(count); return true;
                case VK_RETURN:
                    if (at < count) settings_list_edit(at, r->items[at], true);
                    else settings_list_edit(count, {}, false);
                    return true;
                case VK_DELETE:
                case VK_BACK:
                    if (at < count) {
                        std::vector<std::wstring> items = r->items;
                        items.erase(items.begin() + static_cast<std::ptrdiff_t>(at));
                        settings_list_change(std::move(items), at);
                    }
                    return true;
                case VK_LEFT:
                case VK_RIGHT: return true;
                default: break;
            }
        } else {
            st_.list_open = false;
        }
    }

    const size_t n = st_.rows.size();
    const int page = std::max(1, static_cast<int>(st_.view_h / std::max(1.f, st_.row_h)) - 1);
    switch (vk) {
        case VK_ESCAPE:
            if (!edit_.text().empty()) {
                edit_.clear();
                settings_filter();  // keeps the selected setting, and scrolls to it
                render();
            } else {
                leave_settings();
            }
            return true;
        case VK_UP:
            if (n) settings_select(st_.selected == 0 ? n - 1 : st_.selected - 1);
            return true;
        case VK_DOWN:
            if (n) settings_select(st_.selected + 1 >= n ? 0 : st_.selected + 1);
            return true;
        case VK_PRIOR:
            if (n) settings_select(st_.selected > static_cast<size_t>(page) ? st_.selected - static_cast<size_t>(page) : 0);
            return true;
        case VK_NEXT:
            if (n) settings_select(std::min(n - 1, st_.selected + static_cast<size_t>(page)));
            return true;
        case VK_TAB: {  // the next (Shift: previous) section
            if (st_.headings.empty()) return true;
            const size_t cur = settings_section_of_selection();
            size_t h = 0;
            for (size_t i = 0; i < st_.heading_section.size(); ++i)
                if (st_.heading_section[i] == cur) h = i;
            h = shift ? (h == 0 ? st_.headings.size() - 1 : h - 1) : (h + 1) % st_.headings.size();
            settings_select(st_.headings[h].first, false);
            if (st_.headings[h].first < st_.row_entry.size()) {
                const size_t ei = st_.row_entry[st_.headings[h].first];
                settings_scroll_to(ei > 0 ? st_.entries[ei - 1].y : 0.f);
            }
            render();
            return true;
        }
        case VK_LEFT:
        case VK_RIGHT: {
            const SettingRow* r = settings_row(st_.selected);
            const bool control = r && r->control != SettingRow::Control::Text && r->control != SettingRow::Control::File;
            if (control) {
                settings_step(vk == VK_LEFT ? -1 : 1, shift);
                return true;
            }
            if (vk == VK_LEFT) edit_.move_left(ctrl, shift);
            else edit_.move_right(ctrl, shift);
            restart_caret();
            render();
            return true;
        }
        case VK_RETURN:
            settings_activate();
            return true;
        case VK_HOME:
        case VK_END:
            if (ctrl) {
                if (n) settings_select(vk == VK_HOME ? 0 : n - 1);
            } else {
                if (vk == VK_HOME) edit_.home(shift);
                else edit_.end(shift);
                restart_caret();
                render();
            }
            return true;
        case VK_BACK:
            if (edit_.backspace(ctrl)) {
                settings_filter();
                render();
            }
            return true;
        case VK_DELETE:
            if (edit_.text().empty()) {  // back to the default
                // Lists are edited in the file: Del would remove the whole block with its comments.
                if (const SettingRow* r = settings_row(st_.selected); r && r->modified && r->control != SettingRow::Control::File && cb_.setting_reset) {
                    const std::string key = r->key;  // the page is replaced while App answers
                    cb_.setting_reset(key);
                }
            } else if (edit_.del(ctrl)) {
                settings_filter();
                render();
            }
            return true;
        default: break;
    }
    if (ctrl) {
        switch (vk) {
            case 'O':
                if (cb_.setting_open) {
                    const SettingRow* r = settings_row(st_.selected);
                    cb_.setting_open(r ? r->key : std::string());
                }
                return true;
            case 'A':
                edit_.select_all();
                render();
                return true;
            case 'V':
                if (edit_.insert(read_clipboard_text(hwnd_))) {
                    settings_filter();
                    render();
                }
                return true;
            case 'C':
                if (edit_.has_selection()) copy_to_clipboard(hwnd_, edit_.selected_text());
                return true;
            case 'Z':
                settings_flush();  // a number still being stepped is the last change
                if (cb_.setting_undo) cb_.setting_undo();
                return true;
            default: break;
        }
    }
    return vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_F1;
}

void LauncherWindow::settings_mouse_move(int x_px, int y_px) {
    st_.mouse_in = true;
    st_.mouse_x = static_cast<float>(x_px) * 96.f / dpi_;
    st_.mouse_y = static_cast<float>(y_px) * 96.f / dpi_;
    const int hover0 = st_.hover, rail0 = st_.rail_hover;
    const bool hand0 = st_.hand;
    settings_hover();
    if (hover0 != st_.hover || rail0 != st_.rail_hover || hand0 != st_.hand) render();
}

void LauncherWindow::settings_hover() {
    if (!st_.mouse_in) return;
    const float x = st_.mouse_x, y = st_.mouse_y;
    int hover = -1, rail = -1;
    bool hand = false;
    for (const auto& h : st_.hits) {
        if (!inside(h.rect, x, y)) continue;
        if (h.part == SettingHit::Part::Row) hover = static_cast<int>(h.index);
        else if (h.part == SettingHit::Part::Rail) rail = static_cast<int>(h.index), hand = true;
        else hand = true;
    }
    st_.hover = hover;
    st_.rail_hover = rail;
    st_.hand = hand;
}

void LauncherWindow::settings_click(int x_px, int y_px) {
    const float x = static_cast<float>(x_px) * 96.f / dpi_, y = static_cast<float>(y_px) * 96.f / dpi_;
    // The most specific part wins: controls are recorded after their row.
    const SettingHit* hit = nullptr;
    for (const auto& h : st_.hits)
        if (inside(h.rect, x, y)) hit = &h;
    if (!hit) return;
    const SettingHit h = *hit;
    using Part = SettingHit::Part;
    if (h.part == Part::Rail) {
        for (size_t i = 0; i < st_.heading_section.size(); ++i)
            if (st_.heading_section[i] == h.index) {
                settings_select(st_.headings[i].first, false);
                if (st_.headings[i].first < st_.row_entry.size()) {
                    const size_t ei = st_.row_entry[st_.headings[i].first];
                    settings_scroll_to(ei > 0 ? st_.entries[ei - 1].y : 0.f);
                }
                render();
                return;
            }
        return;
    }
    if (h.part == Part::Reset) {
        if (const SettingRow* r = settings_row(h.index); r && r->control != SettingRow::Control::File && cb_.setting_reset) {
            const std::string key = r->key;
            cb_.setting_reset(key);
        }
        return;
    }
    if (st_.capturing) {
        st_.capturing = false;  // a click is not a key: stop waiting
        if (h.index == st_.selected && h.part == Part::Value) {
            render();
            return;
        }
    }
    if (st_.editing) {
        const bool same_item = h.index == st_.selected && st_.list_open &&
                               ((h.part == Part::Item && h.value == st_.list_sel) || (h.part == Part::Add && h.value == st_.list_sel));
        if (same_item || (h.index == st_.selected && h.part == Part::Value && !st_.list_open)) return;  // already typing there
        settings_commit_edit();  // clicking elsewhere keeps what was typed, as leaving a field does
        if (st_.editing) return;  // refused: the reason is under the title
    }
    if (h.index != st_.selected) settings_select(h.index);
    SettingRow* r = settings_row(h.index);
    if (!r) return;
    SettingRow row = *r;
    switch (h.part) {
        case Part::Toggle: row.on = !row.on; break;
        case Part::Segment:
        case Part::Swatch:
            if (row.choice == h.value) return;
            row.choice = h.value;
            break;
        case Part::Prev: settings_step(-1, false); return;
        case Part::Next: settings_step(1, false); return;
        case Part::Minus: settings_step(-1, false); return;
        case Part::Plus: settings_step(1, false); return;
        case Part::Value:
        case Part::Open: settings_activate(); return;
        case Part::Item:
            if (h.value >= row.items.size()) return;
            if (st_.list_open && st_.list_sel == h.value) settings_list_edit(h.value, row.items[h.value], true);  // picked: now typed
            else {
                st_.list_open = true;
                st_.list_sel = h.value;
                render();
            }
            return;
        case Part::Remove:
            if (h.value < row.items.size()) {
                std::vector<std::wstring> items = row.items;
                items.erase(items.begin() + static_cast<std::ptrdiff_t>(h.value));
                settings_list_change(std::move(items), h.value);
            }
            return;
        case Part::Add: settings_list_edit(row.items.size(), {}, false); return;
        default: return;
    }
    settings_send(std::move(row));
}

void LauncherWindow::settings_wheel(int delta) {
    settings_scroll_to(st_.scroll.to - static_cast<float>(delta) / WHEEL_DELTA * st_.row_h * 1.5f);
    render();
}

// ---------------------------------------------------------------------------------------------
// Footer

void LauncherWindow::settings_footer() {
    using Do = FooterHint::Do;
    const SettingRow* r = settings_row(st_.selected);
    footer_.quiet = true;
    if (st_.capturing) {
        footer_.left = loc(L"Press the new hotkey  ·  Tab: type it  ·  Del: none", L"Yeni kısayola basın  ·  Tab: yazarak  ·  Del: yok");
        footer_.hints = {{L"Esc", loc(L"Cancel", L"İptal"), Do::Back}};
        return;
    }
    if (st_.list_open && !st_.editing && r && r->control == SettingRow::Control::List) {
        const bool on_add = st_.list_sel >= r->items.size();
        footer_.left = on_add ? (r->items.empty() ? std::wstring(loc(L"Type to add", L"Eklemek için yazın"))
                                                  : std::wstring(loc(L"Type to add  ·  ↑ the items", L"Eklemek için yazın  ·  ↑ öğeler")))
                              : std::wstring(loc(L"Del: remove  ·  Ctrl+↑↓: move  ·  typing adds", L"Del: sil  ·  Ctrl+↑↓: taşı  ·  yazmak ekler"));
        footer_.hints = {{L"Enter", on_add ? loc(L"Add", L"Ekle") : loc(L"Edit", L"Düzenle"), Do::Activate}, {L"Esc", loc(L"Close the list", L"Listeyi kapat"), Do::Back}};
        return;
    }
    if (st_.editing) {
        footer_.left = loc(L"Typing a new value", L"Yeni değer yazılıyor");
        footer_.hints = {{L"Enter", loc(L"Save", L"Kaydet"), Do::Activate}, {L"Esc", loc(L"Cancel", L"İptal"), Do::Back}};
        return;
    }
    footer_.left = r && !r->note.empty() ? r->note : std::wstring(loc(L"Saved to settings.yaml at once", L"Değişiklik settings.yaml'a hemen yazılır"));
    if (!st_.page.undo.empty())  // first: a long note is cut at its end
        footer_.left = L"Ctrl+Z " + std::wstring(loc(L"undoes ", L"geri alır: ")) + st_.page.undo + L"  ·  " + footer_.left;
    std::wstring label = loc(L"Change", L"Değiştir");
    if (r) {
        switch (r->control) {
            case SettingRow::Control::Toggle: label = r->on ? loc(L"Turn off", L"Kapalı yap") : loc(L"Turn on", L"Açık yap"); break;
            case SettingRow::Control::Choice:
            case SettingRow::Control::Color: label = loc(L"Next", L"Sonraki"); break;
            case SettingRow::Control::Number: label = loc(L"Type a value", L"Değer yaz"); break;
            case SettingRow::Control::Text: label = loc(L"Edit", L"Düzenle"); break;
            case SettingRow::Control::List: label = loc(L"Show the items", L"Öğeleri göster"); break;
            case SettingRow::Control::File: label = loc(L"Open in settings.yaml", L"settings.yaml'da aç"); break;
        }
    }
    if (!r) {  // nothing matches: only the way back
        footer_.hints = {{L"Esc", loc(L"Clear the search", L"Aramayı temizle"), Do::Back}};
        return;
    }
    footer_.hints = {{L"Enter", label, Do::Activate}, {L"Esc", loc(L"Back", L"Geri"), Do::Back}};
}

// ---------------------------------------------------------------------------------------------
// Drawing

void LauncherWindow::draw_settings(ID2D1DeviceContext* dc, float top, float bottom, double now, bool* moving) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!dw || !brush || !fmt_set_title_) return;
    st_.hits.clear();
    const bool anim = motion();
    const float x0 = margin_;

    // The page fades in and slides 12 DIP from the right when it opens.
    float k = 1.f;
    if (anim) {
        const double t = std::clamp((now - st_.opened_at) / kOpenMs, 0.0, 1.0);
        k = static_cast<float>(ease_out(t));
        if (t < 1.0) *moving = true;
    }
    if (k < 1.f) {
        dc->SetTransform(D2D1::Matrix3x2F::Translation(12.f * (1.f - k), 0.f));
        dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), k), nullptr);
    }

    // ---- rail: the sections, a pill that glides to the section of the selected setting
    const float rail_r = x0 + st_.rail_w;
    brush->SetColor(with_alpha(pal_.text, dark_ ? 0.025f : 0.02f));
    dc->FillRectangle(D2D1::RectF(x0 + 1.f, top, rail_r, bottom), brush.Get());
    brush->SetColor(pal_.divider);
    dc->FillRectangle(D2D1::RectF(rail_r, top, rail_r + 1.f, bottom), brush.Get());
    const float item_h = std::round(s(36.f));
    const float rail_top = top + 8.f;
    const bool searching = !edit_.text().empty();
    {
        const float pos = st_.rail.at(now, kSlideMs, moving);
        if (!st_.rows.empty()) {
            const float py = rail_top + pos * item_h;
            brush->SetColor(pal_.selection);
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0 + 8.f, py + 2.f, rail_r - 8.f, py + item_h - 2.f), 6.f, 6.f), brush.Get());
            // The accent bar at the left of the pill, as in the Windows 11 navigation view.
            brush->SetColor(accent_fg());
            const float bar_h = std::round(s(16.f));
            dc->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(x0 + 8.f, py + (item_h - bar_h) / 2.f, x0 + 11.f, py + (item_h + bar_h) / 2.f), 1.5f, 1.5f), brush.Get());
        }
    }
    const size_t active = settings_section_of_selection();
    for (size_t i = 0; i < st_.page.sections.size(); ++i) {
        const float iy = rail_top + static_cast<float>(i) * item_h;
        if (iy + item_h > bottom) break;
        const D2D1_RECT_F rr = D2D1::RectF(x0 + 8.f, iy + 2.f, rail_r - 8.f, iy + item_h - 2.f);
        st_.hits.push_back({rr, SettingHit::Part::Rail, i, 0});
        const bool empty = searching && i < st_.section_counts.size() && st_.section_counts[i] == 0;
        if (static_cast<int>(i) == st_.rail_hover && i != active && !empty) {
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(rr, 6.f, 6.f), brush.Get());
        }
        const float alpha = empty ? 0.45f : 1.f;
        const D2D1_COLOR_F c = i == active ? pal_.text : pal_.text_secondary;
        const float mid = iy + item_h / 2.f;
        const wchar_t g = st_.page.sections[i].glyph;
        if (g && fmt_rail_glyph_) {
            brush->SetColor(with_alpha(c, c.a * alpha));
            const wchar_t gs[2] = {g, 0};
            dc->DrawText(gs, 1, fmt_rail_glyph_.Get(), D2D1::RectF(x0 + 18.f, mid - 10.f, x0 + 38.f, mid + 10.f), brush.Get());
        }
        float right = rail_r - 16.f;
        if (searching && i < st_.section_counts.size() && st_.section_counts[i] > 0) {
            right = draw_chip(dc, brush.Get(), std::to_wstring(st_.section_counts[i]), fmt_tag_.Get(), right, mid, pal_.fill, pal_.text_secondary, 6.f,
                              4.f) - 6.f;
        }
        if (auto tl = layout_of(dw, st_.page.sections[i].title, fmt_set_title_.Get(), right - (x0 + 46.f))) {
            const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
            brush->SetColor(with_alpha(c, c.a * alpha));
            dc->DrawTextLayout(D2D1::Point2F(x0 + 46.f, mid - m.height / 2.f), tl.Get(), brush.Get());
        }
    }

    // ---- list
    const float list_l = rail_r + 1.f, list_r = x0 + panel_w_;
    st_.list_w = list_r - list_l;
    const float list_top = top + pad_;
    const float view_bottom = list_top + st_.view_h;
    settings_apply_grow(now, moving);
    const float scroll = st_.scroll.at(now, kScrollMs, moving);
    if (st_.rows.empty()) {
        const std::wstring msg = loc(L"No matching setting", L"Eşleşen ayar yok");
        if (auto tl = layout_of(dw, msg, fmt_set_title_.Get(), list_r - list_l - 40.f)) {
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(list_l + 24.f, list_top + 16.f), tl.Get(), brush.Get());
        }
    }
    dc->PushAxisAlignedClip(D2D1::RectF(list_l, list_top - pad_, list_r, view_bottom + pad_), D2D1_ANTIALIAS_MODE_ALIASED);
    if (st_.selected < st_.row_entry.size() && st_.row_entry[st_.selected] < st_.entries.size()) {
        const LauncherEntry& se = st_.entries[st_.row_entry[st_.selected]];
        const float gy = list_top + st_.sel.at(st_.selected, se.y, st_.row_h, anim, now, moving) - scroll;
        brush->SetColor(pal_.selection);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(list_l + 8.f, gy, list_r - 8.f, gy + se.h), 8.f, 8.f), brush.Get());
    }
    for (const auto& e : st_.entries) {
        const float ey = list_top + e.y - scroll;
        if (ey + e.h <= list_top - pad_ || ey >= view_bottom + pad_) continue;
        if (e.section >= 0) {
            const ListSection& h = st_.headings[static_cast<size_t>(e.section)];
            if (auto tl = layout_of(dw, h.title, fmt_set_heading_.Get(), list_r - list_l - 40.f)) {
                const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                brush->SetColor(pal_.text_secondary);
                dc->DrawTextLayout(D2D1::Point2F(list_l + 20.f, ey + e.h - 7.f - m.height), tl.Get(), brush.Get());
            }
            continue;
        }
        const size_t index = static_cast<size_t>(e.hit);
        const SettingRow* row = settings_row(index);
        if (!row) continue;
        const D2D1_RECT_F rr = D2D1::RectF(list_l + 8.f, ey, list_r - 8.f, ey + e.h);
        // Clickable only where it is visible.
        const D2D1_RECT_F click = D2D1::RectF(rr.left, std::max(rr.top, list_top), rr.right, std::min(rr.bottom, view_bottom));
        if (click.bottom > click.top) st_.hits.push_back({click, SettingHit::Part::Row, index, 0});
        if (static_cast<int>(index) == st_.hover && index != st_.selected) {
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(rr, 8.f, 8.f), brush.Get());
        }
        const float mid = ey + st_.row_h / 2.f;  // a grown row keeps its control and title in place
        const size_t hits_before = st_.hits.size();
        const float control_l = draw_setting_control(dc, brush.Get(), index, *row, list_r - 24.f, mid, now, moving);
        // Controls outside the visible list are not clickable.
        for (size_t i = hits_before; i < st_.hits.size(); ++i) {
            D2D1_RECT_F& hr = st_.hits[i].rect;
            hr.top = std::max(hr.top, list_top);
            hr.bottom = std::min(hr.bottom, view_bottom);
            if (hr.bottom <= hr.top) hr = {};
        }

        const float title_x = list_l + 30.f;
        const float text_w = std::max(40.f, control_l - 16.f - title_x);
        if (row->modified) {  // differs from the default
            brush->SetColor(accent_fg());
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(list_l + 19.f, ey + st_.row_h * 0.36f), 3.f, 3.f), brush.Get());
        }
        auto title = layout_of(dw, row->title, fmt_set_title_.Get(), text_w);
        const std::wstring& sub = row->error.empty() ? row->description : row->error;
        auto desc = layout_of(dw, sub, fmt_set_desc_.Get(), text_w);
        const float th = metrics_of(title.Get()).height, dh = sub.empty() ? 0.f : metrics_of(desc.Get()).height;
        const float ty = mid - (th + (dh > 0 ? dh + 2.f : 0.f)) / 2.f;
        if (title) {
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(title_x, ty), title.Get(), brush.Get());
        }
        // Selected: the description wraps (at most five lines) and the row grows to hold it; an
        // open list adds its items below.
        const bool is_sel = index == st_.selected;
        const bool shrinking = e.h > st_.row_h + 0.5f;  // left behind: stays wrapped while it closes
        float desc_extra = 0;
        if ((is_sel || shrinking) && desc && dh > 0) {
            if (auto wrapped = layout_of(dw, sub, fmt_set_desc_.Get(), text_w, 5.f * dh + 1.f)) {
                wrapped->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_WORD, 0, 0};
                ComPtr<IDWriteInlineObject> ellipsis;
                if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt_set_desc_.Get(), &ellipsis))) wrapped->SetTrimming(&trim, ellipsis.Get());
                desc_extra = std::max(0.f, std::round(metrics_of(wrapped.Get()).height - dh));
                desc = wrapped;
            }
        }
        const bool list_shown = row->control == SettingRow::Control::List && is_sel && st_.list_open;
        const float list_h = list_shown ? settings_list_height(*row) : 0.f;
        if (is_sel) {
            const float extra = desc_extra + list_h;
            auto [it, fresh] = st_.grow.try_emplace(row->key);
            const size_t ei = st_.row_entry[st_.selected];
            const float top_y = st_.base_entries[ei].y;
            if (it->second.to != extra) {
                it->second.go(extra, now, kGrowMs, anim);
                *moving = true;
                // Grown past the bottom: the list follows so the whole row shows (its top first).
                const float bottom_y = top_y + st_.row_h + extra;
                if (bottom_y > st_.scroll.to + st_.view_h) st_.scroll.go(std::min(top_y, bottom_y - st_.view_h), now, kScrollMs, anim);
            }
            if (list_shown && st_.list_follow) {  // the picked item stays in view
                st_.list_follow = false;
                const float ih = std::round(s(34.f));
                const float iy = top_y + st_.row_h + desc_extra + static_cast<float>(std::min(st_.list_sel, row->items.size())) * ih;
                float target = st_.scroll.to;
                if (iy + ih + 8.f > target + st_.view_h) target = iy + ih + 8.f - st_.view_h;
                if (iy - 8.f < target) target = std::max(0.f, iy - 8.f);
                if (target != st_.scroll.to) {
                    st_.scroll.go(target, now, kScrollMs, anim);
                    *moving = true;
                }
            }
        }
        if (desc && dh > 0) {
            brush->SetColor(!row->error.empty() ? pal_.red : is_sel ? pal_.text_secondary : pal_.text_tertiary);
            dc->PushAxisAlignedClip(D2D1::RectF(rr.left, rr.top, rr.right, std::min(rr.bottom - 4.f, ey + st_.row_h + desc_extra)), D2D1_ANTIALIAS_MODE_ALIASED);
            dc->DrawTextLayout(D2D1::Point2F(title_x, ty + th + 2.f), desc.Get(), brush.Get());
            dc->PopAxisAlignedClip();
        }
        if (row->control == SettingRow::Control::List && (list_shown || (shrinking && e.h > st_.row_h + desc_extra + 0.5f))) {
            // Revealed as the row grows (and hidden as it closes): drawn inside the row only.
            const D2D1_RECT_F clip = D2D1::RectF(rr.left, std::max(rr.top, list_top - pad_), rr.right, std::min(rr.bottom, view_bottom + pad_));
            if (clip.bottom > clip.top) {
                const size_t hits_from = st_.hits.size();
                draw_setting_list(dc, brush.Get(), index, *row, title_x - 10.f, list_r - 24.f, ey + st_.row_h + desc_extra - 4.f, clip);
                for (size_t i = hits_from; i < st_.hits.size(); ++i) {  // clickable only where visible
                    D2D1_RECT_F& hr = st_.hits[i].rect;
                    hr.top = std::max({hr.top, list_top, clip.top});
                    hr.bottom = std::min({hr.bottom, view_bottom, clip.bottom});
                    if (hr.bottom <= hr.top || !list_shown) hr = {};
                }
            }
        }
    }
    dc->PopAxisAlignedClip();
    // More below / above: the edges of the list fade.
    auto fade = [&](float y_from, float y_to) {
        const D2D1_GRADIENT_STOP stops[2] = {{0.f, with_alpha(pal_.surface, 0.f)}, {1.f, pal_.surface}};
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> grad;
        dc->CreateGradientStopCollection(stops, 2, &collection);
        if (collection)
            dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, y_from), D2D1::Point2F(0, y_to)), collection.Get(), &grad);
        if (grad) dc->FillRectangle(D2D1::RectF(list_l, std::min(y_from, y_to), list_r - 1.f, std::max(y_from, y_to)), grad.Get());
    };
    if (scroll + st_.view_h < st_.content_h - 0.5f) fade(view_bottom - 22.f, view_bottom + pad_);
    if (scroll > 0.5f) fade(list_top + 14.f, list_top - pad_);

    // ---- strip: the selected setting explained
    const float strip_t = view_bottom + pad_;
    brush->SetColor(pal_.divider);
    dc->FillRectangle(D2D1::RectF(list_l, strip_t, list_r - 1.f, strip_t + 1.f), brush.Get());
    if (const SettingRow* row = settings_row(st_.selected)) {
        const float sx = list_l + 20.f;
        float right = list_r - 20.f;
        const float smid = strip_t + 1.f + (st_.strip_h - 1.f) / 2.f;
        // "Back to default [Del]" at the right, when the value differs from it (lists: in the file).
        if (row->modified && row->control != SettingRow::Control::File) {
            const std::vector<std::wstring> del_key = {L"Del"};
            const std::wstring label = loc(L"Back to default", L"Varsayılana dön");
            auto tl = layout_of(dw, label, fmt_set_desc_.Get(), 200.f);
            const float lw = metrics_of(tl.Get()).widthIncludingTrailingWhitespace, kw = keys_width(del_key);
            const float bw = 10.f + lw + 8.f + kw + 6.f, bh = std::round(s(26.f));
            const float bx = right - bw, by = smid - bh / 2.f;
            const D2D1_RECT_F br = D2D1::RectF(bx, by, bx + bw, by + bh);
            st_.hits.push_back({br, SettingHit::Part::Reset, st_.selected, 0});
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(br, 6.f, 6.f), brush.Get());
            if (tl) {
                const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                brush->SetColor(pal_.text_secondary);
                dc->DrawTextLayout(D2D1::Point2F(bx + 10.f, by + (bh - m.height) / 2.f), tl.Get(), brush.Get());
            }
            draw_keys(dc, brush.Get(), del_key, bx + 10.f + lw + 8.f, by + bh / 2.f, false);
            right = bx - 16.f;
        }
        // The key in settings.yaml and the default (the description itself is in the grown row).
        std::wstring meta = widen(row->key);
        if (!row->default_text.empty()) meta += fmt(loc(L"   ·   default: {}", L"   ·   varsayılan: {}"), row->default_text);
        if (auto tl = layout_of(dw, meta, fmt_set_desc_.Get(), std::max(40.f, right - sx))) {
            const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
            brush->SetColor(pal_.text_tertiary);
            dc->DrawTextLayout(D2D1::Point2F(sx, smid - m.height / 2.f), tl.Get(), brush.Get());
        }
    }

    if (k < 1.f) {
        dc->PopLayer();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    // The list moved under a still mouse (wheel, smooth scroll, a grown row): hover follows.
    const int hover0 = st_.hover;
    settings_hover();
    if (st_.hover != hover0) *moving = true;
}

float LauncherWindow::draw_setting_control(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, size_t index, const SettingRow& row, float right,
                                           float mid, double now, bool* moving) {
    IDWriteFactory* dw = renderer_.dwrite();
    const bool anim = motion();
    const bool selected = index == st_.selected;
    using Part = SettingHit::Part;
    auto knob = [&](float target, double ms) {
        auto [it, fresh] = st_.knobs.try_emplace(row.key);
        Motion& m = it->second;
        if (fresh) m.from = m.to = target;
        else if (m.to != target) m.go(target, now, ms, anim);
        return m.at(now, ms, moving);
    };
    auto roll = [&](const std::wstring& text, int64_t value, int dir_hint) -> Roll& {
        auto [it, fresh] = st_.rolls.try_emplace(row.key);
        Roll& r = it->second;
        if (fresh || r.shown.empty()) {
            r.shown = text;
            r.shown_value = value;
        } else if (r.shown != text) {
            r.old_text = r.shown;
            r.dir = dir_hint ? dir_hint : (value >= r.shown_value ? 1 : -1);
            r.start = anim ? now : 0;
            r.shown = text;
            r.shown_value = value;
        }
        return r;
    };
    auto text_at = [&](const std::wstring& t, IDWriteTextFormat* f, float cx, float cy, D2D1_COLOR_F c, bool center = true) {
        auto tl = layout_of(dw, t, f, 400.f);
        if (!tl) return 0.f;
        const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
        brush->SetColor(c);
        // m.left: where the format's own alignment put the text inside the 400 DIP layout box.
        const float x = (center ? cx - m.widthIncludingTrailingWhitespace / 2.f : cx) - m.left;
        dc->DrawTextLayout(D2D1::Point2F(x, cy - m.height / 2.f - m.top), tl.Get(), brush);
        return m.widthIncludingTrailingWhitespace;
    };
    auto width_of = [&](const std::wstring& t, IDWriteTextFormat* f) {
        auto tl = layout_of(dw, t, f, 400.f);
        return metrics_of(tl.Get()).widthIncludingTrailingWhitespace;
    };
    // Draws the rolling text of `r` centred in `box` (clipped).
    auto draw_roll = [&](Roll& r, D2D1_RECT_F box, bool vertical, D2D1_COLOR_F c) {
        double t = 1.0;
        if (r.start > 0) {
            t = std::clamp((now - r.start) / kRollMs, 0.0, 1.0);
            if (t < 1.0) *moving = true;
        }
        const float e = static_cast<float>(ease_out(t));
        const float cx = (box.left + box.right) / 2.f, cy = (box.top + box.bottom) / 2.f;
        // Sideways the labels are wide: the old one is gone before the new one is half in, so
        // they never sit on each other.
        const float dist = vertical ? (box.bottom - box.top) * 0.7f : (box.right - box.left) * 0.5f;
        const float out_a = vertical ? 1.f - e : std::max(0.f, 1.f - 2.f * e);
        const float in_a = vertical ? e : std::clamp((e - 0.25f) / 0.75f, 0.f, 1.f);
        dc->PushAxisAlignedClip(box, D2D1_ANTIALIAS_MODE_ALIASED);
        if (t < 1.0 && !r.old_text.empty()) {
            const float off = -static_cast<float>(r.dir) * dist * e;
            text_at(r.old_text, fmt_set_value_.Get(), cx + (vertical ? 0.f : off), cy + (vertical ? off : 0.f), with_alpha(c, c.a * out_a));
        }
        const float off = static_cast<float>(r.dir) * dist * (1.f - e);
        text_at(r.shown, fmt_set_value_.Get(), cx + (vertical ? 0.f : off), cy + (vertical ? off : 0.f), with_alpha(c, c.a * (t < 1.0 ? in_a : 1.f)));
        dc->PopAxisAlignedClip();
    };

    switch (row.control) {
        case SettingRow::Control::Toggle: {
            const float w = 40.f, h = 20.f;
            const D2D1_RECT_F track = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
            const float t = knob(row.on ? 1.f : 0.f, kToggleMs);
            // Off: an outline with a grey knob; on: the accent colour with a contrasting knob.
            brush->SetColor(with_alpha(accent_fg(), t));
            dc->FillRoundedRectangle(D2D1::RoundedRect(track, h / 2.f, h / 2.f), brush);
            brush->SetColor(with_alpha(pal_.text_secondary, pal_.text_secondary.a * (1.f - t)));
            dc->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(track.left + 0.5f, track.top + 0.5f, track.right - 0.5f, track.bottom - 0.5f), h / 2.f - 0.5f, h / 2.f - 0.5f),
                brush, 1.f);
            const float kr = 5.f + 2.f * t;  // the knob grows a little as it turns on
            const float kx = track.left + 10.f + (w - 20.f) * t;
            const D2D1_COLOR_F on_knob = dark_ ? rgb(0x101010) : rgb(0xFFFFFF);
            brush->SetColor(mix(pal_.text_secondary, on_knob, t));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, mid), kr, kr), brush);
            st_.hits.push_back({D2D1::RectF(track.left - 6.f, track.top - 6.f, track.right + 6.f, track.bottom + 6.f), Part::Toggle, index, 0});
            // "On" / "Off" before the switch.
            const std::wstring label = row.on ? loc(L"On", L"Açık") : loc(L"Off", L"Kapalı");
            const float lw = width_of(label, fmt_set_value_.Get());
            text_at(label, fmt_set_value_.Get(), track.left - 10.f - lw, mid, pal_.text_secondary, false);
            return track.left - 10.f - lw;
        }
        case SettingRow::Control::Choice: {
            if (row.choices.empty()) return right;
            float label_w = 0;
            for (const auto& c : row.choices) label_w = std::max(label_w, width_of(c, fmt_set_value_.Get()));
            const float seg_w = std::ceil(label_w + 24.f), h = std::round(s(30.f));
            const float n = static_cast<float>(row.choices.size());
            const float max_w = std::min(std::round(s(330.f)), std::max(120.f, st_.list_w * 0.5f));
            if (seg_w * n + 4.f <= max_w) {
                // Segmented control: the pill glides to the chosen segment.
                const float w = seg_w * n + 4.f;
                const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush);
                const float pos = knob(static_cast<float>(row.choice), kSlideMs);
                const D2D1_RECT_F pill = D2D1::RectF(box.left + 2.f + pos * seg_w, box.top + 2.f, box.left + 2.f + (pos + 1.f) * seg_w, box.bottom - 2.f);
                if (!dark_) {  // a hint of elevation in the light theme
                    brush->SetColor(D2D1::ColorF(0, 0, 0, 0.06f));
                    dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pill.left, pill.top + 1.f, pill.right, pill.bottom + 1.f), 6.f, 6.f), brush);
                }
                brush->SetColor(dark_ ? with_alpha(rgb(0xFFFFFF), 0.13f) : rgb(0xFFFFFF));
                dc->FillRoundedRectangle(D2D1::RoundedRect(pill, 6.f, 6.f), brush);
                for (size_t i = 0; i < row.choices.size(); ++i) {
                    const float cx = box.left + 2.f + (static_cast<float>(i) + 0.5f) * seg_w;
                    const float near_ = std::clamp(1.f - std::abs(static_cast<float>(i) - pos), 0.f, 1.f);
                    text_at(row.choices[i], fmt_set_value_.Get(), cx, mid, mix(pal_.text_secondary, pal_.text, near_));
                    const D2D1_RECT_F seg = D2D1::RectF(box.left + 2.f + static_cast<float>(i) * seg_w, box.top, box.left + 2.f + (static_cast<float>(i) + 1.f) * seg_w,
                                                        box.bottom);
                    st_.hits.push_back({seg, Part::Segment, index, i});
                }
                return box.left;
            }
            // Too wide: a cycler "‹ label ›"; the new label slides in from the side it came from.
            const float arrow = std::round(s(28.f));
            const float w = label_w + 24.f + 2.f * arrow;
            const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush);
            const D2D1_RECT_F prev = D2D1::RectF(box.left, box.top, box.left + arrow, box.bottom);
            const D2D1_RECT_F next = D2D1::RectF(box.right - arrow, box.top, box.right, box.bottom);
            const bool at_start = row.choice == 0;
            text_at(L"", fmt_rail_glyph_.Get(), (prev.left + prev.right) / 2.f, mid, at_start ? pal_.text_tertiary : pal_.text_secondary);
            const bool at_end = row.choice + 1 >= row.choices.size();
            text_at(L"", fmt_rail_glyph_.Get(), (next.left + next.right) / 2.f, mid, at_end ? pal_.text_tertiary : pal_.text_secondary);
            st_.hits.push_back({prev, Part::Prev, index, 0});
            st_.hits.push_back({next, Part::Next, index, 0});
            const size_t c = std::min(row.choice, row.choices.size() - 1);
            Roll& r = roll(row.choices[c], static_cast<int64_t>(c), 0);
            draw_roll(r, D2D1::RectF(prev.right, box.top, next.left, box.bottom), false, pal_.text);
            return box.left;
        }
        case SettingRow::Control::Number: {
            const float h = std::round(s(30.f)), b = h;
            const std::wstring text = number_text(row.number);
            const float value_w = std::max(std::round(s(56.f)), width_of(number_text(row.max), fmt_set_value_.Get()) + 24.f);
            const float w = b + value_w + b;
            const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush);
            const D2D1_RECT_F minus = D2D1::RectF(box.left, box.top, box.left + b, box.bottom);
            const D2D1_RECT_F plus = D2D1::RectF(box.right - b, box.top, box.right, box.bottom);
            const D2D1_RECT_F value = D2D1::RectF(minus.right, box.top, plus.left, box.bottom);
            // − and + as lines; dimmed at the limits.
            auto sign = [&](D2D1_RECT_F r, bool vertical, bool enabled) {
                const float cx = (r.left + r.right) / 2.f, half = 5.f;
                brush->SetColor(enabled ? pal_.text_secondary : with_alpha(pal_.text_secondary, 0.3f));
                dc->DrawLine(D2D1::Point2F(cx - half, mid), D2D1::Point2F(cx + half, mid), brush, 1.6f, round_cap());
                if (vertical) dc->DrawLine(D2D1::Point2F(cx, mid - half), D2D1::Point2F(cx, mid + half), brush, 1.6f, round_cap());
            };
            sign(minus, false, row.number > row.min);
            sign(plus, true, row.number < row.max);
            st_.hits.push_back({minus, Part::Minus, index, 0});
            st_.hits.push_back({plus, Part::Plus, index, 0});
            if (selected && st_.editing) {
                brush->SetColor(pal_.accent);
                dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(value.left + 1.f, value.top + 2.f, value.right - 1.f, value.bottom - 2.f), 5.f, 5.f),
                                         brush, 1.5f);
                draw_line_edit(dc, brush, st_.edit, &st_.edit_scroll, fmt_set_value_.Get(),
                               D2D1::RectF(value.left + 8.f, value.top, value.right - 8.f, value.bottom), L"", true);
            } else {
                Roll& r = roll(text, row.number, 0);
                draw_roll(r, value, true, pal_.text);
                st_.hits.push_back({value, Part::Value, index, 0});
            }
            return box.left;
        }
        case SettingRow::Control::Color: {
            // "Auto" as a small pill, then the swatches; a ring glides to the chosen one.
            const std::wstring auto_label = row.choices.empty() ? std::wstring() : row.choices[0];
            const float auto_w = row.choices.empty() ? 0.f : width_of(auto_label, fmt_set_value_.Get()) + 18.f;
            const size_t swatches = row.choices.size() > 1 ? row.choices.size() - 1 : 0;
            // Narrow window: smaller swatches, closer together.
            const float roomy = auto_w + 8.f + static_cast<float>(swatches) * 28.f;
            const bool tight = st_.list_w > 0 && roomy > st_.list_w * 0.55f;
            const float d = tight ? 16.f : 20.f, gap = tight ? 4.f : 8.f, h = 24.f;
            const float w = auto_w + (swatches ? gap : 0.f) + static_cast<float>(swatches) * (d + gap) - (swatches ? gap : 0.f);
            const float left = right - w;
            std::vector<D2D1_RECT_F> rects;
            if (!row.choices.empty()) rects.push_back(D2D1::RectF(left, mid - h / 2.f, left + auto_w, mid + h / 2.f));
            for (size_t i = 0; i < swatches; ++i) {
                const float sx = left + auto_w + gap + static_cast<float>(i) * (d + gap);
                rects.push_back(D2D1::RectF(sx, mid - d / 2.f, sx + d, mid + d / 2.f));
            }
            if (rects.empty()) return right;
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(rects[0], h / 2.f, h / 2.f), brush);
            text_at(auto_label, fmt_set_value_.Get(), (rects[0].left + rects[0].right) / 2.f, mid,
                    row.choice == 0 ? pal_.text : pal_.text_secondary);
            st_.hits.push_back({rects[0], Part::Swatch, index, 0});
            for (size_t i = 0; i < swatches; ++i) {
                uint32_t v = 0;
                const std::wstring& hex = row.choices[i + 1];
                parse_hex_color(narrow(hex), &v);
                brush->SetColor(rgb(v));
                const D2D1_RECT_F& r = rects[i + 1];
                dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F((r.left + r.right) / 2.f, mid), d / 2.f, d / 2.f), brush);
                st_.hits.push_back({D2D1::RectF(r.left - gap / 2.f, r.top - 4.f, r.right + gap / 2.f, r.bottom + 4.f), Part::Swatch, index, i + 1});
            }
            // The ring: between the rects of the two nearest choices.
            const float pos = std::clamp(knob(static_cast<float>(row.choice), kSlideMs), 0.f, static_cast<float>(rects.size() - 1));
            const size_t a = static_cast<size_t>(std::floor(pos)), b = std::min(a + 1, rects.size() - 1);
            auto ring_of = [&](size_t i) {
                const D2D1_RECT_F& r = rects[i];
                return D2D1::RectF(r.left - 3.f, r.top - 3.f, r.right + 3.f, r.bottom + 3.f);
            };
            const D2D1_RECT_F ring = lerp_rect(ring_of(a), ring_of(b), pos - static_cast<float>(a));
            const float rad = (ring.bottom - ring.top) / 2.f;
            brush->SetColor(pal_.text);
            dc->DrawRoundedRectangle(D2D1::RoundedRect(ring, rad, rad), brush, 1.6f);
            return left - 4.f;
        }
        case SettingRow::Control::Text: {
            const float h = std::round(s(30.f));
            const float max_w = std::round(s(290.f));
            if (selected && st_.editing) {
                const D2D1_RECT_F box = D2D1::RectF(right - max_w, mid - h / 2.f, right, mid + h / 2.f);
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
                brush->SetColor(row.error.empty() ? pal_.accent : pal_.red);
                dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.75f, box.top + 0.75f, box.right - 0.75f, box.bottom - 0.75f), 6.f, 6.f),
                                         brush, 1.5f);
                draw_line_edit(dc, brush, st_.edit, &st_.edit_scroll, fmt_set_value_.Get(), D2D1::RectF(box.left + 10.f, box.top, box.right - 10.f, box.bottom),
                               row.placeholder, true);
                return box.left;
            }
            if (row.keycaps && selected && st_.capturing) {  // waiting: the keys held now, or a hint
                // Polled from the keyboard itself: Win and Alt alone send nothing useful to the window.
                auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
                std::vector<std::wstring> held;
                if (down(VK_CONTROL)) held.push_back(L"Ctrl");
                if (down(VK_MENU)) held.push_back(L"Alt");
                if (down(VK_SHIFT)) held.push_back(L"Shift");
                if (down(VK_LWIN) || down(VK_RWIN)) held.push_back(L"Win");
                const std::wstring hint = loc(L"Press keys…", L"Tuşlara basın…");
                const float content = held.empty() ? width_of(hint, fmt_set_value_.Get()) : keys_width(held) + 8.f + width_of(L"…", fmt_set_value_.Get());
                const float w = std::max(std::round(s(150.f)), content + 24.f);
                const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
                // The border breathes while it waits.
                const float breath = 0.55f + 0.45f * static_cast<float>(0.5 + 0.5 * std::cos((now - st_.capture_start) / 1100.0 * 6.2831853));
                brush->SetColor(with_alpha(row.error.empty() ? accent_fg() : pal_.red, motion() ? breath : 1.f));
                dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.75f, box.top + 0.75f, box.right - 0.75f, box.bottom - 0.75f), 6.f, 6.f),
                                         brush, 1.5f);
                if (held.empty()) {
                    text_at(hint, fmt_set_value_.Get(), (box.left + box.right) / 2.f, mid, pal_.text_secondary);
                } else {
                    const float x = box.left + (w - content) / 2.f;
                    draw_keys(dc, brush, held, x, mid, false);
                    text_at(L"…", fmt_set_value_.Get(), x + keys_width(held) + 8.f, mid, pal_.text_secondary, false);
                }
                st_.hits.push_back({box, Part::Value, index, 0});
                *moving = true;  // modifiers are polled, and the border breathes
                return box.left;
            }
            if (row.keycaps && !row.text.empty()) {  // a hotkey as key caps
                std::vector<std::wstring> keys;
                for (size_t start = 0; start <= row.text.size();) {
                    size_t plus = row.text.find(L'+', start);
                    if (plus == start) plus = row.text.find(L'+', start + 1);  // "Ctrl++"
                    if (plus == std::wstring::npos) plus = row.text.size();
                    keys.push_back(row.text.substr(start, plus - start));
                    start = plus + 1;
                }
                const float kw = keys_width(keys);
                const D2D1_RECT_F box = D2D1::RectF(right - kw - 16.f, mid - h / 2.f, right, mid + h / 2.f);
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
                draw_keys(dc, brush, keys, box.left + 8.f, mid, false);
                st_.hits.push_back({box, Part::Value, index, 0});
                return box.left;
            }
            const bool empty = row.text.empty();
            const std::wstring& shown = empty ? row.placeholder : row.text;
            auto tl = layout_of(dw, shown, fmt_set_value_.Get(), max_w - 20.f);
            const float tw = std::min(metrics_of(tl.Get()).widthIncludingTrailingWhitespace, max_w - 20.f);
            const float w = std::max(std::round(s(90.f)), tw + 20.f);
            const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
            if (tl) {
                const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                brush->SetColor(empty ? pal_.text_tertiary : pal_.text);
                dc->DrawTextLayout(D2D1::Point2F(box.right - 10.f - tw, mid - m.height / 2.f), tl.Get(), brush);
            }
            st_.hits.push_back({box, Part::Value, index, 0});
            return box.left;
        }
        case SettingRow::Control::List: {
            // "3 entries  ⌄": the items open below the row.
            const float h = std::round(s(30.f));
            const bool open = selected && st_.list_open;
            const float tw = width_of(row.text, fmt_set_value_.Get());
            const float w = tw + 20.f + 24.f;
            const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
            text_at(row.text, fmt_set_value_.Get(), box.left + 10.f, mid, open ? pal_.text : pal_.text_secondary, false);
            // The chevron turns over as the list opens.
            const float turn = knob(open ? 1.f : 0.f, kToggleMs);
            const float cx = box.right - 17.f;
            D2D1_MATRIX_3X2_F base_transform;
            dc->GetTransform(&base_transform);
            dc->SetTransform(D2D1::Matrix3x2F::Rotation(180.f * turn, D2D1::Point2F(cx, mid)) * base_transform);
            text_at(L"\uE70D", fmt_rail_glyph_.Get(), cx, mid, pal_.text_secondary);
            dc->SetTransform(base_transform);
            st_.hits.push_back({box, Part::Value, index, 0});
            return box.left;
        }
        case SettingRow::Control::File: {
            // "3 entries  ↗": the list is edited in settings.yaml.
            const float h = std::round(s(30.f));
            const std::wstring text = row.text;
            const float tw = width_of(text, fmt_set_value_.Get());
            const float w = tw + 20.f + 22.f;
            const D2D1_RECT_F box = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
            text_at(text, fmt_set_value_.Get(), box.left + 10.f, mid, pal_.text_secondary, false);
            text_at(L"", fmt_rail_glyph_.Get(), box.right - 18.f, mid, pal_.text_secondary);
            st_.hits.push_back({box, Part::Open, index, 0});
            return box.left;
        }
    }
    return right;
}

// The items of an open List row, one line each with a remove button, then the "Add" line. `top`
// is where the first line starts; everything is clipped to `clip` (the row as it grows).
void LauncherWindow::draw_setting_list(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, size_t index, const SettingRow& row, float left,
                                       float right, float top, const D2D1_RECT_F& clip) {
    IDWriteFactory* dw = renderer_.dwrite();
    using Part = SettingHit::Part;
    const bool open = index == st_.selected && st_.list_open;
    const float ih = std::round(s(34.f)), bh = std::round(s(30.f));
    auto glyph = [&](const wchar_t* g, float cx, float cy, D2D1_COLOR_F c) {
        if (!fmt_rail_glyph_) return;
        brush->SetColor(c);
        dc->DrawText(g, 1, fmt_rail_glyph_.Get(), D2D1::RectF(cx - 12.f, cy - 12.f, cx + 12.f, cy + 12.f), brush);
    };
    dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = 0; i <= row.items.size(); ++i) {
        const float y = top + static_cast<float>(i) * ih;
        if (y > clip.bottom) break;
        const D2D1_RECT_F box = D2D1::RectF(left, y + (ih - bh) / 2.f, right, y + (ih + bh) / 2.f);
        const float cy = (box.top + box.bottom) / 2.f;
        const bool add = i == row.items.size();
        const bool picked = open && st_.list_sel == i;
        const bool typing = picked && st_.editing;
        if (typing) {  // the value being typed, as in a Text row
            brush->SetColor(pal_.fill);
            dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
            brush->SetColor(row.error.empty() ? pal_.accent : pal_.red);
            dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.75f, box.top + 0.75f, box.right - 0.75f, box.bottom - 0.75f), 6.f, 6.f),
                                     brush, 1.5f);
            draw_line_edit(dc, brush, st_.edit, &st_.edit_scroll, fmt_set_value_.Get(), D2D1::RectF(box.left + 10.f, box.top, box.right - 10.f, box.bottom),
                           add ? row.placeholder : std::wstring(), true);
            st_.hits.push_back({box, add ? Part::Add : Part::Item, index, i});
            continue;
        }
        if (add) {  // "+ Add": a quiet line, a box only when picked
            if (picked) {
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
                brush->SetColor(accent_fg());
                dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 6.f, 6.f), brush,
                                         1.f);
            }
            const D2D1_COLOR_F c = picked ? pal_.text : pal_.text_secondary;
            glyph(L"\uE710", box.left + 18.f, cy, c);
            if (auto tl = layout_of(dw, loc(L"Add", L"Ekle"), fmt_set_value_.Get(), box.right - box.left - 40.f)) {
                const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                brush->SetColor(c);
                dc->DrawTextLayout(D2D1::Point2F(box.left + 34.f, cy - m.height / 2.f), tl.Get(), brush);
            }
            st_.hits.push_back({box, Part::Add, index, i});
            continue;
        }
        brush->SetColor(pal_.fill);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
        if (picked) {
            brush->SetColor(accent_fg());
            dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 6.f, 6.f), brush,
                                     1.f);
        }
        const float xw = std::round(s(28.f));  // the remove button at the right
        const D2D1_RECT_F remove = D2D1::RectF(box.right - xw - 2.f, box.top + 2.f, box.right - 2.f, box.bottom - 2.f);
        if (auto tl = layout_of(dw, row.items[i], fmt_set_value_.Get(), remove.left - box.left - 16.f)) {
            const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
            brush->SetColor(pal_.text);
            dc->DrawTextLayout(D2D1::Point2F(box.left + 10.f, cy - m.height / 2.f), tl.Get(), brush);
        }
        st_.hits.push_back({box, Part::Item, index, i});
        const bool over = st_.mouse_in && inside(remove, st_.mouse_x, st_.mouse_y);
        if (over) {
            brush->SetColor(pal_.hover);
            dc->FillRoundedRectangle(D2D1::RoundedRect(remove, 5.f, 5.f), brush);
        }
        glyph(L"\uE711", (remove.left + remove.right) / 2.f, cy, over ? pal_.text : picked ? pal_.text_secondary : pal_.text_tertiary);
        st_.hits.push_back({remove, Part::Remove, index, i});
    }
    dc->PopAxisAlignedClip();
}

}  // namespace kamil
