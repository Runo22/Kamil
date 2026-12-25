#include "core/i18n.h"
#include "core/units.h"
#include "test.h"

using namespace kamil;

namespace {

std::wstring result(const wchar_t* q, bool comma = false) {
    ConversionOptions o;
    o.decimal_comma = comma;
    const auto c = convert(q, o);
    return c ? c->result : L"(none)";
}

long plus3(int64_t) { return 3 * 3600; }

}  // namespace

TEST(units_format_number) {
    CHECK_EQ(format_number(222.24, false), std::wstring(L"222.24"));
    CHECK_EQ(format_number(222.24, true), std::wstring(L"222,24"));
    CHECK_EQ(format_number(1852, false), std::wstring(L"1852"));
    CHECK_EQ(format_number(0.00508, false), std::wstring(L"0.00508"));
    CHECK_EQ(format_number(-0.0000001, false), std::wstring(L"-0.0000001"));
    CHECK_EQ(format_number(0, false), std::wstring(L"0"));
    CHECK_EQ(format_number(1.0 / 3.0, false), std::wstring(L"0.333333"));
}

TEST(units_aviation) {
    set_language(Lang::En);
    CHECK_EQ(result(L"120 kt"), std::wstring(L"222.2 km/h"));
    CHECK_EQ(result(L"120kt"), std::wstring(L"222.2 km/h"));
    CHECK_EQ(result(L"120 kt to m/s"), std::wstring(L"61.73 m/s"));
    CHECK_EQ(result(L"120 knots in mph"), std::wstring(L"138.1 mph"));
    CHECK_EQ(result(L"120 kt -> m/s"), std::wstring(L"61.73 m/s"));
    CHECK_EQ(result(L"1,5 nm", true), std::wstring(L"2,778 km"));
    CHECK_EQ(result(L"1 NM m"), std::wstring(L"1852 m"));
    CHECK_EQ(result(L"1 mi"), std::wstring(L"1.609 km"));
    CHECK_EQ(result(L"35000 ft"), std::wstring(L"10668 m"));
    CHECK_EQ(result(L"35000 ft fl"), std::wstring(L"FL350"));
    CHECK_EQ(result(L"FL350"), std::wstring(L"35000 ft"));
    CHECK_EQ(result(L"FL 350 m"), std::wstring(L"10668 m"));
    CHECK_EQ(result(L"500 fpm"), std::wstring(L"2.54 m/s"));
    CHECK_EQ(result(L"1013.25 hPa"), std::wstring(L"29.92 inHg"));
    CHECK_EQ(result(L"29.92 inHg"), std::wstring(L"1013 hPa"));
    CHECK_EQ(result(L"100 kg"), std::wstring(L"220.46 lb"));
    CHECK_EQ(result(L"1 lb kg"), std::wstring(L"0.454 kg"));

    const auto c = convert(L"120 kt");
    CHECK(c.has_value());
    CHECK_EQ(c->input, std::wstring(L"120 kt"));
    CHECK_EQ(c->input_name, std::wstring(L"knots"));
    CHECK_EQ(c->copy, std::wstring(L"222.2"));
    CHECK_EQ(c->result_note, std::wstring(L"61.73 m/s \u00B7 138.1 mph"));
    CHECK_EQ(c->table.size(), size_t(3));
}

TEST(units_temperature_angle) {
    CHECK_EQ(result(L"20 C"), std::wstring(L"68 \u00B0F"));
    CHECK_EQ(result(L"20\u00B0C"), std::wstring(L"68 \u00B0F"));
    CHECK_EQ(result(L"-40 F c"), std::wstring(L"-40 \u00B0C"));
    CHECK_EQ(result(L"0 K"), std::wstring(L"-273.15 \u00B0C"));
    CHECK_EQ(result(L"180 deg"), std::wstring(L"3.1416 rad"));
    CHECK_EQ(result(L"180\u00B0"), std::wstring(L"3.1416 rad"));
    CHECK_EQ(result(L"1 rad"), std::wstring(L"57.2958\u00B0"));
    CHECK_EQ(result(L"41.2583 deg dms"), std::wstring(L"41\u00B015'29.9\""));
}

TEST(units_coordinates) {
    CHECK_EQ(result(L"41\u00B015'30\"N"), std::wstring(L"41.258333"));
    CHECK_EQ(result(L"41\u00B0 15' 30\" S"), std::wstring(L"-41.258333"));
    CHECK_EQ(result(L"29\u00B00'36\"W"), std::wstring(L"-29.01"));
    CHECK_EQ(result(L"41.2583N"), std::wstring(L"41\u00B015'29.9\"N"));
    CHECK_EQ(result(L"N41,2583", true), std::wstring(L"41\u00B015'29,9\"N"));
    CHECK_EQ(result(L"29.01 W"), std::wstring(L"29\u00B00'36\"W"));
    CHECK_EQ(result(L"95 N"), std::wstring(L"(none)"));  // beyond the pole
}

TEST(units_numbers_and_time) {
    set_language(Lang::En);
    CHECK_EQ(result(L"0x1F"), std::wstring(L"31"));
    CHECK_EQ(result(L"0b1011"), std::wstring(L"11"));
    CHECK_EQ(result(L"0o17"), std::wstring(L"15"));
    CHECK_EQ(result(L"31 hex"), std::wstring(L"0x1F"));
    CHECK_EQ(result(L"31 to bin"), std::wstring(L"0b11111"));
    CHECK_EQ(result(L"0xff bin"), std::wstring(L"0b11111111"));
    const auto n = convert(L"0x1F");
    CHECK(n.has_value());
    CHECK_EQ(n->result_note, std::wstring(L"0b11111 \u00B7 0o37"));

    CHECK_EQ(result(L"1733600000"), std::wstring(L"2024-12-07 19:33:20 UTC"));
    CHECK_EQ(result(L"1733600000123"), std::wstring(L"2024-12-07 19:33:20 UTC"));
    CHECK_EQ(result(L"0 epoch"), std::wstring(L"1970-01-01 00:00:00 UTC"));
    CHECK_EQ(result(L"2024-12-07 19:33:20Z"), std::wstring(L"1733600000"));
    CHECK_EQ(result(L"2024-02-29"), std::wstring(L"1709164800"));

    ConversionOptions o;
    o.utc_offset = plus3;
    const auto local = convert(L"1733600000", o);
    CHECK(local.has_value());
    CHECK_EQ(local->result, std::wstring(L"2024-12-07 22:33:20"));
    CHECK_EQ(local->result_note, std::wstring(L"2024-12-07 19:33:20 UTC"));
    const auto back = convert(L"2024-12-07 22:33:20", o);
    CHECK(back.has_value());
    CHECK_EQ(back->result, std::wstring(L"1733600000"));
}

TEST(units_colors) {
    set_language(Lang::En);
    const auto c = convert(L"#FF8800");
    CHECK(c.has_value());
    CHECK_EQ(c->result, std::wstring(L"rgb(255, 136, 0)"));
    CHECK_EQ(c->result_note, std::wstring(L"hsl(32, 100%, 50%)"));
    CHECK_EQ(c->color.value_or(0), 0xFF8800u);
    CHECK_EQ(c->table.back().second, std::wstring(L"0x0088FF"));  // COLORREF
    CHECK_EQ(result(L"#f80"), std::wstring(L"rgb(255, 136, 0)"));
    CHECK_EQ(result(L"rgb(255, 136, 0)"), std::wstring(L"#FF8800"));
    CHECK_EQ(result(L"rgb(255,136,0)", true), std::wstring(L"#FF8800"));  // commas separate, in Turkish too
    CHECK_EQ(result(L"RGBA(255 136 0 / 0.5)"), std::wstring(L"#FF8800"));
    CHECK_EQ(result(L"hsl(32, 100%, 50%)"), std::wstring(L"#FF8800"));
    for (const wchar_t* gray : {L"#000000", L"#808080", L"#FFFFFF"}) CHECK_EQ(convert(convert(gray)->result_note)->result, std::wstring(gray));
    for (const wchar_t* hue : {L"#FF0000", L"#00FF00", L"#0000FF", L"#FFFF00", L"#00FFFF", L"#FF00FF"})  // there and back
        CHECK_EQ(convert(convert(hue)->result_note)->result, std::wstring(hue));
    CHECK(c->strong);
    CHECK(!convert(L"#123")->strong);  // an issue number
    for (const wchar_t* q : {L"#", L"#12", L"#1234", L"#FF88", L"#GGHHII", L"#FF8_00", L"rgb(256,0,0)", L"rgb(1,2)", L"rgb", L"rgb(1,2,3", L"hsl(400,1%,1%)"})
        CHECK(!convert(q).has_value());
}

TEST(units_strong_and_weak) {
    CHECK(convert(L"120 kt")->strong);
    CHECK(convert(L"0x1F")->strong);
    CHECK(convert(L"20 c to f")->strong);
    CHECK(!convert(L"20 c")->strong);         // one-letter unit
    CHECK(!convert(L"1733600000")->strong);   // could be a phone or order number
    CHECK(convert(L"1733600000 epoch")->strong);
    CHECK(convert(L"5 m")->strong == false);
    CHECK(convert(L"5m").has_value());         // metres may be written together
}

TEST(units_digit_groups) {
    ConversionOptions en;
    CHECK_EQ(convert(L"35,000 ft", en)->result, std::wstring(L"10668 m"));
    CHECK_EQ(convert(L"1,5 nm", en)->result, std::wstring(L"2.778 km"));  // not a group: decimal
    ConversionOptions tr;
    tr.decimal_comma = true;
    CHECK_EQ(convert(L"1.000 m", tr)->result, std::wstring(L"3281 ft"));
    CHECK_EQ(convert(L"1.5 nm", tr)->result, std::wstring(L"2,778 km"));
    CHECK_EQ(convert(L"1.234.567 m", tr)->result, convert(L"1234567 m", tr)->result);
    // A group has one to three digits in front and no leading zero: these are decimal points.
    CHECK_EQ(convert(L"0.125 nm", tr)->input, std::wstring(L"0,125 NM"));
    CHECK_EQ(convert(L"0.500 kg", tr)->result, convert(L"0,5 kg", tr)->result);
    CHECK_EQ(convert(L"-0.250 m", tr)->result, convert(L"-0,25 m", tr)->result);
    CHECK_EQ(convert(L"1234.567 m", tr)->result, convert(L"1234,567 m", tr)->result);
    CHECK_EQ(convert(L"0,125 nm", en)->input, std::wstring(L"0.125 NM"));
}

TEST(units_not_conversions) {
    for (const wchar_t* q : {L"", L"kamil", L"2022", L"31", L"7 zip", L"120 kt to kg", L"vs 2022", L"flash.py", L"0x", L"0xZZ",
                             L"1 2 3", L"30 deg to C", L"12345", L"2024-13-01", L"notepad++", L"w11", L"w10", L"s3", L"e2", L"n1",
                             L"30s", L"5e", L"4k", L"8k", L"20c", L"1f", L"5 mb", L"41 N"}) {
        CHECK(!convert(q).has_value());
    }
}
