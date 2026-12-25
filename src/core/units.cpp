#include "core/units.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>

#include "core/calc.h"
#include "core/i18n.h"

namespace kamil {

namespace {

constexpr double kPi = 3.14159265358979323846;

// ---- text helpers ----------------------------------------------------------------------------

std::wstring_view trim(std::wstring_view s) {
    while (!s.empty() && iswspace(s.front())) s.remove_prefix(1);
    while (!s.empty() && iswspace(s.back())) s.remove_suffix(1);
    return s;
}

std::wstring lower_ascii(std::wstring_view s) {
    std::wstring out(s);
    for (auto& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return out;
}

std::wstring ascii(const char* s) { return std::wstring(s, s + std::char_traits<char>::length(s)); }

bool is_digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool is_degree(wchar_t c) { return c == L'°' || c == L'º'; }  // ° and º (Turkish keyboards)

// Reads a decimal number ("120", "-1.5", "1,5") at the start of `s`; advances `s` past it.
// `thousands` (',' in English, '.' in Turkish) followed by exactly three digits groups digits:
// "35,000 ft" is 35000 in English, "1.000 m" is 1000 in Turkish.
std::optional<double> read_number(std::wstring_view& s, wchar_t thousands = 0) {
    size_t i = 0;
    std::string text;
    if (i < s.size() && (s[i] == L'-' || s[i] == L'+' || s[i] == L'−')) {
        if (s[i] != L'+') text += '-';
        ++i;
    }
    size_t digits = 0;
    bool point = false, groups = false;
    for (; i < s.size(); ++i) {
        const wchar_t c = s[i];
        if (is_digit(c)) {
            text += static_cast<char>(c);
            ++digits;
        } else if (c == thousands && !point && (groups || (digits > 0 && digits <= 3 && text[text.size() - digits] != '0')) && i + 3 < s.size() &&
                   is_digit(s[i + 1]) && is_digit(s[i + 2]) && is_digit(s[i + 3]) && (i + 4 == s.size() || !is_digit(s[i + 4]))) {
            groups = true;  // a separator; "0.125" and "1234.567" have a decimal point in any language
            continue;
        } else if ((c == L'.' || c == L',') && !point && i + 1 < s.size() && is_digit(s[i + 1])) {
            text += '.';
            point = true;
        } else {
            break;
        }
    }
    if (digits == 0) return std::nullopt;
    double v = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc() || end != text.data() + text.size()) return std::nullopt;
    s.remove_prefix(i);
    return v;
}

// ---- units -----------------------------------------------------------------------------------

enum class Group { Speed, Length, Angle, Pressure, Temperature, Mass };

struct Unit {
    Group group;
    const wchar_t* symbol;
    std::array<const wchar_t*, 6> aliases;  // lower case; nullptr ends the list
    double factor;                           // value in the group's base unit = v * factor + offset
    double offset;
    const wchar_t* name_en;
    const wchar_t* name_tr;
    std::array<const wchar_t*, 3> targets;  // shown when no target unit is typed; first is the result
    int decimals;                            // at most, in results: 29,92 inHg, 1013 hPa, 35000 ft
};

// Base units: m/s, m, rad, hPa, K, kg.
const Unit kUnits[] = {
    {Group::Speed, L"kt", {L"kt", L"kts", L"kn", L"knot", L"knots"}, 1852.0 / 3600.0, 0, L"knots", L"knot", {L"km/h", L"m/s", L"mph"}, 1},
    {Group::Speed, L"km/h", {L"km/h", L"kmh", L"kph", L"km/sa"}, 1.0 / 3.6, 0, L"kilometres per hour", L"kilometre/saat", {L"kt", L"m/s", L"mph"}, 1},
    {Group::Speed, L"m/s", {L"m/s", L"mps"}, 1.0, 0, L"metres per second", L"metre/saniye", {L"kt", L"km/h", L"ft/min"}, 2},
    {Group::Speed, L"mph", {L"mph"}, 1609.344 / 3600.0, 0, L"miles per hour", L"mil/saat", {L"km/h", L"kt", L"m/s"}, 1},
    {Group::Speed, L"ft/min", {L"ft/min", L"fpm"}, 0.00508, 0, L"feet per minute", L"feet/dakika", {L"m/s", L"kt"}, 0},

    {Group::Length, L"NM", {L"nm", L"nmi"}, 1852.0, 0, L"nautical miles", L"deniz mili", {L"km", L"m", L"mi"}, 2},
    {Group::Length, L"km", {L"km"}, 1000.0, 0, L"kilometres", L"kilometre", {L"NM", L"mi"}, 3},
    {Group::Length, L"m", {L"m", L"metre", L"meter", L"metres", L"meters"}, 1.0, 0, L"metres", L"metre", {L"ft", L"NM"}, 1},
    {Group::Length, L"mi", {L"mi", L"mile", L"miles"}, 1609.344, 0, L"statute miles", L"kara mili", {L"km", L"NM"}, 2},
    {Group::Length, L"ft", {L"ft", L"feet", L"foot"}, 0.3048, 0, L"feet", L"feet", {L"m", L"FL"}, 0},
    {Group::Length, L"FL", {L"fl"}, 30.48, 0, L"flight level", L"uçuş seviyesi", {L"ft", L"m"}, 0},

    {Group::Angle, L"°", {L"deg", L"°", L"º", L"degree", L"degrees", L"derece"}, kPi / 180.0, 0, L"degrees", L"derece", {L"rad", L"mrad"}, 4},
    {Group::Angle, L"rad", {L"rad", L"radian", L"radians", L"radyan"}, 1.0, 0, L"radians", L"radyan", {L"°", L"mrad"}, 4},
    {Group::Angle, L"mrad", {L"mrad"}, 0.001, 0, L"milliradians", L"miliradyan", {L"°", L"rad"}, 1},

    {Group::Pressure, L"hPa", {L"hpa", L"mbar"}, 1.0, 0, L"hectopascals", L"hektopaskal", {L"inHg", L"kPa"}, 0},
    {Group::Pressure, L"inHg", {L"inhg"}, 33.8639, 0, L"inches of mercury", L"inç cıva", {L"hPa", L"kPa"}, 2},
    {Group::Pressure, L"kPa", {L"kpa"}, 10.0, 0, L"kilopascals", L"kilopaskal", {L"hPa", L"inHg"}, 2},

    {Group::Temperature, L"°C", {L"c", L"°c", L"ºc", L"celsius", L"santigrat"}, 1.0, 273.15, L"degrees Celsius", L"santigrat", {L"°F", L"K"}, 2},
    {Group::Temperature, L"°F", {L"f", L"°f", L"ºf", L"fahrenheit"}, 5.0 / 9.0, 273.15 - 32.0 * 5.0 / 9.0, L"degrees Fahrenheit", L"fahrenhayt", {L"°C", L"K"}, 1},
    {Group::Temperature, L"K", {L"k", L"kelvin"}, 1.0, 0, L"kelvin", L"kelvin", {L"°C", L"°F"}, 2},

    {Group::Mass, L"kg", {L"kg", L"kilogram", L"kilograms"}, 1.0, 0, L"kilograms", L"kilogram", {L"lb"}, 3},
    {Group::Mass, L"lb", {L"lb", L"lbs", L"pound", L"pounds"}, 0.45359237, 0, L"pounds", L"libre", {L"kg"}, 2},
};

const Unit* find_unit(std::wstring_view text) {
    const std::wstring key = lower_ascii(text);
    for (const auto& u : kUnits)
        for (const wchar_t* a : u.aliases)
            if (a && key == a) return &u;
    return nullptr;
}

const Unit* by_symbol(const wchar_t* symbol) {
    for (const auto& u : kUnits)
        if (std::wstring_view(u.symbol) == symbol) return &u;
    return nullptr;
}

double convert_value(double v, const Unit& from, const Unit& to) { return (v * from.factor + from.offset - to.offset) / to.factor; }

std::wstring with_unit(const std::wstring& number, const Unit& u) {
    if (u.symbol[0] == L'°' && u.symbol[1] == 0) return number + u.symbol;  // 30°
    if (std::wstring_view(u.symbol) == L"FL") return L"FL" + number;
    return number + L" " + u.symbol;
}

// 41°15'30.0"N (lat) / 29°0'0.0"E (lon); `hemis` "NS" or "EW"; empty: signed.
std::wstring dms_text(double deg, const wchar_t* hemis, bool comma) {
    const bool neg = deg < 0;
    double a = std::fabs(deg);
    int d = static_cast<int>(a);
    a = (a - d) * 60.0;
    int m = static_cast<int>(a);
    double s = (a - m) * 60.0;
    s = std::round(s * 10.0) / 10.0;
    if (s >= 60.0) {
        s = 0;
        if (++m == 60) {
            m = 0;
            ++d;
        }
    }
    std::wstring out = (neg && !hemis ? L"-" : L"") + std::to_wstring(d) + L"°" + std::to_wstring(m) + L"'" + format_number(s, comma) + L"\"";
    if (hemis) out += neg ? hemis[1] : hemis[0];
    return out;
}

// ---- conversions -----------------------------------------------------------------------------

std::wstring join_note(const std::vector<std::wstring>& parts) {
    std::wstring out;
    for (const auto& p : parts) {
        if (!out.empty()) out += L" · ";
        out += p;
    }
    return out;
}

std::optional<Conversion> unit_conversion(double v, const Unit& from, const Unit* target, bool comma) {
    Conversion c;
    c.input = with_unit(format_number(v, comma), from);
    c.input_name = loc(from.name_en, from.name_tr);
    std::vector<const Unit*> outs;
    if (target) outs.push_back(target);
    for (const wchar_t* t : from.targets)
        if (t) {
            const Unit* u = by_symbol(t);
            if (u && u != target && u != &from) outs.push_back(u);
        }
    if (outs.empty()) return std::nullopt;
    std::vector<std::wstring> note;
    for (size_t i = 0; i < outs.size(); ++i) {
        const std::wstring n = format_number(convert_value(v, from, *outs[i]), comma, outs[i]->decimals);
        if (i == 0) {
            c.result = with_unit(n, *outs[i]);
            c.copy = n;
        } else {
            note.push_back(with_unit(n, *outs[i]));
        }
        c.table.emplace_back(outs[i]->symbol, n);
    }
    if (from.group == Group::Angle) {  // degrees also as degrees-minutes-seconds
        const double deg = convert_value(v, from, *by_symbol(L"°"));
        c.table.emplace_back(L"DMS", dms_text(deg, nullptr, comma));
    }
    c.result_note = join_note(note);
    return c;
}

// ---- numbers in other bases ------------------------------------------------------------------

std::wstring to_base(uint64_t v, int base) {
    if (v == 0) return L"0";
    std::wstring out;
    while (v) {
        const int d = static_cast<int>(v % static_cast<uint64_t>(base));
        out.insert(out.begin(), static_cast<wchar_t>(d < 10 ? L'0' + d : L'A' + d - 10));
        v /= static_cast<uint64_t>(base);
    }
    return out;
}

std::optional<uint64_t> parse_base(std::wstring_view digits, int base) {
    if (digits.empty()) return std::nullopt;
    uint64_t v = 0;
    for (wchar_t c : digits) {
        if (c == L'_') continue;
        int d = -1;
        if (is_digit(c)) d = c - L'0';
        else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
        if (d < 0 || d >= base) return std::nullopt;
        if (v > (UINT64_MAX - static_cast<uint64_t>(d)) / static_cast<uint64_t>(base)) return std::nullopt;
        v = v * static_cast<uint64_t>(base) + static_cast<uint64_t>(d);
    }
    return v;
}

int base_word(std::wstring_view w) {
    const std::wstring k = lower_ascii(w);
    if (k == L"hex" || k == L"hexadecimal") return 16;
    if (k == L"bin" || k == L"binary") return 2;
    if (k == L"oct" || k == L"octal") return 8;
    if (k == L"dec" || k == L"decimal") return 10;
    return 0;
}

std::wstring base_text(uint64_t v, int base) {
    switch (base) {
        case 16: return L"0x" + to_base(v, 16);
        case 2: return L"0b" + to_base(v, 2);
        case 8: return L"0o" + to_base(v, 8);
        default: return to_base(v, 10);
    }
}

const wchar_t* base_name(int base) {
    switch (base) {
        case 16: return L"hex";
        case 2: return L"binary";
        case 8: return L"octal";
        default: return L"decimal";
    }
}

Conversion number_conversion(uint64_t v, int from, int to) {
    Conversion c;
    c.input = base_text(v, from);
    c.input_name = base_name(from);
    c.result = base_text(v, to);
    c.copy = c.result;
    std::vector<std::wstring> note;
    for (int b : {10, 16, 2, 8}) {
        c.table.emplace_back(loc(b == 10 ? L"Decimal" : b == 16 ? L"Hex" : b == 2 ? L"Binary" : L"Octal",
                                 b == 10 ? L"Onluk" : b == 16 ? L"Onaltılık" : b == 2 ? L"İkilik" : L"Sekizlik"),
                             base_text(v, b));
        if (b != from && b != to) note.push_back(base_text(v, b));
    }
    c.result_note = join_note(note);
    return c;
}

// "0x1F", "0b1011", "0o17", optionally followed by a base word; "31 hex".
std::optional<Conversion> number_query(std::wstring_view q) {
    size_t sp = q.find_first_of(L" \t");
    std::wstring_view first = q.substr(0, sp), rest = sp == std::wstring_view::npos ? std::wstring_view() : trim(q.substr(sp));
    if (rest.substr(0, 3) == L"to " || rest.substr(0, 3) == L"in ") rest = trim(rest.substr(3));
    int to = 0;
    if (!rest.empty() && !(to = base_word(rest))) return std::nullopt;
    int from = 10;
    std::wstring_view digits = first;
    if (first.size() > 2 && first[0] == L'0') {
        const wchar_t p = static_cast<wchar_t>(first[1] | 0x20);
        from = p == L'x' ? 16 : p == L'b' ? 2 : p == L'o' ? 8 : 10;
        if (from != 10) digits = first.substr(2);
    }
    if (from == 10 && !to) return std::nullopt;  // a plain number is not a conversion ("2022" searches)
    const auto v = parse_base(digits, from);
    if (!v) return std::nullopt;
    if (!to) to = 10;
    if (to == from) to = from == 10 ? 16 : 10;
    return number_conversion(*v, from, to);
}

// ---- colours ---------------------------------------------------------------------------------

// The three numbers of "rgb(255, 136, 0)" and "hsl(32 100% 50%)"; a fourth one (alpha) is left out.
std::optional<std::array<double, 3>> function_values(std::wstring_view q, std::wstring_view name) {
    const std::wstring text = lower_ascii(q);
    std::wstring_view s = text;
    if (s.substr(0, name.size()) != name) return std::nullopt;
    s.remove_prefix(name.size());
    if (!s.empty() && s.front() == L'a') s.remove_prefix(1);  // rgba, hsla
    s = trim(s);
    if (s.size() < 2 || s.front() != L'(' || s.back() != L')') return std::nullopt;
    s = s.substr(1, s.size() - 2);
    std::array<double, 3> out{};
    size_t n = 0;
    while (!(s = trim(s)).empty()) {
        // "255,136,0": the comma separates here, it is not a decimal one.
        size_t end = 0;
        while (end < s.size() && (is_digit(s[end]) || s[end] == L'.')) ++end;
        std::wstring_view number = s.substr(0, end);
        const auto v = read_number(number);
        if (!v || !number.empty()) return std::nullopt;
        if (n < 3) out[n] = *v;
        ++n;
        s.remove_prefix(end);
        while (!s.empty() && (s.front() == L'%' || s.front() == L',' || s.front() == L'/' || is_degree(s.front()) || iswspace(s.front()))) s.remove_prefix(1);
    }
    return n == 3 || n == 4 ? std::optional(out) : std::nullopt;
}

uint32_t rgb_of_hsl(double h, double s, double l) {  // degrees, 0..1, 0..1
    const double c = (1 - std::fabs(2 * l - 1)) * s;
    auto channel = [&](double shift) {
        const double k = std::fmod(shift + h / 30, 12);
        return static_cast<uint32_t>(std::lround((l - c / 2 * std::max(-1.0, std::min({k - 3, 9 - k, 1.0}))) * 255));
    };
    return channel(0) << 16 | channel(8) << 8 | channel(4);
}

std::wstring hsl_text(uint32_t rgb) {
    const double r = ((rgb >> 16) & 255) / 255.0, g = ((rgb >> 8) & 255) / 255.0, b = (rgb & 255) / 255.0;
    const double high = std::max({r, g, b}), low = std::min({r, g, b}), d = high - low, l = (high + low) / 2;
    double h = 0;
    if (d > 0) h = high == r ? std::fmod((g - b) / d + 6, 6) : high == g ? (b - r) / d + 2 : (r - g) / d + 4;
    const double s = d > 0 ? d / (1 - std::fabs(2 * l - 1)) : 0;
    return L"hsl(" + std::to_wstring(std::lround(h * 60) % 360) + L", " + std::to_wstring(std::lround(s * 100)) + L"%, " +
           std::to_wstring(std::lround(l * 100)) + L"%)";
}

std::wstring hex_digits(uint32_t v, int digits) {
    std::wstring out;
    for (int i = digits - 1; i >= 0; --i) out += L"0123456789ABCDEF"[v >> (4 * i) & 15];
    return out;
}

// "#FF8800", "#f80", "rgb(255, 136, 0)", "hsl(32, 100%, 50%)"
std::optional<Conversion> color_query(std::wstring_view q) {
    uint32_t rgb = 0;
    bool strong = true;
    const bool from_hex = q.front() == L'#';
    if (from_hex) {
        const std::wstring_view digits = q.substr(1);
        const auto v = parse_base(digits, 16);
        if (!v || digits.find(L'_') != std::wstring_view::npos || (digits.size() != 3 && digits.size() != 6)) return std::nullopt;
        rgb = static_cast<uint32_t>(*v);
        if (digits.size() == 3) rgb = ((rgb >> 8 & 15) * 0x110000) | ((rgb >> 4 & 15) * 0x1100) | ((rgb & 15) * 0x11);
        strong = digits.size() == 6 || !std::all_of(digits.begin(), digits.end(), is_digit);  // "#123" may be an issue
    } else if (const auto c = function_values(q, L"rgb")) {
        for (const double v : *c)
            if (v > 255) return std::nullopt;
        rgb = static_cast<uint32_t>(std::lround((*c)[0])) << 16 | static_cast<uint32_t>(std::lround((*c)[1])) << 8 | static_cast<uint32_t>(std::lround((*c)[2]));
    } else if (const auto h = function_values(q, L"hsl")) {
        if ((*h)[0] > 360 || (*h)[1] > 100 || (*h)[2] > 100) return std::nullopt;
        rgb = rgb_of_hsl((*h)[0], (*h)[1] / 100, (*h)[2] / 100);
    } else {
        return std::nullopt;
    }
    const std::wstring hex = L"#" + hex_digits(rgb, 6);
    const std::wstring dec = L"rgb(" + std::to_wstring(rgb >> 16) + L", " + std::to_wstring(rgb >> 8 & 255) + L", " + std::to_wstring(rgb & 255) + L")";
    const std::wstring hsl = hsl_text(rgb);
    Conversion c;
    c.color = rgb;
    c.strong = strong;
    c.input = from_hex ? hex : lower_ascii(q);
    c.input_name = loc(L"color", L"renk");
    c.result = c.copy = from_hex ? dec : hex;
    c.result_note = from_hex || lower_ascii(q.substr(0, 3)) == L"rgb" ? hsl : dec;
    c.table = {{L"HEX", hex}, {L"RGB", dec}, {L"HSL", hsl}, {L"0xRRGGBB", L"0x" + hex_digits(rgb, 6)},
               {L"COLORREF (0xBBGGRR)", L"0x" + hex_digits((rgb & 255) << 16 | (rgb & 0xFF00) | rgb >> 16, 6)}};
    return c;
}

// ---- Unix time -------------------------------------------------------------------------------

int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {  // Howard Hinnant's algorithm
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civil_from_days(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}

std::wstring date_text(int64_t t) {  // "2024-12-07 19:33:20" for seconds since the epoch (already shifted)
    int64_t days = t / 86400, secs = t % 86400;
    if (secs < 0) {
        secs += 86400;
        --days;
    }
    int64_t y;
    unsigned m, d;
    civil_from_days(days, y, m, d);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%04lld-%02u-%02u %02d:%02d:%02d", static_cast<long long>(y), m, d, static_cast<int>(secs / 3600),
                  static_cast<int>(secs / 60 % 60), static_cast<int>(secs % 60));
    return ascii(buf);
}

std::wstring offset_text(long off) {  // "+03:00"
    char buf[16];
    const long a = off < 0 ? -off : off;
    std::snprintf(buf, sizeof(buf), "%c%02ld:%02ld", off < 0 ? '-' : '+', a / 3600, a / 60 % 60);
    return ascii(buf);
}

Conversion epoch_conversion(int64_t secs, std::wstring input, bool millis, const ConversionOptions& o) {
    Conversion c;
    c.input = std::move(input);
    c.input_name = millis ? loc(L"Unix time (ms)", L"Unix zamanı (ms)") : loc(L"Unix time", L"Unix zamanı");
    const std::wstring utc = date_text(secs) + L" UTC";
    if (o.utc_offset) {
        const long off = o.utc_offset(secs);
        const std::wstring local = date_text(secs + off);
        c.result = local;
        c.copy = local;
        c.result_note = utc;
        c.table.emplace_back(loc(L"Local", L"Yerel"), local + L" (UTC" + offset_text(off) + L")");
    } else {
        c.result = utc;
        c.copy = date_text(secs);
    }
    c.table.emplace_back(L"UTC", date_text(secs));
    std::wstring iso = date_text(secs);
    iso[10] = L'T';
    c.table.emplace_back(L"ISO 8601", iso + L"Z");
    c.table.emplace_back(loc(L"Seconds", L"Saniye"), std::to_wstring(secs));
    c.table.emplace_back(loc(L"Milliseconds", L"Milisaniye"), std::to_wstring(secs * 1000));
    return c;
}

// "2024-12-07", "2024-12-07 12:00", "2024-12-07T12:00:30Z", "... UTC"
std::optional<Conversion> date_query(std::wstring_view q, const ConversionOptions& o) {
    auto num = [&](size_t at, size_t n) -> int {
        if (at + n > q.size()) return -1;
        int v = 0;
        for (size_t i = at; i < at + n; ++i) {
            if (!is_digit(q[i])) return -1;
            v = v * 10 + (q[i] - L'0');
        }
        return v;
    };
    if (q.size() < 10 || q[4] != L'-' || q[7] != L'-') return std::nullopt;
    const int y = num(0, 4), mo = num(5, 2), d = num(8, 2);
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31) return std::nullopt;
    int h = 0, mi = 0, s = 0;
    size_t i = 10;
    if (i < q.size() && (q[i] == L' ' || q[i] == L'T') && i + 6 <= q.size() && q[i + 3] == L':') {
        h = num(i + 1, 2);
        mi = num(i + 4, 2);
        if (h < 0 || h > 23 || mi < 0 || mi > 59) return std::nullopt;
        i += 6;
        if (i < q.size() && q[i] == L':') {
            s = num(i + 1, 2);
            if (s < 0 || s > 59) return std::nullopt;
            i += 3;
        }
    }
    std::wstring_view tail = trim(q.substr(i));
    const bool utc = tail == L"Z" || lower_ascii(tail) == L"utc";
    if (!tail.empty() && !utc) return std::nullopt;
    const int64_t wall = days_from_civil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d)) * 86400 + h * 3600 + mi * 60 + s;
    int64_t t = wall;
    if (!utc && o.utc_offset) {
        t = wall - o.utc_offset(wall);
        t = wall - o.utc_offset(t);  // the offset of the instant itself (daylight saving)
    }
    Conversion c;
    c.input = std::wstring(q.substr(0, i)) + (utc ? L" UTC" : L"");
    c.input_name = utc || !o.utc_offset ? L"UTC" : loc(L"Local time", L"Yerel saat");
    c.result = std::to_wstring(t);
    c.copy = c.result;
    c.result_note = loc(L"Unix time", L"Unix zamanı");
    c.table = epoch_conversion(t, {}, false, o).table;
    return c;
}

// ---- coordinates -----------------------------------------------------------------------------

// Decimal degrees with 6 decimals (about 10 cm), trailing zeros dropped.
std::wstring coordinate_text(double v, bool comma) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.6f", v);
    std::string t = buf;
    while (t.back() == '0') t.pop_back();
    if (t.back() == '.') t.pop_back();
    if (t == "-0") t = "0";
    std::wstring out = ascii(t.c_str());
    if (comma) std::replace(out.begin(), out.end(), L'.', L',');
    return out;
}

// +1 N/E, -1 S/W, 0 none. (Not the Turkish K/G/D/B: "5 K" is kelvin.)
int hemisphere(wchar_t c) {
    switch (c) {
        case L'N': case L'n': case L'E': case L'e': return 1;
        case L'S': case L's': case L'W': case L'w': return -1;
        default: return 0;
    }
}

bool is_lat(wchar_t c) { return c == L'N' || c == L'n' || c == L'S' || c == L's'; }

// 41°15'30"N, N41°15.5', 41° 15' 30" N
std::optional<Conversion> dms_query(std::wstring_view q, bool comma) {
    int sign = 0;
    bool lat = true;
    if (!q.empty() && hemisphere(q.front()) && (q.size() > 1 && (is_digit(q[1]) || q[1] == L' '))) {
        sign = hemisphere(q.front());
        lat = is_lat(q.front());
        q = trim(q.substr(1));
    }
    std::wstring_view s = q;
    const auto deg = read_number(s);
    if (!deg || s.empty() || !is_degree(s.front())) return std::nullopt;
    s = trim(s.substr(1));
    double minutes = 0, seconds = 0;
    if (!s.empty() && is_digit(s.front())) {
        const auto m = read_number(s);
        if (!m || s.empty() || (s.front() != L'\'' && s.front() != L'′')) return std::nullopt;
        minutes = *m;
        s = trim(s.substr(1));
        if (!s.empty() && is_digit(s.front())) {
            const auto sec = read_number(s);
            if (!sec || s.empty()) return std::nullopt;
            if (s.front() == L'"' || s.front() == L'″') s = s.substr(1);
            else if (s.size() >= 2 && s[0] == L'\'' && s[1] == L'\'') s = s.substr(2);
            else return std::nullopt;
            seconds = *sec;
            s = trim(s);
        }
    } else if (sign == 0 && (s.empty() || !hemisphere(s.front()))) {
        return std::nullopt;  // "30°" alone is an angle (degrees -> radians)
    }
    if (!s.empty()) {
        if (s.size() != 1 || !hemisphere(s.front()) || sign) return std::nullopt;
        sign = hemisphere(s.front());
        lat = is_lat(s.front());
    }
    if (*deg < 0 || minutes >= 60 || seconds >= 60) return std::nullopt;
    const double value = (*deg + minutes / 60.0 + seconds / 3600.0) * (sign < 0 ? -1.0 : 1.0);
    if (std::fabs(value) > (lat || !sign ? (sign ? 90.0 : 360.0) : 180.0)) return std::nullopt;
    Conversion c;
    const wchar_t* hemis = sign ? (lat ? L"NS" : L"EW") : nullptr;
    c.input = dms_text(value, hemis, comma);
    c.input_name = loc(L"degrees minutes seconds", L"derece dakika saniye");
    c.copy = coordinate_text(value, comma);
    c.result = c.copy;
    c.result_note = loc(L"decimal degrees", L"ondalık derece");
    c.table.emplace_back(loc(L"Decimal", L"Ondalık"), c.copy);
    c.table.emplace_back(L"DMS", c.input);
    c.table.emplace_back(L"rad", format_number(value * kPi / 180.0, comma));
    return c;
}

// 41.2583N, N41.2583, 41,2583 N -> 41°15'29.9"N
std::optional<Conversion> decimal_coordinate(std::wstring_view q, bool comma) {
    int sign = 0;
    bool lat = true;
    std::wstring_view s = q;
    // Only with decimals: "w11", "s3", "e2" (Windows 11, AWS S3 ...) are searches, not coordinates.
    if (q.find_first_of(L".,") == std::wstring_view::npos) return std::nullopt;
    if (!s.empty() && hemisphere(s.front()) && s.size() > 1 && (is_digit(s[1]) || s[1] == L' ')) {
        sign = hemisphere(s.front());
        lat = is_lat(s.front());
        s = trim(s.substr(1));
        const auto v = read_number(s);
        if (!v || !trim(s).empty() || *v < 0) return std::nullopt;
        const double value = *v * sign;
        if (std::fabs(value) > (lat ? 90.0 : 180.0)) return std::nullopt;
        Conversion c;
        c.input = coordinate_text(std::fabs(value), comma) + L"°" + (lat ? (sign > 0 ? L"N" : L"S") : (sign > 0 ? L"E" : L"W"));
        c.input_name = loc(L"decimal degrees", L"ondalık derece");
        c.result = dms_text(value, lat ? L"NS" : L"EW", comma);
        c.copy = c.result;
        c.result_note = loc(L"degrees minutes seconds", L"derece dakika saniye");
        c.table.emplace_back(L"DMS", c.result);
        c.table.emplace_back(loc(L"Decimal", L"Ondalık"), coordinate_text(value, comma));
        return c;
    }
    const auto v = read_number(s);
    if (!v || *v < 0) return std::nullopt;
    s = trim(s);
    if (!s.empty() && is_degree(s.front())) s = trim(s.substr(1));
    if (s.size() != 1 || !hemisphere(s.front())) return std::nullopt;
    const std::wstring flipped = std::wstring(1, s.front()) + coordinate_text(*v, false);
    return decimal_coordinate(flipped, comma);
}

}  // namespace

std::wstring format_number(double value, bool decimal_comma, int max_decimals) {
    if (!std::isfinite(value)) return value != value ? L"NaN" : value < 0 ? L"-∞" : L"∞";
    const double a = std::fabs(value);
    char buf[64];
    if (a == 0) {
        return L"0";
    } else if (a >= 1e15 || a < 1e-9) {
        std::snprintf(buf, sizeof(buf), "%.6g", value);
    } else {
        const int exp = static_cast<int>(std::floor(std::log10(a)));
        int decimals = std::clamp(5 - exp, 0, 12);  // six significant digits
        // Fewer for the unit, unless that leaves nothing of a small value (0,0004 kt stays).
        if (max_decimals >= 0 && max_decimals < decimals && a >= 0.5 * std::pow(10.0, -max_decimals)) decimals = max_decimals;
        std::snprintf(buf, sizeof(buf), "%.*f", decimals, value);
        std::string s = buf;
        if (s.find('.') != std::string::npos) {
            while (s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
        }
        if (s == "-0") s = "0";
        std::snprintf(buf, sizeof(buf), "%s", s.c_str());
    }
    std::wstring out = ascii(buf);
    if (decimal_comma) std::replace(out.begin(), out.end(), L'.', L',');
    return out;
}

namespace {

// Units, other bases, coordinates and times: everything but calculations.
std::optional<Conversion> convert_text(std::wstring_view q, const ConversionOptions& options) {
    if (q.empty()) return std::nullopt;
    const bool comma = options.decimal_comma;
    const wchar_t thousands = comma ? L'.' : L',';

    if (auto c = number_query(q)) return c;
    if (auto c = color_query(q)) return c;
    if (auto c = date_query(q, options)) return c;
    if (auto c = dms_query(q, comma)) return c;
    if (auto c = decimal_coordinate(q, comma)) return c;

    // Unix time: 10 digits (2001..2286) or 13 (milliseconds), or any integer followed by "epoch" / "unix".
    {
        std::wstring_view s = q;
        size_t n = 0;
        while (n < s.size() && is_digit(s[n])) ++n;
        std::wstring_view tail = trim(s.substr(n));
        const std::wstring t = lower_ascii(tail);
        const bool word = t == L"epoch" || t == L"unix" || t == L"unix time";
        if (n > 0 && n <= 13 && (tail.empty() ? (n == 10 || n == 13) : word)) {
            int64_t v = 0;
            for (size_t i = 0; i < n; ++i) v = v * 10 + (s[i] - L'0');
            const bool millis = n == 13;
            Conversion c = epoch_conversion(millis ? v / 1000 : v, std::wstring(s.substr(0, n)), millis, options);
            c.strong = word;  // a bare 10-digit number may be a phone or order number
            return c;
        }
    }

    // "FL350"
    if (q.size() > 2 && (q[0] | 0x20) == L'f' && (q[1] | 0x20) == L'l') {
        std::wstring_view s = trim(q.substr(2));
        if (!s.empty() && is_digit(s.front())) {
            const auto v = read_number(s, thousands);
            s = trim(s);
            const Unit* target = nullptr;
            if (!s.empty()) {
                if (lower_ascii(s.substr(0, 3)) == L"to " || lower_ascii(s.substr(0, 3)) == L"in ") s = trim(s.substr(3));
                target = find_unit(s);
                if (!target || target->group != Group::Length) return std::nullopt;
            }
            if (v) return unit_conversion(*v, *by_symbol(L"FL"), target, comma);
        }
    }

    // "<number> <unit> [to|in|->] [<unit>]"
    std::wstring_view s = q;
    const auto v = read_number(s, thousands);
    if (!v) return std::nullopt;
    const bool spaced = !s.empty() && (iswspace(s.front()) || is_degree(s.front()));
    std::wstring rest(trim(s));
    for (const wchar_t* arrow : {L"->", L"→", L"=>", L"="}) {
        const size_t at = rest.find(arrow);
        if (at != std::wstring::npos) rest.replace(at, std::wcslen(arrow), L" -> ");
    }
    std::vector<std::wstring> words;
    for (size_t i = 0; i < rest.size();) {
        while (i < rest.size() && iswspace(rest[i])) ++i;
        size_t j = i;
        while (j < rest.size() && !iswspace(rest[j])) ++j;
        if (j > i) words.emplace_back(rest.substr(i, j - i));
        i = j;
    }
    if (words.empty()) return std::nullopt;
    if (words.size() == 3) {
        const std::wstring w = lower_ascii(words[1]);
        if (w != L"to" && w != L"in" && w != L"->") return std::nullopt;
        words.erase(words.begin() + 1);
    }
    if (words.size() > 2) return std::nullopt;
    const Unit* from = find_unit(words[0]);
    if (!from) return std::nullopt;
    // One-letter units (k, c, f, m) are easy to hit by accident: "4k" and "20c" are not
    // conversions, "20 c" is a weak one.
    const bool one_letter = words[0].size() == 1;
    if (one_letter && !spaced && std::wstring_view(from->symbol) != L"m") return std::nullopt;
    const Unit* target = nullptr;
    if (words.size() == 2) {
        if (lower_ascii(words[1]) == L"dms" && from->group == Group::Angle) {
            const double deg = convert_value(*v, *from, *by_symbol(L"°"));
            auto c = unit_conversion(*v, *from, nullptr, comma);
            if (c) {
                c->result = dms_text(deg, nullptr, comma);
                c->copy = c->result;
            }
            return c;
        }
        target = find_unit(words[1]);
        if (!target || target->group != from->group) return std::nullopt;
    }
    auto c = unit_conversion(*v, *from, target, comma);
    if (c) c->strong = target || !one_letter;
    return c;
}

}  // namespace

std::optional<Conversion> convert(std::wstring_view query, const ConversionOptions& options) {
    std::wstring_view q = trim(query);
    const bool asked = !q.empty() && q.front() == L'=';  // "= 10-5", also "= 120 kt"
    if (asked)
        if (auto c = calculate(q, options)) return c;
    if (asked) q = trim(q.substr(1));
    if (auto c = q.size() <= 80 ? convert_text(q, options) : std::nullopt) return c;
    if (auto c = calculate(q, options)) return c;
    // "0x1F <<": the card of "0x1F" stays while the calculation is typed.
    const size_t last = q.find_last_not_of(L" +-*/%&|^<>(");
    if (last != std::wstring_view::npos && last + 1 < q.size() && q[0] == L'0') return number_query(q.substr(0, last + 1));
    return std::nullopt;
}

}  // namespace kamil
