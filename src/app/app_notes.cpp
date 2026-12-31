// Notes: tasks and plain notes in notes.md (core/notes.h). The file is read and written on a thread of its own; the
// notes in memory are what the launcher shows. A write first looks whether the file is still what Kamil last saw:
// what was saved in an editor meanwhile is read, and Kamil's change goes on top of it. Texts of notes never go to
// the log, the diagnostics or the learning data.

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "platform/local_time.h"
#include "platform/system_theme.h"

namespace kamil {

namespace {

constexpr size_t kUndoSteps = 20;
constexpr UINT kHoldMs = 950;     // a finished task stays in its place that long
constexpr size_t kNotesFound = 3;  // among the search results
constexpr wchar_t kFallbackKey[] = L"note:as";  // "Add as a note: …", when nothing is found
constexpr wchar_t kUnsavedFile[] = L"notes.unsaved.md";  // beside settings.yaml: what notes.md did not take when Kamil closed

uint64_t note_id(const Item& item) { return item.kind == ItemKind::Note && item.key.rfind(L"note:", 0) == 0 ? std::wcstoull(item.key.c_str() + 5, nullptr, 10) : 0; }

// The whole file; false when it exists but cannot be read. A file that is not there is empty.
bool read_file(const std::filesystem::path& file, std::string* text, bool* exists, std::wstring* error) {
    text->clear();
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        *exists = e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND;
        if (*exists) *error = win32_error_message(e);
        return !*exists;
    }
    *exists = true;
    bool ok = true;
    char buffer[16 * 1024];
    for (DWORD n = 0;;) {
        if (!ReadFile(h, buffer, sizeof(buffer), &n, nullptr)) {
            *error = win32_error_message(GetLastError());
            ok = false;
            break;
        }
        if (!n) break;
        text->append(buffer, n);
    }
    CloseHandle(h);
    if (ok && text->find('\0') != std::string::npos) {  // UTF-16: every other byte is zero
        *error = loc(L"It is not saved as UTF-8.", L"UTF-8 olarak kaydedilmemiş.");
        ok = false;
    }
    return ok;
}

// Written next to it and moved over it: an editor or a crash never sees half a file.
bool write_file(const std::filesystem::path& file, const std::string& text, bool backup, const wchar_t* tmp_ending, std::wstring* error) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (backup && std::filesystem::exists(file, ec)) std::filesystem::copy_file(file, file.wstring() + L".bak", std::filesystem::copy_options::overwrite_existing, ec);
    const std::filesystem::path tmp = file.wstring() + tmp_ending;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out) {
            *error = win32_error_message(GetLastError());
            return false;
        }
    }
    if (MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    *error = win32_error_message(GetLastError());
    DeleteFileW(tmp.c_str());
    return false;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// The file

void App::load_notes_settings(const Settings& s, bool initial) {
    note_keywords_.clear();
    for (const auto& k : s.get_list(keys::kNoteKeywords))
        if (const std::wstring w = fold(trim(std::wstring_view(widen(k)))); !w.empty()) note_keywords_.push_back(w);
    std::filesystem::path file = expand_env(widen(s.get_string(keys::kNotesFile)));
    if (file.empty()) file = paths_.config_dir / L"notes.md";
    else if (file.is_relative()) file = paths_.config_dir / file;
    if (initial) notes_checked_ = local_now();  // what came due before Kamil started is late; no cards for it
    if (file == notes_file_) {
        if (!initial) notes_changed();
        return;
    }
    notes_file_ = file;
    notes_io_.moved = !initial;
    watch_notes();
    read_notes();
}

void App::watch_notes() {
    notes_watcher_.stop();
    // Not in the network: a server that does not answer would hold up the window. It is read when the window opens.
    notes_io_.watched = !may_block(notes_file_.wstring()) && notes_watcher_.start(notes_file_.parent_path(), {notes_file_.filename().wstring()}, hwnd_, 1);
}

void App::refresh_notes() {
    if (notes_file_.empty()) return;
    if (!notes_io_.waiting.empty() && notes_io_.loaded) write_notes();
    else if (!notes_io_.watched || !notes_io_.loaded) read_notes();
}

void App::read_notes() {
    if (notes_io_.writing) return;  // the write looks at the file itself
    notes_thread_->post([file = notes_file_, unsaved = notes_io_.loaded ? std::filesystem::path() : paths_.config_dir / kUnsavedFile, target = hwnd_] {
        auto r = std::make_unique<NotesIo>();
        r->file = file;
        r->result = read_file(file, &r->text, &r->exists, &r->error) ? NotesIo::Result::Read : NotesIo::Result::Failed;
        bool exists = false;
        std::wstring error;
        if (!unsaved.empty() && !read_file(unsaved, &r->unsaved, &exists, &error)) r->unsaved.clear();
        post_owned(target, WM_KAMIL_NOTES, r.release());
    });
}

void App::write_notes() {
    if (!notes_io_.loaded || notes_io_.writing || notes_io_.waiting.empty()) return;
    notes_io_.writing = true;
    notes_io_.sent = notes_io_.waiting.size();
    notes_io_.sent_text = notes_.save();
    notes_io_.sent_book = notes_;
    const bool backup = !notes_io_.backed_up;
    notes_thread_->post([file = notes_file_, base = notes_io_.disk, text = notes_io_.sent_text, backup, target = hwnd_] {
        auto r = std::make_unique<NotesIo>();
        r->file = file;
        r->write = true;
        std::string now;
        if (!read_file(file, &now, &r->exists, &r->error)) {
            r->result = NotesIo::Result::Failed;
        } else if (now != base) {
            r->result = NotesIo::Result::Changed;
            r->text = std::move(now);
        } else {
            r->result = write_file(file, text, backup, L".tmp", &r->error) ? NotesIo::Result::Written : NotesIo::Result::Failed;
            r->backup = backup;
        }
        post_owned(target, WM_KAMIL_NOTES, r.release());
    });
}

void App::on_notes_io(std::unique_ptr<NotesIo> r) {
    auto& io = notes_io_;
    const bool ours = r->file == notes_file_;  // else: the setting names another file meanwhile
    if (r->write) {
        io.writing = false;
        if (!ours) {
            read_notes();
            return;
        }
    } else if (!ours || io.writing) {
        return;
    }
    NoteBook kept;  // what notes.md did not take before Kamil closed the last time
    if (!r->unsaved.empty() && !std::exchange(io.kept_read, true)) {
        kept.load(r->unsaved);
        auto run = [kept](NoteBook& b) { b.add_missing(kept); };
        run(notes_);  // shown also while notes.md still cannot be read
        io.waiting.push_back({run, false});
        io.kept = true;
    }
    switch (r->result) {
        case NotesIo::Result::Written:
            io.disk = io.sent_text;
            io.base = std::move(io.sent_book);
            io.backed_up |= r->backup;
            if (std::exchange(io.kept, false)) notes_thread_->post([file = paths_.config_dir / kUnsavedFile] { DeleteFileW(file.c_str()); });
            io.waiting.erase(io.waiting.begin(), io.waiting.begin() + static_cast<std::ptrdiff_t>(std::min(io.sent, io.waiting.size())));
            io.failed = false;
            if (!io.watched) watch_notes();  // its folder may be new
            if (!notes_error_.empty()) {
                notes_error_.clear();
                notes_changed();
            }
            write_notes();  // what changed while it was written
            return;
        case NotesIo::Result::Failed:
            log_line(L"[notes] " + std::wstring(r->write ? L"not written: " : L"not read: ") + r->file.wstring() + L": " + r->error);
            notes_error_ = fmt(r->write ? loc(L"{} could not be written", L"{} yazılamadı") : loc(L"{} could not be read", L"{} okunamadı"), r->file.filename().wstring());
            if (!io.failed)  // once: it is tried again with the next change and when the window opens
                notify(notes_error_, r->error + L"\n" + r->file.wstring(), Tray::Balloon::Error);
            io.failed = true;
            if (!io.waiting.empty()) keep_unsaved_notes();
            notes_changed();
            return;
        case NotesIo::Result::Read:
        case NotesIo::Result::Changed:
            break;
    }
    // What the file says now. Changes that are not in it yet go on top.
    const bool first = !io.loaded;
    if (!first && !io.moved && r->text.empty() && !notes_.empty()) {
        // Gone or empty while Kamil has notes: an editor or a synchronizing program may be in the middle of saving it.
        if (!std::exchange(io.vanished, true)) {
            SetTimer(hwnd_, kTimerReadNotes, 1500, nullptr);
            return;
        }
        if (!r->exists) {  // still gone: the notes are not lost with it. (A file that was emptied is taken as it is.)
            log_line("[notes] the file is gone, written again");
            io.vanished = false;
            io.disk.clear();
            if (io.waiting.empty()) io.waiting.push_back({[book = notes_](NoteBook& b) { b = book; }, true});
            write_notes();
            return;
        }
    }
    io.vanished = false;
    const bool moved = std::exchange(io.moved, false);
    io.failed = false;
    if (!first && r->text == io.disk && !moved && r->result == NotesIo::Result::Read) {
        if (!notes_error_.empty()) {
            notes_error_.clear();
            notes_changed();
        }
        write_notes();  // one that failed before
        return;
    }
    notes_error_.clear();
    remind_due();
    if (moved && !r->exists && !notes_.empty())  // a new place without a file: the notes move there, the old file stays
        io.waiting = {NoteChange{[book = notes_](NoteBook& b) { b = book; }, false}};
    if (moved) notes_undo_.clear();  // what was done in the other file
    NoteBook book;
    book.skip_ids(notes_);
    book.load(r->text, moved ? &notes_ : &io.base);
    io.base = book;
    std::erase_if(io.waiting, [](const NoteChange& c) { return c.whole; });
    if (NoteBook now = book; now.add_missing(kept)) {
        log_line("[notes] notes of the last time that were not written: added");
        notify(loc(L"Your notes are back", L"Notların geri geldi"),
               fmt(loc(L"{} could not be written when Kamil closed; what was missing is in the list again.", L"Kamil kapanırken {} yazılamamıştı; eksik kalanlar yine listede."),
                   notes_file_.filename().wstring()),
               Tray::Balloon::Info);
    }
    for (const NoteChange& c : io.waiting) c.run(book);
    notes_ = std::move(book);
    io.disk = std::move(r->text);
    io.loaded = true;
    log_line("[notes] read, " + std::to_string(notes_.notes().size()) + " notes");
    notes_changed();
    write_notes();
}

// notes.md does not take them (open in another program, not UTF-8, a network that does not answer): they wait in a file of
// their own as well, so that neither a power cut nor the end of Windows loses them. The next start adds them.
void App::keep_unsaved_notes() {
    notes_io_.kept = true;
    notes_thread_->post([file = paths_.config_dir / kUnsavedFile, text = notes_.save()] {
        std::wstring error;
        if (!write_file(file, text, false, L".tmp", &error)) log_line(L"[notes] nor kept: " + error);
    });
}

// At the end, when no answer comes any more: what is not in the file yet is written now.
void App::flush_notes() {
    auto& io = notes_io_;
    if (io.waiting.empty()) return;
    std::string now;
    bool exists = false, written = false;
    std::wstring error;
    if (!(io.failed && may_block(notes_file_.wstring())) && read_file(notes_file_, &now, &exists, &error)) {
        std::string text = notes_.save();
        if (!io.loaded || (now != io.disk && now != io.sent_text)) {
            NoteBook book;
            book.skip_ids(notes_);
            book.load(now, &io.base);
            for (const NoteChange& c : io.waiting)
                if (!c.whole) c.run(book);
            text = book.save();
        }
        written = text == now || write_file(notes_file_, text, !io.backed_up, L".end.tmp", &error);
    }
    if (!written) {
        log_line(L"[notes] not written at the end: " + error);
        if (!write_file(paths_.config_dir / kUnsavedFile, notes_.save(), false, L".tmp", &error)) log_line(L"[notes] nor kept: " + error);
    } else if (io.kept) {
        DeleteFileW((paths_.config_dir / kUnsavedFile).c_str());
    }
    io.waiting.clear();
}

// ---------------------------------------------------------------------------------------------
// Changes

void App::change_notes(std::wstring label, std::function<void(NoteBook&)> run) {
    remind_due();
    NoteBook before = notes_;
    run(notes_);
    notes_undo_.push_back({std::move(label), std::move(before), notes_});
    if (notes_undo_.size() > kUndoSteps) notes_undo_.erase(notes_undo_.begin());
    notes_io_.waiting.push_back({std::move(run), false});
    if (notes_io_.failed && !notes_io_.loaded) read_notes();
    write_notes();
    notes_changed();
}

void App::undo_notes() {
    if (notes_undo_.empty()) {
        launcher_.flash(loc(L"Nothing to undo", L"Geri alınacak bir şey yok"), false);
        return;
    }
    NoteUndo u = std::move(notes_undo_.back());
    notes_undo_.pop_back();
    notes_held_.clear();
    remind_due();
    // Only that change goes back: what another program wrote into the file meanwhile stays.
    std::function<void(NoteBook&)> run = [before = std::move(u.before), after = std::move(u.after)](NoteBook& b) { b.revert(before, after); };
    const std::string was = notes_.save();
    run(notes_);
    const bool done = notes_.save() != was;
    if (done) notes_io_.waiting.push_back({std::move(run), false});
    write_notes();
    notes_changed();
    if (done) launcher_.flash(fmt(loc(L"Undone: {}", L"Geri alındı: {}"), u.label));
    else launcher_.flash(fmt(loc(L"Changed elsewhere meanwhile: {}", L"Bu arada başka yerde değişmiş: {}"), u.label), false);
}

// The views show what is in memory now.
void App::notes_changed() {
    NotesView view;
    view.notes = notes_.notes();
    const ULONGLONG now = GetTickCount64();
    std::erase_if(notes_held_, [&](const HeldNote& h) {
        const Note* n = notes_.find(h.before.id);
        return now >= h.until || !n || n->state != NoteState::Done;
    });
    for (const HeldNote& h : notes_held_) view.held.push_back(h);
    for (const auto& r : repos_) view.projects.push_back(r.name);
    for (const Note& n : view.notes)
        if (!n.tag.empty() && std::none_of(view.projects.begin(), view.projects.end(), [&](const std::wstring& p) { return in_project(n.tag, p); }))
            view.projects.push_back(n.tag);
    view.can_undo = !notes_undo_.empty();
    view.error = notes_error_;

    // The open notes among the search results.
    std::vector<Item> items;
    for (const Note& n : view.notes) {
        if (!n.info && n.state == NoteState::Done && !view.is_held(n.id)) continue;  // finished in the results: ticked for a moment first
        Item it;
        it.kind = ItemKind::Note;
        it.key = L"note:" + std::to_wstring(n.id);
        it.target = L"note";
        it.title = n.text;
        it.subtitle = n.body.substr(0, n.body.find(L'\n'));
        it.prepare();
        items.push_back(std::move(it));
    }
    launcher_.set_notes(std::move(view));
    update_widget();
    schedule_notes_tick();
    const std::wstring keep = launcher_.moved_key();
    const std::vector<Item> before = std::exchange(note_items_, std::move(items));  // the launcher points into them until the search has run again
    if (!launcher_.in_notes()) {
        run_query(launcher_.query());
        launcher_.select_key(keep);
    }
}

uint64_t App::add_note(const NoteDraft& draft, bool info, const std::wstring& body) {
    Note n;
    n.id = notes_.new_id();
    n.info = info;
    n.text = draft.text;
    n.body = body;
    n.tag = draft.tag;
    n.priority = !info && draft.priority;
    if (!info) n.due = draft.due, n.time = draft.time;
    const uint64_t id = n.id;
    change_notes(fmt(loc(L"Added: {}", L"Eklendi: {}"), n.text), [n](NoteBook& b) { b.add(n); });
    return id;
}

// Enter on the card, in the search or on the page.
void App::on_note_add(const NoteDraft& draft, bool info, const std::wstring& body, bool stay, bool page) {
    if (draft.text.empty()) return;
    const uint64_t id = add_note(draft, info, body);
    if (page || stay) {
        launcher_.glow_note(id);
        launcher_.flash(fmt(loc(L"Added: {}", L"Eklendi: {}"), draft.text), true, true);
        return;
    }
    launcher_.hide();
    const bool waits = !notes_error_.empty();  // the file does not take it now: it says so
    if (widget_ok_ && widget_.in_sight(id)) {  // it lights up where it now stands: no card needed
        widget_.glow(id);
        if (!waits) return;
    }
    ToastSpec card;
    card.level = waits ? ToastSpec::Level::Warning : ToastSpec::Level::Success;
    card.title = draft.text;
    card.text = info ? loc(L"Added to your notes", L"Bilgi notlarına eklendi") : loc(L"Added to your tasks", L"Yapılacaklara eklendi");
    if (draft.due != kNoDay) card.text += L": " + due_label_long(draft.due, draft.time, local_now());
    if (waits) card.text += L". " + fmt(loc(L"{}: it waits in Kamil", L"{}: Kamil'de bekliyor"), notes_error_);
    card.buttons.push_back({loc(L"Undo", L"Geri al"), [this, id] { delete_note(id); }});
    notify(std::move(card));
}

void App::delete_note(uint64_t id) {
    const Note* n = notes_.find(id);
    if (n) change_notes(fmt(loc(L"Deleted: {}", L"Silindi: {}"), n->text), [id](NoteBook& b) { b.remove(id); });
}

void App::on_note_edited(const Note& note) {
    const std::wstring label = fmt(loc(L"Saved: {}", L"Kaydedildi: {}"), note.text);
    change_notes(label, [note](NoteBook& b) { b.change(note); });
    launcher_.glow_note(note.id);
    launcher_.flash(label, true, true);
}

// Finished, or open again.
void App::finish_note(uint64_t id) {
    const Note* found = notes_.find(id);
    if (!found || found->info) return;
    Note n = *found;
    const Moment now = local_now();
    std::wstring label;
    for (const HeldNote& h : notes_held_)  // the second click of a double click does not open it again
        if (h.before.id == id && h.until > GetTickCount64() + kHoldMs - 350) return;
    if (n.state == NoteState::Done) {
        n.state = NoteState::Todo;
        n.done_day = kNoDay;
        n.done_time = kNoTime;
        for (const HeldNote& h : notes_held_)  // a wrong click, taken back at once: as it was
            if (h.before.id == id) n = h.before;
        std::erase_if(notes_held_, [&](const HeldNote& h) { return h.before.id == id; });
        label = fmt(loc(L"Open again: {}", L"Geri açıldı: {}"), n.text);
    } else {
        HeldNote h;
        h.before = n;
        h.until = GetTickCount64() + kHoldMs;
        for (const Note& above : notes_.notes()) {  // its place, before it goes to the finished ones
            if (above.id == id) break;
            h.after = above.id;
        }
        notes_held_.push_back(std::move(h));
        SetTimer(hwnd_, kTimerNotesHold, kHoldMs + 20, nullptr);
        n.state = NoteState::Done;
        n.done_day = now.day;
        n.done_time = now.minute;
        label = fmt(loc(L"Done: {}", L"Bitti: {}"), n.text);
    }
    change_notes(label, [n](NoteBook& b) { b.change(n); });
    launcher_.flash(label, true, true);
}

// What the keys of the page, its buttons and the Ctrl+K list do.
void App::note_action(uint64_t id, const std::wstring& action) {
    const Note* found = notes_.find(id);
    if (!found) return;
    const Note before = *found;
    Note n = before;
    const Moment now = local_now();
    auto change = [&](const std::wstring& label) {
        change_notes(label, [n](NoteBook& b) { b.change(n); });
        launcher_.glow_note(id);
        launcher_.flash(label, true, true);
    };
    auto copy = [&](const std::wstring& text, const std::wstring& what) {
        if (copy_to_clipboard(hwnd_, text)) launcher_.flash(fmt(loc(L"Copied: {}", L"Kopyalandı: {}"), what));
        else launcher_.flash(loc(L"Not copied: another program is using the clipboard", L"Kopyalanamadı: panoyu başka bir program kullanıyor"), false);
    };
    if (action == L"note-done") {
        finish_note(id);
    } else if (action == L"note-next" || action.rfind(L"note-state:", 0) == 0) {
        if (n.info || n.state == NoteState::Done) return;
        if (action == L"note-next") n.state = n.state == NoteState::Todo ? NoteState::Doing : n.state == NoteState::Doing ? NoteState::Waiting : NoteState::Todo;
        else n.state = static_cast<NoteState>(std::clamp(static_cast<int>(action.back() - L'0'), 0, 2));
        change(std::wstring(note_state_name(n.state)) + L": " + n.text);
    } else if (action == L"note-priority") {
        n.priority = !n.priority;
        change(fmt(n.priority ? loc(L"Priority: {}", L"Öncelikli: {}") : loc(L"No priority any more: {}", L"Önceliği kalktı: {}"), n.text));
    } else if (action == L"note-day") {
        show_note_days(id);
    } else if (action == L"note-day:none") {
        n.due = kNoDay;
        n.time = kNoTime;
        change(fmt(loc(L"Without a day: {}", L"Tarihi kaldırıldı: {}"), n.text));
    } else if (action.rfind(L"note-day:", 0) == 0) {  // "note-day:2026-12-29", "note-day:2026-12-29 14:30"
        const auto day = parse_iso_day(action.substr(9, 10));
        if (!day) return;
        n.due = *day;
        if (const auto time = action.size() > 20 ? parse_clock(action.substr(20)) : std::nullopt) n.time = *time;
        change(due_label_long(n.due, n.time, now) + L": " + n.text);
    } else if (action == L"note-copy") {
        const std::wstring& text = n.info && !n.body.empty() ? n.body : n.text;
        copy(text, text.substr(0, text.find(L'\n')));
    } else if (action == L"note-copy-week") {
        const DoneReport r = done_report(notes_.notes(), now);
        if (r.count) copy(r.text, fmt(r.last_week ? loc(L"{} done last week", L"geçen hafta biten {} iş") : loc(L"{} done this week", L"bu hafta biten {} iş"), std::to_wstring(r.count)));
        else launcher_.flash(r.last_week ? loc(L"Nothing was done last week", L"Geçen hafta biten iş yok") : loc(L"Nothing done this week yet", L"Bu hafta biten iş yok"), false);
    } else if (action == L"note-edit") {
        open_note(id);
        launcher_.edit_note(id);
    } else if (action == L"note-turn") {  // task <-> plain note
        n.info = !n.info;
        n.state = NoteState::Todo;
        n.due = n.done_day = kNoDay;
        n.time = n.done_time = kNoTime;
        n.priority = false;
        change_notes(fmt(n.info ? loc(L"A note now: {}", L"Bilgi notu oldu: {}") : loc(L"A task now: {}", L"Yapılacak oldu: {}"), n.text), [n](NoteBook& b) { b.change(n); });
        launcher_.flash(notes_undo_.back().label, true, true);
    } else if (action == L"note-file") {
        const int line = notes_.line_of(id);
        const std::wstring file = notes_file_.wstring();
        launcher_.hide();
        open_at_line(file, std::max(1, line), 1);
    } else if (action == L"note-line") {
        open_note_location(n);
    } else if (action == L"note-delete") {
        delete_note(id);
        launcher_.flash(notes_undo_.back().label, true, true);
    } else if (action == L"note-project") {
        for (const Item& it : items_)
            if (it.kind == ItemKind::Repo && in_project(n.tag, it.title)) {
                const Item project = it;
                on_activate(project, LaunchMode::Normal);
                return;
            }
    }
}

// Put beside another note: Ctrl+Up / Down, or dragged there. Dragging into another part of the list also gives the
// task what that part stands for: today, a priority, the day of the task it lands beside.
void App::on_note_dropped(uint64_t id, uint64_t other_id, bool after, bool dragged) {
    const Note *a = notes_.find(id), *b = notes_.find(other_id);
    if (!a || !b || a->info != b->info) return;
    const Moment now = local_now();
    Note n = *a;
    std::wstring label = fmt(loc(L"Moved: {}", L"Taşındı: {}"), n.text);
    if (!n.info) {
        const NoteGroup from = note_group(*a, now), to = note_group(*b, now);
        if (from != to) {
            if (!dragged || to == NoteGroup::Late) return;
            if (n.state != NoteState::Todo) n.state = NoteState::Todo;
            switch (to) {
                case NoteGroup::Today:
                    if (n.time != kNoTime && (n.due == kNoDay || n.time <= now.minute)) n.time = kNoTime;  // that hour is over
                    n.due = now.day;
                    break;
                case NoteGroup::Priority:
                case NoteGroup::Next:
                    n.priority = to == NoteGroup::Priority;
                    n.due = kNoDay;
                    n.time = kNoTime;
                    break;
                case NoteGroup::Waiting:
                    n.state = NoteState::Waiting;
                    if (n.due != kNoDay && n.due <= now.day) n.due = kNoDay, n.time = kNoTime;
                    break;
                default:  // a day later on
                    n.due = b->due;
                    break;
            }
            label = std::wstring(n.due != kNoDay && to != NoteGroup::Waiting ? due_label_long(n.due, n.time, now) : note_group_name(to)) + L": " + n.text;
        } else if (dragged && b->due != kNoDay && n.due != b->due && to != NoteGroup::Late && to != NoteGroup::Today) {
            n.due = b->due;
            label = due_label_long(n.due, n.time, now) + L": " + n.text;
        }
    }
    auto run = [n, id, other_id, after](NoteBook& book) {
        book.change(n);
        book.place(id, other_id, after);
    };
    if (n == *a && !n.info) {  // only the order: does it count here?
        NoteBook next = notes_;
        run(next);
        auto order = [&](const NoteBook& book) {
            std::vector<uint64_t> ids;
            const std::vector<Note> notes = book.notes();
            for (const NoteSection& s : note_sections(notes, now))
                for (const size_t i : s.notes) ids.push_back(notes[i].id);
            return ids;
        };
        if (order(next) == order(notes_)) {
            launcher_.set_notes(NotesView(notes_view()));  // a dragged note goes back
            if (!dragged) launcher_.flash(loc(L"The day and the hour give the order here", L"Burada sırayı gün ve saat belirler"), false);
            return;
        }
    }
    change_notes(label, std::move(run));
    if (!(n == *notes_.find(id)) || dragged) launcher_.flash(label, true, true);
}

// ---------------------------------------------------------------------------------------------
// Search and quick note

// "not kartı yarın dene": the card of what Enter adds. Programs whose name begins with just that come first ("not defteri").
bool App::note_query(const std::wstring& query, std::vector<Hit>& hits) {
    launcher_.set_note_card(std::nullopt);
    const std::wstring f = fold(query);
    const size_t start = f.find_first_not_of(L' ');
    if (start == std::wstring::npos) return false;
    size_t offset = 0;
    for (const auto& k : note_keywords_)
        if (f.compare(start, k.size(), k) == 0 && start + k.size() < f.size() && (f[start + k.size()] == L' ' || f[start + k.size()] == L':'))  // "not kartı dene", "not: kartı dene"
            offset = std::max(offset, start + k.size() + 1);
    if (!offset) {
        quick_info_ = false;  // the next quick note is a task again
        return false;
    }
    while (offset < f.size() && f[offset] == L' ') ++offset;
    NoteCard card;
    card.info = quick_info_;
    card.offset = offset;
    card.draft = read_note(std::wstring_view(query).substr(offset), local_now(), notes_view().projects, card.info);
    if (offset < query.size()) {
        const std::wstring_view name = trim(std::wstring_view(f));
        for (const Item& it : items_)
            if (it.kind == ItemKind::App && std::wstring_view(it.title_folded).substr(0, name.size()) == name) {
                Hit h{&it, 0, {}};
                for (size_t i = 0; i < name.size(); ++i) h.positions.push_back(static_cast<uint16_t>(i));
                hits.push_back(std::move(h));
            }
    }
    Item it;
    it.kind = ItemKind::Note;
    it.key = kNewNoteKey;
    it.title = card.draft.text;
    it.glyph = kGlyphNote;
    it.prepare();
    note_card_item_ = std::move(it);
    hits.push_back(Hit{&*note_card_item_, 0, {}});
    launcher_.set_note_card(std::move(card));
    return true;
}

// Open notes with every word of the query, after the best few other results.
size_t App::add_note_hits(const std::wstring& query, std::vector<Hit>& hits) {
    const std::wstring q = fold(trim(std::wstring_view(query)));
    if (q.size() < 3) return 0;
    struct Found {
        Hit hit;
        int rank = 0;  // 0: its text begins with the query, 1: has every word of it, 2: only its further lines or its project do
    };
    std::vector<Found> found;
    const std::vector<Note> notes = notes_.notes();
    for (const Item& it : note_items_) {
        const uint64_t id = note_id(it);
        const auto n = std::find_if(notes.begin(), notes.end(), [&](const Note& x) { return x.id == id; });
        if (n == notes.end() || !note_matches(*n, q)) continue;
        Found f{Hit{&it, 0, {}}, it.title_folded.rfind(q, 0) == 0 ? 0 : 1};
        for (size_t at = 0; at < q.size();) {
            const size_t end = std::min(q.find(L' ', at), q.size());
            const size_t pos = end > at ? it.title_folded.find(q.substr(at, end - at)) : 0;
            if (pos == std::wstring::npos) f.rank = 2;
            else
                for (size_t i = 0; i < end - at; ++i) f.hit.positions.push_back(static_cast<uint16_t>(pos + i));
            at = end + 1;
        }
        std::sort(f.hit.positions.begin(), f.hit.positions.end());
        f.hit.positions.erase(std::unique(f.hit.positions.begin(), f.hit.positions.end()), f.hit.positions.end());
        found.push_back(std::move(f));
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.rank < b.rank; });
    if (found.size() > kNotesFound) found.resize(kNotesFound);
    auto at = hits.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(4, hits.size()));
    for (Found& f : found) at = hits.insert(at, std::move(f.hit)) + 1;
    return found.size();
}

// Nothing was found: what was typed can still become a note. With a day, a "!" or a project it is a task and nothing
// else: then it comes first and Enter adds it, without the word "not" before it.
void App::add_note_fallback(const std::wstring& text, std::vector<Hit>& hits) {
    const Moment now = local_now();
    const NoteDraft d = read_note(text, now, notes_view().projects);
    const std::wstring f = fold(text);
    auto said = [&](const NoteSpan& s) {  // "rapor 2026-12-28" may be the name of a file
        return s.kind != NoteSpan::Kind::Day ||
               std::any_of(f.begin() + static_cast<std::ptrdiff_t>(s.begin), f.begin() + static_cast<std::ptrdiff_t>(s.end), [](wchar_t c) { return c >= L'a' && c <= L'z'; });
    };
    const bool task = !d.text.empty() && std::any_of(d.spans.begin(), d.spans.end(), said);
    Item it;
    it.kind = ItemKind::Note;
    it.key = kFallbackKey;
    it.target = text;
    it.title = fmt(loc(L"Add as a task: {}", L"Yapılacaklara ekle: {}"), d.text.empty() ? text : d.text);
    auto say = [&](const std::wstring& s) {
        if (!s.empty()) it.subtitle += (it.subtitle.empty() ? L"" : L"  ·  ") + s;
    };
    say(due_label_long(d.due, d.time, now));
    if (d.priority) say(loc(L"Priority", L"Öncelikli"));
    say(d.tag);
    if (it.subtitle.empty()) it.subtitle = L"Ctrl+N";
    it.completion = text;
    it.glyph = kGlyphAdd;
    it.prepare();
    note_card_item_ = std::move(it);
    hits.insert(task ? hits.begin() : hits.end(), Hit{&*note_card_item_, 0, {}});
}

void App::quick_note(const std::wstring& project) {
    if (note_keywords_.empty()) {  // no word for it: the page
        launcher_.show_notes(NoteTab::Tasks);
        return;
    }
    if (!launcher_.visible()) show_launcher();
    quick_info_ = false;
    const std::wstring word = note_keywords_.front() + L" ";
    launcher_.type(project.empty() ? word : word + L" #" + project_tag(project), word.size());
}

std::vector<const Note*> App::project_notes(const std::wstring& project, const std::vector<Note>& notes) const {
    std::vector<const Note*> out;
    for (const NoteSection& s : note_sections(notes, local_now()))
        for (const size_t i : s.notes)
            if (in_project(notes[i].tag, project)) out.push_back(&notes[i]);
    return out;
}

std::optional<FileLocation> App::note_location(const Note& note) const {
    const std::wstring all = note.text + L"\n" + note.body;
    for (size_t at = 0; at < all.size();) {  // a whole line ("C:\\My files\\a.cpp:12"), then its words
        const size_t end = std::min(all.find(L'\n', at), all.size());
        const std::wstring line = all.substr(at, end - at);
        at = end + 1;
        if (const auto whole = parse_file_location(line)) return whole;
        for (size_t w = 0; w < line.size();) {
            const size_t e = std::min(line.find(L' ', w), line.size());
            if (e > w)
                if (const auto word = parse_file_location(line.substr(w, e - w))) return word;
            w = e + 1;
        }
    }
    return std::nullopt;
}

void App::open_note_location(const Note& note) {
    const auto at = note_location(note);
    if (!at) {
        launcher_.flash(loc(L"No file:line in this note", L"Bu notta dosya:satır yok"), false);
        return;
    }
    const std::wstring written = expand_user_path(at->file, home_dir(), expand_env);
    std::wstring file;
    if (is_absolute_path(written)) {
        file = written;
    } else {
        for (const auto& r : repos_) {  // under the project of the note
            const std::wstring p = r.path + L"\\" + written;
            std::error_code ec;
            if (in_project(note.tag, r.name) && !may_block(p) && std::filesystem::is_regular_file(p, ec)) file = p;
        }
        if (file.empty()) {  // as the same text typed into the search
            std::vector<Hit> hits;
            if (location_query(at->file + L":" + std::to_wstring(at->line), hits) && !hits.empty()) file = hits.front().item->path;
            run_query(launcher_.query());  // the search pointed into the list this replaced
        }
    }
    std::error_code gone;
    if (file.empty() || (!may_block(file) && !std::filesystem::exists(file, gone))) {  // an editor would open an empty file of that name
        launcher_.flash(fmt(loc(L"Not found: {}", L"Bulunamadı: {}"), at->file), false);
        return;
    }
    launcher_.hide();
    open_at_line(file, at->line, at->column);
}

void App::open_note(uint64_t id) {
    const Note* n = notes_.find(id);
    if (!n) return;
    launcher_.show_notes(n->info ? NoteTab::Info : n->state == NoteState::Done ? NoteTab::Done : NoteTab::Tasks, id);
}

bool App::activate_note(const Item& item) {
    if (item.kind != ItemKind::Note) return false;
    if (item.key == kFallbackKey) on_note_add(read_note(item.target, local_now(), notes_view().projects), false, {}, false, false);
    else open_note(note_id(item));
    return true;
}

// ---------------------------------------------------------------------------------------------
// Reminders

// One timer for the next minute at which something changes: nothing runs in between.
void App::schedule_notes_tick() {
    const Moment now = local_now();
    int next = 24 * 60;  // midnight: "tomorrow" is today then
    for (const Note& n : notes_.notes()) {
        if (n.info || n.state == NoteState::Done || n.due != now.day || n.time == kNoTime) continue;
        for (const int t : {n.time, n.time + 1})  // its card, and a minute later it is late
            if (t > now.minute) next = std::min(next, t);
    }
    SYSTEMTIME t{};
    GetLocalTime(&t);
    const int ms = (next - now.minute) * 60'000 - t.wSecond * 1000 - t.wMilliseconds + 200;
    SetTimer(hwnd_, kTimerNotes, static_cast<UINT>(std::max(200, ms)), nullptr);
}

void App::notes_tick() {
    KillTimer(hwnd_, kTimerNotes);
    remind_due();
    notes_changed();
}

void App::remind_due() {
    const Moment now = local_now();
    auto minutes = [](Day day, int minute) { return static_cast<int64_t>(day) * 1440 + minute; };
    const int64_t from = minutes(notes_checked_.day, notes_checked_.minute), to = minutes(now.day, now.minute);
    notes_checked_ = now;  // also when the clock was set back
    if (store_.current()->get_bool(keys::kNotesReminders)) {
        std::vector<Note> due;
        for (const Note& n : notes_.notes())
            if (!n.info && n.state != NoteState::Done && n.due != kNoDay && n.time != kNoTime && minutes(n.due, n.time) > from && minutes(n.due, n.time) <= to) due.push_back(n);
        std::sort(due.begin(), due.end(), [](const Note& a, const Note& b) { return a.due != b.due ? a.due < b.due : a.time < b.time; });
        for (size_t i = due.size() > 3 ? due.size() - 3 : 0; i < due.size(); ++i) remind(due[i]);  // the last ones, after a long sleep
    }
}

void App::remind(const Note& note) {
    const Moment now = local_now();
    const int late = (now.day - note.due) * 1440 + now.minute - note.time;
    ToastSpec card;
    card.title = note.text;
    card.text = time_text(note.time);
    if (late > 1) card.text += late < 60 ? fmt(loc(L", {} minutes ago", L", {} dakika önceydi"), std::to_wstring(late)) : L", " + date_label(note.due, true, now);
    if (!note.tag.empty()) card.text += L"  ·  " + note.tag;
    card.seconds = 180;
    card.wait_for_user = true;  // it may come due at lunch, or while the computer wakes up by itself at night
    card.buttons.push_back({loc(L"Done", L"Bitti"), [this, id = note.id] {
                                const Note* n = notes_.find(id);
                                if (n && n->state != NoteState::Done) finish_note(id);
                            }});
    card.buttons.push_back({loc(L"In 10 minutes", L"10 dk ertele"), [this, id = note.id] {
                                const Moment t = local_now();
                                const int at = t.minute + 10;
                                note_action(id, L"note-day:" + iso_day(t.day + at / 1440) + L" " + time_text(at % 1440));
                            }});
    notify(std::move(card));
}

// ---------------------------------------------------------------------------------------------
// Desktop widget

void App::update_widget() {
    const std::string setting = store_.current()->get_string(keys::kNotesWidget);
    const auto place = setting == "off" ? NotesWidget::Place::Off : setting == "top" ? NotesWidget::Place::Top : NotesWidget::Place::Desktop;
    if (!widget_ok_) {
        if (place == NotesWidget::Place::Off || notes_.empty()) return;  // no window before the first note
        NotesWidget::Callbacks cb;
        cb.finish = [this](uint64_t id) { finish_note(id); };
        cb.open = [this](uint64_t id) {
            if (id) open_note(id);
            else launcher_.show_notes(NoteTab::Tasks);
        };
        cb.add = [this] { quick_note(); };
        cb.menu = [this](uint64_t id, POINT at) { widget_menu(id, at); };
        cb.moved = [this](const WidgetSpot& spot) {
            widget_spot_ = spot;
            write_ui_state();
        };
        widget_ok_ = widget_.create(instance_, std::move(cb));
        if (!widget_ok_) {
            log_line("[notes] the widget could not be created");
            return;
        }
        widget_look();
        widget_.set_spot(widget_spot_);
    }
    widget_.set_notes(launcher_.notes_view());
    widget_.set_place(place);
}

void App::widget_look() {
    if (!widget_ok_) return;
    const auto s = store_.current();
    const SystemTheme sys = read_system_theme();
    const std::string theme = s->get_string(keys::kTheme), a = s->get_string(keys::kAccent);
    const uint32_t accent = a.size() == 7 && a[0] == '#' ? static_cast<uint32_t>(std::strtoul(a.c_str() + 1, nullptr, 16)) : sys.accent_rgb;
    widget_.set_look(theme == "dark" || (theme == "auto" && sys.apps_dark), accent, static_cast<int>(s->get_int(keys::kFontSize)), s->get_bool(keys::kAnimations));
}

void App::widget_menu(uint64_t id, POINT at) {
    enum : UINT { Finish = 1, Tomorrow, NextWeek, Priority, OpenNote, New, Page, Desktop, Top, Off, Reset };
    const Note* found = notes_.find(id);
    const Note note = found ? *found : Note{};
    HMENU menu = CreatePopupMenu();
    if (found) {
        AppendMenuW(menu, MF_STRING, Finish, loc(L"Done", L"Bitti"));
        AppendMenuW(menu, MF_STRING, Tomorrow, note.due == kNoDay ? loc(L"Tomorrow", L"Yarın") : loc(L"Put off to tomorrow", L"Yarına ertele"));
        AppendMenuW(menu, MF_STRING, NextWeek, note.due == kNoDay ? loc(L"Next week", L"Haftaya") : loc(L"Put off to next week", L"Haftaya ertele"));
        AppendMenuW(menu, MF_STRING | (note.priority ? MF_CHECKED : 0u), Priority, loc(L"Priority", L"Öncelikli"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, OpenNote, loc(L"Open in the notes", L"Notlarda aç"));
    } else {
        const auto place = widget_.place();
        AppendMenuW(menu, MF_STRING, New, loc(L"New task", L"Yeni iş"));
        AppendMenuW(menu, MF_STRING, Page, loc(L"Open the notes", L"Notları aç"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (place == NotesWidget::Place::Desktop ? MF_CHECKED : 0u), Desktop, loc(L"On the desktop", L"Masaüstünde"));
        AppendMenuW(menu, MF_STRING | (place == NotesWidget::Place::Top ? MF_CHECKED : 0u), Top, loc(L"Always on top", L"Hep üstte"));
        AppendMenuW(menu, MF_STRING, Off, loc(L"Close the widget", L"Widget'ı kapat"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, Reset, loc(L"Reset place and size", L"Yerini ve boyutunu sıfırla"));
    }
    use_dark_menus(hwnd_, read_system_theme().apps_dark);
    SetForegroundWindow(hwnd_);  // required for the menu to close when clicking elsewhere
    const UINT cmd = static_cast<UINT>(TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, hwnd_, nullptr));
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    use_default_menus(hwnd_);
    const Day today = local_now().day;
    switch (cmd) {
        case Finish: finish_note(id); break;
        case Tomorrow: note_action(id, L"note-day:" + iso_day(today + 1)); break;
        case NextWeek: note_action(id, L"note-day:" + iso_day(today + 7 - weekday(today))); break;
        case Priority: note_action(id, L"note-priority"); break;
        case OpenNote: open_note(id); break;
        case New: quick_note(); break;
        case Page: launcher_.show_notes(NoteTab::Tasks); break;
        case Desktop: write_setting(keys::kNotesWidget, "desktop"); break;
        case Top: write_setting(keys::kNotesWidget, "top"); break;
        case Off:
            write_setting(keys::kNotesWidget, "off");
            notify(loc(L"The widget is closed", L"Widget kapandı"), loc(L"⚙ → Settings → Notes brings it back.", L"⚙ → Ayarlar → Notlar'dan geri açılır."), Tray::Balloon::Info);
            break;
        case Reset:
            widget_spot_ = WidgetSpot{};
            widget_.set_spot(widget_spot_);
            write_ui_state();
            break;
        default: break;
    }
}

// ---------------------------------------------------------------------------------------------
// Ctrl+K

std::vector<Item> App::note_actions(const Item& item) const {
    std::vector<Item> list;
    const Note* n = notes_.find(note_id(item));
    if (!n) {
        if (item.key == kFallbackKey) list.push_back(make_action(L"note-as", loc(L"Add as a task", L"Yapılacaklara ekle"), {}, kGlyphAdd));
        return list;
    }
    const Moment now = local_now();
    if (!n->info) {
        const bool done = n->state == NoteState::Done;
        list.push_back(make_action(L"note-done", done ? loc(L"Open again", L"Geri aç") : loc(L"Done", L"Bitti"), {}, done ? kGlyphTodo : kGlyphDone));
        if (!done) {
            const std::pair<NoteState, wchar_t> states[] = {{NoteState::Todo, kGlyphTodo}, {NoteState::Doing, kGlyphDoing}, {NoteState::Waiting, kGlyphWaiting}};
            for (const auto& [state, glyph] : states)
                if (state != n->state) list.push_back(make_action(L"note-state:" + std::to_wstring(static_cast<int>(state)), note_state_name(state), {}, glyph));
            const Day monday = now.day + 7 - weekday(now.day);
            const bool dated = n->due != kNoDay;
            if (n->due != now.day + 1)
                list.push_back(make_action(L"note-day:" + iso_day(now.day + 1), dated ? loc(L"Put off to tomorrow", L"Yarına ertele") : loc(L"Tomorrow", L"Yarın"), {}, kGlyphCalendar,
                                           date_label(now.day + 1, true, now)));
            if (n->due != monday && monday != now.day + 1)
                list.push_back(make_action(L"note-day:" + iso_day(monday), dated ? loc(L"Put off to next week", L"Haftaya ertele") : loc(L"Next week", L"Haftaya"), {}, kGlyphCalendar,
                                           date_label(monday, true, now)));
            list.push_back(make_action(L"note-day", loc(L"Choose a day…", L"Tarih seç…"), {}, kGlyphCalendar));
            if (dated) list.push_back(make_action(L"note-day:none", loc(L"Remove the day", L"Tarihi kaldır"), {}, kGlyphNoDate));
            list.push_back(make_action(L"note-priority", n->priority ? loc(L"No priority", L"Önceliği kaldır") : loc(L"Priority", L"Öncelikli"), {}, kGlyphFlag));
        }
    }
    if (n->info) list.push_back(make_action(L"note-copy", loc(L"Copy", L"Kopyala"), {}, kGlyphCopy));  // what Enter does
    if (const auto at = note_location(*n))
        list.push_back(make_action(L"note-line", fmt(loc(L"Open {} at line {}", L"{}, {}. satırı aç"), last_path_part(at->file), std::to_wstring(at->line)), {}, kGlyphPlay, at->file));
    if (n->info || n->state != NoteState::Done) list.push_back(make_action(L"note-edit", loc(L"Edit", L"Düzenle"), {}, kGlyphEdit));
    if (!n->info) list.push_back(make_action(L"note-copy", loc(L"Copy", L"Kopyala"), {}, kGlyphCopy));
    list.push_back(make_action(L"note-delete", loc(L"Delete", L"Sil"), {}, kGlyphDelete));
    if (n->info || n->state != NoteState::Done)
        list.push_back(make_action(L"note-turn", n->info ? loc(L"Turn into a task", L"Yapılacağa çevir") : loc(L"Turn into a note", L"Bilgi notuna çevir"), {}, n->info ? kGlyphTodo : kGlyphNote));
    list.push_back(make_action(L"note-file", loc(L"Open in the file", L"Dosyada aç"), {}, kGlyphFolder,
                               fmt(loc(L"{}, line {}: further lines are written there", L"{}, {}. satır; alt satırlar orada yazılır"), notes_file_.filename().wstring(),
                                   std::to_wstring(notes_.line_of(n->id)))));
    if (std::any_of(repos_.begin(), repos_.end(), [&](const RepoInfo& r) { return in_project(n->tag, r.name); }))
        list.push_back(make_action(L"note-project", fmt(loc(L"Open {}", L"{} projesini aç"), n->tag), {}, kGlyphTag));
    return list;
}

std::vector<ListSection> App::note_action_sections(const std::vector<Item>& actions) {
    std::vector<ListSection> sections;
    std::wstring last;
    for (size_t i = 0; i < actions.size(); ++i) {
        const std::wstring& t = actions[i].target;
        const std::wstring title = t == L"note-done" || t.rfind(L"note-state:", 0) == 0          ? loc(L"State", L"Durum")
                                   : t.rfind(L"note-day", 0) == 0 || t == L"note-priority" ? loc(L"Day and priority", L"Gün ve öncelik")
                                   : t == L"note-project"                                        ? loc(L"Project", L"Proje")
                                                                                                 : loc(L"Note", L"Not");
        if (title != last) sections.push_back({i, title, {}});
        last = title;
    }
    if (sections.size() < 2) sections.clear();
    return sections;
}

std::vector<std::wstring> App::note_action_keys(const Item& parent, const std::wstring& action) const {
    const Note* n = notes_.find(note_id(parent));
    if (!n || !launcher_.in_notes()) return {};  // the keys of the page
    if (action == L"note-done") return {L"Space"};
    if (action == L"note-day") return {L"Alt", L"D"};
    if (action == L"note-priority") return {L"Alt", L"P"};
    if (action == L"note-edit") return {L"Alt", L"E"};
    if (action == L"note-copy") return {L"Ctrl", L"C"};
    if (action == L"note-line") return {L"Ctrl", L"↵"};
    if (action == L"note-file") return {L"Ctrl", L"O"};
    if (action == L"note-delete") return {L"Del"};
    const NoteState next = n->state == NoteState::Todo ? NoteState::Doing : n->state == NoteState::Doing ? NoteState::Waiting : NoteState::Todo;
    if (action == L"note-state:" + std::to_wstring(static_cast<int>(next))) return {L"Alt", L"S"};
    return {};
}

bool App::run_note_action(const Item& parent, const std::wstring& action) {
    if (parent.kind == ItemKind::Repo && action == L"note-new") {
        quick_note(parent.title);
        return true;
    }
    if (parent.kind == ItemKind::Repo && action == L"note-list") {
        const std::wstring project = project_tag(parent.title);
        launcher_.show_notes(NoteTab::Tasks);
        launcher_.search_notes(L"#" + project);
        return true;
    }
    if (parent.kind != ItemKind::Note) return false;
    if (action == L"note-as") {
        activate_note(parent);
        return true;
    }
    const uint64_t id = note_id(parent);
    if (action != L"note-day") launcher_.back_to_results();  // else the days take the place of this list
    note_action(id, action);
    return true;
}

// The days one picks: no calendar, and anything else can be typed ("3 gün sonra", "15 ocak 14:30").
void App::show_note_days(uint64_t id) {
    const Note* n = notes_.find(id);
    if (!n || n->info) return;
    const Moment now = local_now();
    std::vector<Item> list;
    auto add = [&](const wchar_t* title, Day day) {
        const std::wstring target = L"note-day:" + iso_day(day);
        if (std::any_of(list.begin(), list.end(), [&](const Item& i) { return i.target == target; })) return;
        list.push_back(make_action(target, title, {}, kGlyphCalendar, date_label(day, true, now)));
    };
    const int wd = weekday(now.day);
    const CivilDay today = civil(now.day);
    add(loc(L"Today", L"Bugün"), now.day);
    add(loc(L"Tomorrow", L"Yarın"), now.day + 1);
    add(loc(L"Weekend", L"Hafta sonu"), now.day + (wd >= 5 ? 12 - wd : 5 - wd));
    add(loc(L"Next week", L"Haftaya"), now.day + 7 - wd);
    add(loc(L"End of the month", L"Ay sonu"), today.month == 12 ? make_day(today.year + 1, 1, 1) - 1 : make_day(today.year, today.month + 1, 1) - 1);
    if (n->due != kNoDay) list.push_back(make_action(L"note-day:none", loc(L"Remove the day", L"Tarihi kaldır"), {}, kGlyphNoDate));
    Item parent;
    parent.kind = ItemKind::Note;
    parent.key = L"note:" + std::to_wstring(id);
    parent.title = n->text;
    parent.target = L"note";
    launcher_.show_list(parent, std::move(list), loc(L"Or type: in 3 days, 15 january", L"Ya da yaz: 3 gün sonra, 15 ocak"), {}, [](const std::wstring& text) -> std::optional<Item> {
        const Moment t = local_now();
        const NoteDraft d = read_note(L"x " + text, t, {});
        if (d.due == kNoDay) return std::nullopt;
        const std::wstring target = L"note-day:" + iso_day(d.due) + (d.time == kNoTime ? L"" : L" " + time_text(d.time));
        return make_action(target, due_label_long(d.due, d.time, t), {}, d.time == kNoTime ? kGlyphCalendar : kGlyphClock);
    });
}

// ---------------------------------------------------------------------------------------------
// In the results

Footer App::note_footer(const Item& item) const {
    using Do = FooterHint::Do;
    Footer f;
    f.quiet = true;
    if (item.key == kNewNoteKey) {
        f.all = true;
        f.left = quick_info_ ? loc(L"Added to your notes", L"Bilgi notlarına eklenir") : loc(L"Added to your tasks", L"Yapılacaklara eklenir");
        FooterHint stay{L"Shift+Enter", loc(L"Add, next one", L"Ekle, devam et"), Do::Key};
        stay.vk = VK_RETURN;
        stay.shift = true;
        f.hints = {{L"Enter", loc(L"Add", L"Ekle"), Do::Activate}, stay};
        return f;
    }
    if (item.key == kFallbackKey) {
        f.left = loc(L"What you typed is not lost", L"Yazdığın kaybolmasın");
        f.hints = {{L"Enter", loc(L"Add", L"Ekle"), Do::Activate}};
        return f;
    }
    if (const Note* n = notes_.find(note_id(item))) f.left = n->info ? loc(L"Note", L"Bilgi notu") : note_state_name(n->state);
    f.hints = {{L"Enter", loc(L"Open in the notes", L"Notlarda aç"), Do::Activate}, {L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions}};
    return f;
}

RowInfo App::note_row_info(const Item& item) const {
    RowInfo info;
    const Note* n = notes_.find(note_id(item));
    if (!n || n->info) return info;
    const Moment now = local_now();
    if (!n->tag.empty()) info.tags.push_back({n->tag});
    if (n->due != kNoDay) info.tags.push_back({due_label(n->due, n->time, now), note_late(*n, now) ? RowTag::Tone::Orange : RowTag::Tone::Normal});
    return info;
}

void App::add_note_preview(const Item& item, Preview& pv) const {
    const Note* n = notes_.find(note_id(item));
    if (!n) return;
    const Moment now = local_now();
    if (!n->info) pv.meta.push_back({loc(L"State", L"Durum"), note_state_name(n->state)});
    if (n->due != kNoDay) pv.meta.push_back({loc(L"Day", L"Tarih"), due_label_long(n->due, n->time, now), note_late(*n, now) ? RowTag::Tone::Orange : RowTag::Tone::Normal});
    if (n->priority) pv.meta.push_back({loc(L"Priority", L"Öncelik"), loc(L"Yes", L"Öncelikli")});
    if (!n->tag.empty()) pv.meta.push_back({loc(L"Project", L"Proje"), n->tag});
    pv.code = n->body;
}

}  // namespace kamil
