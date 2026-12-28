#include "core/when.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cwctype>

#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

// ---------------------------------------------------------------------------------------------
// Calendar

Day make_day(int year, int month, int day) {
    using namespace std::chrono;
    if (year < 1970 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31) return kNoDay;
    const year_month_day ymd{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)}, std::chrono::day{static_cast<unsigned>(day)}};
    if (!ymd.ok()) return kNoDay;
    return static_cast<Day>(sys_days{ymd}.time_since_epoch().count());
}

CivilDay civil(Day day) {
    using namespace std::chrono;
    const year_month_day ymd{sys_days{days{day}}};
    return {static_cast<int>(ymd.year()), static_cast<int>(static_cast<unsigned>(ymd.month())), static_cast<int>(static_cast<unsigned>(ymd.day()))};
}

int weekday(Day day) { return ((day + 3) % 7 + 7) % 7; }  // 1970-01-01 was a Thursday

namespace {

// `months` later, the same day of the month or the last one there is.
Day add_months(Day day, int months, int day_of_month = 0) {
    const CivilDay c = civil(day);
    const int index = c.year * 12 + (c.month - 1) + months;
    int d = day_of_month ? day_of_month : c.day;
    for (; d > 28; --d)
        if (const Day r = make_day(index / 12, index % 12 + 1, d); r != kNoDay) return r;
    return make_day(index / 12, index % 12 + 1, d);
}

Day month_end(Day day) { return add_months(day, 1, 1) - 1; }

// ---------------------------------------------------------------------------------------------
// Reading. The text is folded: "Salı günü" is "sali gunu".

bool is_quote(wchar_t c) { return c == L'\'' || c == 0x2019; }
bool is_alnum(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'_' || (c > 127 && std::iswalnum(static_cast<wint_t>(c))); }
bool is_num(wchar_t c) { return c >= L'0' && c <= L'9'; }

// One word: "cuma", "cuma'ya" (stem and suffix), "20dk", "15'ine".
struct Word {
    size_t begin = 0, end = 0;
    std::wstring_view stem, suffix;
    explicit operator bool() const { return end > begin; }
};

using List = std::initializer_list<std::wstring_view>;

bool any_of(std::wstring_view s, List list) { return std::find(list.begin(), list.end(), s) != list.end(); }

constexpr List kDative = {L"ya", L"ye", L"a", L"e"};
constexpr List kLocative = {L"da", L"de", L"ta", L"te"};

class Reader {
public:
    Reader(std::wstring_view text, Moment now) : f_(text), now_(now), monday_(now.day + 7 - weekday(now.day)) {}

    When read() {
        When w;
        size_t best_begin = f_.size() + 1, best_end = 0;
        for (size_t i = 0; i < f_.size() && best_end == 0; ++i) {
            if (!starts_here(i)) continue;
            const Found f = day_at(i);  // the longest reading that starts here
            if (!f.end) continue;
            best_begin = f.begin;
            best_end = f.end;
            w.day = f.day;
            w.time = f.time;
        }
        if (best_end) w.day_at = TextRange{best_begin - (best_begin > 0 && f_[best_begin - 1] == L'@' ? 1 : 0), best_end};
        // A time on its own, outside the words of the day.
        if (auto t = clock_time(best_begin, best_end)) {
            w.time = t->second;
            w.time_at = t->first;
        }
        return w;
    }

private:
    struct Found {
        size_t begin = 0, end = 0;
        Day day = kNoDay;
        int time = kNoTime;
    };

    // A word starts at i, after a space or an opening mark: not inside a path, a version or "main.cpp:12".
    bool starts_here(size_t i) const {
        if (!is_alnum(f_[i])) return false;
        if (i == 0) return true;
        const wchar_t p = f_[i - 1];
        if (p == L'@') return i == 1 || f_[i - 2] == L' ';  // "@2027-01-15" as in the file, "@yarın"
        return p == L' ' || p == L'\t' || p == L'(' || p == L',' || p == L';';
    }
    // ... and nothing that would make it part of something else follows.
    bool ends_here(size_t i) const {
        if (i >= f_.size()) return true;
        const wchar_t c = f_[i];
        if (c == L'.' || c == L',' || c == L':') return i + 1 >= f_.size() || f_[i + 1] == L' ';
        return !is_alnum(c) && !is_quote(c) && c != L'\\' && c != L'/' && c != L'-' && c != L'=' && c != L'@';
    }
    size_t skip_spaces(size_t i) const {
        while (i < f_.size() && (f_[i] == L' ' || f_[i] == L'\t')) ++i;
        return i;
    }
    Word word(size_t i) const {
        Word w;
        w.begin = w.end = i;
        while (w.end < f_.size() && is_alnum(f_[w.end])) ++w.end;
        w.stem = f_.substr(i, w.end - i);
        if (w.end > i && w.end + 1 < f_.size() && is_quote(f_[w.end]) && is_alnum(f_[w.end + 1]) && !is_num(f_[w.end + 1])) {
            size_t j = w.end + 1;
            while (j < f_.size() && is_alnum(f_[j])) ++j;
            w.suffix = f_.substr(w.end + 1, j - w.end - 1);
            w.end = j;
        }
        return w;
    }
    // The word after position i (one or more spaces between), empty at the end of the text.
    Word next(size_t i) const {
        const size_t j = skip_spaces(i);
        return j > i && j < f_.size() ? word(j) : Word{};
    }
    // "cuma", "cumaya", "cuma'ya": the base with nothing or one of the suffixes.
    static bool form(const Word& w, std::wstring_view base, List suffixes = {}) {
        if (w.stem.substr(0, base.size()) != base) return false;
        const std::wstring_view rest = w.stem.substr(base.size());
        if (!w.suffix.empty()) return rest.empty() && any_of(w.suffix, suffixes);
        return rest.empty() || any_of(rest, suffixes);
    }
    static bool is(const Word& w, List list) { return w.suffix.empty() && any_of(w.stem, list); }

    static int number_word(std::wstring_view s) {
        static constexpr std::array<std::wstring_view, 10> names = {L"bir", L"iki", L"uc", L"dort", L"bes", L"alti", L"yedi", L"sekiz", L"dokuz", L"on"};
        for (size_t i = 0; i < names.size(); ++i)
            if (s == names[i]) return static_cast<int>(i) + 1;
        return -1;
    }
    // The digits at the start of s (at most `max_digits`), -1: none. `rest`: what follows them.
    static int digits(std::wstring_view s, size_t max_digits, std::wstring_view* rest = nullptr) {
        size_t n = 0;
        int v = 0;
        while (n < s.size() && is_num(s[n])) v = n < 6 ? v * 10 + (s[n] - L'0') : v, ++n;
        if (rest) *rest = s.substr(n);
        return n == 0 || n > max_digits || (!rest && n != s.size()) ? -1 : v;
    }

    // "3" alone is the afternoon: nobody writes "saat 3" for the night.
    static int hour(int h, std::wstring_view part = {}) {
        if (h < 0 || h > 23) return kNoTime;
        if (part.substr(0, 4) == L"aksa" || part.substr(0, 4) == L"gece") return (h < 12 ? h + 12 : h) * 60;
        if (part.empty() && h >= 1 && h <= 7) h += 12;
        return h * 60;
    }
    static int part_time(std::wstring_view part) {
        const std::wstring_view p = part.substr(0, 3);
        return p == L"sab" ? 9 * 60 : p == L"ogl" ? 12 * 60 : p == L"aks" ? 18 * 60 : p == L"gec" ? 21 * 60 : kNoTime;
    }
    static bool is_part(const Word& w) {
        return form(w, L"sabah", {L"i", L"a", L"leyin"}) || form(w, L"oglen", {L"i", L"e", L"leyin"}) || form(w, L"ogle", {L"ye", L"nin", L"yin"}) ||
               form(w, L"aksam", {L"i", L"a", L"leyin"}) || form(w, L"gece", {L"si", L"ye", L"leyin"});
    }

    // What may follow a day: "sabah", "akşamı", "3'te", "9da", "akşam 8'de", "kadar".
    void tail(Found& f) const {
        std::wstring_view part;
        if (const Word w = next(f.end); w && is_part(w) && ends_here(w.end)) {
            part = w.stem;
            f.time = part_time(part);
            f.end = w.end;
        }
        if (const Word w = next(f.end); w && ends_here(w.end)) {
            std::wstring_view rest;
            const int h = digits(w.stem, 2, &rest);
            const bool at = w.suffix.empty() ? any_of(rest, kLocative) : rest.empty() && (any_of(w.suffix, kLocative) || any_of(w.suffix, kDative));
            if (h >= 0 && at && hour(h, part) != kNoTime) {
                f.time = hour(h, part);
                f.end = w.end;
            }
        }
        until(f.end);
    }
    void until(size_t& end) const {
        if (const Word w = next(end); w && is(w, {L"kadar"}) && ends_here(w.end)) end = w.end;
    }

    Found day_at(size_t i) const {
        Found best;
        auto take = [&](Found f) {
            if (f.end && f.day != kNoDay && ends_here(f.end) && f.end > best.end) best = f;
        };
        take(relative(i));
        take(week_day(i));
        take(near_day(i));
        take(span(i));
        take(day_of_month(i));
        take(numeric(i));
        return best;
    }

    // "3 gün sonra", "20 dk sonra", "20dk sonra", "yarım saat sonra", "in 3 days"
    Found relative(size_t i) const {
        Word w = word(i);
        int n = -1;
        std::wstring_view unit;
        size_t end = 0;
        bool english = false;
        if (is(w, {L"in"})) {
            english = true;
            w = next(w.end);
            if (!w) return {};
        }
        if (is(w, {L"yarim"})) {
            const Word u = next(w.end), after = u ? next(u.end) : Word{};
            if (is(u, {L"saat"}) && is(after, {L"sonra"})) return minutes(i, after.end, 30);
            return {};
        }
        std::wstring_view rest;
        n = number_word(w.stem);
        if (n < 0) n = digits(w.stem, 3, &rest);
        if (n < 0 || !w.suffix.empty()) return {};
        end = w.end;
        if (rest.empty()) {
            w = next(end);
            unit = w.stem;
            end = w.end;
        } else {
            unit = rest;  // "20dk"
        }
        if (english) {
            const std::wstring_view u = unit.size() > 1 && unit.back() == L's' ? unit.substr(0, unit.size() - 1) : unit;
            if (u == L"minute" || u == L"min") return minutes(i, end, n);
            if (u == L"hour") return minutes(i, end, n * 60);
            if (u == L"day") return {i, end, now_.day + n};
            if (u == L"week") return {i, end, now_.day + 7 * n};
            if (u == L"month") return {i, end, add_months(now_.day, n)};
            return {};
        }
        if (!any_of(unit, {L"dk", L"dakika", L"saat", L"gun", L"hafta", L"ay"})) return {};
        const Word after = next(end);
        if (!is(after, {L"sonra", L"sonraya", L"icinde"})) return {};
        end = after.end;
        until(end);
        if (unit == L"dk" || unit == L"dakika") return minutes(i, end, n);
        if (unit == L"saat") return minutes(i, end, n * 60);
        if (unit == L"gun") return {i, end, now_.day + n};
        if (unit == L"hafta") return {i, end, now_.day + 7 * n};
        return {i, end, add_months(now_.day, n)};
    }
    Found minutes(size_t begin, size_t end, int n) const {
        const int t = now_.minute + n;
        return {begin, end, now_.day + t / 1440, t % 1440};
    }

    // "cuma", "cumaya kadar", "salı günü", "haftaya salı", "gelecek hafta salı", "önümüzdeki cuma", "by friday"
    Found week_day(size_t i) const {
        size_t at = i;
        Word w = word(at);
        if (is(w, {L"by", L"on", L"until", L"before"})) {  // English only: "on" is also ten
            const Word d = next(w.end);
            if (!d || english_day(d) < 0) return {};
            w = d;
        }
        enum class Which { Next, This, NextWeek } which = Which::Next;
        bool prefixed = false;
        if (is(w, {L"bu", L"this", L"haftaya", L"next", L"gelecek", L"onumuzdeki"})) {
            which = is(w, {L"bu", L"this"}) ? Which::This : is(w, {L"haftaya", L"next"}) ? Which::NextWeek : Which::Next;
            prefixed = true;
            const bool coming = is(w, {L"gelecek", L"onumuzdeki"});
            Word d = next(w.end);
            if (is(d, {L"hafta"})) {
                if (coming) which = Which::NextWeek;
                d = next(d.end);
            }
            w = d;
        }
        if (!w) return {};
        static constexpr std::array<std::wstring_view, 7> names = {L"pazartesi", L"sali", L"carsamba", L"persembe", L"cuma", L"cumartesi", L"pazar"};
        int d = english_day(w);
        bool dative = false;
        for (size_t k = 0; d < 0 && k < names.size(); ++k)
            if (form(w, names[k], kDative)) {
                d = static_cast<int>(k);
                dative = w.stem.size() > names[k].size() || !w.suffix.empty();
            }
        if (d < 0) return {};
        Found f{i, w.end};
        bool said = false;  // "günü": certainly a day
        if (const Word g = next(f.end); g && is(g, {L"gunu", L"gunune"}) && ends_here(g.end)) {
            f.end = g.end;
            said = true;
        }
        const size_t before_tail = f.end;
        tail(f);
        // "pazar" is also a market: "pazar araştırması yap", "pazara gidip meyve al". A day only when it is said
        // to be one, or when nothing but a time follows.
        if (d == 6 && w.stem.substr(0, 5) == L"pazar" && !prefixed && !said && f.end == before_tail) {
            const size_t j = skip_spaces(f.end);
            const std::wstring_view after = f_.substr(j);
            const bool clock = !after.empty() && is_num(after[0]) && after.find(L':') != std::wstring_view::npos && after.find(L':') <= 2;
            const bool mark = !after.empty() && (after[0] == 1 || after[0] == L',' || after[0] == L'.');  // a masked "!" or "#project"
            if (dative || !(after.empty() || clock || mark || after.substr(0, 5) == L"saat ")) return {};
        }
        const int today = weekday(now_.day);
        int ahead = (d - today + 7) % 7;
        if (ahead == 0 && which != Which::This) ahead = 7;  // "pazartesi" said on a Monday is the next one
        f.day = which == Which::NextWeek ? monday_ + d : now_.day + ahead;
        return f;
    }
    static int english_day(const Word& w) {
        static constexpr std::array<std::wstring_view, 7> names = {L"monday", L"tuesday", L"wednesday", L"thursday", L"friday", L"saturday", L"sunday"};
        for (size_t k = 0; k < names.size(); ++k)
            if (w.suffix.empty() && w.stem == names[k]) return static_cast<int>(k);
        return -1;
    }

    // "bugün", "yarın sabah", "yarın 9'da", "öbür gün", "bu akşam", "tonight"
    Found near_day(size_t i) const {
        const Word w = word(i);
        Found f{i, w.end};
        if (form(w, L"bugun", {L"e"}) || is(w, {L"today"})) f.day = now_.day;
        else if (form(w, L"yarin", {L"a"}) || is(w, {L"tomorrow"})) f.day = now_.day + 1;
        else if (form(w, L"oburgun", {L"e"})) f.day = now_.day + 2;
        else if (is(w, {L"tonight"})) return {i, w.end, now_.day, 21 * 60};
        else if (is(w, {L"obur"})) {
            const Word g = next(w.end);
            if (!form(g, L"gun", {L"e"})) return {};
            f.end = g.end;
            f.day = now_.day + 2;
        } else if (is(w, {L"bu"})) {
            const Word p = next(w.end);
            if (!p || !is_part(p)) return {};
            f.day = now_.day;
        } else return {};
        tail(f);
        return f;
    }

    // "hafta sonu", "haftaya", "gelecek hafta", "bu hafta", "ay sonuna kadar", "gelecek ay"
    Found span(size_t i) const {
        Word w = word(i);
        int weeks = 0;
        bool coming = false, this_one = false;
        if (is(w, {L"bu", L"this"})) this_one = true;
        else if (is(w, {L"gelecek", L"onumuzdeki", L"next"})) coming = true, weeks = 1;
        const Word first = w;
        if (this_one || coming) {
            w = next(w.end);
            if (!w) return {};
        } else if (is(w, {L"haftaya"})) {  // "haftaya", "haftaya hafta sonu"
            Found f{i, w.end, monday_};
            if (const Word h = next(w.end); h) {
                if (const size_t e = weekend(h)) return ended({i, e, saturday() + 7});
            }
            return ended(f);
        }
        if (const size_t e = weekend(w)) {
            const bool sunday = weekday(now_.day) == 6;
            return ended({i, e, sunday && !weeks ? now_.day : saturday() + 7 * weeks});
        }
        if (this_one && is(w, {L"hafta", L"week"})) {
            Found f{i, w.end, weekday(now_.day) <= 4 ? now_.day + 4 - weekday(now_.day) : monday_ - 1};  // by its Friday
            if (const Word c = next(f.end); is(c, {L"icinde"})) f.end = c.end;
            return ended(f);
        }
        if (coming && (form(w, L"hafta", {L"ya"}) || is(w, {L"week"}))) return ended({i, w.end, monday_});
        if (coming && (form(w, L"ay", {L"a"}) || is(w, {L"month"}))) return ended({i, w.end, add_months(now_.day, 1, 1)});
        if (first.begin == w.begin) {
            size_t e = form(w, L"aysonu", {L"na", L"nda"}) ? w.end : 0;
            if (is(w, {L"ay"}))
                if (const Word s = next(w.end); form(s, L"sonu", {L"na", L"nda"})) e = s.end;
            if (e) return ended({i, e, month_end(now_.day)});
        }
        return {};
    }
    // The end of "hafta sonu" / "haftasonuna" that starts with this word, 0: it does not.
    size_t weekend(const Word& w) const {
        if (form(w, L"haftasonu", {L"na", L"nda"}) || is(w, {L"weekend"})) return w.end;
        if (!is(w, {L"hafta"})) return 0;
        const Word s = next(w.end);
        return form(s, L"sonu", {L"na", L"nda"}) ? s.end : 0;
    }
    Day saturday() const { return now_.day + 5 - weekday(now_.day); }
    Found ended(Found f) const {
        until(f.end);
        return f;
    }

    // "15 ocak", "15 ocağa kadar", "5 january 2027", "ayın 15'ine kadar"
    Found day_of_month(size_t i) const {
        const Word w = word(i);
        const int today_year = civil(now_.day).year;
        if (is(w, {L"ayin"})) {
            const Word n = next(w.end);
            std::wstring_view rest;
            const int d = digits(n.stem, 2, &rest);
            if (d < 1 || rest.size() > 4) return {};
            const CivilDay c = civil(now_.day);
            Day day = make_day(c.year, c.month, d);
            if (day == kNoDay || day < now_.day) {
                const CivilDay m = civil(add_months(now_.day, 1, 1));
                day = make_day(m.year, m.month, d);
            }
            return ended({i, n.end, day});
        }
        const int d = digits(w.stem, 2);
        if (d < 1 || !w.suffix.empty()) return {};
        const Word m = next(w.end);
        const int month = month_of(m);
        if (!month) return {};
        Found f{i, m.end};
        int year = 0;
        if (const Word y = next(m.end); y && ends_here(y.end) && y.stem.size() == 4 && digits(y.stem, 4) >= 1970) {
            year = digits(y.stem, 4);
            f.end = y.end;
        }
        f.day = make_day(year ? year : today_year, month, d);
        if (!year && f.day != kNoDay && f.day < now_.day) f.day = make_day(today_year + 1, month, d);
        tail(f);
        return f;
    }
    static int month_of(const Word& w) {
        static constexpr std::array<std::wstring_view, 12> tr = {L"ocak", L"subat", L"mart", L"nisan", L"mayis", L"haziran", L"temmuz", L"agustos", L"eylul", L"ekim", L"kasim", L"aralik"};
        static constexpr std::array<std::wstring_view, 12> en = {L"january", L"february", L"march", L"april", L"may", L"june", L"july", L"august", L"september", L"october", L"november", L"december"};
        if (form(w, L"ocag", {L"a"}) && w.stem != L"ocag") return 1;  // the k softens: ocağa, aralığa
        if (form(w, L"aralig", {L"a"}) && w.stem != L"aralig") return 12;
        for (size_t k = 0; k < 12; ++k)
            if (form(w, tr[k], {L"a", L"e", L"ta", L"te", L"da", L"de"}) || (w.suffix.empty() && w.stem == en[k])) return static_cast<int>(k) + 1;
        return 0;
    }

    // "2027-01-15", "15.01.2027", "05.01"
    Found numeric(size_t i) const {
        if (!is_num(f_[i])) return {};
        auto number = [&](size_t& at, size_t min_digits, size_t max_digits) {
            size_t n = 0;
            int v = 0;
            while (at < f_.size() && is_num(f_[at]) && n <= max_digits) v = v * 10 + (f_[at++] - L'0'), ++n;
            return n < min_digits || n > max_digits ? -1 : v;
        };
        auto mark = [&](size_t& at, wchar_t c) { return at < f_.size() && f_[at] == c ? (++at, true) : false; };
        size_t at = i;
        if (const int y = number(at, 4, 4); y >= 0 && mark(at, L'-')) {
            const int m = number(at, 2, 2);
            const int d = mark(at, L'-') ? number(at, 2, 2) : -1;
            return {i, at, make_day(y, m, d)};
        }
        at = i;
        const int d = number(at, 1, 2);
        const size_t day_digits = at - i;
        if (d < 1 || !mark(at, L'.')) return {};
        const size_t month_at = at;
        const int m = number(at, 1, 2);
        const size_t month_digits = at - month_at;
        if (m < 1) return {};
        if (size_t full = at; mark(full, L'.')) {
            const int y = number(full, 4, 4);
            if (y >= 0) return {i, full, make_day(y, m, d)};
        }
        // "05.01" is a day, "3.10" a version, "saat 10.12" a time.
        if (day_digits != 2 || month_digits != 2) return {};
        if (i >= 5 && f_.substr(i - 5, 5) == L"saat ") return {};
        const int year = civil(now_.day).year;
        Day day = make_day(year, m, d);
        if (day != kNoDay && day < now_.day) day = make_day(year + 1, m, d);
        return {i, at, day};
    }

    // "14:30", "saat 14:30'da", "saat 14.30", "14.30'da", "saat 3'te", "at 14:30", outside [skip_b, skip_e)
    std::optional<std::pair<TextRange, int>> clock_time(size_t skip_b, size_t skip_e) const {
        auto digit2 = [&](size_t at, int max) {
            return at + 1 < f_.size() && is_num(f_[at]) && is_num(f_[at + 1]) && (f_[at] - L'0') * 10 + (f_[at + 1] - L'0') <= max ? (f_[at] - L'0') * 10 + (f_[at + 1] - L'0') : -1;
        };
        // Rounds from the plainest writing on: "14:30" anywhere wins over "saat 3" before it.
        for (int round = 0; round < 3; ++round)
            for (size_t i = 0; i < f_.size(); ++i) {
                if (!starts_here(i) || (skip_e && i >= skip_b && i < skip_e)) continue;
                size_t begin = i, at = i;
                const Word w = word(i);
                const bool named = is(w, {L"saat"}) || (round == 0 && is(w, {L"at"}));
                if (named) {
                    const size_t j = skip_spaces(w.end);
                    if (j == w.end || j >= f_.size() || (skip_e && j >= skip_b && j < skip_e)) continue;
                    at = j;
                }
                size_t n = at;
                int h = 0;
                while (n < f_.size() && is_num(f_[n]) && n < at + 2) h = h * 10 + (f_[n++] - L'0');
                if (n == at || h > 23 || (n < f_.size() && is_num(f_[n]))) continue;
                int time = kNoTime;
                size_t end = n;
                bool suffixed = false;
                auto suffix = [&](size_t e) {  // 'da / da / 'e ...
                    size_t s = e;
                    if (s < f_.size() && is_quote(f_[s])) ++s;
                    const Word x = s < f_.size() ? word(s) : Word{};
                    if (x && x.suffix.empty() && (any_of(x.stem, kLocative) || any_of(x.stem, kDative))) {
                        suffixed = s > e;
                        return x.end;
                    }
                    return e;
                };
                if (round < 2) {
                    const int m = n < f_.size() && f_[n] == (round == 0 ? L':' : L'.') ? digit2(n + 1, 59) : -1;
                    if (m < 0) continue;
                    end = suffix(n + 3);
                    if (round == 1 && !named && !suffixed) continue;  // "14.30" alone may be a version or a price
                    time = h * 60 + m;
                } else {
                    if (!named) continue;
                    end = suffix(n);
                    time = hour(h);
                }
                if (time == kNoTime || !ends_here(end)) continue;
                until(end);
                return std::pair{TextRange{begin, end}, time};
            }
        return std::nullopt;
    }

    std::wstring_view f_;
    Moment now_;
    Day monday_;  // of the next week
};

const wchar_t* month_name(int month) {
    static constexpr const wchar_t* tr[] = {L"Ocak", L"Şubat", L"Mart", L"Nisan", L"Mayıs", L"Haziran", L"Temmuz", L"Ağustos", L"Eylül", L"Ekim", L"Kasım", L"Aralık"};
    static constexpr const wchar_t* en[] = {L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October", L"November", L"December"};
    const auto i = static_cast<size_t>(std::clamp(month, 1, 12) - 1);
    return loc(en[i], tr[i]);
}

std::wstring lower(std::wstring s) {  // names only: no "I" / "İ" among them
    for (auto& c : s) c = c == L'Ç' ? L'ç' : c == L'Ş' ? L'ş' : static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
    return s;
}

std::wstring two(int n) { return (n < 10 ? L"0" : L"") + std::to_wstring(n); }

}  // namespace

When find_when(std::wstring_view folded, Moment now) { return Reader(folded, now).read(); }

// ---------------------------------------------------------------------------------------------
// Writing

std::wstring time_text(int time) { return time < 0 ? std::wstring() : two(time / 60) + L":" + two(time % 60); }

std::wstring iso_day(Day day) {
    if (day == kNoDay) return {};
    const CivilDay c = civil(day);
    return std::to_wstring(c.year) + L"-" + two(c.month) + L"-" + two(c.day);
}

std::optional<Day> parse_iso_day(std::wstring_view t) {
    if (t.size() != 10 || t[4] != L'-' || t[7] != L'-') return std::nullopt;
    int v[3] = {};
    const size_t from[4] = {0, 5, 8, 11};
    for (int k = 0; k < 3; ++k)
        for (size_t i = from[k]; i + 1 < from[k + 1]; ++i) {
            if (!is_num(t[i])) return std::nullopt;
            v[k] = v[k] * 10 + (t[i] - L'0');
        }
    const Day d = make_day(v[0], v[1], v[2]);
    return d == kNoDay ? std::nullopt : std::optional<Day>(d);
}

std::optional<int> parse_clock(std::wstring_view t) {
    if (t.size() != 5 || t[2] != L':' || !is_num(t[0]) || !is_num(t[1]) || !is_num(t[3]) || !is_num(t[4])) return std::nullopt;
    const int h = (t[0] - L'0') * 10 + (t[1] - L'0'), m = (t[3] - L'0') * 10 + (t[4] - L'0');
    return h < 24 && m < 60 ? std::optional<int>(h * 60 + m) : std::nullopt;
}

const wchar_t* weekday_name(int d, bool brief) {
    static constexpr const wchar_t* tr[] = {L"Pazartesi", L"Salı", L"Çarşamba", L"Perşembe", L"Cuma", L"Cumartesi", L"Pazar"};
    static constexpr const wchar_t* en[] = {L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday", L"Sunday"};
    static constexpr const wchar_t* tr3[] = {L"Pzt", L"Sal", L"Çar", L"Per", L"Cum", L"Cmt", L"Paz"};
    static constexpr const wchar_t* en3[] = {L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat", L"Sun"};
    const auto i = static_cast<size_t>(std::clamp(d, 0, 6));
    return brief ? loc(en3[i], tr3[i]) : loc(en[i], tr[i]);
}

std::wstring date_label(Day day, bool weekday_too, Moment now) {
    const CivilDay c = civil(day);
    std::wstring s = std::to_wstring(c.day) + L" " + month_name(c.month);
    if (c.year != civil(now.day).year && std::abs(day - now.day) > 180) s += L" " + std::to_wstring(c.year);
    if (weekday_too) s += std::wstring(L" ") + weekday_name(weekday(day));
    return s;
}

std::wstring due_label(Day due, int time, Moment now) {
    if (due == kNoDay) return {};
    const int d = due - now.day;
    const std::wstring t = time == kNoTime ? std::wstring() : L" " + time_text(time);
    if (d < -13) return date_label(due, false, now);
    if (d < -1) return fmt(loc(L"{} days late", L"{} gün geç"), std::to_wstring(-d));
    if (d == -1) return loc(L"Yesterday", L"Dün") + t;
    if (d == 0) return time == kNoTime ? std::wstring(loc(L"Today", L"Bugün")) : time_text(time);
    if (d == 1) return loc(L"Tomorrow", L"Yarın") + t;
    if (d < 7) return weekday_name(weekday(due)) + t;
    return date_label(due, false, now) + t;
}

std::wstring due_label_long(Day due, int time, Moment now) {
    if (due == kNoDay) return {};
    const int d = due - now.day, left = 6 - weekday(now.day);
    const std::wstring t = time == kNoTime ? std::wstring() : L" " + time_text(time), name = weekday_name(weekday(due)), date = date_label(due, false, now);
    if (d < 0) return date + L" " + name + t;
    if (d == 0) return loc(L"Today", L"Bugün") + t;
    if (d == 1) return std::wstring(loc(L"Tomorrow", L"Yarın")) + L", " + name + t;
    if (d <= left || d < 7) return name + L", " + date + t;
    if (d <= left + 7) return fmt(loc(L"Next {}", L"Haftaya {}"), name) + L", " + date + t;
    return date + L" " + name + t;
}

std::wstring due_words(Day due, int time, Moment now) {
    if (due == kNoDay) return {};
    const int d = due - now.day;
    std::wstring s;
    if (d == 0) s = loc(L"today", L"bugün");
    else if (d == 1) s = loc(L"tomorrow", L"yarın");
    else if (d > 1 && d < 7) s = lower(weekday_name(weekday(due)));
    else if (d < 0 || d > 300) s = iso_day(due);  // "26 aralık" would be next year's
    else {
        const CivilDay c = civil(due);
        s = std::to_wstring(c.day) + L" " + lower(month_name(c.month));
    }
    if (time != kNoTime) s += L" " + time_text(time);
    return s;
}

}  // namespace kamil
