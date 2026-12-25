#include "core/calc.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr int64_t kMin = INT64_MIN, kMax = INT64_MAX;

struct Number {
    bool whole = true;
    int64_t i = 0;  // whole; in unsigned calculations the bit pattern
    double d = 0;
    bool percent = false;  // "20%", already divided by 100: "1200 + 20%" adds a fifth
};

enum class Op { Or, Xor, And, Shl, Shr, Add, Sub, Mul, Div, Mod, Pow, Not, Open, Close, Caret, Percent };

struct Token {
    bool number = false;
    Number value;
    Op op = Op::Add;
};

bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool letter(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'_' || (c > 127 && c != L'\u00d7' && c != L'\u00f7' && c != L'\u2212');
}

int precedence(Op op) {  // as in C; ** binds tightest
    switch (op) {
        case Op::Or: return 1;
        case Op::Xor: return 2;
        case Op::And: return 3;
        case Op::Shl:
        case Op::Shr: return 4;
        case Op::Add:
        case Op::Sub: return 5;
        case Op::Mul:
        case Op::Div:
        case Op::Mod: return 6;
        case Op::Pow: return 8;
        default: return 0;
    }
}
constexpr int kUnary = 7;

class Calculator {
public:
    explicit Calculator(bool comma) : comma_(comma) {}

    bool read(std::wstring_view s) {
        std::vector<size_t> ends;  // of each token in `shown`
        while (true) {
            while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) {
                shown += L' ';
                s.remove_prefix(1);
            }
            if (s.empty()) break;
            Token t;
            if (digit(s.front()) || ((s.front() == L'.' || s.front() == L',') && s.size() > 1 && digit(s[1]))) {
                t.number = true;
                if (!read_number(s, &t.value)) return false;
            } else {
                const std::wstring_view before = s;
                if (s == L"<" || s == L">") break;  // half of "<<"
                if (!read_operator(s, &t.op)) return false;
                shown += before.substr(0, before.size() - s.size());
                bits |= t.op == Op::Shl || t.op == Op::Shr || t.op == Op::And || t.op == Op::Or || t.op == Op::Not;
            }
            tokens_.push_back(t);
            ends.push_back(shown.size());
        }
        // '%' behind a number is a percentage unless a number or '(' follows: "1200*20%", "17 % 5".
        for (size_t i = 0; i < tokens_.size(); ++i) {
            if (tokens_[i].number || tokens_[i].op != Op::Mod) continue;
            if (i + 1 == tokens_.size() || (!tokens_[i + 1].number && tokens_[i + 1].op != Op::Open)) tokens_[i].op = Op::Percent;
        }
        // Still being typed: "12*8+", "3*(".
        while (!tokens_.empty() && !tokens_.back().number && tokens_.back().op != Op::Close && tokens_.back().op != Op::Percent) {
            tokens_.pop_back();
            ends.pop_back();
        }
        if (tokens_.empty()) return false;
        shown.resize(ends.back());
        // '^' is xor for whoever works with bits, and a power for everybody else.
        caret_xor = base != 10 || bits;
        for (Token& t : tokens_)
            if (!t.number && t.op == Op::Caret) {
                t.op = caret_xor ? Op::Xor : Op::Pow;
                caret = true;
            }
        return true;
    }

    std::optional<Number> value() {
        auto v = run();
        if (!v && !unsigned_ && wants_unsigned_) {  // "1 << 63"
            unsigned_ = true;
            v = run();
        }
        return v;
    }

    std::wstring shown;       // the input as it was read: the language's decimal point, no digit groups
    int base = 10;            // of the first number that is not decimal
    bool bits = false;        // << >> & | ~ were used
    bool caret = false;       // '^' was used ...
    bool caret_xor = false;   // ... as xor
    size_t operators = 0;     // between two numbers
    bool certain = false;     // one of them is not '-' or '/', which also occur in dates and names
    bool is_unsigned() const { return unsigned_; }

private:
    static bool read_operator(std::wstring_view& s, Op* op) {
        struct Symbol {
            const wchar_t* text;
            Op op;
        };
        static constexpr Symbol kSymbols[] = {{L"<<", Op::Shl}, {L">>", Op::Shr}, {L"**", Op::Pow}, {L"+", Op::Add},     {L"-", Op::Sub},
                                              {L"\u2212", Op::Sub}, {L"*", Op::Mul}, {L"\u00d7", Op::Mul}, {L"/", Op::Div}, {L"\u00f7", Op::Div},
                                              {L"%", Op::Mod},  {L"&", Op::And},  {L"|", Op::Or},   {L"^", Op::Caret},   {L"~", Op::Not},
                                              {L"(", Op::Open}, {L")", Op::Close}};
        for (const Symbol& k : kSymbols) {
            const std::wstring_view text(k.text);
            if (s.substr(0, text.size()) != text) continue;
            s.remove_prefix(text.size());
            *op = k.op;
            return true;
        }
        return false;
    }

    bool read_number(std::wstring_view& s, Number* out) {
        if (s.size() > 2 && s[0] == L'0' && letter(s[1])) {
            const wchar_t p = static_cast<wchar_t>(s[1] | 0x20);
            const int b = p == L'x' ? 16 : p == L'b' ? 2 : p == L'o' ? 8 : 0;
            if (!b) return false;
            const std::wstring_view before = s;
            s.remove_prefix(2);
            if (base == 10) base = b;
            if (!read_digits(s, b, out)) return false;
            shown += before.substr(0, before.size() - s.size());
            return read_suffix(s);
        }
        // Digits with '.' and ',' between them; which one is the decimal point is decided at the end.
        size_t n = 0;
        while (n < s.size() && (digit(s[n]) || ((s[n] == L'.' || s[n] == L',') && n + 1 < s.size() && digit(s[n + 1])))) ++n;
        const std::wstring_view text = s.substr(0, n);
        if (text.size() > 1 && text[0] == L'0' && digit(text[1])) return false;  // "0555": a phone number, a version
        s.remove_prefix(n);
        const wchar_t point = decimal_point(text);
        if (!point && !std::all_of(text.begin(), text.end(), digit) && !grouped(text)) return false;  // "192.168.1.1"
        std::string plain;
        for (const wchar_t c : text) {
            if (digit(c)) plain += static_cast<char>(c);
            else if (c == point) plain += '.';
            if (digit(c)) shown += c;
            else if (c == point) shown += comma_ ? L',' : L'.';
        }
        bool exponent = false;
        if (s.size() > 1 && (s[0] == L'e' || s[0] == L'E')) {
            const size_t sign = s[1] == L'-' || s[1] == L'+' ? 2 : 1;
            size_t end = sign;
            while (end < s.size() && digit(s[end])) ++end;
            if (end == sign) return false;
            plain += 'e';
            for (size_t i = 1; i < end; ++i)
                if (s[i] != L'+') plain += static_cast<char>(s[i]);
            shown += s.substr(0, end);
            s.remove_prefix(end);
            exponent = true;
        }
        if (!point && !exponent) {
            const std::wstring digits = widen(plain);
            std::wstring_view rest(digits);
            return read_digits(rest, 10, out) && read_suffix(s);
        }
        if (!s.empty() && (s[0] == L'f' || s[0] == L'F')) s.remove_prefix(1);  // "0.5f", pasted from code
        out->whole = false;
        const auto [end, error] = std::from_chars(plain.data(), plain.data() + plain.size(), out->d);
        return error == std::errc() && end == plain.data() + plain.size() && (s.empty() || !letter(s[0]));
    }

    // The digits of a whole number, with ' or _ between them as in code.
    bool read_digits(std::wstring_view& s, int b, Number* out) {
        uint64_t v = 0;
        double rounded = 0;
        bool too_long = false;
        size_t n = 0, count = 0;
        for (; n < s.size(); ++n) {
            const wchar_t c = s[n];
            if ((c == L'_' || c == L'\'') && count) continue;
            const int d = digit(c)                     ? c - L'0'
                          : c >= L'a' && c <= L'f' ? c - L'a' + 10
                          : c >= L'A' && c <= L'F' ? c - L'A' + 10
                                                   : 99;
            if (d >= b) break;
            rounded = rounded * b + d;
            if (v > (UINT64_MAX - static_cast<uint64_t>(d)) / static_cast<uint64_t>(b)) too_long = true;
            v = v * static_cast<uint64_t>(b) + static_cast<uint64_t>(d);
            ++count;
        }
        if (!count) return false;
        s.remove_prefix(n);
        if (b == 10 && (too_long || v > static_cast<uint64_t>(kMax))) {  // rounded, as other calculators do
            out->whole = false;
            out->d = rounded;
            return true;
        }
        if (too_long) return false;
        if (v > static_cast<uint64_t>(kMax)) unsigned_ = true;  // 0xFFFFFFFFFFFFFFFF
        out->i = static_cast<int64_t>(v);
        return true;
    }

    // "0x1FUL": the suffix of a constant pasted from code. Any other letter makes it a name ("7zip").
    static bool read_suffix(std::wstring_view& s) {
        size_t n = 0;
        while (n < s.size() && n < 3 && ((s[n] | 0x20) == L'u' || (s[n] | 0x20) == L'l')) ++n;
        s.remove_prefix(n);
        return s.empty() || (!letter(s[0]) && !digit(s[0]));
    }

    // The character that is the decimal point of `text`; 0: it has none.
    wchar_t decimal_point(std::wstring_view text) const {
        const size_t dots = static_cast<size_t>(std::count(text.begin(), text.end(), L'.'));
        const size_t commas = static_cast<size_t>(std::count(text.begin(), text.end(), L','));
        if (dots && commas) {  // "1.234,5", "1,234.5": the last one, the other one groups
            const wchar_t point = text.find_last_of(L".,") == text.rfind(L'.') ? L'.' : L',';
            const std::wstring_view head = text.substr(0, text.find(point));
            return (point == L'.' ? dots : commas) == 1 && grouped(head) ? point : 0;
        }
        if (dots == 1) return L'.';
        if (commas == 1) return !comma_ && grouped(text) ? 0 : L',';  // "1,000" is a thousand in English
        return 0;
    }

    // "1,234,567": groups of three behind one to three digits.
    static bool grouped(std::wstring_view text) {
        const size_t first = text.find_first_of(L".,");
        if (first == std::wstring_view::npos || first == 0 || first > 3 || text[0] == L'0') return false;
        for (size_t i = first; i < text.size(); i += 4) {
            if (text[i] != text[first] || i + 4 > text.size()) return false;
            for (size_t k = 1; k < 4; ++k)
                if (!digit(text[i + k])) return false;
        }
        return true;
    }

    // ---- evaluation ------------------------------------------------------------------------------

    std::optional<Number> run() {
        at_ = 0;
        depth_ = 0;
        operators = 0;
        certain = false;
        const auto v = expression(1);
        if (!v || at_ != tokens_.size()) return std::nullopt;
        return v->whole ? v : fraction(v->d);
    }

    std::optional<Number> operand() {
        if (at_ >= tokens_.size() || ++depth_ > 200) return std::nullopt;
        const Token& t = tokens_[at_++];
        std::optional<Number> v;
        if (t.number) {
            v = t.value;
        } else if (t.op == Op::Open) {
            v = expression(1);
            if (v && at_ < tokens_.size()) {  // a missing ')' at the end is still being typed
                if (tokens_[at_].number || tokens_[at_].op != Op::Close) return std::nullopt;
                ++at_;
            }
        } else if (t.op == Op::Sub || t.op == Op::Add || t.op == Op::Not) {
            v = expression(kUnary);
            if (!v) return v;
            if (t.op == Op::Sub) {
                if (v->whole) v = apply(Op::Sub, Number{}, *v);
                else v->d = -v->d;
            } else if (t.op == Op::Not) {
                if (!v->whole) return std::nullopt;
                v->i = ~v->i;
            }
        }
        while (v && at_ < tokens_.size() && !tokens_[at_].number && tokens_[at_].op == Op::Percent) {
            v = Number{false, 0, real(*v, unsigned_) / 100, true};
            certain = true;
            ++at_;
        }
        --depth_;
        return v;
    }

    std::optional<Number> expression(int lowest) {
        auto left = operand();
        while (left && at_ < tokens_.size()) {
            const Token& t = tokens_[at_];
            const int p = t.number ? 0 : precedence(t.op);
            if (p < lowest || p == 0) break;
            ++at_;
            ++operators;
            certain |= t.op != Op::Sub && t.op != Op::Div;
            const auto right = expression(t.op == Op::Pow ? p : p + 1);  // 2**3**2: from the right. 2**-1: operand() reads the sign
            left = right ? apply(t.op, *left, *right) : std::nullopt;
        }
        return left;
    }

    static double real(const Number& n, bool uns) {
        return !n.whole ? n.d : uns ? static_cast<double>(static_cast<uint64_t>(n.i)) : static_cast<double>(n.i);
    }
    static Number whole(int64_t v) { return Number{true, v, 0}; }
    static std::optional<Number> fraction(double d) {
        if (!std::isfinite(d)) return std::nullopt;
        if (d == std::floor(d) && std::fabs(d) <= 9007199254740992.0) return whole(static_cast<int64_t>(d));  // 0.5 * 4
        return Number{false, 0, d};
    }

    std::optional<Number> apply(Op op, const Number& a, const Number& b) {
        const uint64_t ua = static_cast<uint64_t>(a.i), ub = static_cast<uint64_t>(b.i);
        const double x = real(a, unsigned_), y = real(b, unsigned_) * (b.percent && (op == Op::Add || op == Op::Sub) ? x : 1.0);
        const bool both = a.whole && b.whole;
        switch (op) {
            case Op::Or: return both ? std::optional(whole(a.i | b.i)) : std::nullopt;
            case Op::Xor: return both ? std::optional(whole(a.i ^ b.i)) : std::nullopt;
            case Op::And: return both ? std::optional(whole(a.i & b.i)) : std::nullopt;
            case Op::Shl:
            case Op::Shr: {
                if (!both || b.i < 0 || b.i > 63) return std::nullopt;
                if (op == Op::Shr) return whole(unsigned_ ? static_cast<int64_t>(ua >> b.i) : a.i >> b.i);
                const int64_t r = static_cast<int64_t>(ua << b.i);
                if (!unsigned_ && (r >> b.i) != a.i) {  // the top bit: only as an unsigned number
                    wants_unsigned_ = true;
                    return std::nullopt;
                }
                return whole(r);
            }
            case Op::Add:
                if (both && unsigned_) return whole(static_cast<int64_t>(ua + ub));
                if (both && !(b.i > 0 ? a.i > kMax - b.i : a.i < kMin - b.i)) return whole(a.i + b.i);
                return fraction(x + y);
            case Op::Sub:
                if (both && unsigned_) return whole(static_cast<int64_t>(ua - ub));
                if (both && !(b.i < 0 ? a.i > kMax + b.i : a.i < kMin + b.i)) return whole(a.i - b.i);
                return fraction(x - y);
            case Op::Mul:
                if (both && std::fabs(x * y) < 9.2e18) return whole(static_cast<int64_t>(ua * ub));
                return fraction(x * y);
            case Op::Div:
                if (y == 0) return std::nullopt;
                if (both && unsigned_ && ua % ub == 0) return whole(static_cast<int64_t>(ua / ub));
                if (both && !unsigned_ && b.i != -1 && a.i % b.i == 0) return whole(a.i / b.i);
                return fraction(x / y);
            case Op::Mod:
                if (y == 0) return std::nullopt;
                if (both && unsigned_) return whole(static_cast<int64_t>(ua % ub));
                if (both) return whole(b.i == -1 ? 0 : a.i % b.i);
                return fraction(std::fmod(x, y));
            case Op::Pow: {
                if (both && !unsigned_ && b.i >= 0) {
                    int64_t r = 1;
                    bool fits = true;
                    for (int64_t k = 0; fits && k < b.i && (k < 64 || (a.i != 0 && a.i != 1 && a.i != -1)); ++k) {
                        fits = std::fabs(static_cast<double>(r) * x) < 9.2e18;
                        if (fits) r *= a.i;
                    }
                    if (a.i == -1) r = b.i % 2 ? -1 : 1;
                    if (fits) return whole(r);
                }
                return fraction(std::pow(x, y));
            }
            default: return std::nullopt;
        }
    }

    bool comma_;
    bool unsigned_ = false, wants_unsigned_ = false;
    std::vector<Token> tokens_;
    size_t at_ = 0;
    int depth_ = 0;
};

std::wstring in_base(uint64_t v, int base) {
    std::wstring out;
    do {
        out.insert(out.begin(), L"0123456789ABCDEF"[v % static_cast<uint64_t>(base)]);
        v /= static_cast<uint64_t>(base);
    } while (v);
    return (base == 16 ? L"0x" : base == 2 ? L"0b" : base == 8 ? L"0o" : L"") + out;
}

// Twelve significant digits: 0.1 + 0.2 is 0.3.
std::wstring fraction_text(double v, bool comma) {
    char buf[64];
    const double a = std::fabs(v);
    if (a >= 1e15 || a < 1e-6) {
        std::snprintf(buf, sizeof(buf), "%.12g", v);
    } else {
        const int decimals = std::clamp(11 - static_cast<int>(std::floor(std::log10(a))), 0, 17);
        std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
        std::string s = buf;
        if (s.find('.') != std::string::npos) s.erase(s.find_last_not_of('0') + 1);
        if (!s.empty() && s.back() == '.') s.pop_back();
        std::snprintf(buf, sizeof(buf), "%s", s.c_str());
    }
    std::wstring out = widen(buf);
    if (comma) std::replace(out.begin(), out.end(), L'.', L',');
    return out;
}

// "2024-12", "12/2024": a year and a month.
bool looks_like_date(std::wstring_view s) {
    const size_t at = s.find_first_of(L"-/");
    if (at == std::wstring_view::npos || s.find_first_of(L"-/", at + 1) != std::wstring_view::npos) return false;
    const std::wstring_view a = s.substr(0, at), b = s.substr(at + 1);
    auto year = [](std::wstring_view t) { return t.size() == 4 && (t.substr(0, 2) == L"19" || t.substr(0, 2) == L"20"); };
    return (year(a) && b.size() <= 2) || (year(b) && a.size() <= 2);
}

}  // namespace

std::optional<Conversion> calculate(std::wstring_view text, const ConversionOptions& options) {
    std::wstring_view s = trim(text);
    const bool asked = !s.empty() && s.front() == L'=';
    if (asked) s = trim(s.substr(1));
    if (s.empty() || s.size() > 200) return std::nullopt;
    Calculator calc(options.decimal_comma);
    if (!calc.read(s)) return std::nullopt;
    const auto v = calc.value();
    if (!v || calc.operators == 0) return std::nullopt;
    // "10-5" and "7/24" are also names and dates: the first result stays selected. "2024-12" is a date.
    const bool strong = asked || calc.certain || s.find(L' ') != std::wstring_view::npos;
    if (!strong && looks_like_date(s)) return std::nullopt;

    Conversion c;
    c.calculation = true;
    c.strong = strong;
    c.input = calc.shown;
    c.input_name = loc(L"calculation", L"hesap");
    if (calc.caret) c.input_name += calc.caret_xor ? loc(L"  ·  ^ is xor", L"  ·  ^ xor'dur") : loc(L"  ·  ^ is a power", L"  ·  ^ üs almadır");
    if (!v->whole) {
        c.result = c.copy = fraction_text(v->d, options.decimal_comma);
        c.table.emplace_back(loc(L"Decimal", L"Onluk"), c.result);
        return c;
    }
    // Whole numbers also in the other bases; negative ones as two's complement, in 32 bits if they fit.
    const bool negative = !calc.is_unsigned() && v->i < 0;
    const uint64_t bits = negative && v->i >= INT32_MIN ? static_cast<uint32_t>(v->i) : static_cast<uint64_t>(v->i);
    const std::wstring decimal = calc.is_unsigned() ? std::to_wstring(static_cast<uint64_t>(v->i)) : std::to_wstring(v->i);
    const std::wstring hex = in_base(bits, 16), binary = bits <= UINT32_MAX ? in_base(bits, 2) : std::wstring();
    const bool programmer = calc.base != 10 || calc.bits || (calc.caret && calc.caret_xor);
    // A hexadecimal question gets a hexadecimal answer; "0x10 - 0x20" is -16 all the same.
    const bool as_hex = calc.base == 16 && (!negative || calc.bits);
    c.result = c.copy = as_hex ? hex : decimal;
    if (as_hex) c.result_note = decimal;
    else if (programmer || negative || v->i > 9 || calc.is_unsigned()) c.result_note = hex;
    if (programmer && !negative && bits <= 0xFFFF) c.result_note += (c.result_note.empty() ? L"" : L"  ·  ") + binary;
    c.table.emplace_back(loc(L"Decimal", L"Onluk"), decimal);
    c.table.emplace_back(loc(L"Hex", L"Onaltılık"), hex);
    if (!binary.empty()) c.table.emplace_back(loc(L"Binary", L"İkilik"), binary);
    c.table.emplace_back(loc(L"Octal", L"Sekizlik"), in_base(bits, 8));
    return c;
}

}  // namespace kamil
