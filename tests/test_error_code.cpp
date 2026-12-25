#include <set>

#include "core/error_code.h"
#include "core/i18n.h"
#include "test.h"

using namespace kamil;

TEST(error_code_parse) {
    CHECK_EQ(parse_error_code(L"5").value_or(0), 5u);
    CHECK_EQ(parse_error_code(L" 0x80070005 ").value_or(0), 0x80070005u);
    CHECK_EQ(parse_error_code(L"0X8007000e").value_or(0), 0x8007000Eu);
    CHECK_EQ(parse_error_code(L"-1073741515").value_or(0), 0xC0000135u);  // an exit code
    CHECK_EQ(parse_error_code(L"3221225781").value_or(0), 0xC0000135u);   // the same without its sign
    CHECK_EQ(parse_error_code(L"80070005").value_or(0), 0x80070005u);     // without 0x
    CHECK_EQ(parse_error_code(L"c0000005").value_or(0), 0xC0000005u);
    CHECK_EQ(parse_error_code(L"0x80004005L").value_or(0), 0x80004005u);
    CHECK_EQ(parse_error_code(L"0xFFFFFFFF80070005").value_or(0), 0x80070005u);
    CHECK_EQ(parse_error_code(L"-2147483648").value_or(0), 0x80000000u);
    for (const wchar_t* q : {L"", L"-", L"log", L"0x", L"0x123456789", L"-2147483649", L"99999999999", L"5a", L"deadbeef1", L"c00", L"5 6"})
        CHECK(!parse_error_code(q).has_value());
}

TEST(error_code_without_prefix) {
    // Recognized in an ordinary search only when nothing else is likely.
    for (const wchar_t* q : {L"0x80070005", L"0xC0000135", L"-1073741515", L"0xE06D7363", L"c0000005", L"0xFFFFFFFF80004005"}) CHECK(looks_like_error_code(q));
    for (const wchar_t* q : {L"5", L"0x1F", L"0x40000000", L"-5", L"80070005", L"1733600000", L"0x8007", L"kamil", L""}) CHECK(!looks_like_error_code(q));
}

TEST(error_code_meanings) {
    set_language(Lang::En);
    using Kind = ErrorMeaning::Kind;
    auto m = error_meanings(5);
    CHECK_EQ(m.size(), 2u);
    CHECK(m[0].kind == Kind::Win32);
    CHECK_EQ(m[0].name, std::wstring(L"ERROR_ACCESS_DENIED"));
    CHECK(m[1].kind == Kind::Errno);
    CHECK_EQ(m[1].name, std::wstring(L"EIO"));

    m = error_meanings(0x80070005);
    CHECK_EQ(m.size(), 1u);
    CHECK(m[0].kind == Kind::HResult);
    CHECK_EQ(m[0].name, std::wstring(L"E_ACCESSDENIED"));
    CHECK_EQ(error_meanings(0x80070020)[0].name, std::wstring(L"ERROR_SHARING_VIOLATION"));  // Win32 32 as an HRESULT

    m = error_meanings(0xC0000135);
    CHECK(m[0].kind == Kind::NtStatus);
    CHECK_EQ(m[0].name, std::wstring(L"STATUS_DLL_NOT_FOUND"));
    CHECK(!m[0].hint.empty());
    CHECK(error_meanings(0xC0001234)[0].kind == Kind::NtStatus);
    CHECK(error_meanings(0x80001234)[0].kind == Kind::HResult);
    CHECK(error_meanings(0x80000003)[0].kind == Kind::NtStatus);
    CHECK_EQ(error_meanings(10061)[0].name, std::wstring(L"WSAECONNREFUSED"));
    CHECK(error_meanings(60000)[0].name.empty());
}

TEST(error_code_exit_hint) {
    set_language(Lang::En);
    CHECK(exit_code_hint(0).empty());
    CHECK(exit_code_hint(1).empty());
    CHECK(exit_code_hint(5).empty());  // the program's own number, not "access denied"
    CHECK(exit_code_hint(0xC0000135).find(L"DLL") != std::wstring::npos);
    CHECK(exit_code_hint(0xC0000135).find(L"\u00b7  STATUS_DLL_NOT_FOUND") != std::wstring::npos);
    CHECK_EQ(exit_code_hint(0xE06D7363), std::wstring(L"An unhandled C++ exception"));  // it has no name
    set_language(Lang::Tr);
    CHECK(exit_code_hint(0xC0000005).find(L"Erişim ihlali") != std::wstring::npos);
    set_language(Lang::En);
}
