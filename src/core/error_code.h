#pragma once

// Windows error codes: "err 5", "err 0x80070005", a pasted "0xC0000135", the exit code -1073741515.
// Which kind of code a number is, its name in the SDK headers and, for the ones a program ends with, what
// that means in plain words. The message text itself comes from Windows (platform/win.h: error_code_text).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kamil {

struct ErrorMeaning {
    enum class Kind { Win32, HResult, NtStatus, Errno };
    Kind kind = Kind::Win32;
    uint32_t code = 0;
    std::wstring name;  // "ERROR_ACCESS_DENIED"; empty: not in the list here
    std::wstring hint;  // in the language of the user interface; empty: only Windows' own text
};

// What a number can mean, the most likely first: 5 is Win32's "access denied" and errno's EIO, 0xC0000135
// an NTSTATUS. Never empty; whether Windows knows the code is another matter.
std::vector<ErrorMeaning> error_meanings(uint32_t code);

// "5", "-1073741515", "0x80070005", "80070005", "c0000005", "0x80004005L"; nullopt for anything else.
std::optional<uint32_t> parse_error_code(std::wstring_view text);

// Whether a number typed without "err" is one: an HRESULT or NTSTATUS failure written with all its eight
// digits, or as the negative number an exit code is shown as.
bool looks_like_error_code(std::wstring_view text);

const wchar_t* error_kind_name(ErrorMeaning::Kind kind);  // "Win32", "HRESULT", "NTSTATUS", "errno"

// For the console: why a program that ended with `code` probably stopped, "A DLL it needs is missing  ·
// STATUS_DLL_NOT_FOUND"; empty for the exit codes programs choose themselves.
std::wstring exit_code_hint(uint32_t code);

}  // namespace kamil
