#pragma once

// Days and times written in a sentence, Turkish and English: "kartı yarın 14:30 dene", "raporu cumaya
// kadar bitir", "call Bob in 3 days". Offline and platform independent; used by the notes.
//
//   bugün  yarın  öbür gün  cuma  cumaya kadar  haftaya salı  hafta sonu  ay sonu  bu hafta
//   3 gün sonra  iki hafta sonra  20 dk sonra  yarım saat sonra
//   15 ocak  15 ocağa kadar  ayın 15'i  05.01  15.01.2027  2027-01-15
//   14:30  saat 14.30  saat 3  yarın 9'da  yarın akşam 8'de  cuma sabahı  bu akşam
//   today  tomorrow  by friday  next monday  next week  in 3 days  5 january
//
// Turkish puts the day in the middle of the sentence, so it is looked for everywhere. What only looks like a
// day is left alone: "yarınki toplantı", "pazar araştırması" (market research), "Python 3.10", "main.cpp:120".

#include <climits>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace kamil {

using Day = int;  // days since 1970-01-01, local calendar
inline constexpr Day kNoDay = INT_MIN;
inline constexpr int kNoTime = -1;  // else minutes since midnight

struct Moment {  // local time
    Day day = 0;
    int minute = 0;
};

struct CivilDay {
    int year = 1970, month = 1, day = 1;
};
Day make_day(int year, int month, int day);  // kNoDay when there is no such day
CivilDay civil(Day day);
int weekday(Day day);  // Monday 0 ... Sunday 6

struct TextRange {
    size_t begin = 0, end = 0;
};

struct When {
    Day day = kNoDay;
    int time = kNoTime;
    std::optional<TextRange> day_at, time_at;  // where they are written; a time that belongs to the day ("yarın akşam") is in day_at
};

// The first day and the first time in `folded` (core/text.h: fold() keeps positions). A time alone does not
// set the day.
When find_when(std::wstring_view folded, Moment now);

// "14:30", "2027-01-15"
std::wstring time_text(int time);
std::wstring iso_day(Day day);
std::optional<Day> parse_iso_day(std::wstring_view text);    // exactly "YYYY-MM-DD"
std::optional<int> parse_clock(std::wstring_view text);      // exactly "HH:MM"

// In the language of the UI. The day beside a task, as short as it can be: "Yarın 14:30", "Cuma", "2 gün geç".
std::wstring due_label(Day due, int time, Moment now);
// Relative and exact, before a note is added: "Yarın, Salı 14:30", "Haftaya Salı, 5 Ocak".
std::wstring due_label_long(Day due, int time, Moment now);
// The words that give this day again when they are read: "yarın 14:30", "cuma", "15 ocak".
std::wstring due_words(Day due, int time, Moment now);
std::wstring date_label(Day day, bool weekday_too, Moment now);  // "28 Aralık Pazartesi"; the year when it is another one
const wchar_t* weekday_name(int weekday, bool brief = false);

}  // namespace kamil
