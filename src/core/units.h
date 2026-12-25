#pragma once

// Conversions typed into the search box: aviation units (speed, distance, altitude, angle,
// pressure, temperature, mass), coordinates (DMS <-> decimal degrees), numbers in other bases
// and Unix time. Offline and platform independent; no currencies.
//
//   "120 kt"            -> 222,24 km/h   (and m/s, mph)
//   "120kt to m/s"      -> 61,73 m/s     ("to", "in", "->" or just the unit)
//   "1,5 nm"            -> 2,778 km      (Turkish decimal comma accepted)
//   "41°15'30\"N"       -> 41,258333
//   "0x1F", "31 hex"    -> 31 / 0x1F / 0b11111 / 0o37
//   "1733600000"        -> 2024-12-07 19:33:20 UTC (and local time)
//   "2024-12-07 12:00"  -> Unix time
//   "#FF8800"           -> rgb(255, 136, 0), hsl(32, 100%, 50%); both also as input
//   "12*8+3"            -> 99            (core/calc.h)

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kamil {

struct Conversion {
    std::wstring input;       // left side of the card: "120 kt"
    std::wstring input_name;  // below it: "knot"
    std::wstring result;      // right side: "222,24 km/h"
    std::wstring result_note; // below it: the other common equivalents, "61,73 m/s · 138,09 mph"
    std::wstring copy;        // what Enter copies: "222,24"
    std::vector<std::pair<std::wstring, std::wstring>> table;  // every equivalent (unit, value) for the preview
    // Strong: unmistakably a conversion ("120 kt", "0x1F", "41.2583N", a target unit), so the card
    // takes the selection. Weak ("20 c", a bare 10-digit number): the card is shown, the first
    // search result stays selected.
    bool strong = true;
    bool calculation = false;  // "12*8+3" (core/calc.h), not a conversion
    std::optional<uint32_t> color;  // "#FF8800": 0xRRGGBB, shown as a swatch
};

struct ConversionOptions {
    bool decimal_comma = false;  // Turkish: "1,5"; also used for the copied text
    // Seconds east of UTC for a Unix time (local time rows); nullptr: UTC only.
    long (*utc_offset)(int64_t unix_seconds) = nullptr;
};

// Recognizes `query` as a conversion; nullopt for anything else (the search goes on as usual).
std::optional<Conversion> convert(std::wstring_view query, const ConversionOptions& options = {});

// "222.24" / "222,24": at most 6 significant digits (and `max_decimals` decimals if >= 0),
// trailing zeros dropped.
std::wstring format_number(double value, bool decimal_comma, int max_decimals = -1);

}  // namespace kamil
