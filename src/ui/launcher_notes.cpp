// The notes page of the launcher (Ctrl+N): tasks, plain notes and what is done, in three tabs. One text field both
// searches and adds; the list is ordered by what comes next (core/notes.h). The selected note opens and shows its
// further lines, a finished one is struck through and stays a moment before it leaves, a moved one glides to its
// new place. App owns the notes and the file: every change goes there and comes back with set_notes().

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#include "core/i18n.h"
#include "core/text.h"
#include "platform/local_time.h"
#include "platform/shell.h"
#include "ui/launcher_common.h"
#include "ui/launcher_window.h"

namespace kamil {

using namespace lw;

namespace {

constexpr double kScrollMs = 230, kOpenMs = 190, kGrowMs = 170, kMoveMs = 200, kFadeMs = 160, kPillMs = 210, kGlowMs = 1500, kStrikeMs = 240;
constexpr size_t kOpenLines = 12;  // further lines shown of the selected note
constexpr UINT32 kTitleLines = 6;  // of its own text
constexpr float kMark = 20.f;      // the state mark; its box is 24 wide
constexpr float kDragStart = 5.f;

ComPtr<IDWriteTextLayout> layout_of(IDWriteFactory* dw, std::wstring_view text, IDWriteTextFormat* format, float max_w, float max_h = 200.f) {
    ComPtr<IDWriteTextLayout> tl;
    if (dw && format) dw->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format, std::max(1.f, max_w), max_h, &tl);
    return tl;
}

DWRITE_TEXT_METRICS metrics_of(IDWriteTextLayout* tl) {
    DWRITE_TEXT_METRICS m{};
    if (tl) tl->GetMetrics(&m);
    return m;
}

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

size_t line_count(const std::wstring& s) { return s.empty() ? 0 : static_cast<size_t>(std::count(s.begin(), s.end(), L'\n')) + 1; }

std::wstring first_line(const std::wstring& s) { return s.substr(0, s.find(L'\n')); }

// The arrow keys, Home, End, Backspace, Delete and the clipboard in a text field; false: another key.
bool field_key(HWND hwnd, LineEdit& e, WPARAM vk, bool ctrl, bool shift, bool* changed) {
    switch (vk) {
        case VK_LEFT: e.move_left(ctrl, shift); return true;
        case VK_RIGHT: e.move_right(ctrl, shift); return true;
        case VK_HOME: e.home(shift); return true;
        case VK_END: e.end(shift); return true;
        case VK_BACK: *changed = e.backspace(ctrl); return true;
        case VK_DELETE: *changed = e.del(ctrl); return true;
        default: break;
    }
    if (!ctrl) return false;
    if (vk == 'A') {
        e.select_all();
        return true;
    }
    if (vk == 'X' || vk == 'C') {
        if (!e.has_selection()) return vk == 'X';
        copy_to_clipboard(hwnd, e.selected_text());
        if (vk == 'X') *changed = e.insert(L"");
        return true;
    }
    return false;
}

// Headings glide like the notes below them; their keys do not meet the ids of notes.
uint64_t heading_key(const std::wstring& title) { return (uint64_t{1} << 63) | std::hash<std::wstring>{}(title); }

Item item_of(const Note& note) {
    Item it;
    it.kind = ItemKind::Note;
    it.key = L"note:" + std::to_wstring(note.id);
    it.title = note.text;
    it.target = L"note";
    it.prepare();
    return it;
}

}  // namespace

NoteColors LauncherWindow::note_colors() const {
    return {pal_.surface, pal_.text, pal_.text_secondary, pal_.text_tertiary, pal_.accent_text, pal_.green, pal_.orange, pal_.red};
}

// ---------------------------------------------------------------------------------------------
// Entering and leaving

void LauncherWindow::show_notes(NoteTab tab, uint64_t select) {
    if (!visible()) show();
    enter_notes(tab, select);
}

void LauncherWindow::enter_notes(NoteTab tab, uint64_t select) {
    st_.from_notes = false;  // it opens here anyway
    if (mode_ == Mode::Help) leave_help();
    if (mode_ == Mode::Actions || mode_ == Mode::Input) close_actions();
    if (mode_ == Mode::Settings) leave_settings();
    type_menu_open_ = app_menu_open_ = false;
    notes_button_hover_ = false;
    if (notes_page_) {  // from the widget, which leaves the page open: nothing that is being typed is lost
        if (nt_.editing) notes_commit_edit(true);
        if (select) notes_keep_draft();
    } else {
        saved_query_.clear();
        scope_query_ = scope_ ? edit_.text() : std::wstring();
        edit_.set_text(std::exchange(nt_.draft, {}));  // typed but not added the last time
        nt_.body = std::exchange(nt_.draft_body, {});
        input_scroll_ = 0;
        nt_.opened_at = now_ms();
        if (select) notes_keep_draft();
    }
    note_card_.reset();
    hits_.clear();  // they point into App's lists, which change while the page is open
    sections_.clear();
    card_.reset();
    notes_page_ = true;
    mode_ = Mode::Notes;
    nt_.tab = tab;
    nt_.filter = NoteFilter::None;
    nt_.editing = 0;
    nt_.selected = 0;
    nt_.selected_id = select;
    nt_.scroll = Motion{};
    nt_.tab_w = Motion{};
    nt_.still = true;
    nt_.mouse_in = false;
    notes_build(!edit_.text().empty());
    layout();
    if (select && nt_.selected < nt_.row_entry.size()) {  // in the middle of the list, not at its edge
        notes_scroll_to(nt_.entries[nt_.row_entry[nt_.selected]].y - nt_.view_h / 3.f);
        nt_.scroll.go(nt_.scroll.to, now_ms(), kScrollMs, false);
    }
    if (visible()) place_window();
    restart_caret();
    render();
}

// A new note that was not added yet is there again when the page opens the next time.
void LauncherWindow::notes_keep_draft() {
    if (nt_.tab != NoteTab::Done && !trim(std::wstring_view(edit_.text())).empty()) {
        nt_.draft = edit_.text();
        nt_.draft_body = nt_.body;
    }
    edit_.clear();
    input_scroll_ = 0;
    nt_.body.clear();
}

void LauncherWindow::notes_reset() {
    if (nt_.editing) notes_commit_edit(true);  // leaving a field keeps what was typed
    notes_keep_draft();
    if (nt_.dragging || nt_.press) ReleaseCapture();
    notes_page_ = false;
    nt_.editing = 0;
    nt_.press = 0;
    nt_.dragging = false;
    nt_.body.clear();
    nt_.card.reset();
    nt_.hits.clear();
    nt_.rows.clear();
    nt_.hand = false;
    nt_.offset.clear();
    nt_.last_y.clear();
    nt_.since.clear();
    nt_.grow.clear();
}

void LauncherWindow::leave_notes(bool keep_draft) {
    if (!notes_page_) return;
    notes_reset();
    if (!keep_draft) nt_.draft.clear(), nt_.draft_body.clear();  // Esc emptied it already
    mode_ = Mode::Results;
    edit_.set_text(std::exchange(scope_query_, {}));
    input_scroll_ = 0;
    hits_.clear();
    sections_.clear();
    card_.reset();
    selected_ = 0;
    scroll_y_ = 0;
    if (cb_.query_changed) cb_.query_changed(edit_.text());
    layout();
    if (visible()) place_window();
    restart_caret();
    render();
}

void LauncherWindow::set_notes(NotesView view) {
    const double now = now_ms();
    for (const HeldTask& h : view.held)
        if (!nt_.view.is_held(h.before.id)) nt_.since[h.before.id] = now;  // the tick is drawn from here on
    nt_.view = std::move(view);
    if (notes_page_) notes_refresh();
    else if (visible()) render();  // the number on the notes button
}

void LauncherWindow::notes_refresh() {
    notes_build();
    layout();
    if (!visible()) return;
    place_window();
    render();
}

void LauncherWindow::glow_note(uint64_t id) {
    nt_.glow = id;
    nt_.glow_at = now_ms();
    if (!notes_page_) return;
    nt_.selected_id = id;
    notes_build();
    layout();
    // With the keys the list follows the note, for the next key is for it as well. With the mouse it stays: the next click
    // is for what lies there.
    notes_select(nt_.selected, !nt_.by_mouse);
}

// ---------------------------------------------------------------------------------------------
// The list

const Note* LauncherWindow::selected_note() const {
    if (nt_.selected >= nt_.rows.size() || nt_.rows[nt_.selected].kind != NoteRow::Kind::Note) return nullptr;
    return &nt_.rows[nt_.selected].note;
}

std::wstring LauncherWindow::note_when(const NoteRow& row) const {
    const Note& note = row.note;
    if (note.info) return {};
    if (note.state == NoteState::Done && !row.held)
        return note.done_day == kNoDay ? std::wstring() : note.done_day >= nt_.now.day - 1 ? time_text(note.done_time) : date_label(note.done_day, false, nt_.now);
    if (note.due == kNoDay) return {};
    return row.group == NoteGroup::Today && note.due == nt_.now.day ? time_text(note.time) : due_label(note.due, note.time, nt_.now);  // under "Today" only the time
}

LauncherWindow::NoteLayout LauncherWindow::note_layout(const NoteRow& row) const {
    NoteLayout l;
    IDWriteFactory* dw = renderer_.dwrite();
    const Note& note = row.note;
    if (!dw || !fmt_title_ || !fmt_code_ || row.kind != NoteRow::Kind::Note || row.held || note.id == nt_.editing) return l;
    const float text_x = 8.f + 46.f, right = list_w_ - 8.f - 10.f;
    // The text beside its day, its project and its flag. When it does not fit there, it takes more lines, and leaves
    // room for the buttons from the start: the lines do not change under the mouse.
    const bool wide = list_w_ > s(430.f), finished = !note.info && note.state == NoteState::Done;
    float side = 0;
    if (const std::wstring when = note_when(row); !when.empty() && wide) side += text_width(layout_of(dw, when, fmt_kind_.Get(), 200.f).Get()) + 10.f;
    if (wide && !note.tag.empty()) side += std::min(text_width(layout_of(dw, note.tag, fmt_tag_.Get(), 400.f).Get()) + 12.f, s(150.f)) + 8.f;
    const float flag = note.priority && !note.info && !finished ? 22.f : 0.f;
    const float tools = !wide || finished ? flag : (note.info ? 2.f : 3.f) * (std::round(s(28.f)) + 2.f) + 4.f;
    auto weight = [&](IDWriteTextLayout* tl) {
        if (tl && note.priority && !finished) tl->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(note.text.size())});
    };
    auto one = layout_of(dw, note.text, fmt_title_.Get(), 100'000.f);
    weight(one.Get());
    const DWRITE_TEXT_METRICS m = metrics_of(one.Get());
    if (one && m.widthIncludingTrailingWhitespace > right - side - flag - 4.f - text_x) {
        l.title = layout_of(dw, note.text, fmt_title_.Get(), std::max(60.f, right - side - tools - 4.f - text_x), 2000.f);
        if (l.title) {
            weight(l.title.Get());
            l.title->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
            const DWRITE_TEXT_METRICS all = metrics_of(l.title.Get());
            l.title_extra = std::ceil(m.height * static_cast<float>(std::min(all.lineCount, kTitleLines) - 1));
        }
    }
    if (note.body.empty()) return l;
    const float lh = std::round(s(20.f));
    l.body = layout_of(dw, note.body, fmt_code_.Get(), std::max(60.f, right - 2.f - text_x), 20'000.f);
    if (!l.body) return l;
    l.body->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);  // a long command can be read to its end
    l.body->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lh, std::round(lh * 0.72f));
    const size_t lines = metrics_of(l.body.Get()).lineCount, shown = std::min<size_t>(lines, kOpenLines);
    if (lines > shown) {  // what is left, counted in lines of the note
        std::vector<DWRITE_LINE_METRICS> each(lines);
        UINT32 count = 0;
        l.body->GetLineMetrics(each.data(), static_cast<UINT32>(each.size()), &count);
        size_t begun = 1;
        for (size_t i = 0; i + 1 < shown && i < count; ++i) begun += each[i].newlineLength ? 1 : 0;
        l.more = std::max<size_t>(1, line_count(note.body) - std::min(begun, line_count(note.body)));
    }
    l.body_h = static_cast<float>(shown + (l.more ? 1 : 0)) * lh + 10.f;
    return l;
}

float LauncherWindow::note_open_height(const NoteRow& row) const {
    const NoteLayout l = note_layout(row);
    return l.title_extra + l.body_h;
}

void LauncherWindow::notes_build(bool typed) {
    NotesState& n = nt_;
    const double t = now_ms();
    n.now = local_now();
    const Moment now = n.now;
    n.rows.clear();
    n.headings.clear();
    n.late_heading = -1;
    n.card.reset();
    n.tab_counts[0] = n.tab_counts[1] = n.tab_counts[2] = 0;
    n.late = n.priority = 0;

    // What is typed adds a note and searches the others; "#sen" alone only searches.
    const std::wstring_view text = trim(std::wstring_view(edit_.text()));
    std::wstring query = fold(text), tag;
    if (!text.empty() && n.tab != NoteTab::Done) {
        NoteCard c;
        c.info = n.tab == NoteTab::Info;
        c.draft = read_note(edit_.text(), now, n.view.projects, c.info);
        query = fold(c.draft.text);
        tag = fold(c.draft.tag);
        if (!c.draft.text.empty() || c.draft.tag.empty()) n.card = std::move(c);
    }
    auto shown = [&](const Note& note) { return (tag.empty() || fold(note.tag) == tag) && note_matches(note, query); };
    auto add_note = [&](const Note& note, NoteGroup group = NoteGroup::Next, bool held = false) {
        NoteRow r;
        r.note = note;
        r.group = group;
        r.held = held;
        n.rows.push_back(std::move(r));
    };
    auto empty = [&] {
        NoteRow r;
        r.kind = NoteRow::Kind::Empty;
        n.rows.push_back(std::move(r));
    };
    if (n.card) {
        NoteRow r;
        r.kind = NoteRow::Kind::Card;
        n.rows.push_back(std::move(r));
    }

    // A note finished a moment ago still counts as what it was: it keeps its place.
    const std::vector<Note> notes = with_held(n.view.notes, n.view.held);
    std::vector<bool> held(notes.size());
    for (size_t i = 0; i < notes.size(); ++i) {
        held[i] = n.view.is_held(notes[i].id);
        const Note& note = notes[i];
        if (note.info) ++n.tab_counts[1];
        if (note.info || held[i] || note.state == NoteState::Done) continue;
        ++n.tab_counts[0];
        if (note_group(note, now) == NoteGroup::Late) ++n.late;
        if (note.priority) ++n.priority;
    }
    if (n.filter == NoteFilter::Late && !n.late) n.filter = NoteFilter::None;  // its last one is done
    if (n.filter == NoteFilter::Priority && !n.priority) n.filter = NoteFilter::None;

    if (n.tab == NoteTab::Tasks) {
        for (const NoteSection& sec : note_sections(notes, now)) {
            if (n.filter == NoteFilter::Late && sec.group != NoteGroup::Late) continue;
            const size_t first = n.rows.size();
            for (const size_t i : sec.notes) {
                if (!shown(notes[i]) || (n.filter == NoteFilter::Priority && !notes[i].priority)) continue;
                add_note(held[i] ? *n.view.find(notes[i].id) : notes[i], sec.group, held[i]);
            }
            if (n.rows.size() == first) continue;
            std::wstring note;
            if (sec.group == NoteGroup::Today) {
                note = date_label(now.day, true, now);
            } else if (sec.group == NoteGroup::NextWeek) {  // "4 – 10 Ocak"
                const Day monday = now.day + 7 - weekday(now.day), sunday = monday + 6;
                const std::wstring from = civil(monday).month == civil(sunday).month ? std::to_wstring(civil(monday).day) : date_label(monday, false, now);
                note = from + L" – " + date_label(sunday, false, now);
            }
            if (sec.group == NoteGroup::Late) n.late_heading = static_cast<int>(n.headings.size());
            n.headings.push_back({first, note_group_name(sec.group), std::move(note)});
        }
    } else if (n.tab == NoteTab::Info) {
        for (const Note& note : notes)
            if (note.info && shown(note)) add_note(note);
    } else {
        if (text.empty()) {
            NoteRow r;
            r.kind = NoteRow::Kind::Week;
            n.rows.push_back(std::move(r));
        }
        const Day monday = now.day - weekday(now.day);
        std::wstring last;
        for (const size_t i : done_notes(notes)) {
            if (!shown(notes[i])) continue;
            const Day d = notes[i].done_day;
            const std::wstring title = d == kNoDay         ? loc(L"Without a day", L"Günü yazılmamış")
                                       : d >= now.day      ? loc(L"Today", L"Bugün")
                                       : d == now.day - 1  ? loc(L"Yesterday", L"Dün")
                                       : d >= monday       ? loc(L"This week", L"Bu hafta")
                                       : d >= monday - 7   ? loc(L"Last week", L"Geçen hafta")
                                                           : loc(L"Earlier", L"Daha önce");
            if (title != last) n.headings.push_back({n.rows.size(), title, {}});
            last = title;
            add_note(notes[i]);
        }
    }
    const bool any = std::any_of(n.rows.begin(), n.rows.end(), [](const NoteRow& r) { return r.kind == NoteRow::Kind::Note; });
    if (!any && !n.card) empty();

    // Heights and places.
    n.base_entries.clear();
    n.row_entry.assign(n.rows.size(), 0);
    float y = 0;
    size_t next = 0;
    for (size_t i = 0; i < n.rows.size(); ++i) {
        if (next < n.headings.size() && n.headings[next].first == i) {
            n.base_entries.push_back({-1, static_cast<int>(next), y, section_h_});
            y += section_h_;
            ++next;
        }
        const NoteRow& r = n.rows[i];
        const bool tall = r.kind == NoteRow::Kind::Card || (r.kind == NoteRow::Kind::Note && r.note.id == n.editing);
        const float h = tall                                  ? std::round(s(84.f))
                        : r.kind == NoteRow::Kind::Empty      ? std::round(s(240.f))
                        : r.kind == NoteRow::Kind::Week       ? std::round(s(88.f))
                                                              : row_h_;
        n.row_entry[i] = n.base_entries.size();
        n.base_entries.push_back({static_cast<int>(i), -1, y, h});
        y += h;
    }
    n.base_content_h = y;

    // The selection: the note that was selected; while typing the note that has this text, else the card.
    auto pickable = [&](size_t i) { return n.rows[i].kind == NoteRow::Kind::Note || n.rows[i].kind == NoteRow::Kind::Card; };
    size_t pick = n.rows.size();
    if (typed) {
        n.selected_id = 0;
        if (n.card && query.size() > 2 && n.card->draft.due == kNoDay && !n.card->draft.priority)
            for (size_t i = 0; i < n.rows.size() && pick == n.rows.size(); ++i)
                if (n.rows[i].kind == NoteRow::Kind::Note && fold(n.rows[i].note.text).find(query) != std::wstring::npos) pick = i;
        for (size_t i = 0; i < n.rows.size() && pick == n.rows.size(); ++i)
            if (pickable(i)) pick = i;
    } else {
        if (n.selected_id)
            for (size_t i = 0; i < n.rows.size() && pick == n.rows.size(); ++i)
                if (n.rows[i].kind == NoteRow::Kind::Note && n.rows[i].note.id == n.selected_id) pick = i;
        if (pick == n.rows.size() && !n.rows.empty()) {  // it left the list: what took its place
            size_t i = std::min(n.selected, n.rows.size() - 1);
            while (i < n.rows.size() && !pickable(i)) ++i;
            if (i == n.rows.size())
                for (size_t k = 0; k < n.rows.size(); ++k)
                    if (pickable(k)) i = k;
            pick = i;
        }
    }
    n.selected = std::min(pick, n.rows.empty() ? 0 : n.rows.size() - 1);
    const Note* sel = selected_note();
    n.selected_id = sel ? sel->id : 0;

    // What moved glides from where it was drawn last; what is new fades in.
    const bool glide = motion() && !n.still && !typed && visible();
    bool unused = false;
    notes_apply_grow(t, &unused);
    std::unordered_map<uint64_t, float> places;
    for (const auto& e : n.entries) {
        if (e.hit >= 0 && n.rows[static_cast<size_t>(e.hit)].kind != NoteRow::Kind::Note) continue;
        const uint64_t id = e.hit < 0 ? heading_key(n.headings[static_cast<size_t>(e.section)].title) : n.rows[static_cast<size_t>(e.hit)].note.id;
        places[id] = e.y;
        if (!glide) continue;
        if (const auto it = n.last_y.find(id); it == n.last_y.end()) {
            if (e.hit >= 0) n.since[id] = t;
        } else if (std::abs(it->second - e.y) > 0.5f) {
            Motion m;
            m.from = it->second - e.y;
            m.start = t;
            n.offset[id] = m;
        }
    }
    if (!glide) {
        n.offset.clear();
        std::erase_if(n.since, [&](const auto& kv) { return !n.view.is_held(kv.first); });
    }
    n.last_y = std::move(places);
    n.still = false;
    if (n.selected_id != n.sel_id) n.sel.valid = false;  // the list changed, not the user's choice: the box is on its note at once
}

void LauncherWindow::notes_apply_grow(double now, bool* moving) {
    NotesState& n = nt_;
    const bool anim = motion() && visible() && !n.still;
    const Note* sel = selected_note();
    const uint64_t open = sel && !n.dragging ? sel->id : 0;
    for (auto& [id, m] : n.grow)
        if (id != open && m.to != 0.f) m.go(0.f, now, kGrowMs, anim);
    if (open) {
        const float want = note_open_height(n.rows[n.selected]);
        Motion& m = n.grow[open];
        if (m.to != want) m.go(want, now, kGrowMs, anim);
    }
    n.entries = n.base_entries;
    float add = 0;
    for (auto& e : n.entries) {
        e.y += add;
        if (e.hit < 0) continue;
        const NoteRow& r = n.rows[static_cast<size_t>(e.hit)];
        if (r.kind != NoteRow::Kind::Note) continue;
        if (const auto it = n.grow.find(r.note.id); it != n.grow.end()) {
            const float g = it->second.at(now, kGrowMs, moving);
            e.h += g;
            add += g;
        }
    }
    n.content_h = n.base_content_h + add;
}

void LauncherWindow::notes_layout(float avail_h) {
    NotesState& n = nt_;
    n.tabs_h = std::round(s(48.f));
    // As tall as a full result list, whatever is in it: the window does not jump while typing or changing the tab.
    float view = static_cast<float>(std::max(1, style_.max_rows)) * row_h_ + 2.f * section_h_;
    if (avail_h > 0) view = std::min(view, avail_h - input_h_ - 1.f - n.tabs_h - 2.f * pad_ - footer_h_);
    n.view_h = std::max(view, 3.f * row_h_);
    const float max_scroll = std::max(0.f, n.content_h - n.view_h);
    if (n.scroll.to > max_scroll) n.scroll.go(max_scroll, now_ms(), kScrollMs, motion() && visible() && !n.still);
    panel_h_ = input_h_ + 1.f + n.tabs_h + 2.f * pad_ + n.view_h + footer_h_;
}

void LauncherWindow::notes_scroll_to(float y) {
    nt_.scroll.go(std::clamp(y, 0.f, std::max(0.f, nt_.content_h - nt_.view_h)), now_ms(), kScrollMs, motion());
}

void LauncherWindow::notes_select(size_t index, bool scroll) {
    NotesState& n = nt_;
    if (n.rows.empty()) return;
    n.selected = std::min(index, n.rows.size() - 1);
    const Note* sel = selected_note();
    n.selected_id = sel ? sel->id : 0;
    if (scroll && n.selected < n.row_entry.size()) {
        // Where it will be once it is open and the one before it is closed.
        const size_t ei = n.row_entry[n.selected];
        const LauncherEntry& e = n.base_entries[ei];
        const float open = note_open_height(n.rows[n.selected]), fade = ei + 1 < n.base_entries.size() ? 20.f : 0.f;
        const float top = ei > 0 && n.base_entries[ei - 1].section >= 0 ? n.base_entries[ei - 1].y : e.y;
        float target = n.scroll.to;
        if (e.y + e.h + open > target + n.view_h - fade) target = e.y + e.h + open - n.view_h + fade;
        if (top < target) target = top;
        n.content_h = n.base_content_h + open;
        if (target != n.scroll.to) notes_scroll_to(target);
    }
    render();
}

void LauncherWindow::notes_set_tab(NoteTab tab) {
    if (nt_.editing) notes_commit_edit(true);
    if (mode_ == Mode::Actions) close_actions();
    nt_.tab = tab;
    nt_.filter = NoteFilter::None;
    nt_.selected = 0;
    nt_.selected_id = 0;
    nt_.scroll = Motion{};
    nt_.still = true;
    nt_.tab_at = now_ms();
    notes_build(!edit_.text().empty());
    layout();
    if (visible()) place_window();
    render();
}

void LauncherWindow::notes_set_filter(NoteFilter filter) {
    nt_.filter = nt_.filter == filter ? NoteFilter::None : filter;
    nt_.selected = 0;
    nt_.selected_id = 0;
    nt_.scroll = Motion{};
    nt_.still = true;
    notes_refresh();
}

// ---------------------------------------------------------------------------------------------
// Typing

void LauncherWindow::notes_text_changed() {
    if (edit_.text().empty()) nt_.body.clear();
    restart_caret();
    nt_.scroll = Motion{};
    notes_build(true);
    layout();
    render();
}

// Several lines: the first one is the note, the rest goes below it.
void LauncherWindow::notes_paste(LineEdit& edit) {
    std::wstring clip = read_clipboard_text(hwnd_);
    std::erase(clip, L'\r');
    const std::wstring_view all = trim(std::wstring_view(clip));
    const size_t end = all.find(L'\n');
    if (end == std::wstring_view::npos) {
        edit.insert(all);
        return;
    }
    if (&edit != &edit_) {  // a note's own line stays one line
        std::wstring one(all);
        std::replace(one.begin(), one.end(), L'\n', L' ');
        edit.insert(one);
        return;
    }
    edit.insert(trim(all.substr(0, end)));
    nt_.body = std::wstring(all.substr(end + 1));
}

void LauncherWindow::search_notes(std::wstring text) {
    if (!notes_page_) return;
    notes_keep_draft();
    edit_.set_text(std::move(text));
    notes_text_changed();
}

void LauncherWindow::edit_note(uint64_t id) {
    if (!notes_page_) return;
    if (mode_ == Mode::Actions) close_actions();
    nt_.selected_id = id;
    nt_.editing = 0;
    notes_build();
    const Note* note = selected_note();
    if (!note || note->id != id || note->state == NoteState::Done) return;
    const std::wstring words = note_words(*note, nt_.now);
    nt_.editing = id;
    nt_.edit.set_text(words);
    // The caret at the end of the text itself, before its day and marks.
    const size_t at = words.find(note->text);
    if (at != std::wstring::npos) nt_.edit.set_caret(at + note->text.size());
    nt_.edit_scroll = 0;
    nt_.edit_draft = read_note(words, nt_.now, nt_.view.projects, note->info);
    notes_build();
    layout();
    restart_caret();
    notes_select(nt_.selected);
}

void LauncherWindow::notes_commit_edit(bool keep) {
    const uint64_t id = std::exchange(nt_.editing, 0);
    if (!id) return;
    const Note* found = nullptr;
    for (const Note& note : nt_.view.notes)
        if (note.id == id) found = &note;
    const NoteDraft d = found ? read_note(nt_.edit.text(), local_now(), nt_.view.projects, found->info) : NoteDraft{};
    // Unchanged text is no change, also when it reads differently now ("cuma raporu" of a note without a day).
    const bool same = !found || nt_.edit.text() == note_words(*found, nt_.now);
    if (keep && found && !same && !d.text.empty()) {
        Note changed = *found;
        changed.text = d.text;
        changed.tag = d.tag;
        if (!changed.info) {
            changed.due = d.due;
            changed.time = d.time;
            changed.priority = d.priority;
        }
        if (!(changed == *found) && cb_.note_edited) {
            cb_.note_edited(changed);  // answers with set_notes()
            return;
        }
    }
    notes_refresh();
}

void LauncherWindow::notes_activate(bool stay) {
    NotesState& n = nt_;
    if (n.editing) {
        notes_commit_edit(true);
        return;
    }
    if (n.selected >= n.rows.size()) return;
    const NoteRow row = n.rows[n.selected];
    if (row.kind == NoteRow::Kind::Card && n.card) {
        const NoteCard card = *n.card;
        if (card.draft.text.empty()) {
            flash(loc(L"First write what there is to do", L"Önce ne yapılacağını yaz"), false);
            return;
        }
        const std::wstring body = std::exchange(n.body, {});
        edit_.clear();
        input_scroll_ = 0;
        n.scroll = Motion{};
        if (cb_.note_add) cb_.note_add(card.draft, card.info, body, stay, true);  // answers with set_notes() and glow_note()
        return;
    }
    if (row.kind != NoteRow::Kind::Note || row.held) return;
    if (row.note.info) {
        if (cb_.note_action) cb_.note_action(row.note.id, L"note-copy");
    } else if (row.note.state == NoteState::Done) {
        if (cb_.note_action) cb_.note_action(row.note.id, L"note-done");
    } else {
        edit_note(row.note.id);
    }
}

bool LauncherWindow::notes_char(wchar_t ch) {
    if (nt_.editing) {
        if (nt_.edit.insert(std::wstring_view(&ch, 1))) {
            const Note* note = selected_note();
            nt_.edit_draft = read_note(nt_.edit.text(), nt_.now, nt_.view.projects, note && note->info);
            restart_caret();
            render();
        }
        return true;
    }
    const Note* note = selected_note();
    if (ch == L' ' && edit_.text().empty()) {  // Space on a task: done, or open again
        if (note && !note->info && !key_repeat_ && cb_.note_action) cb_.note_action(note->id, L"note-done");
        return true;
    }
    if (edit_.insert(std::wstring_view(&ch, 1))) notes_text_changed();
    return true;
}

bool LauncherWindow::notes_key(WPARAM vk, bool alt, bool ctrl, bool shift) {
    NotesState& n = nt_;
    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) return false;
    if (n.dragging) {  // Esc lets go of the note where it was
        if (vk == VK_ESCAPE) {
            n.dragging = false;
            n.press = 0;
            ReleaseCapture();
            notes_refresh();
        }
        return true;
    }
    if (alt && vk == VK_F4) {
        hide();
        return true;
    }
    if (n.editing) {
        if (vk == VK_RETURN || vk == VK_ESCAPE) {
            notes_commit_edit(vk == VK_RETURN);
            return true;
        }
        if (vk == VK_UP || vk == VK_DOWN || vk == VK_TAB) {
            notes_commit_edit(true);  // and the key does what it does in the list
        } else {
            bool changed = false;
            if (ctrl && vk == 'V') notes_paste(n.edit), changed = true;
            else field_key(hwnd_, n.edit, vk, ctrl, shift, &changed);
            if (changed) {
                const Note* note = selected_note();
                n.edit_draft = read_note(n.edit.text(), n.now, n.view.projects, note && note->info);
            }
            restart_caret();
            render();
            return true;
        }
    }

    const Note* sel = selected_note();
    const uint64_t id = sel ? sel->id : 0;
    const bool open_task = sel && !sel->info && sel->state != NoteState::Done, empty = edit_.text().empty();
    auto act = [&](const wchar_t* action) {
        if (id && cb_.note_action) cb_.note_action(id, action);
        return true;
    };
    auto move = [&](int delta, bool wrap) {  // over the rows that can be selected
        std::vector<size_t> rows;
        size_t at = 0;
        for (size_t i = 0; i < n.rows.size(); ++i)
            if (n.rows[i].kind == NoteRow::Kind::Note || n.rows[i].kind == NoteRow::Kind::Card) {
                if (i == n.selected) at = rows.size();
                rows.push_back(i);
            }
        if (rows.empty()) return;
        const int count = static_cast<int>(rows.size());
        int next = static_cast<int>(at) + delta;
        next = wrap ? (next + count) % count : std::clamp(next, 0, count - 1);
        notes_select(rows[static_cast<size_t>(next)]);
    };

    if (key_repeat_ && (alt || (vk == VK_DELETE && empty))) return true;
    if (alt) {
        if (vk == 'E' && id && (open_task || sel->info)) edit_note(id);
        else if (vk == 'S' && open_task) act(L"note-next");
        else if (vk == 'P' && open_task) act(L"note-priority");
        else if (vk == 'D' && open_task) act(L"note-day");
        return vk != VK_SPACE;  // Alt+Space stays with Windows and the hotkey
    }
    if (ctrl) {
        if (vk != VK_OEM_COMMA && (MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_CHAR) & 0xFFFF) == L',') vk = VK_OEM_COMMA;
        switch (vk) {
            case 'K':
                if (sel) reopen_actions(item_of(*sel));
                return true;
            case 'N':
                if (n.card && !n.card->draft.text.empty()) {
                    n.selected = 0;  // the card, also when a note with this text is selected
                    notes_activate(false);
                }
                return true;
            case 'Z':
                if (cb_.note_undo) cb_.note_undo();
                return true;
            case 'O': return act(L"note-file");
            case 'P':
                if (n.tab == NoteTab::Tasks) {  // late, priority, all
                    if (n.filter == NoteFilter::None && n.late) notes_set_filter(NoteFilter::Late);
                    else if (n.filter != NoteFilter::Priority && n.priority) notes_set_filter(NoteFilter::Priority);
                    else if (n.filter != NoteFilter::None) notes_set_filter(n.filter);
                }
                return true;
            case 'V':
                notes_paste(edit_);
                notes_text_changed();
                return true;
            case 'C':
                if (!edit_.has_selection()) return act(sel && sel->state == NoteState::Done && !sel->info ? L"note-copy-week" : L"note-copy");
                break;
            case 'J': move(1, true); return true;
            case VK_OEM_COMMA:
                if (cb_.open_settings) cb_.open_settings();
                return true;
            case VK_TAB:
                break;
            case VK_UP:
            case VK_DOWN: {  // one place up or down in its own part of the list
                if (!sel || (sel->state == NoteState::Done && !sel->info) || !cb_.note_dropped) return true;
                const size_t other = vk == VK_UP ? n.selected - 1 : n.selected + 1;
                if ((vk == VK_UP && n.selected == 0) || other >= n.rows.size()) return true;
                const NoteRow &from = n.rows[n.selected], &to = n.rows[other];
                if (to.kind != NoteRow::Kind::Note || to.held || to.group != from.group) return true;
                cb_.note_dropped(from.note.id, to.note.id, vk == VK_DOWN, false);
                return true;
            }
            case VK_HOME: move(-static_cast<int>(n.rows.size()), false); return true;
            case VK_END: move(static_cast<int>(n.rows.size()), false); return true;
            default: break;
        }
    }
    switch (vk) {
        case VK_ESCAPE:
            if (!empty) {
                edit_.clear();
                input_scroll_ = 0;
                n.body.clear();
                notes_refresh();
                restart_caret();
            } else if (n.filter != NoteFilter::None) {
                notes_set_filter(n.filter);
            } else {
                leave_notes();
            }
            return true;
        case VK_TAB: {
            const int step = shift ? 2 : 1;
            notes_set_tab(static_cast<NoteTab>((static_cast<int>(n.tab) + step) % 3));
            return true;
        }
        case VK_RETURN:
            if (ctrl && id) return act(L"note-line");  // "serial_port.cpp:214" in the note
            notes_activate(shift);
            return true;
        case VK_UP: move(-1, true); return true;
        case VK_DOWN: move(1, true); return true;
        case VK_PRIOR: move(-7, false); return true;
        case VK_NEXT: move(7, false); return true;
        case VK_F2:
            if (id && (open_task || sel->info)) edit_note(id);
            return true;
        case VK_F1:
            if (!ctrl && !shift) enter_help();
            return true;
        case VK_DELETE:
            if (empty && id) return act(L"note-delete");
            break;
        case VK_RIGHT:
            if (empty && sel && !shift) {
                reopen_actions(item_of(*sel));
                return true;
            }
            break;
        default: break;
    }
    bool changed = false;
    if (!field_key(hwnd_, edit_, vk, ctrl, shift, &changed)) return ctrl;
    if (changed) notes_text_changed();
    restart_caret();
    render();
    return true;
}

// ---------------------------------------------------------------------------------------------
// Mouse

const LauncherWindow::NoteHit* LauncherWindow::note_hit_at(float x, float y) const {
    const NoteHit* hit = nullptr;  // the most specific part wins: the parts of a row are recorded after it
    for (const auto& h : nt_.hits)
        if (inside(h.rect, x, y)) hit = &h;
    return hit;
}

void LauncherWindow::notes_hover() {
    NotesState& n = nt_;
    if (!n.mouse_in) return;
    int hover = -1;
    for (const auto& h : n.hits)
        if (h.part == NoteHit::Part::Row && inside(h.rect, n.mouse_x, n.mouse_y)) hover = static_cast<int>(h.index);
    n.hover = hover;
    const NoteHit* hit = note_hit_at(n.mouse_x, n.mouse_y);
    n.hover_part = hit ? std::optional<NoteHit>(*hit) : std::nullopt;
    n.hand = hit && hit->part != NoteHit::Part::Row;
}

void LauncherWindow::notes_mouse_move(int x_px, int y_px) {
    NotesState& n = nt_;
    n.mouse_in = true;
    n.mouse_x = static_cast<float>(x_px) * 96.f / dpi_;
    n.mouse_y = static_cast<float>(y_px) * 96.f / dpi_;
    if (n.press && !n.dragging && std::abs(n.mouse_y - n.press_y) > kDragStart && !n.editing) {
        n.dragging = true;
        n.drop = 0;
        n.shift.clear();
        for (size_t i = 0; i < n.rows.size(); ++i)
            if (n.rows[i].kind == NoteRow::Kind::Note && n.rows[i].note.id == n.press) n.selected = i, n.selected_id = n.press;
        bool unused = false;
        notes_apply_grow(now_ms(), &unused);
    }
    if (n.dragging) {
        render();  // finds the place under it
        return;
    }
    const int hover0 = n.hover;
    const auto part0 = n.hover_part;
    notes_hover();
    const bool same = part0.has_value() == n.hover_part.has_value() && (!part0 || (part0->part == n.hover_part->part && part0->index == n.hover_part->index));
    if (hover0 != n.hover || !same) render();
}

void LauncherWindow::notes_press(int x_px, int y_px) {
    NotesState& n = nt_;
    const float x = static_cast<float>(x_px) * 96.f / dpi_, y = static_cast<float>(y_px) * 96.f / dpi_;
    n.press = 0;
    const NoteHit* hit = note_hit_at(x, y);
    if (!hit || hit->part != NoteHit::Part::Row || hit->index >= n.rows.size()) return;
    const NoteRow& r = n.rows[hit->index];
    if (r.kind != NoteRow::Kind::Note || r.held || n.editing || n.tab == NoteTab::Done) return;
    n.press = r.note.id;
    n.press_y = y;
    n.grab = y - hit->rect.top;
    SetCapture(hwnd_);
}

void LauncherWindow::notes_release(int x_px, int y_px) {
    NotesState& n = nt_;
    const uint64_t pressed = std::exchange(n.press, 0);
    const bool dragged = std::exchange(n.dragging, false);  // before the capture goes: losing it ends a drag
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (dragged) {
        const uint64_t drop = std::exchange(n.drop, 0);
        if (drop && drop != pressed && cb_.note_dropped) cb_.note_dropped(pressed, drop, n.drop_after, true);
        else notes_refresh();
        return;
    }
    const float x = static_cast<float>(x_px) * 96.f / dpi_, y = static_cast<float>(y_px) * 96.f / dpi_;
    const NoteHit* found = note_hit_at(x, y);
    if (!found) return;
    const NoteHit hit = *found;
    using P = NoteHit::Part;
    if (hit.part == P::Back) {
        leave_notes();
        return;
    }
    if (hit.part == P::Tab) {
        notes_set_tab(static_cast<NoteTab>(hit.index));
        return;
    }
    if (hit.part == P::Filter) {
        notes_set_filter(static_cast<NoteFilter>(hit.index));
        return;
    }
    if (hit.index >= n.rows.size()) return;
    const uint64_t id = n.rows[hit.index].kind == NoteRow::Kind::Note ? n.rows[hit.index].note.id : 0;
    if (n.editing) {
        if (id == n.editing) return;
        notes_commit_edit(true);  // the list may have changed: the note is looked up again
    }
    size_t index = hit.index;
    if (id) {
        index = n.rows.size();
        for (size_t i = 0; i < n.rows.size(); ++i)
            if (n.rows[i].kind == NoteRow::Kind::Note && n.rows[i].note.id == id) index = i;
        if (index == n.rows.size()) return;
    }
    if (hit.part == P::Mark || hit.part == P::Copy) {  // the selection stays where it is
        if (cb_.note_action) cb_.note_action(id, hit.part == P::Mark ? L"note-done" : L"note-copy");
        return;
    }
    const bool twice = index == n.selected;
    if (!twice) notes_select(index);
    if (hit.part == P::Flag || hit.part == P::Day) {
        if (cb_.note_action) cb_.note_action(id, hit.part == P::Flag ? L"note-priority" : L"note-day");
    } else if (hit.part == P::More) {
        if (const Note* note = selected_note()) reopen_actions(item_of(*note));
    } else if (twice || n.rows[index].kind == NoteRow::Kind::Card) {
        notes_activate(false);
    }
}

void LauncherWindow::notes_wheel(int delta) {
    notes_scroll_to(nt_.scroll.to - static_cast<float>(delta) / WHEEL_DELTA * row_h_ * 1.5f);
    render();
}

// ---------------------------------------------------------------------------------------------
// Footer

void LauncherWindow::notes_footer() {
    using Do = FooterHint::Do;
    const NotesState& n = nt_;
    footer_ = Footer{};
    footer_.all = true;
    auto key = [&](const wchar_t* keys, std::wstring label, WPARAM vk, bool ctrl = false, bool alt = false) {
        FooterHint h{keys, std::move(label), Do::Key};
        h.vk = vk;
        h.ctrl = ctrl;
        h.alt = alt;
        footer_.hints.push_back(std::move(h));
    };
    if (n.editing) {
        footer_.left = loc(L"Change the day, the time or ! in the same line", L"Günü, saati ya da ! işaretini aynı satırda değiştir");
        footer_.hints = {{L"Enter", loc(L"Save", L"Kaydet"), Do::Activate}, {L"Esc", loc(L"Cancel", L"Vazgeç"), Do::Back}};
        return;
    }
    if (!n.view.error.empty()) footer_.left = n.view.error;
    const NoteRow* row = n.selected < n.rows.size() ? &n.rows[n.selected] : nullptr;
    if (row && row->kind == NoteRow::Kind::Card && n.card) {
        if (footer_.left.empty()) footer_.left = n.card->info ? loc(L"Added to your notes", L"Bilgi notlarına eklenir") : loc(L"Added to your tasks", L"Yapılacaklara eklenir");
        footer_.hints = {{L"Enter", loc(L"Add", L"Ekle"), Do::Activate}};
        return;
    }
    const Note* note = selected_note();
    if (!note) {
        if (footer_.left.empty())
            footer_.left = n.tab == NoteTab::Info ? loc(L"Type to add a note", L"Yeni bilgi notu için yaz") : loc(L"Type to add a task", L"Yeni iş için yaz");
        footer_.hints = {{L"Esc", loc(L"Back", L"Geri"), Do::Back}};
        return;
    }
    const FooterHint more{L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions};
    if (note->info) {
        if (footer_.left.empty()) footer_.left = loc(L"Note", L"Bilgi notu");
        footer_.hints = {{L"Enter", loc(L"Copy", L"Kopyala"), Do::Activate}};
        key(L"Alt+E", loc(L"Edit", L"Düzenle"), 'E', false, true);
        footer_.hints.push_back(more);
    } else if (note->state == NoteState::Done) {
        if (footer_.left.empty()) footer_.left = note_state_name(NoteState::Done);
        footer_.hints = {{L"Space", loc(L"Reopen", L"Geri aç"), Do::Activate}};
        key(L"Ctrl+C", weekday(n.now.day) == 0 ? loc(L"Copy last week", L"Geçen haftayı kopyala") : loc(L"Copy this week", L"Bu haftayı kopyala"), 'C', true);
    } else {
        if (footer_.left.empty()) footer_.left = note_state_name(note->state);
        footer_.hints = {{L"Enter", loc(L"Edit", L"Düzenle"), Do::Activate}};
        key(L"Space", loc(L"Done", L"Bitti"), VK_SPACE);
        footer_.hints.push_back(more);
        const NoteState next = note->state == NoteState::Todo ? NoteState::Doing : note->state == NoteState::Doing ? NoteState::Waiting : NoteState::Todo;
        footer_.hints.push_back({L"Alt+S", note_state_name(next), Do::Quick, L'S'});
        footer_.hints.push_back({L"Alt+P", note->priority ? loc(L"No priority", L"Önceliği kaldır") : loc(L"Priority", L"Öncelikli"), Do::Quick, L'P'});
        footer_.hints.push_back({L"Alt+D", loc(L"Day", L"Tarih"), Do::Quick, L'D'});
    }
}

// ---------------------------------------------------------------------------------------------
// Drawing

// What was understood, as small labels: "Yarın, Salı 14:30", "Öncelikli", "SensorUI". Returns the right edge.
float LauncherWindow::draw_note_chips(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const NoteDraft& d, size_t body_lines, float x, float right,
                                      float top) {
    IDWriteFactory* dw = renderer_.dwrite();
    const float h = std::round(s(22.f));
    auto chip = [&](wchar_t glyph, const std::wstring& text, D2D1_COLOR_F color) {
        const float room = right - x - 32.f;
        if (room < 24.f) return;
        auto tl = layout_of(dw, text, fmt_kind_.Get(), room);
        const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
        const float w = 6.f + 14.f + 5.f + std::min(m.widthIncludingTrailingWhitespace, room) + 7.f;
        brush->SetColor(pal_.fill);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, top, x + w, top + h), 5.f, 5.f), brush);
        art_.icon(dc, brush, glyph, x + 6.f, top + (h - 14.f) / 2.f, 14.f, color);
        brush->SetColor(color);
        if (tl) dc->DrawTextLayout(D2D1::Point2F(x + 25.f, top + (h - m.height) / 2.f), tl.Get(), brush);
        x += w + 6.f;
    };
    if (d.due != kNoDay) chip(d.time == kNoTime ? kMarkCalendar : kMarkClock, due_label_long(d.due, d.time, local_now()), pal_.accent_text);
    if (d.priority) chip(kMarkFlag, loc(L"Priority", L"Öncelikli"), pal_.orange);
    if (!d.tag.empty()) chip(kMarkTag, d.tag, pal_.text);
    if (body_lines) chip(kMarkText, fmt(loc(L"+{} lines", L"+{} satır"), std::to_wstring(body_lines)), pal_.text);
    return x;
}

void LauncherWindow::draw_note_card(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const NoteCard& card, const std::wstring& body, float left, float right,
                                    float y, bool selected) {
    IDWriteFactory* dw = renderer_.dwrite();
    if (!dw || !fmt_pv_title_ || !fmt_kind_) return;
    const float h = std::round(s(80.f)), first = std::round(s(46.f)), text_x = left + 46.f;
    if (selected) {
        brush->SetColor(pal_.selection);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, y, right, y + h), 8.f, 8.f), brush);
    }
    Note note;
    note.info = card.info;
    note.priority = card.draft.priority;
    const float mid = y + first / 2.f + 1.f;
    art_.state(dc, brush, note, left + 22.f, mid, kMark, note_colors());

    float r = right - 10.f;
    auto kind = layout_of(dw, card.info ? loc(L"Note", L"Bilgi notu") : loc(L"Task", L"Yapılacak"), fmt_kind_.Get(), 200.f);
    const DWRITE_TEXT_METRICS km = metrics_of(kind.Get());
    if (kind) {
        brush->SetColor(pal_.text_tertiary);
        dc->DrawTextLayout(D2D1::Point2F(r - km.widthIncludingTrailingWhitespace, mid - km.height / 2.f), kind.Get(), brush);
        r -= km.widthIncludingTrailingWhitespace + 12.f;
    }
    const bool blank = card.draft.text.empty();
    const std::wstring title = !blank ? card.draft.text : card.info ? loc(L"What do you want to note?", L"Ne not edilecek?") : loc(L"What is there to do?", L"Ne yapılacak?");
    if (auto tl = layout_of(dw, title, fmt_pv_title_.Get(), r - text_x)) {
        if (blank) tl->SetFontWeight(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(title.size())});
        const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
        brush->SetColor(blank ? pal_.text_tertiary : pal_.text);
        dc->DrawTextLayout(D2D1::Point2F(text_x, std::round(mid - m.height / 2.f)), tl.Get(), brush);
    }
    if (draw_note_chips(dc, brush, card.draft, line_count(body), text_x, right - 10.f, y + first) > text_x) return;
    const std::wstring hint = card.info ? loc(L"Text without a box. Enter copies it later.", L"Kutusu olmayan bilgi. Sonra Enter ile kopyalanır.")
                                        : loc(L"A day, a time, ! or #project may be in it: tomorrow, friday 14:30, 15 january",
                                              L"Gün, saat, ! ya da #proje ekleyebilirsin: yarın, cuma 14:30, 15 ocak");
    if (auto tl = layout_of(dw, hint, fmt_kind_.Get(), right - 10.f - text_x)) {
        brush->SetColor(pal_.text_tertiary);
        dc->DrawTextLayout(D2D1::Point2F(text_x, y + first + (std::round(s(22.f)) - metrics_of(tl.Get()).height) / 2.f), tl.Get(), brush);
    }
}

void LauncherWindow::draw_note_row(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, size_t index, float y, float h, double now, bool* moving) {
    IDWriteFactory* dw = renderer_.dwrite();
    NotesState& n = nt_;
    const NoteRow& row = n.rows[index];
    const Note& note = row.note;
    const float left = margin_ + 8.f, right = margin_ + list_w_ - 8.f, text_x = left + 46.f, mid = y + row_h_ / 2.f;
    const bool selected = index == n.selected, task = !note.info, finished = task && note.state == NoteState::Done, wide = list_w_ > s(430.f);
    const bool hot = static_cast<int>(index) == n.hover && n.mouse_in && mode_ == Mode::Notes && !n.dragging;
    using P = NoteHit::Part;
    auto hovered = [&](P part) { return hot && n.hover_part && n.hover_part->part == part && n.hover_part->index == index; };
    n.hits.push_back({D2D1::RectF(left, y, right, y + h), P::Row, index});

    if (n.glow == note.id && n.glow) {  // just added or changed
        const double t = (now - n.glow_at) / kGlowMs;
        if (t < 1.0 && motion()) {
            const float a = t < 0.35 ? 1.f : static_cast<float>(1.0 - (t - 0.35) / 0.65);
            brush->SetColor(with_alpha(pal_.accent_tint, pal_.accent_tint.a * a));
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, y, right, y + h), 8.f, 8.f), brush);
            *moving = true;
        } else {
            n.glow = 0;
        }
    }
    if (hot && !selected) {
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, y, right, y + h), 8.f, 8.f), brush);
    }

    // The state: a click on it finishes the task or opens it again.
    float struck = row.held ? 1.f : 0.f;
    if (row.held && motion())
        if (const auto it = n.since.find(note.id); it != n.since.end()) {
            const double t = std::clamp((now - it->second) / kStrikeMs, 0.0, 1.0);
            struck = static_cast<float>(ease_out(t));
            if (t < 1.0) *moving = true;
        }
    art_.state(dc, brush, note, left + 22.f, mid, kMark, note_colors(), task && !finished && hovered(P::Mark), row.held ? struck : 1.f);
    if (task) n.hits.push_back({D2D1::RectF(left, y, left + 42.f, y + row_h_), P::Mark, index});

    if (n.editing == note.id) {  // the line is a text field, with what was understood below it
        const float fh = std::round(s(32.f));
        const D2D1_RECT_F box = D2D1::RectF(text_x - 8.f, mid - fh / 2.f, right - 8.f, mid + fh / 2.f);
        brush->SetColor(pal_.accent);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + .75f, box.top + .75f, box.right - .75f, box.bottom - .75f), 6.f, 6.f), brush, 1.5f);
        draw_line_edit(dc, brush, n.edit, &n.edit_scroll, fmt_title_.Get(), D2D1::RectF(text_x, box.top, box.right - 8.f, box.bottom), L"", true, &n.edit_draft.spans);
        const float top = y + row_h_ + 4.f;
        if (draw_note_chips(dc, brush, n.edit_draft, 0, text_x, right - 10.f, top) <= text_x)
            if (auto tl = layout_of(dw, note.info ? loc(L"Text and #project", L"Yalnız metin ve #proje") : loc(L"Without a day", L"Tarihsiz"), fmt_kind_.Get(), 300.f)) {
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(text_x, top + (std::round(s(22.f)) - metrics_of(tl.Get()).height) / 2.f), tl.Get(), brush);
            }
        return;
    }

    // Right side, from the right edge leftwards: day, project, priority; before them the buttons under the mouse.
    float r = right - 10.f;
    const std::wstring when = note_when(row);
    if (!when.empty() && (wide || (row.group == NoteGroup::Late && list_w_ > s(260.f))))
        if (auto tl = layout_of(dw, when, fmt_kind_.Get(), 200.f)) {
            const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
            r -= m.widthIncludingTrailingWhitespace;
            brush->SetColor(row.group == NoteGroup::Late && n.tab == NoteTab::Tasks ? pal_.red : pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(r, mid - m.height / 2.f), tl.Get(), brush);
            r -= 10.f;
        }
    if (wide && !note.tag.empty())
        r = draw_chip(dc, brush, note.tag, fmt_tag_.Get(), r, mid, with_alpha(pal_.text, dark_ ? 0.06f : 0.05f), pal_.text_secondary, 6.f, 4.f, s(150.f)) - 8.f;
    const bool tools = hot && wide && !finished;
    if (note.priority && task && !finished && !tools) {
        r -= 14.f;
        art_.icon(dc, brush, kMarkFlag, r, mid - 7.f, 14.f, pal_.orange);
        r -= 8.f;
    }
    if (tools) {
        const float b = std::round(s(28.f));
        auto button = [&](P part, wchar_t glyph, bool on = false) {
            r -= b;
            const D2D1_RECT_F box = D2D1::RectF(r, mid - b / 2.f, r + b, mid + b / 2.f);
            if (hovered(part)) {
                brush->SetColor(pal_.fill);
                dc->FillRoundedRectangle(D2D1::RoundedRect(box, 6.f, 6.f), brush);
            }
            art_.icon(dc, brush, glyph, r + (b - 16.f) / 2.f, mid - 8.f, 16.f, on ? pal_.orange : hovered(part) ? pal_.text : pal_.text_secondary);
            n.hits.push_back({box, part, index});
            r -= 2.f;
        };
        button(P::More, kMarkMore);
        if (task) {
            button(P::Day, kMarkCalendar);
            button(P::Flag, kMarkFlag, note.priority);
        } else {
            button(P::Copy, kMarkCopy);
        }
        r -= 4.f;
    }

    // The text, and beside it a hint of its further lines while it is closed.
    const size_t lines = line_count(note.body);
    const float avail = std::max(10.f, r - 4.f - text_x);
    const NoteLayout open = h > row_h_ + 1.f ? note_layout(row) : NoteLayout{};
    if (selected && open.title) {  // its whole text, the first line where the one line was
        const float line = open.title_extra / static_cast<float>(std::max<UINT32>(1, std::min(metrics_of(open.title.Get()).lineCount, kTitleLines) - 1));
        dc->PushAxisAlignedClip(D2D1::RectF(left, y, right, std::min(y + h, y + row_h_ + open.title_extra)), D2D1_ANTIALIAS_MODE_ALIASED);
        brush->SetColor(finished ? pal_.text_secondary : pal_.text);
        dc->DrawTextLayout(D2D1::Point2F(text_x, std::round(mid - line / 2.f)), open.title.Get(), brush);
        dc->PopAxisAlignedClip();
    } else if (auto tl = layout_of(dw, note.text, fmt_title_.Get(), avail)) {
        if (note.priority && !finished) tl->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(note.text.size())});
        const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
        const float w = std::min(m.widthIncludingTrailingWhitespace, avail), ty = std::round(mid - m.height / 2.f);
        brush->SetColor(finished ? pal_.text_secondary : pal_.text);
        dc->DrawTextLayout(D2D1::Point2F(text_x, ty), tl.Get(), brush);
        if (struck > 0.f) dc->FillRectangle(D2D1::RectF(text_x, std::round(mid) + 0.f, text_x + w * struck, std::round(mid) + 1.f), brush);
        const float after = text_x + w + 8.f;
        if (lines && !selected) {
            if (note.info && r - after > 40.f) {
                if (auto sub = layout_of(dw, first_line(note.body), fmt_kind_.Get(), r - 4.f - after)) {
                    brush->SetColor(pal_.text_path);
                    dc->DrawTextLayout(D2D1::Point2F(after, ty + baseline_of(tl.Get()) - baseline_of(sub.Get())), sub.Get(), brush);
                }
            } else if (r - after > 16.f) {
                art_.icon(dc, brush, kMarkText, after, mid - 7.f, 14.f, pal_.text_tertiary);
            }
        }
    }
    // Its further lines, as far as the row is open.
    if (open.body) {
        const float lh = std::round(s(20.f)), top = y + row_h_ - 2.f + (selected ? open.title_extra : 0.f), end = top + lh * static_cast<float>(kOpenLines);
        if (y + h > top) {
            dc->PushAxisAlignedClip(D2D1::RectF(left, top - 2.f, right, std::min(y + h, open.more ? end : y + h)), D2D1_ANTIALIAS_MODE_ALIASED);
            brush->SetColor(pal_.text_secondary);
            dc->DrawTextLayout(D2D1::Point2F(text_x, top), open.body.Get(), brush);
            dc->PopAxisAlignedClip();
        }
        if (open.more && y + h > end + lh)
            if (auto tl = layout_of(dw, open.more == 1 ? std::wstring(loc(L"1 more line", L"1 satır daha")) : fmt(loc(L"{} more lines", L"{} satır daha"), std::to_wstring(open.more)),
                                    fmt_kind_.Get(), right - 12.f - text_x)) {
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(text_x, end + (lh - metrics_of(tl.Get()).height) / 2.f), tl.Get(), brush);
            }
    }
}

void LauncherWindow::draw_notes(ID2D1DeviceContext* dc, float top, float bottom, double now, bool* moving) {
    IDWriteFactory* dw = renderer_.dwrite();
    ComPtr<ID2D1SolidColorBrush> brush;
    dc->CreateSolidColorBrush(pal_.text, &brush);
    if (!dw || !brush || !fmt_title_ || !fmt_kind_) return;
    NotesState& n = nt_;
    using P = NoteHit::Part;
    n.hits.clear();
    const bool anim = motion();
    const float x0 = margin_, full = panel_w_;
    n.hits.push_back({D2D1::RectF(x0 + 10.f, margin_ + 8.f, x0 + 46.f, margin_ + input_h_ - 8.f), P::Back, 0});
    auto hovered = [&](P part, size_t index) { return n.mouse_in && mode_ == Mode::Notes && n.hover_part && n.hover_part->part == part && n.hover_part->index == index; };

    // The page, and a tab, slide in 12 DIP from the right.
    auto slide = [&](double from) {
        const double t = anim ? std::clamp((now - from) / kOpenMs, 0.0, 1.0) : 1.0;
        if (t < 1.0) *moving = true;
        return static_cast<float>(ease_out(t));
    };
    auto push = [&](float k) {
        if (k >= 1.f) return;
        dc->SetTransform(D2D1::Matrix3x2F::Translation(12.f * (1.f - k), 0.f));
        dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), k), nullptr);
    };
    auto pop = [&](float k) {
        if (k >= 1.f) return;
        dc->PopLayer();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
    };
    const float page_k = slide(n.opened_at);
    push(page_k);

    // ---- tabs, and at the right what needs attention
    const float mid = top + n.tabs_h / 2.f - 0.5f, seg_h = std::round(s(30.f));
    {
        const std::wstring names[3] = {loc(L"Tasks", L"Yapılacak"), loc(L"Notes", L"Bilgi notları"), loc(L"Done", L"Bitti")};
        float x = x0 + 14.f, widths[3] = {}, lefts[3] = {};
        ComPtr<IDWriteTextLayout> labels[3], counts[3];
        for (size_t i = 0; i < 3; ++i) {
            labels[i] = layout_of(dw, names[i], fmt_subtitle_.Get(), 300.f);
            if (n.tab_counts[i]) counts[i] = layout_of(dw, std::to_wstring(n.tab_counts[i]), fmt_tag_.Get(), 100.f);
            lefts[i] = x;
            widths[i] = std::ceil(12.f + text_width(labels[i].Get()) + (counts[i] ? 6.f + text_width(counts[i].Get()) : 0.f) + 12.f);
            x += widths[i];
        }
        const D2D1_RECT_F box = D2D1::RectF(x0 + 12.f, mid - seg_h / 2.f, x + 2.f, mid + seg_h / 2.f);
        brush->SetColor(pal_.fill);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, 8.f, 8.f), brush.Get());
        const size_t at = static_cast<size_t>(n.tab);
        const bool first = n.tab_w.to == 0.f;
        n.tab_x.go(lefts[at], now, kPillMs, anim && !first);
        n.tab_w.go(widths[at], now, kPillMs, anim && !first);
        const float px_ = n.tab_x.at(now, kPillMs, moving), pw = n.tab_w.at(now, kPillMs, moving);
        const D2D1_RECT_F pill = D2D1::RectF(px_, box.top + 2.f, px_ + pw, box.bottom - 2.f);
        if (!dark_) {
            brush->SetColor(D2D1::ColorF(0, 0, 0, 0.06f));
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pill.left, pill.top + 1.f, pill.right, pill.bottom + 1.f), 6.f, 6.f), brush.Get());
        }
        brush->SetColor(dark_ ? with_alpha(rgb(0xFFFFFF), 0.13f) : rgb(0xFFFFFF));
        dc->FillRoundedRectangle(D2D1::RoundedRect(pill, 6.f, 6.f), brush.Get());
        for (size_t i = 0; i < 3; ++i) {
            const DWRITE_TEXT_METRICS m = metrics_of(labels[i].Get());
            brush->SetColor(i == at || hovered(P::Tab, i) ? pal_.text : pal_.text_secondary);
            if (labels[i]) dc->DrawTextLayout(D2D1::Point2F(lefts[i] + 12.f, mid - m.height / 2.f), labels[i].Get(), brush.Get());
            if (counts[i]) {
                brush->SetColor(pal_.text_tertiary);
                dc->DrawTextLayout(D2D1::Point2F(lefts[i] + 18.f + m.widthIncludingTrailingWhitespace, mid - metrics_of(counts[i].Get()).height / 2.f), counts[i].Get(),
                                   brush.Get());
            }
            n.hits.push_back({D2D1::RectF(lefts[i], box.top, lefts[i] + widths[i], box.bottom), P::Tab, i});
        }
        float r = x0 + full - 12.f;
        auto filter = [&](NoteFilter which, size_t count, const wchar_t* one, wchar_t glyph, D2D1_COLOR_F color) {
            if (!count || n.tab != NoteTab::Tasks) return;
            auto tl = layout_of(dw, std::to_wstring(count) + L" " + one, fmt_kind_.Get(), 200.f);
            const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
            const float w = 9.f + 16.f + 5.f + m.widthIncludingTrailingWhitespace + 9.f, h = std::round(s(28.f));
            if (r - w < box.right + 8.f) return;
            const D2D1_RECT_F b = D2D1::RectF(r - w, mid - h / 2.f, r, mid + h / 2.f);
            const bool on = n.filter == which;
            if (on || hovered(P::Filter, static_cast<size_t>(which))) {
                brush->SetColor(on ? pal_.selection : pal_.hover);
                dc->FillRoundedRectangle(D2D1::RoundedRect(b, 7.f, 7.f), brush.Get());
            }
            art_.icon(dc, brush.Get(), glyph, b.left + 9.f, mid - 7.f, 14.f, color);
            brush->SetColor(color);
            if (tl) dc->DrawTextLayout(D2D1::Point2F(b.left + 29.f, mid - m.height / 2.f), tl.Get(), brush.Get());
            n.hits.push_back({b, P::Filter, static_cast<size_t>(which)});
            r = b.left - 4.f;
        };
        filter(NoteFilter::Priority, n.priority, loc(L"priority", L"öncelikli"), kMarkFlag, pal_.orange);
        filter(NoteFilter::Late, n.late, loc(L"late", L"geç kaldı"), kMarkClock, pal_.red);
        brush->SetColor(pal_.divider);
        dc->FillRectangle(D2D1::RectF(x0 + 1.f, top + n.tabs_h - 1.f, x0 + full - 1.f, top + n.tabs_h), brush.Get());
    }

    // ---- list
    const float list_top = top + n.tabs_h + pad_, list_bottom = std::min(list_top + n.view_h, bottom - pad_);
    notes_apply_grow(now, moving);
    // The action pane may have made the view taller: at the end of the list the rows still stay where they were.
    const float max_scroll = std::max({0.f, n.content_h - n.view_h, mode_ == Mode::Actions ? n.scroll.to : 0.f});
    if (n.dragging) {  // near an edge the list scrolls on
        const float up = list_top + 24.f - n.mouse_y, down = n.mouse_y - (list_bottom - 24.f);
        const float step = up > 0 ? -std::min(up, 24.f) * 0.35f : down > 0 ? std::min(down, 24.f) * 0.35f : 0.f;
        if (step != 0.f && std::clamp(n.scroll.to + step, 0.f, max_scroll) != n.scroll.to) {
            n.scroll.go(std::clamp(n.scroll.to + step, 0.f, max_scroll), now, 0, false);
            *moving = true;
        }
    }
    const float scroll = std::clamp(n.scroll.at(now, kScrollMs, moving), 0.f, max_scroll);
    const float tab_k = slide(n.tab_at);
    push(tab_k);
    dc->PushAxisAlignedClip(D2D1::RectF(x0, list_top, x0 + list_w_, list_bottom), D2D1_ANTIALIAS_MODE_ALIASED);

    auto offset_of = [&](uint64_t id) {
        const auto it = n.offset.find(id);
        return it == n.offset.end() ? 0.f : it->second.at(now, kMoveMs, moving);
    };
    const float left = x0 + 8.f, right = x0 + list_w_ - 8.f;
    // Where a dragged note would go: beside the row under its middle. The rows between make room for it there.
    size_t drag_row = n.rows.size();
    n.shift.resize(n.entries.size());
    if (n.dragging) {
        const float at = n.mouse_y - n.grab + row_h_ / 2.f - list_top + scroll;
        n.drop = 0;
        float best = 1e9f;
        size_t from = 0, to = 0;  // the places of the dragged row and of the gap, among the entries
        for (size_t k = 0; k < n.entries.size(); ++k) {
            const LauncherEntry& e = n.entries[k];
            if (e.hit < 0) continue;
            const NoteRow& r = n.rows[static_cast<size_t>(e.hit)];
            if (r.kind != NoteRow::Kind::Note || r.held) continue;
            if (r.note.id == n.press) drag_row = static_cast<size_t>(e.hit), from = k;
            const float d = std::abs(at - (e.y + e.h / 2.f));
            if (d >= best || (r.group == NoteGroup::Late && r.note.id != n.press)) continue;  // nothing can be put among what is late
            best = d;
            n.drop = r.note.id;
            n.drop_after = at > e.y + e.h / 2.f;
            to = n.drop_after ? k + 1 : k;
        }
        if (n.drop == n.press) n.drop = 0, to = from;
        for (size_t k = 0; k < n.entries.size(); ++k) {
            const float want = k > from && k < to ? -row_h_ : k < from && k >= to ? row_h_ : 0.f;
            if (n.shift[k].to != want) n.shift[k].go(want, now, kGrowMs, anim);
        }
    }

    if (n.selected < n.row_entry.size() && n.row_entry[n.selected] < n.entries.size() && !n.dragging) {
        const LauncherEntry& e = n.entries[n.row_entry[n.selected]];
        const NoteRow& r = n.rows[n.selected];
        if (r.kind == NoteRow::Kind::Note || r.kind == NoteRow::Kind::Card) {
            // The box glides from the note selected before; it stays on its note when the list changes around it.
            const float base = n.base_entries[n.row_entry[n.selected]].y;
            if (n.sel_id == r.note.id && base != n.sel.to) n.sel.valid = false;
            n.sel_id = r.note.id;
            const float gy = list_top + n.sel.at(n.selected, base, row_h_, anim && mode_ == Mode::Notes, now, moving) + (e.y - base) +
                             (r.kind == NoteRow::Kind::Note ? offset_of(r.note.id) : 0.f) - scroll;
            brush->SetColor(pal_.selection);
            const float bh = r.kind == NoteRow::Kind::Card ? std::round(s(80.f)) : e.h;
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, gy, right, gy + bh), 8.f, 8.f), brush.Get());
        }
    }
    const size_t chrome = n.hits.size();  // the tabs, the filters, the arrow
    for (size_t k = 0; k < n.entries.size(); ++k) {
        const LauncherEntry& e = n.entries[k];
        float ey = list_top + e.y - scroll + (n.dragging ? n.shift[k].at(now, kGrowMs, moving) : 0.f);
        if (e.section >= 0) {
            const uint64_t key = heading_key(n.headings[static_cast<size_t>(e.section)].title);
            ey += offset_of(key);
            n.last_y[key] = ey - list_top + scroll;
            if (ey + e.h <= list_top || ey >= list_bottom) continue;
            const ListSection& sec = n.headings[static_cast<size_t>(e.section)];
            const float base = ey + e.h - 6.f;
            if (auto tl = layout_of(dw, sec.title, fmt_kind_.Get(), list_w_ * 0.6f)) {
                brush->SetColor(e.section == n.late_heading ? pal_.red : pal_.text_secondary);
                dc->DrawTextLayout(D2D1::Point2F(x0 + 20.f, base - metrics_of(tl.Get()).height), tl.Get(), brush.Get());
            }
            if (!sec.note.empty() && list_w_ > s(300.f))
                if (auto tl = layout_of(dw, sec.note, fmt_kind_.Get(), list_w_ * 0.5f)) {
                    const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                    brush->SetColor(pal_.text_tertiary);
                    dc->DrawTextLayout(D2D1::Point2F(x0 + list_w_ - 18.f - m.widthIncludingTrailingWhitespace, base - m.height), tl.Get(), brush.Get());
                }
            continue;
        }
        const size_t index = static_cast<size_t>(e.hit);
        const NoteRow& r = n.rows[index];
        switch (r.kind) {
            case NoteRow::Kind::Note: {
                if (index == drag_row) break;  // drawn last, under the mouse
                const float y = ey + offset_of(r.note.id);
                n.last_y[r.note.id] = y - list_top + scroll;  // from here it glides when the list changes
                if (y + e.h <= list_top || y >= list_bottom) break;
                float a = 1.f;
                if (const auto it = n.since.find(r.note.id); it != n.since.end() && !r.held) {  // new in the list: fades in
                    const double t = std::clamp((now - it->second) / kFadeMs, 0.0, 1.0);
                    if (t < 1.0 && anim) a = static_cast<float>(t), *moving = true;
                    else n.since.erase(it);
                }
                if (a < 1.f)
                    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), a), nullptr);
                draw_note_row(dc, brush.Get(), index, y, e.h, now, moving);
                if (a < 1.f) dc->PopLayer();
                break;
            }
            case NoteRow::Kind::Card:
                if (n.card) draw_note_card(dc, brush.Get(), *n.card, n.body, left, right, ey, false);
                n.hits.push_back({D2D1::RectF(left, ey, right, ey + e.h - 4.f), P::Row, index});
                break;
            case NoteRow::Kind::Empty: {
                std::wstring title, text;
                if (!edit_.text().empty()) {
                    title = loc(L"Nothing found", L"Bulunamadı");
                } else if (n.tab == NoteTab::Info) {
                    title = loc(L"No notes yet", L"Bilgi notu yok");
                    text = loc(L"An address, a command, a setting: type it and it is added here.", L"Adres, komut, ayar: yazınca buraya eklenir.");
                } else if (n.tab == NoteTab::Done) {
                    title = loc(L"Nothing done yet", L"Biten iş yok");
                    text = loc(L"A finished task stays here under its day.", L"Bir işi bitirince burada gününe göre durur.");
                } else {
                    title = loc(L"All done", L"Hepsi bitti");
                    text = loc(L"Type to add a task.", L"Yeni iş için yazmaya başla.");
                }
                const float cx = x0 + list_w_ / 2.f, cy = ey + e.h / 2.f - 26.f;
                Note done;
                done.state = NoteState::Done;
                if (n.tab != NoteTab::Info) art_.state(dc, brush.Get(), done, cx, cy, s(34.f), note_colors());
                else art_.icon(dc, brush.Get(), kMarkNote, cx - s(15.f), cy - s(15.f), s(30.f), pal_.text_tertiary);
                auto centred = [&](const std::wstring& t, IDWriteTextFormat* f, float y, D2D1_COLOR_F c) {
                    auto tl = layout_of(dw, t, f, list_w_ - 40.f);
                    const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                    brush->SetColor(c);
                    if (tl) dc->DrawTextLayout(D2D1::Point2F(cx - m.widthIncludingTrailingWhitespace / 2.f, y), tl.Get(), brush.Get());
                    return m.height;
                };
                const float th = centred(title, fmt_pv_title_.Get(), cy + s(28.f), pal_.text);
                if (!text.empty()) centred(text, fmt_subtitle_.Get(), cy + s(28.f) + th + 4.f, pal_.text_secondary);
                break;
            }
            case NoteRow::Kind::Week: {  // finished in the last seven days
                size_t count[7] = {}, sum = 0, most = 3;
                for (const Note& note : n.view.notes)
                    if (!note.info && note.state == NoteState::Done && note.done_day != kNoDay && note.done_day > n.now.day - 7 && note.done_day <= n.now.day)
                        ++count[6 - (n.now.day - note.done_day)], ++sum;
                for (const size_t c : count) most = std::max(most, c);
                const float w = s(34.f), gap = s(10.f), base = ey + e.h - s(28.f), tallest = s(40.f);
                for (size_t i = 0; i < 7; ++i) {
                    const float cx = x0 + 20.f + static_cast<float>(i) * (w + gap) + w / 2.f;
                    const float h = count[i] ? s(4.f) + tallest * static_cast<float>(count[i]) / static_cast<float>(most) : 3.f;
                    brush->SetColor(count[i] ? with_alpha(pal_.green, 0.8f) : with_alpha(pal_.text, 0.14f));
                    dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s(11.f), base - h, cx + s(11.f), base), count[i] ? 3.f : 1.5f, count[i] ? 3.f : 1.5f), brush.Get());
                    auto tl = layout_of(dw, weekday_name(weekday(n.now.day - 6 + static_cast<int>(i)), true), fmt_tag_.Get(), 60.f);
                    const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                    brush->SetColor(i == 6 ? pal_.text : pal_.text_tertiary);
                    if (tl) dc->DrawTextLayout(D2D1::Point2F(cx - m.widthIncludingTrailingWhitespace / 2.f, base + 5.f), tl.Get(), brush.Get());
                }
                if (list_w_ > s(520.f))
                    if (auto tl = layout_of(dw, fmt(loc(L"{} done in the last seven days", L"Son yedi günde {} iş bitti"), std::to_wstring(sum)), fmt_subtitle_.Get(), 300.f)) {
                        const DWRITE_TEXT_METRICS m = metrics_of(tl.Get());
                        brush->SetColor(pal_.text_secondary);
                        dc->DrawTextLayout(D2D1::Point2F(x0 + list_w_ - 20.f - m.widthIncludingTrailingWhitespace, ey + e.h / 2.f - m.height / 2.f - 4.f), tl.Get(), brush.Get());
                    }
                break;
            }
        }
    }
    if (n.dragging && drag_row < n.rows.size()) {
        const float y = std::clamp(n.mouse_y - n.grab, list_top - 8.f, list_bottom - row_h_ + 8.f);
        n.last_y[n.press] = y - list_top + scroll;
        draw_raised(dc, brush.Get(), D2D1::RectF(left, y, right, y + row_h_));
        draw_note_row(dc, brush.Get(), drag_row, y, row_h_, now, moving);
    }
    dc->PopAxisAlignedClip();
    pop(tab_k);
    // What is scrolled under the tabs or the footer cannot be clicked there.
    for (size_t i = chrome; i < n.hits.size(); ++i) {
        n.hits[i].rect.top = std::max(n.hits[i].rect.top, list_top);
        n.hits[i].rect.bottom = std::min(n.hits[i].rect.bottom, list_bottom);
    }
    n.hits.erase(std::remove_if(n.hits.begin() + static_cast<std::ptrdiff_t>(chrome), n.hits.end(), [](const NoteHit& h) { return h.rect.bottom <= h.rect.top; }), n.hits.end());
    if (scroll + n.view_h < n.content_h - 0.5f)
        draw_fade(dc, D2D1::RectF(x0 + 1.f, list_bottom + pad_ - 28.f, x0 + list_w_ - 1.f, list_bottom + pad_), pal_.surface);
    pop(page_k);

    // The list moved under a still mouse: the buttons follow.
    const int hover0 = n.hover;
    notes_hover();
    if (n.hover != hover0) *moving = true;
}

// How many tasks are for today, red when one is late: beside the type button of the search.
float LauncherWindow::draw_notes_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid) {
    notes_button_ = {};
    if (nt_.view.notes.empty()) return right;
    const Moment now = local_now();
    size_t due = 0, late = 0;
    for (const Note& note : nt_.view.notes) {
        if (note.info || note.state == NoteState::Done) continue;
        const NoteGroup g = note_group(note, now);
        if (g == NoteGroup::Late) ++late;
        if (g == NoteGroup::Late || g == NoteGroup::Today) ++due;
    }
    const float h = std::round(s(30.f));
    ComPtr<IDWriteTextLayout> tl;
    if (due) tl = layout_of(renderer_.dwrite(), std::to_wstring(due), fmt_kind_.Get(), 60.f);
    if (tl) tl->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_RANGE{0, 8});
    const float w = std::max(h, 7.f + 16.f + (tl ? 6.f + text_width(tl.Get()) : 0.f) + 7.f);
    notes_button_ = D2D1::RectF(right - w, mid - h / 2.f, right, mid + h / 2.f);
    if (notes_button_hover_) {
        brush->SetColor(pal_.hover);
        dc->FillRoundedRectangle(D2D1::RoundedRect(notes_button_, 8.f, 8.f), brush);
    }
    brush->SetColor(pal_.divider);
    dc->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(notes_button_.left + .5f, notes_button_.top + .5f, notes_button_.right - .5f, notes_button_.bottom - .5f), 8.f, 8.f), brush, 1.f);
    const float ix = tl ? notes_button_.left + 7.f : notes_button_.left + (w - 16.f) / 2.f;
    art_.icon(dc, brush, kMarkNotes, ix, mid - 8.f, 16.f, notes_button_hover_ ? pal_.text : pal_.text_secondary);
    if (tl) {
        brush->SetColor(late ? pal_.red : pal_.text_secondary);
        dc->DrawTextLayout(D2D1::Point2F(ix + 22.f, mid - metrics_of(tl.Get()).height / 2.f), tl.Get(), brush);
    }
    return notes_button_.left;
}

}  // namespace kamil
