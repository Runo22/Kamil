#pragma once

// Notes: tasks (with a box) and plain notes, kept in one Markdown file the user may edit as well.
//
//   # Yapılacak
//   - [/] ! COM port zaman aşımını düzelt #SensorUI @2026-12-28
//         Zaman aşımı 500 ms.
//   - [ ] Test planı toplantısı @2026-12-28 14:15
//
//   # Bilgi notları
//   - Flash komutu
//     py D:\tools\flash.py --port COM7
//
//   # Bitti
//   - [x] Seri port günlüğünü temizle (2026-12-28 09:12)
//
// [ ] to do, [/] doing, [~] waiting, [x] done; "!" priority, "#" project, "@" day and time. Lines indented below
// a note belong to it. The order in the file is the order in the list. Everything else in the file (headings,
// blank lines, text) stays where it is, and a note that did not change keeps its lines byte by byte.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/when.h"

namespace kamil {

enum class NoteState : uint8_t { Todo, Doing, Waiting, Done };

struct Note {
    uint64_t id = 0;    // for this run of Kamil; not in the file
    bool info = false;  // a plain note: no box, no state, no day
    NoteState state = NoteState::Todo;
    bool priority = false;
    std::wstring text;
    std::wstring body;  // further lines, '\n' between them
    std::wstring tag;   // project, without '#'
    Day due = kNoDay;
    int time = kNoTime;
    Day done_day = kNoDay;  // Done: when, if the file says so
    int done_time = kNoTime;

    bool operator==(const Note&) const = default;
};

// A project's name as one word after '#': "Motor Kart" -> "Motor-Kart". Note::tag has this form.
std::wstring project_tag(std::wstring_view name);
bool in_project(std::wstring_view tag, std::wstring_view name);

// ---- what is typed

struct NoteSpan {
    enum class Kind : uint8_t { Priority, Tag, Day, Time };
    size_t begin = 0, end = 0;  // in the typed text
    Kind kind = Kind::Day;
};
struct NoteDraft {
    std::wstring text;  // without the words that were understood
    bool priority = false;
    std::wstring tag;
    Day due = kNoDay;
    int time = kNoTime;
    std::vector<NoteSpan> spans;  // in order
};
// "kartı yarın 14:30 dene ! #sen" -> "kartı dene", tomorrow 14:30, priority, SensorUI (completed from `projects`).
// The "!" may also stand right at either end: "kartı dene!". Text in double quotes is left alone. Of several "#words" the last is the project; "PR #45", "#include" and
// "#FF8800" are none. `info`: a plain note, only its #project is read.
NoteDraft read_note(std::wstring_view typed, Moment now, const std::vector<std::wstring>& projects, bool info = false);
// The note as it would be typed: the text of its edit field.
std::wstring note_words(const Note& note, Moment now);

// ---- the list

enum class NoteGroup : uint8_t { Late, Today, Priority, Next, ThisWeek, NextWeek, Later, Waiting };
inline constexpr size_t kNoteGroups = 8;
const wchar_t* note_group_name(NoteGroup group);
const wchar_t* note_state_name(NoteState state);

bool note_late(const Note& note, Moment now);  // its day, or its time today, has passed
// Which heading an open task stands under. What is being worked on is today's; what waits for somebody comes
// back when its day has come; a priority without a day has a heading of its own.
NoteGroup note_group(const Note& note, Moment now);

struct NoteSection {
    NoteGroup group = NoteGroup::Next;
    std::vector<size_t> notes;  // indexes into the list
};
std::vector<NoteSection> note_sections(const std::vector<Note>& notes, Moment now);  // only those that have notes
std::vector<size_t> done_notes(const std::vector<Note>& notes);                      // the latest first

// A task that was finished a moment ago: for that moment it is shown as and where it was, struck through.
struct HeldTask {
    Note before;
    uint64_t after = 0;  // the note above it in the file; 0: it was the first
};
// `notes` with the held ones back in their state and place. `held`: in the order they were finished.
std::vector<Note> with_held(std::vector<Note> notes, const std::vector<HeldTask>& held);

// Every word of the folded query is in the text, the body or the project.
bool note_matches(const Note& note, std::wstring_view folded_query);

// "Geçen hafta bitenler (21 Aralık – 27 Aralık)\n- ...": this week's, on a Monday last week's (that is when it is
// asked for).
struct DoneReport {
    bool last_week = false;
    size_t count = 0;
    std::wstring text;
};
DoneReport done_report(const std::vector<Note>& notes, Moment now);

// ---- the file

class NoteBook {
public:
    // `before`: the notes shown until now; the same note keeps its id, so the list does not lose its place.
    void load(std::string_view utf8, const NoteBook* before = nullptr);
    std::string save() const;

    std::vector<Note> notes() const;  // in file order
    const Note* find(uint64_t id) const;
    bool empty() const;

    // A new note goes on top: under its heading, which is added when the file has none. It keeps its id when it
    // brings a free one (new_id()). 0: it has no text.
    uint64_t add(Note note);
    uint64_t new_id() { return next_id_++; }
    void skip_ids(const NoteBook& other) { next_id_ = next_id_ > other.next_id_ ? next_id_ : other.next_id_; }  // those `other` gave stay free
    // Writes the changed note (text, body, state, day ...). It moves to the part of the file it now belongs to
    // when it was finished or reopened, or when it changed between task and plain note.
    bool change(const Note& note);
    bool remove(uint64_t id);
    void to_top(uint64_t id);                             // first in its part of the file
    bool place(uint64_t id, uint64_t other, bool after);  // right before / after another note
    int line_of(uint64_t id) const;                       // 1-based, to open the file there; 0: not in the file
    // Takes back what made `after` out of `before`. When nothing else happened since, this is `before` again; else only
    // that change goes back and what another program wrote meanwhile stays. false: there was nothing to take back.
    bool revert(const NoteBook& before, const NoteBook& after);
    // The notes of `other` that are not here (by their text), each on top of its part; how many.
    size_t add_missing(const NoteBook& other);

private:
    enum class Part : uint8_t { Tasks, Info, Done };
    struct Entry {  // a note with its lines, or one line that is none
        uint64_t id = 0;
        Note note;
        std::vector<std::string> lines;  // as in the file, also when they are not valid UTF-8
    };
    static Part part_of(const Note& note);
    static std::vector<std::string> write(const Note& note);
    size_t index_of(uint64_t id) const;    // npos: none
    size_t top_of(Part part);              // where a new note goes; adds the heading
    static std::optional<Part> heading(const Entry& entry);  // nullopt: not one of ours

    std::vector<Entry> entries_;
    uint64_t next_id_ = 1;
    bool crlf_ = true, bom_ = false;
};

}  // namespace kamil
