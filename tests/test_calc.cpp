#include "core/calc.h"
#include "core/i18n.h"
#include "test.h"

using namespace kamil;

namespace {

std::wstring calc(const wchar_t* q, bool comma = false) {
    ConversionOptions o;
    o.decimal_comma = comma;
    const auto c = calculate(q, o);
    return c ? c->result : L"(none)";
}

std::wstring note(const wchar_t* q) {
    const auto c = calculate(q);
    return c ? c->result_note : L"(none)";
}

}  // namespace

TEST(calc_arithmetic) {
    CHECK_EQ(calc(L"12*8+3"), std::wstring(L"99"));
    CHECK_EQ(calc(L"2+3*4"), std::wstring(L"14"));
    CHECK_EQ(calc(L"(1024-16)/4"), std::wstring(L"252"));
    CHECK_EQ(calc(L"10/4"), std::wstring(L"2.5"));
    CHECK_EQ(calc(L"10/3"), std::wstring(L"3.33333333333"));
    CHECK_EQ(calc(L"0.1+0.2"), std::wstring(L"0.3"));
    CHECK_EQ(calc(L"17 % 5"), std::wstring(L"2"));
    CHECK_EQ(calc(L"-5+2"), std::wstring(L"-3"));
    CHECK_EQ(calc(L"3 - -2"), std::wstring(L"5"));
    CHECK_EQ(calc(L"-7/2"), std::wstring(L"-3.5"));
    CHECK_EQ(calc(L"100 - 7 - 3"), std::wstring(L"90"));  // from the left
    CHECK_EQ(calc(L"0.5*4"), std::wstring(L"2"));
    CHECK_EQ(calc(L"1e3/8"), std::wstring(L"125"));
    CHECK_EQ(calc(L"1.5e-3*2"), std::wstring(L"0.003"));
    CHECK_EQ(calc(L"0.5f * 3"), std::wstring(L"1.5"));  // pasted from code
    CHECK_EQ(calc(L"6\u00d77"), std::wstring(L"42"));     // × ÷ −
    CHECK_EQ(calc(L"84\u00f72\u22122"), std::wstring(L"40"));
}

TEST(calc_power_and_xor) {
    CHECK_EQ(calc(L"2**10"), std::wstring(L"1024"));
    CHECK_EQ(calc(L"2**3**2"), std::wstring(L"512"));  // from the right
    CHECK_EQ(calc(L"-2**2"), std::wstring(L"-4"));
    CHECK_EQ(calc(L"2**-1"), std::wstring(L"0.5"));
    CHECK_EQ(calc(L"2**-1*3"), std::wstring(L"1.5"));
    CHECK_EQ(calc(L"2**0.5"), std::wstring(L"1.41421356237"));
    CHECK_EQ(calc(L"(-1)**1000001"), std::wstring(L"-1"));
    CHECK_EQ(calc(L"2^10"), std::wstring(L"1024"));        // a power ...
    CHECK_EQ(calc(L"0xFF ^ 0x0F"), std::wstring(L"0xF0"));  // ... but xor between bits
    CHECK_EQ(calc(L"(1<<4) ^ 3"), std::wstring(L"19"));
    set_language(Lang::En);
    CHECK(calculate(L"2^10")->input_name.find(L"power") != std::wstring::npos);  // the card says which
    CHECK(calculate(L"0xFF^1")->input_name.find(L"xor") != std::wstring::npos);
    CHECK(calculate(L"2*3")->input_name == L"calculation");
}

TEST(calc_bits_and_bases) {
    CHECK_EQ(calc(L"0x1F << 3"), std::wstring(L"0xF8"));
    CHECK_EQ(note(L"0x1F << 3"), std::wstring(L"248  \u00b7  0b11111000"));
    CHECK_EQ(calc(L"1<<12"), std::wstring(L"4096"));
    CHECK_EQ(note(L"1<<12"), std::wstring(L"0x1000  \u00b7  0b1000000000000"));
    CHECK_EQ(calc(L"0b1010 | 0b0101"), std::wstring(L"15"));
    CHECK_EQ(calc(L"0x40000000 + 0x1C"), std::wstring(L"0x4000001C"));
    CHECK_EQ(calc(L"0x1F & ~1"), std::wstring(L"0x1E"));
    CHECK_EQ(calc(L"1 | 2 & 3"), std::wstring(L"3"));  // & before |
    CHECK_EQ(calc(L"1 << 2 + 1"), std::wstring(L"8"));  // + before <<, as in C
    CHECK_EQ(calc(L"0x10 - 0x20"), std::wstring(L"-16"));
    CHECK_EQ(note(L"0x10 - 0x20"), std::wstring(L"0xFFFFFFF0"));
    CHECK_EQ(calc(L"~0x0F & 0xFFFFFFFF"), std::wstring(L"0xFFFFFFF0"));
    CHECK_EQ(calc(L"~0x0F | 0"), std::wstring(L"0xFFFFFFF0"));  // 32 bits when they are enough
    CHECK_EQ(calc(L"1 << 63"), std::wstring(L"9223372036854775808"));
    CHECK_EQ(calc(L"0xFFFFFFFFFFFFFFFF >> 60"), std::wstring(L"0xF"));
    CHECK_EQ(calc(L"0xFFFFFFFFFFFFFFFF - 1"), std::wstring(L"0xFFFFFFFFFFFFFFFE"));
    CHECK_EQ(calc(L"0x1FUL + 1u"), std::wstring(L"0x20"));
    CHECK_EQ(calc(L"0xFFFF'0000 + 0x1_0"), std::wstring(L"0xFFFF0010"));
    CHECK_EQ(calc(L"1.5 << 2"), std::wstring(L"(none)"));
    CHECK_EQ(calc(L"1 << 64"), std::wstring(L"(none)"));
    CHECK_EQ(note(L"2*3"), std::wstring(L""));
    CHECK_EQ(note(L"12*8+3"), std::wstring(L"0x63"));
    const auto c = calculate(L"0x1F << 3");
    CHECK_EQ(c->copy, std::wstring(L"0xF8"));
    CHECK_EQ(c->table.size(), 4u);
}

TEST(calc_large_numbers) {
    CHECK_EQ(calc(L"9007199254740993 + 0"), std::wstring(L"9007199254740993"));  // exact beyond 2^53
    CHECK_EQ(calc(L"3000000000 * 3000000000"), std::wstring(L"9000000000000000000"));
    CHECK_EQ(calc(L"9223372036854775807 + 1"), std::wstring(L"9.22337203685e+18"));  // no wrap-around
    CHECK_EQ(calc(L"-9223372036854775807 - 10"), std::wstring(L"-9.22337203685e+18"));
    CHECK_EQ(calc(L"2**64"), std::wstring(L"1.84467440737e+19"));
    CHECK_EQ(calc(L"123456789012345678901234567890 * 2"), std::wstring(L"2.46913578025e+29"));
    CHECK_EQ(calc(L"10**400"), std::wstring(L"(none)"));
}

TEST(calc_decimal_comma) {
    CHECK_EQ(calc(L"1,5*2", true), std::wstring(L"3"));
    CHECK_EQ(calc(L"10/4", true), std::wstring(L"2,5"));
    CHECK_EQ(calc(L"0.125*8", true), std::wstring(L"1"));     // '.' is a decimal point here too
    CHECK_EQ(calc(L"3.125*2", true), std::wstring(L"6,25"));
    CHECK_EQ(calc(L"1,000*2"), std::wstring(L"2000"));        // a group in English only
    CHECK_EQ(calc(L"1,000*2", true), std::wstring(L"2"));
    CHECK_EQ(calc(L"1.234.567*2", true), std::wstring(L"2469134"));
    CHECK_EQ(calc(L"1.234,5*2", true), std::wstring(L"2469"));
    CHECK_EQ(calc(L"1,234.5*2"), std::wstring(L"2469"));
    ConversionOptions tr;
    tr.decimal_comma = true;
    CHECK_EQ(calculate(L"1.5 * 1.234.567", tr)->input, std::wstring(L"1,5 * 1234567"));  // shown as it was read
}

TEST(calc_percent) {
    CHECK_EQ(calc(L"1200*20%"), std::wstring(L"240"));
    CHECK_EQ(calc(L"1200 + 20%"), std::wstring(L"1440"));
    CHECK_EQ(calc(L"1200 - 20%"), std::wstring(L"960"));
    CHECK_EQ(calc(L"(1000+200)+20%"), std::wstring(L"1440"));
    CHECK_EQ(calc(L"50%*50%"), std::wstring(L"0.25"));
    CHECK_EQ(calc(L"17%5"), std::wstring(L"2"));
    CHECK_EQ(calc(L"17%(2+3)"), std::wstring(L"2"));
    CHECK_EQ(calc(L"20%"), std::wstring(L"(none)"));
}

TEST(calc_while_typing) {
    CHECK_EQ(calc(L"12*8+"), std::wstring(L"96"));
    CHECK_EQ(calculate(L"12*8+")->input, std::wstring(L"12*8"));
    CHECK_EQ(calc(L"12*8 << "), std::wstring(L"96"));
    CHECK_EQ(calc(L"12*8 <"), std::wstring(L"96"));
    CHECK_EQ(calc(L"(12+8"), std::wstring(L"20"));
    CHECK_EQ(calc(L"(12+8)*("), std::wstring(L"20"));
    CHECK_EQ(calc(L"= 1/0"), std::wstring(L"(none)"));
    CHECK_EQ(calc(L"1 % 0"), std::wstring(L"(none)"));
}

TEST(calc_strong_and_weak) {
    CHECK(calculate(L"12*8")->strong);
    CHECK(calculate(L"= 10-5")->strong);
    CHECK(calculate(L"10 - 5")->strong);
    CHECK(!calculate(L"10-5")->strong);  // also a name; the first result stays selected
    CHECK(!calculate(L"7/24")->strong);
    CHECK(!calculate(L"2024-12").has_value());  // a date
    CHECK(!calculate(L"12/2024").has_value());
    CHECK(calculate(L"= 2024-12").has_value());
}

TEST(calc_not_calculations) {
    for (const wchar_t* q : {L"", L"=", L"5", L"-5", L"= 5", L"0x1F", L"7-zip", L"7zip", L"c++", L"notepad++", L"192.168.1.1", L"192.168.1.1-5",
                             L"0555-123-45-67", L"+90 555 123 45 67", L"1 2", L"2(3)", L"(1+2) 3", L"1920x1080", L"3*x", L"foo*2", L"a+b", L"1+2)",
                             L"*", L"()", L"1..2", L"v1.2-3", L"3 kt + 4", L"10-5a", L"1.2.3-4", L"C:\\a", L"<<", L"12e+3e"}) {
        const auto c = calculate(q);
        if (c) std::printf("    unexpected: %ls\n", q);
        CHECK(!c.has_value());
    }
}

TEST(calc_deep_nesting) {
    const std::wstring open(150, L'('), close(150, L')'), minus(400, L'-');
    CHECK(!calculate(open + L"1+1" + close).has_value());  // longer than an expression typed by hand
    CHECK_EQ(calculate(open.substr(0, 90) + L"1+1" + close.substr(0, 90))->result, std::wstring(L"2"));
    CHECK_EQ(calculate(L"1" + minus.substr(0, 198) + L"1")->result, std::wstring(L"2"));
}

TEST(calc_beside_conversions) {
    set_language(Lang::En);
    CHECK_EQ(convert(L"12*8")->result, std::wstring(L"96"));
    CHECK(convert(L"12*8")->calculation);
    CHECK_EQ(convert(L"= 120 kt")->result, std::wstring(L"222.2 km/h"));
    CHECK(!convert(L"= 120 kt")->calculation);
    CHECK_EQ(convert(L"= 0x1F")->result, std::wstring(L"31"));
    CHECK_EQ(convert(L"2024-12-07")->calculation, false);  // a date, not 2005
    CHECK(!convert(L"= 5").has_value());
    for (const wchar_t* q : {L"0x1F", L"0x1F ", L"0x1F <", L"0x1F <<", L"0x1F << ", L"0x1F +"}) CHECK_EQ(convert(q)->result, std::wstring(L"31"));
    CHECK(!convert(L"2022 +").has_value());
}
