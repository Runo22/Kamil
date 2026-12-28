#include "core/notes.h"

#include <algorithm>
#include <optional>

#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr wchar_t kMask = 1;  // what was understood already, for the readers after it

bool space(wchar_t c) { return c == L' ' || c == L'\t'; }

// The folded text with quoted parts masked: "\"yarın\" kelimesini çevir" keeps its word.
std::wstring readable(std::wstring_view typed) {
    std::wstring f = fold(typed);
    for (size_t a = f.find(L'"'); a != std::wstring::npos;) {
        const size_t b = f.find(L'"', a + 1);
        if (b == std::wstring::npos) break;
        std::fill(f.begin() + static_cast<std::ptrdiff_t>(a), f.begin() + static_cast<std::ptrdiff_t>(b) + 1, kMask);
        a = f.find(L'"', b + 1);
    }
    return f;
}

struct Token {
    size_t begin = 0, end = 0;
};
std::vector<Token> tokens_of(std::wstring_view s) {
    std::vector<Token> out;
    for (size_t i = 0; i < s.size();) {
        while (i < s.size() && space(s[i])) ++i;
        const size_t b = i;
        while (i < s.size() && !space(s[i])) ++i;
        if (i > b) out.push_back({b, i});
    }
    return out;
}

void mask(std::wstring& f, size_t begin, size_t end) {
    for (size_t i = begin; i < end && i < f.size(); ++i) f[i] = kMask;
}

// The text without the given ranges: single spaces, no punctuation left hanging at the ends ("yarın: rapor").
std::wstring without(std::wstring_view s, std::vector<NoteSpan> cut) {
    std::sort(cut.begin(), cut.end(), [](const NoteSpan& a, const NoteSpan& b) { return a.begin < b.begin; });
    std::wstring raw;
    size_t at = 0;
    for (const NoteSpan& c : cut) {
        raw += s.substr(at, c.begin - at);
        raw += L' ';
        at = c.end;
    }
    raw += s.substr(at);
    std::wstring out;
    for (const wchar_t c : raw) {
        if (space(c) || c == L'\n' || c == L'\r') {
            if (!out.empty() && out.back() != L' ') out += L' ';
        } else {
            out += c;
        }
    }
    auto hanging = [](wchar_t c) { return c == L' ' || c == L',' || c == L';' || c == L':'; };
    while (!out.empty() && hanging(out.back())) out.pop_back();
    size_t b = 0;
    while (b < out.size() && hanging(out[b])) ++b;
    return out.substr(b);
}

// "#sen" -> "SensorUI", "#motork" -> "Motor-Kart": the project with that name, else the first that starts with it, else as
// typed.
std::wstring complete_tag(std::wstring_view typed, const std::vector<std::wstring>& projects) {
    auto plain = [](std::wstring s) {
        std::erase_if(s, [](wchar_t c) { return c == L'-' || c == L'_' || c == L'.'; });
        return s;
    };
    const std::wstring f = fold(typed), g = plain(f);
    for (const auto& p : projects)
        if (in_project(typed, p)) return project_tag(p);
    for (const auto& p : projects)
        if (fold(project_tag(p)).rfind(f, 0) == 0) return project_tag(p);
    for (const auto& p : projects)
        if (!g.empty() && plain(fold(project_tag(p))).rfind(g, 0) == 0) return project_tag(p);
    return std::wstring(typed);
}

bool is_priority(std::wstring_view token) { return !token.empty() && token.size() <= 3 && token.find_first_not_of(L'!') == std::wstring_view::npos; }

// "#SensorUI" -> "SensorUI", without the comma after it. Empty for what a developer writes with '#' that is no
// project: "PR #45", "#include sırası", "#FF8800".
std::wstring_view tag_of(std::wstring_view token) {
    if (token.size() < 2 || token[0] != L'#') return {};
    token.remove_prefix(1);
    while (!token.empty() && std::wstring_view(L",.;:)!?").find(token.back()) != std::wstring_view::npos) token.remove_suffix(1);
    if (token.empty() || token[0] == L'#' || token[0] == L'-' || token[0] == L'/' || token[0] == kMask) return {};
    const std::wstring f = fold(token);
    const bool any_digit = f.find_first_of(L"0123456789") != std::wstring::npos, number = f.find_first_not_of(L"0123456789") == std::wstring::npos;
    const bool color = any_digit && f.find_first_not_of(L"0123456789abcdef") == std::wstring::npos && (f.size() == 3 || f.size() == 4 || f.size() == 6 || f.size() == 8);
    if (number || color) return {};
    for (const wchar_t* word : {L"include", L"define", L"undef", L"pragma", L"if", L"ifdef", L"ifndef", L"else", L"elif", L"endif", L"error"})
        if (f == word) return {};
    return token;
}
// The last one counts, in what is typed and in the file alike: that is where the file has it.
template <class T>
const Token* tag_token(const T& tokens, std::wstring_view f) {
    const Token* last = nullptr;
    for (const Token& t : tokens)
        if (!tag_of(f.substr(t.begin, t.end - t.begin)).empty()) last = &t;
    return last;
}

std::vector<std::wstring> split_lines(std::wstring_view s) {
    std::vector<std::wstring> out;
    size_t at = 0;
    for (;;) {
        const size_t e = s.find(L'\n', at);
        out.emplace_back(s.substr(at, e == std::wstring_view::npos ? std::wstring_view::npos : e - at));
        if (e == std::wstring_view::npos) return out;
        at = e + 1;
    }
}

size_t indent_of(std::wstring_view line) {
    size_t n = 0;
    for (const wchar_t c : line) {
        if (c == L' ') ++n;
        else if (c == L'\t') n += 4;
        else return n;
    }
    return n;
}

bool blank(std::wstring_view line) { return line.find_first_not_of(L" \t") == std::wstring_view::npos; }

// "[1] ...", "[x] ...", "[a](...": what a line would be taken for something else with. A plain note that begins so is
// written with a backslash in front, as Markdown does.
bool like_a_box(std::wstring_view s) {
    if (s.empty() || s[0] != L'[') return false;
    return (s.size() >= 3 && s[2] == L']' && (s.size() == 3 || space(s[3]))) || (s.find(L"](") != std::wstring_view::npos && s.find(L']') < 3);
}
bool like_an_escaped_box(std::wstring_view s) {
    const size_t at = s.find_first_not_of(L'\\');
    return at != std::wstring_view::npos && at > 0 && like_a_box(s.substr(at));
}

// "- [ ] text" / "* text" at the start of a line; nullopt: not a note.
std::optional<Note> read_line(std::wstring_view line) {
    if (line.size() < 3 || (line[0] != L'-' && line[0] != L'*' && line[0] != L'+') || line[1] != L' ') return std::nullopt;
    std::wstring_view rest = trim(line.substr(2));
    if (rest.empty()) return std::nullopt;
    Note n;
    n.info = true;
    if (rest.size() >= 3 && rest[0] == L'[' && rest[2] == L']' && (rest.size() == 3 || space(rest[3]))) {
        const wchar_t c = rest[1];
        n.info = false;
        if (c == L'x' || c == L'X') n.state = NoteState::Done;
        else if (c == L'/') n.state = NoteState::Doing;
        else if (c == L'~') n.state = NoteState::Waiting;
        else if (c != L' ') return std::nullopt;  // "[a] link text" and boxes of other programs: not ours
        rest = trim(rest.substr(3));
        if (rest.empty()) return std::nullopt;
    } else if (like_a_box(rest)) {
        return std::nullopt;
    } else if (like_an_escaped_box(rest)) {
        rest.remove_prefix(1);
    }
    // "(2026-12-28 09:12)" at the end of a finished one.
    if (n.state == NoteState::Done && rest.back() == L')') {
        const size_t open = rest.rfind(L'(');
        const std::wstring_view stamp = open == std::wstring_view::npos ? std::wstring_view() : rest.substr(open + 1, rest.size() - open - 2);
        if (stamp.size() >= 10)
            if (const auto day = parse_iso_day(stamp.substr(0, 10)); day && (stamp.size() == 10 || (stamp.size() == 16 && stamp[10] == L' '))) {
                const auto clock = stamp.size() == 16 ? parse_clock(stamp.substr(11)) : std::optional<int>(kNoTime);
                if (clock) {
                    n.done_day = *day;
                    n.done_time = *clock;
                    rest = trim(rest.substr(0, open));
                }
            }
    }
    std::vector<NoteSpan> cut;
    const std::wstring f = readable(rest);
    const auto tokens = tokens_of(f);
    const Token* tag = tag_token(tokens, f);
    auto day_in = [&](const Token& t) { return f[t.begin] == L'@' ? parse_iso_day(std::wstring_view(f).substr(t.begin + 1, t.end - t.begin - 1)) : std::optional<Day>(); };
    size_t due = tokens.size();  // the last "@day" counts, as with the project: that is where it is written
    for (size_t i = 0; i < tokens.size() && !n.info; ++i)
        if (day_in(tokens[i])) due = i;
    for (size_t i = 0; i < tokens.size(); ++i) {
        const Token t = tokens[i];
        const std::wstring_view s = std::wstring_view(f).substr(t.begin, t.end - t.begin);
        if (!n.info && is_priority(s)) {
            n.priority = true;
            cut.push_back({t.begin, t.end, NoteSpan::Kind::Priority});
        } else if (&tokens[i] == tag) {
            n.tag = std::wstring(tag_of(rest.substr(t.begin, t.end - t.begin)));
            cut.push_back({t.begin, t.end, NoteSpan::Kind::Tag});
        } else if (i == due) {
            n.due = *day_in(t);
            size_t end = t.end;
            if (i + 1 < tokens.size()) {
                const Token u = tokens[i + 1];
                if (const auto clock = parse_clock(std::wstring_view(f).substr(u.begin, u.end - u.begin))) {
                    n.time = *clock;
                    end = u.end;
                    ++i;
                }
            }
            cut.push_back({t.begin, end, NoteSpan::Kind::Day});
        }
    }
    if (cut.empty()) {
        n.text = std::wstring(rest);
    } else {
        n.text = without(rest, cut);
        if (n.text.empty()) {  // only "#ev" or "@2027-01-05": that is the text; a task in the file is never left out
            n.due = kNoDay;
            n.time = kNoTime;
            std::erase_if(cut, [](const NoteSpan& c) { return c.kind == NoteSpan::Kind::Day; });
            n.text = without(rest, cut);
        }
        if (n.text.empty()) {
            n.text = std::wstring(rest);
            n.tag.clear();
            n.priority = false;
        }
    }
    return n;
}

}  // namespace

std::wstring project_tag(std::wstring_view name) {
    std::wstring s;
    for (const wchar_t c : name) {
        const bool other = space(c) || std::wstring_view(L"#\"'()[]{},;:!?@/\\").find(c) != std::wstring_view::npos;
        if (!other) s += c;
        else if (!s.empty() && s.back() != L'-') s += L'-';
    }
    while (!s.empty() && (s.back() == L'-' || s.back() == L'.')) s.pop_back();
    if (!s.empty() && tag_of(L"#" + s).size() != s.size()) s += L'_';  // "2048", "include": no project on its own
    return s;
}

bool in_project(std::wstring_view tag, std::wstring_view name) {
    const std::wstring f = fold(tag);
    return !f.empty() && (f == fold(project_tag(name)) || f == fold(name));
}

// ---------------------------------------------------------------------------------------------
// Typed text

NoteDraft read_note(std::wstring_view typed, Moment now, const std::vector<std::wstring>& projects, bool info) {
    NoteDraft d;
    std::wstring f = readable(typed);
    const auto tokens = tokens_of(f);
    const Token* tag = tag_token(tokens, f);
    for (const Token& t : tokens) {
        if (!info && is_priority(std::wstring_view(f).substr(t.begin, t.end - t.begin))) {
            d.priority = true;
            d.spans.push_back({t.begin, t.end, NoteSpan::Kind::Priority});
        } else if (&t == tag) {
            d.tag = complete_tag(tag_of(typed.substr(t.begin, t.end - t.begin)), projects);
            d.spans.push_back({t.begin, t.end, NoteSpan::Kind::Tag});
        }
    }
    for (const NoteSpan& s : d.spans) mask(f, s.begin, s.end);
    if (!info) {
        const When w = find_when(f, now);
        std::vector<NoteSpan> with = d.spans;
        bool urgent = false;
        auto take = [&](TextRange r, NoteSpan::Kind kind) {
            auto ends = [&](size_t i) { return i >= typed.size() || space(typed[i]); };
            // What would be left hanging goes with it: "(yarın)", "yarın, sonra ...". "yarın!" is a priority as well.
            if (r.begin > 0 && typed[r.begin - 1] == L'(' && r.end < typed.size() && typed[r.end] == L')') --r.begin, ++r.end;
            if (!ends(r.end) && std::wstring_view(L",;:.").find(typed[r.end]) != std::wstring_view::npos && ends(r.end + 1)) ++r.end;
            with.push_back({r.begin, r.end, kind});
            size_t e = r.end;
            while (e < typed.size() && typed[e] == L'!') ++e;
            if (e > r.end && e <= r.end + 3 && ends(e)) {
                with.push_back({r.end, e, NoteSpan::Kind::Priority});
                urgent = true;
            }
        };
        if (w.day_at) take(*w.day_at, NoteSpan::Kind::Day);
        if (w.time_at) take(*w.time_at, NoteSpan::Kind::Time);
        // Only "yarın": that is the text, not a day without a task.
        if (with.size() > d.spans.size() && !without(typed, with).empty()) {
            d.spans = std::move(with);
            d.priority |= urgent;
            d.due = w.day;
            d.time = w.time;
            // A time without a day: today, or tomorrow when it has passed.
            if (d.time != kNoTime && d.due == kNoDay) d.due = now.day + (d.time > now.minute ? 0 : 1);
        }
        // "süt al!", "!süt al": the mark without its space, at either end of what is left. "dikkat! kart sıcak" says it, "!important" is CSS.
        auto free = [&](size_t i) {
            return !space(typed[i]) && std::none_of(d.spans.begin(), d.spans.end(), [&](const NoteSpan& s) { return i >= s.begin && i < s.end; });
        };
        size_t a = 0, b = typed.size();
        while (a < b && !free(a)) ++a;
        while (b > a && !free(b - 1)) --b;
        size_t first = a, last = b;
        while (first < b && f[first] == L'!') ++first;
        while (last > first && f[last - 1] == L'!') --last;
        const std::wstring_view word = std::wstring_view(f).substr(first, last - first);
        auto starts = [&](std::wstring_view w) { return word.substr(0, w.size()) == w; };
        if (first > a && first - a <= 3 && !word.empty() && std::wstring_view(L"=([.").find(word[0]) == std::wstring_view::npos && !starts(L"important") && !starts(L"include"))
            d.spans.push_back({a, first, NoteSpan::Kind::Priority}), d.priority = true;
        if (last < b && b - last <= 3 && !word.empty() && word.back() != kMask) d.spans.push_back({last, b, NoteSpan::Kind::Priority}), d.priority = true;
    }
    std::sort(d.spans.begin(), d.spans.end(), [](const NoteSpan& a, const NoteSpan& b) { return a.begin < b.begin; });
    d.text = without(typed, d.spans);
    return d;
}

std::wstring note_words(const Note& n, Moment now) {
    const std::wstring day = n.info ? std::wstring() : due_words(n.due, n.time, now);
    const std::wstring rest = std::wstring(n.priority && !n.info ? L" !" : L"") + (n.tag.empty() ? L"" : L" #" + n.tag);
    if (day.empty()) return n.text + rest;
    // "cuma toplantısını hazırla", due tomorrow: the first day in a sentence counts, so its own goes first. On a Sunday
    // that is "pazar günü": "pazar" before another word is a market. The date itself is never mistaken.
    const std::wstring clock = n.time == kNoTime ? std::wstring() : L" " + time_text(n.time), after = L" " + n.text + rest;
    std::vector<std::wstring> ways = {n.text + L" " + day + rest, day + after};
    if (weekday(n.due) == 6 && n.due > now.day && n.due - now.day < 7) ways.push_back(loc(L"sunday", L"pazar günü") + clock + after);
    ways.push_back(iso_day(n.due) + clock + after);
    for (const bool strict : {true, false})  // the text as well, unless no way keeps it
        for (const std::wstring& s : ways)
            if (const NoteDraft d = read_note(s, now, {}); d.due == n.due && d.time == n.time && (!strict || d.text == n.text)) return s;
    return ways.back();
}

// ---------------------------------------------------------------------------------------------
// The list

const wchar_t* note_group_name(NoteGroup g) {
    switch (g) {
        case NoteGroup::Late: return loc(L"Late", L"Geç kaldı");
        case NoteGroup::Today: return loc(L"Today", L"Bugün");
        case NoteGroup::Priority: return loc(L"Priority", L"Öncelikli");
        case NoteGroup::Next: return loc(L"Next up", L"Sırada");
        case NoteGroup::ThisWeek: return loc(L"This week", L"Bu hafta");
        case NoteGroup::NextWeek: return loc(L"Next week", L"Haftaya");
        case NoteGroup::Later: return loc(L"Later", L"Daha sonra");
        case NoteGroup::Waiting: return loc(L"Waiting", L"Bekliyor");
    }
    return L"";
}

const wchar_t* note_state_name(NoteState s) {
    switch (s) {
        case NoteState::Todo: return loc(L"To do", L"Yapılacak");
        case NoteState::Doing: return loc(L"Doing", L"Sürüyor");
        case NoteState::Waiting: return loc(L"Waiting", L"Bekliyor");
        case NoteState::Done: return loc(L"Done", L"Bitti");
    }
    return L"";
}

bool note_late(const Note& n, Moment now) {
    if (n.info || n.state == NoteState::Done || n.due == kNoDay) return false;
    return n.due < now.day || (n.due == now.day && n.time != kNoTime && n.time < now.minute);
}

NoteGroup note_group(const Note& n, Moment now) {
    if (n.state == NoteState::Doing) return NoteGroup::Today;
    if (n.state == NoteState::Waiting && (n.due == kNoDay || n.due > now.day)) return NoteGroup::Waiting;
    if (n.due == kNoDay) return n.priority ? NoteGroup::Priority : NoteGroup::Next;
    if (note_late(n, now)) return NoteGroup::Late;
    const Day sunday = now.day + 6 - weekday(now.day);
    if (n.due == now.day) return NoteGroup::Today;
    return n.due <= sunday ? NoteGroup::ThisWeek : n.due <= sunday + 7 ? NoteGroup::NextWeek : NoteGroup::Later;
}

std::vector<NoteSection> note_sections(const std::vector<Note>& notes, Moment now) {
    std::vector<NoteSection> by(kNoteGroups);
    for (size_t g = 0; g < by.size(); ++g) by[g].group = static_cast<NoteGroup>(g);
    for (size_t i = 0; i < notes.size(); ++i)
        if (!notes[i].info && notes[i].state != NoteState::Done) by[static_cast<size_t>(note_group(notes[i], now))].notes.push_back(i);
    for (auto& s : by) {
        // The file's order counts, except where the day or the hour does.
        std::stable_sort(s.notes.begin(), s.notes.end(), [&](size_t a, size_t b) {
            const Note &x = notes[a], &y = notes[b];
            if (s.group == NoteGroup::Priority || s.group == NoteGroup::Next) return false;
            if (s.group == NoteGroup::Today) {
                const bool dx = x.state == NoteState::Doing, dy = y.state == NoteState::Doing;
                if (dx != dy) return dx;
                if (dx) return false;
                const int tx = x.time == kNoTime ? INT_MAX : x.time, ty = y.time == kNoTime ? INT_MAX : y.time;
                return tx < ty;
            }
            const Day ax = x.due == kNoDay ? INT_MAX : x.due, ay = y.due == kNoDay ? INT_MAX : y.due;
            if (ax != ay) return ax < ay;
            const int tx = x.time == kNoTime ? INT_MAX : x.time, ty = y.time == kNoTime ? INT_MAX : y.time;
            return tx < ty;
        });
    }
    std::erase_if(by, [](const NoteSection& s) { return s.notes.empty(); });
    return by;
}

std::vector<size_t> done_notes(const std::vector<Note>& notes) {
    std::vector<size_t> out;
    for (size_t i = 0; i < notes.size(); ++i)
        if (!notes[i].info && notes[i].state == NoteState::Done) out.push_back(i);
    std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) {
        const Note &x = notes[a], &y = notes[b];
        return x.done_day != y.done_day ? x.done_day > y.done_day : x.done_time > y.done_time;
    });
    return out;
}

std::vector<Note> with_held(std::vector<Note> notes, const std::vector<HeldTask>& held) {
    // The last one first: what was above it when it left may have left before it.
    for (auto h = held.rbegin(); h != held.rend(); ++h) {
        const auto at = std::find_if(notes.begin(), notes.end(), [&](const Note& n) { return n.id == h->before.id; });
        if (at == notes.end()) continue;
        notes.erase(at);
        const auto above = std::find_if(notes.begin(), notes.end(), [&](const Note& n) { return n.id == h->after; });
        notes.insert(above == notes.end() ? notes.begin() : above + 1, h->before);
    }
    return notes;
}

bool note_matches(const Note& n, std::wstring_view query) {
    const std::wstring hay = fold(n.text + L"\n" + n.body + L"\n" + n.tag);
    for (const Token& t : tokens_of(query)) {
        std::wstring_view w = query.substr(t.begin, t.end - t.begin);
        if (w.size() > 1 && w[0] == L'#') w.remove_prefix(1);
        if (hay.find(w) == std::wstring::npos) return false;
    }
    return true;
}

DoneReport done_report(const std::vector<Note>& notes, Moment now) {
    DoneReport r;
    const Day monday = now.day - weekday(now.day);
    r.last_week = weekday(now.day) == 0;
    const Day from = r.last_week ? monday - 7 : monday, to = from + 6;
    r.text = fmt(r.last_week ? loc(L"Done last week ({} – {})", L"Geçen hafta bitenler ({} – {})") : loc(L"Done this week ({} – {})", L"Bu hafta bitenler ({} – {})"),
                 date_label(from, false, now), date_label(to, false, now));
    auto done = done_notes(notes);
    std::reverse(done.begin(), done.end());  // a report goes forward in time
    for (const size_t i : done) {
        const Note& n = notes[i];
        if (n.done_day == kNoDay || n.done_day < from || n.done_day > to) continue;
        ++r.count;
        r.text += L"\n- " + n.text + (n.tag.empty() ? L"" : L" (" + n.tag + L")");
    }
    return r;
}

// ---------------------------------------------------------------------------------------------
// The file

NoteBook::Part NoteBook::part_of(const Note& n) { return n.info ? Part::Info : n.state == NoteState::Done ? Part::Done : Part::Tasks; }

std::optional<NoteBook::Part> NoteBook::heading(const Entry& entry) {
    if (entry.id || entry.lines.empty() || entry.lines[0].empty() || entry.lines[0][0] != '#') return std::nullopt;
    const std::wstring line = widen(entry.lines[0]);
    size_t n = 0;
    while (n < line.size() && line[n] == L'#') ++n;
    if (n >= line.size() || line[n] != L' ') return std::nullopt;
    const std::wstring f = fold(trim(std::wstring_view(line).substr(n)));
    if (f == L"yapilacak" || f == L"yapilacaklar" || f == L"to do" || f == L"todo" || f == L"tasks") return Part::Tasks;
    if (f == L"bilgi notlari" || f == L"notlar" || f == L"notes") return Part::Info;
    if (f == L"bitti" || f == L"bitenler" || f == L"done") return Part::Done;
    return std::nullopt;
}

std::vector<std::string> NoteBook::write(const Note& n) {
    std::wstring s = L"- ";
    if (!n.info) s += n.state == NoteState::Done ? L"[x] " : n.state == NoteState::Doing ? L"[/] " : n.state == NoteState::Waiting ? L"[~] " : L"[ ] ";
    if (n.priority && !n.info) s += L"! ";
    if (n.info && (like_a_box(n.text) || like_an_escaped_box(n.text))) s += L'\\';
    s += n.text;
    if (!n.tag.empty()) s += L" #" + n.tag;
    if (!n.info && n.due != kNoDay) s += L" @" + iso_day(n.due) + (n.time == kNoTime ? L"" : L" " + time_text(n.time));
    if (!n.info && n.state == NoteState::Done && n.done_day != kNoDay)
        s += L" (" + iso_day(n.done_day) + (n.done_time == kNoTime ? L"" : L" " + time_text(n.done_time)) + L")";
    std::vector<std::string> lines{narrow(s)};
    if (!n.body.empty())
        for (const auto& l : split_lines(n.body)) lines.push_back(blank(l) ? std::string() : std::string(n.info ? 2 : 6, ' ') + narrow(l));
    return lines;
}

void NoteBook::load(std::string_view utf8, const NoteBook* before) {
    entries_.clear();
    bom_ = utf8.substr(0, 3) == "\xEF\xBB\xBF";
    if (bom_) utf8.remove_prefix(3);
    crlf_ = utf8.empty() || utf8.find("\r\n") != std::string_view::npos || utf8.find('\n') == std::string_view::npos;
    std::vector<std::string> raw;
    std::vector<std::wstring> lines;
    for (size_t at = 0; at < utf8.size();) {
        const size_t end = std::min(utf8.find('\n', at), utf8.size());
        std::string_view line = utf8.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        raw.emplace_back(line);
        lines.push_back(widen(line));
        at = end + 1;
    }
    if (before) next_id_ = std::max(next_id_, before->next_id_);

    for (size_t i = 0; i < lines.size();) {
        Entry e;
        auto note = read_line(lines[i]);
        e.lines.push_back(raw[i]);
        const size_t first = ++i;  // of its further lines
        if (!note) {
            entries_.push_back(std::move(e));
            continue;
        }
        // Its further lines: indented below it, blank lines between them included.
        for (size_t j = i; j < lines.size(); ++j) {
            if (blank(lines[j])) continue;
            if (indent_of(lines[j]) < 2) break;
            for (; i <= j; ++i) e.lines.push_back(raw[i]);
        }
        size_t indent = std::wstring::npos;
        for (size_t k = first; k < i; ++k)
            if (!blank(lines[k])) indent = std::min(indent, indent_of(lines[k]));
        for (size_t k = first; k < i; ++k) {
            std::wstring_view l = lines[k];
            for (size_t n = 0; n < indent && !l.empty() && space(l[0]);) {
                n += l[0] == L'\t' ? 4 : 1;
                l.remove_prefix(1);
            }
            note->body += (k > first ? L"\n" : L"") + std::wstring(blank(l) ? std::wstring_view() : l);
        }
        e.note = std::move(*note);
        entries_.push_back(std::move(e));
    }

    // Ids: the same note as before keeps its own, first by its content, then a changed one by its text.
    std::vector<const Entry*> old;
    if (before)
        for (const auto& e : before->entries_)
            if (e.id) old.push_back(&e);
    auto adopt = [&](auto same) {
        for (auto& e : entries_) {
            if (e.id || e.note.text.empty()) continue;
            for (auto& o : old)
                if (o && same(o->note, e.note)) {
                    e.id = o->id;
                    o = nullptr;
                    break;
                }
        }
    };
    adopt([](const Note& a, const Note& b) { return a.text == b.text && a.body == b.body && a.info == b.info && a.state == b.state && a.due == b.due; });
    adopt([](const Note& a, const Note& b) { return a.text == b.text; });
    for (auto& e : entries_) {
        if (!e.id && !e.note.text.empty()) e.id = next_id_++;
        e.note.id = e.id;
    }
}

std::string NoteBook::save() const {
    std::string out = bom_ ? "\xEF\xBB\xBF" : "";
    for (const auto& e : entries_)
        for (const auto& l : e.lines) {
            out += l;
            out += crlf_ ? "\r\n" : "\n";
        }
    return out;
}

std::vector<Note> NoteBook::notes() const {
    std::vector<Note> out;
    for (const auto& e : entries_)
        if (e.id) out.push_back(e.note);
    return out;
}

const Note* NoteBook::find(uint64_t id) const {
    const size_t i = index_of(id);
    return i == std::string::npos ? nullptr : &entries_[i].note;
}

bool NoteBook::empty() const {
    return std::none_of(entries_.begin(), entries_.end(), [](const Entry& e) { return e.id != 0; });
}

size_t NoteBook::index_of(uint64_t id) const {
    if (id)
        for (size_t i = 0; i < entries_.size(); ++i)
            if (entries_[i].id == id) return i;
    return std::string::npos;
}

int NoteBook::line_of(uint64_t id) const {
    int line = 1;
    for (const auto& e : entries_) {
        if (id && e.id == id) return line;
        line += static_cast<int>(e.lines.size());
    }
    return 0;
}

size_t NoteBook::top_of(Part part) {
    auto blank_line = [](const Entry& e) { return e.lines.back().find_first_not_of(" \t") == std::string::npos; };
    auto at_heading = [&](Part p) {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (heading(entries_[i]) == p) return i;
        return std::string::npos;
    };
    size_t i = at_heading(part);
    if (i == std::string::npos) {
        // The parts are written in the order tasks, notes, done: before the first heading of a later part, else at
        // the end of the file.
        size_t at = entries_.size();
        for (int p = static_cast<int>(part) + 1; p <= static_cast<int>(Part::Done); ++p)
            if (const size_t h = at_heading(static_cast<Part>(p)); h != std::string::npos) at = std::min(at, h);
        // A file of loose notes without any heading: they stay on top as they are.
        const wchar_t* name = part == Part::Tasks ? loc(L"# To do", L"# Yapılacak") : part == Part::Info ? loc(L"# Notes", L"# Bilgi notları") : loc(L"# Done", L"# Bitti");
        auto line = [](std::wstring_view text) {
            Entry e;
            e.lines.push_back(narrow(text));
            return e;
        };
        std::vector<Entry> add;
        const bool after_text = at > 0 && !blank_line(entries_[at - 1]);
        if (after_text) add.push_back(line(L""));
        add.push_back(line(name));
        i = at + add.size() - 1;
        if (at < entries_.size()) add.push_back(line(L""));
        entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(at), std::make_move_iterator(add.begin()), std::make_move_iterator(add.end()));
    }
    ++i;
    while (i < entries_.size() && !entries_[i].id && blank_line(entries_[i]) && i + 1 < entries_.size() && entries_[i + 1].id) ++i;  // "# To do", a blank line, notes
    return i;
}

namespace {

// One line of text, no blank lines around the body.
void tidy(Note& n) {
    n.text = without(n.text, {});
    std::erase(n.body, L'\r');
    size_t e = n.body.size();
    while (e > 0 && (space(n.body[e - 1]) || n.body[e - 1] == L'\n')) --e;
    n.body.resize(e);
    size_t b = 0;
    for (size_t i = 0; i < n.body.size() && (space(n.body[i]) || n.body[i] == L'\n'); ++i)
        if (n.body[i] == L'\n') b = i + 1;
    n.body.erase(0, b);
}

}  // namespace

uint64_t NoteBook::add(Note note) {
    tidy(note);
    if (note.text.empty()) return 0;
    Entry e;
    if (!note.id || index_of(note.id) != std::string::npos) note.id = next_id_++;
    next_id_ = std::max(next_id_, note.id + 1);
    e.id = note.id;
    e.lines = write(note);
    e.note = std::move(note);
    const size_t at = top_of(part_of(e.note));
    const uint64_t id = e.id;
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(at), std::move(e));
    return id;
}

bool NoteBook::change(const Note& changed) {
    Note note = changed;
    tidy(note);
    const size_t i = index_of(note.id);
    if (i == std::string::npos || note.text.empty()) return false;
    if (entries_[i].note == note) return true;
    const bool moves = part_of(entries_[i].note) != part_of(note);
    entries_[i].note = note;
    entries_[i].lines = write(note);
    if (moves) to_top(note.id);
    return true;
}

bool NoteBook::remove(uint64_t id) {
    const size_t i = index_of(id);
    if (i == std::string::npos) return false;
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
    return true;
}

void NoteBook::to_top(uint64_t id) {
    const size_t i = index_of(id);
    if (i == std::string::npos) return;
    Entry e = std::move(entries_[i]);
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
    const size_t at = top_of(part_of(e.note));
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(at), std::move(e));
}

bool NoteBook::revert(const NoteBook& before, const NoteBook& after) {
    const uint64_t next = std::max({next_id_, before.next_id_, after.next_id_});
    const std::string start = save();
    if (start == after.save()) {  // nothing else happened since
        *this = before;
        next_id_ = next;
        return true;
    }
    next_id_ = next;
    // What was added goes; of what was changed, only that part goes back.
    for (const Entry& e : after.entries_) {
        const Note *old = before.find(e.id), *now = find(e.id);
        if (!now) continue;
        if (!old) {
            remove(e.id);
            continue;
        }
        Note n = *now;
        auto back = [&](auto Note::*field) {
            if (old->*field != e.note.*field) n.*field = old->*field;
        };
        back(&Note::info), back(&Note::state), back(&Note::priority), back(&Note::text), back(&Note::body), back(&Note::tag);
        back(&Note::due), back(&Note::time), back(&Note::done_day), back(&Note::done_time);
        change(n);
    }
    // What was deleted comes back, what was put elsewhere returns: beside the note of its part it stood beside.
    auto beside = [](const NoteBook& book, uint64_t id) {
        std::pair<uint64_t, uint64_t> ids{0, 0};  // above, below
        const size_t at = book.index_of(id);
        if (at == std::string::npos) return ids;
        const Part part = part_of(book.entries_[at].note);
        for (size_t i = at; i-- > 0 && !ids.first;)
            if (book.entries_[i].id && part_of(book.entries_[i].note) == part) ids.first = book.entries_[i].id;
        for (size_t i = at + 1; i < book.entries_.size() && !ids.second; ++i)
            if (book.entries_[i].id && part_of(book.entries_[i].note) == part) ids.second = book.entries_[i].id;
        return ids;
    };
    for (const Entry& e : before.entries_) {
        if (!e.id) continue;
        const auto [above, below] = beside(before, e.id);
        const bool deleted = after.index_of(e.id) == std::string::npos;
        if (deleted ? index_of(e.id) != std::string::npos : beside(after, e.id).first == above || index_of(e.id) == std::string::npos) continue;
        if (deleted) add(e.note);
        if (index_of(above) != std::string::npos) place(e.id, above, true);
        else if (deleted && index_of(below) != std::string::npos) place(e.id, below, false);
    }
    return save() != start;
}

size_t NoteBook::add_missing(const NoteBook& other) {
    size_t count = 0;
    std::vector<Note> notes = other.notes();
    std::reverse(notes.begin(), notes.end());  // each goes on top
    for (Note& n : notes) {
        if (std::any_of(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.id && e.note.text == n.text && e.note.info == n.info; })) continue;
        n.id = 0;
        if (add(std::move(n))) ++count;
    }
    return count;
}

bool NoteBook::place(uint64_t id, uint64_t other, bool after) {
    const size_t i = index_of(id);
    if (i == std::string::npos || id == other || index_of(other) == std::string::npos) return false;
    Entry e = std::move(entries_[i]);
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
    const size_t at = index_of(other) + (after ? 1 : 0);
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(at), std::move(e));
    return true;
}

}  // namespace kamil
