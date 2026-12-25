#include "core/error_code.h"

#include <algorithm>
#include <iterator>

#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

namespace {

struct Name {
    uint32_t code;
    const wchar_t* name;
};

// The ones met while writing and running programs; Windows has the text of all the others too.
constexpr Name kWin32[] = {
    {1, L"ERROR_INVALID_FUNCTION"},
    {2, L"ERROR_FILE_NOT_FOUND"},
    {3, L"ERROR_PATH_NOT_FOUND"},
    {4, L"ERROR_TOO_MANY_OPEN_FILES"},
    {5, L"ERROR_ACCESS_DENIED"},
    {6, L"ERROR_INVALID_HANDLE"},
    {8, L"ERROR_NOT_ENOUGH_MEMORY"},
    {11, L"ERROR_BAD_FORMAT"},
    {13, L"ERROR_INVALID_DATA"},
    {14, L"ERROR_OUTOFMEMORY"},
    {15, L"ERROR_INVALID_DRIVE"},
    {17, L"ERROR_NOT_SAME_DEVICE"},
    {18, L"ERROR_NO_MORE_FILES"},
    {19, L"ERROR_WRITE_PROTECT"},
    {21, L"ERROR_NOT_READY"},
    {22, L"ERROR_BAD_COMMAND"},
    {23, L"ERROR_CRC"},
    {31, L"ERROR_GEN_FAILURE"},
    {32, L"ERROR_SHARING_VIOLATION"},
    {33, L"ERROR_LOCK_VIOLATION"},
    {38, L"ERROR_HANDLE_EOF"},
    {50, L"ERROR_NOT_SUPPORTED"},
    {53, L"ERROR_BAD_NETPATH"},
    {64, L"ERROR_NETNAME_DELETED"},
    {65, L"ERROR_NETWORK_ACCESS_DENIED"},
    {67, L"ERROR_BAD_NET_NAME"},
    {80, L"ERROR_FILE_EXISTS"},
    {87, L"ERROR_INVALID_PARAMETER"},
    {109, L"ERROR_BROKEN_PIPE"},
    {111, L"ERROR_BUFFER_OVERFLOW"},
    {112, L"ERROR_DISK_FULL"},
    {120, L"ERROR_CALL_NOT_IMPLEMENTED"},
    {121, L"ERROR_SEM_TIMEOUT"},
    {122, L"ERROR_INSUFFICIENT_BUFFER"},
    {123, L"ERROR_INVALID_NAME"},
    {126, L"ERROR_MOD_NOT_FOUND"},
    {127, L"ERROR_PROC_NOT_FOUND"},
    {145, L"ERROR_DIR_NOT_EMPTY"},
    {161, L"ERROR_BAD_PATHNAME"},
    {170, L"ERROR_BUSY"},
    {183, L"ERROR_ALREADY_EXISTS"},
    {193, L"ERROR_BAD_EXE_FORMAT"},
    {203, L"ERROR_ENVVAR_NOT_FOUND"},
    {206, L"ERROR_FILENAME_EXCED_RANGE"},
    {216, L"ERROR_EXE_MACHINE_TYPE_MISMATCH"},
    {225, L"ERROR_VIRUS_INFECTED"},
    {230, L"ERROR_BAD_PIPE"},
    {231, L"ERROR_PIPE_BUSY"},
    {232, L"ERROR_NO_DATA"},
    {233, L"ERROR_PIPE_NOT_CONNECTED"},
    {234, L"ERROR_MORE_DATA"},
    {258, L"WAIT_TIMEOUT"},
    {259, L"ERROR_NO_MORE_ITEMS"},
    {267, L"ERROR_DIRECTORY"},
    {299, L"ERROR_PARTIAL_COPY"},
    {487, L"ERROR_INVALID_ADDRESS"},
    {535, L"ERROR_PIPE_CONNECTED"},
    {740, L"ERROR_ELEVATION_REQUIRED"},
    {995, L"ERROR_OPERATION_ABORTED"},
    {996, L"ERROR_IO_INCOMPLETE"},
    {997, L"ERROR_IO_PENDING"},
    {998, L"ERROR_NOACCESS"},
    {1001, L"ERROR_STACK_OVERFLOW"},
    {1053, L"ERROR_SERVICE_REQUEST_TIMEOUT"},
    {1056, L"ERROR_SERVICE_ALREADY_RUNNING"},
    {1058, L"ERROR_SERVICE_DISABLED"},
    {1060, L"ERROR_SERVICE_DOES_NOT_EXIST"},
    {1062, L"ERROR_SERVICE_NOT_ACTIVE"},
    {1067, L"ERROR_PROCESS_ABORTED"},
    {1114, L"ERROR_DLL_INIT_FAILED"},
    {1117, L"ERROR_IO_DEVICE"},
    {1167, L"ERROR_DEVICE_NOT_CONNECTED"},
    {1168, L"ERROR_NOT_FOUND"},
    {1200, L"ERROR_BAD_DEVICE"},
    {1203, L"ERROR_NO_NET_OR_BAD_PATH"},
    {1219, L"ERROR_SESSION_CREDENTIAL_CONFLICT"},
    {1223, L"ERROR_CANCELLED"},
    {1225, L"ERROR_CONNECTION_REFUSED"},
    {1231, L"ERROR_NETWORK_UNREACHABLE"},
    {1232, L"ERROR_HOST_UNREACHABLE"},
    {1235, L"ERROR_REQUEST_ABORTED"},
    {1236, L"ERROR_CONNECTION_ABORTED"},
    {1314, L"ERROR_PRIVILEGE_NOT_HELD"},
    {1326, L"ERROR_LOGON_FAILURE"},
    {1359, L"ERROR_INTERNAL_ERROR"},
    {1385, L"ERROR_LOGON_TYPE_NOT_GRANTED"},
    {1392, L"ERROR_FILE_CORRUPT"},
    {1400, L"ERROR_INVALID_WINDOW_HANDLE"},
    {1407, L"ERROR_CANNOT_FIND_WND_CLASS"},
    {1409, L"ERROR_HOTKEY_ALREADY_REGISTERED"},
    {1410, L"ERROR_CLASS_ALREADY_EXISTS"},
    {1411, L"ERROR_CLASS_DOES_NOT_EXIST"},
    {1418, L"ERROR_CLIPBOARD_NOT_OPEN"},
    {1450, L"ERROR_NO_SYSTEM_RESOURCES"},
    {1455, L"ERROR_COMMITMENT_LIMIT"},
    {1460, L"ERROR_TIMEOUT"},
    {1603, L"ERROR_INSTALL_FAILURE"},
    {1618, L"ERROR_INSTALL_ALREADY_RUNNING"},
    {1722, L"RPC_S_SERVER_UNAVAILABLE"},
    {1726, L"RPC_S_CALL_FAILED"},
    {1813, L"ERROR_RESOURCE_TYPE_NOT_FOUND"},
    {1814, L"ERROR_RESOURCE_NAME_NOT_FOUND"},
    {1816, L"ERROR_NOT_ENOUGH_QUOTA"},
    {1909, L"ERROR_ACCOUNT_LOCKED_OUT"},
    {3010, L"ERROR_SUCCESS_REBOOT_REQUIRED"},
    {10004, L"WSAEINTR"},
    {10013, L"WSAEACCES"},
    {10014, L"WSAEFAULT"},
    {10022, L"WSAEINVAL"},
    {10024, L"WSAEMFILE"},
    {10035, L"WSAEWOULDBLOCK"},
    {10036, L"WSAEINPROGRESS"},
    {10038, L"WSAENOTSOCK"},
    {10040, L"WSAEMSGSIZE"},
    {10048, L"WSAEADDRINUSE"},
    {10049, L"WSAEADDRNOTAVAIL"},
    {10050, L"WSAENETDOWN"},
    {10051, L"WSAENETUNREACH"},
    {10052, L"WSAENETRESET"},
    {10053, L"WSAECONNABORTED"},
    {10054, L"WSAECONNRESET"},
    {10055, L"WSAENOBUFS"},
    {10056, L"WSAEISCONN"},
    {10057, L"WSAENOTCONN"},
    {10058, L"WSAESHUTDOWN"},
    {10060, L"WSAETIMEDOUT"},
    {10061, L"WSAECONNREFUSED"},
    {10064, L"WSAEHOSTDOWN"},
    {10065, L"WSAEHOSTUNREACH"},
    {10093, L"WSANOTINITIALISED"},
    {11001, L"WSAHOST_NOT_FOUND"},
    {11002, L"WSATRY_AGAIN"},
    {11004, L"WSANO_DATA"},
    {14001, L"ERROR_SXS_CANT_GEN_ACTCTX"},
};

constexpr Name kHResult[] = {
    {0x80004001, L"E_NOTIMPL"},
    {0x80004002, L"E_NOINTERFACE"},
    {0x80004003, L"E_POINTER"},
    {0x80004004, L"E_ABORT"},
    {0x80004005, L"E_FAIL"},
    {0x8000FFFF, L"E_UNEXPECTED"},
    {0x80010001, L"RPC_E_CALL_REJECTED"},
    {0x80010105, L"RPC_E_SERVERFAULT"},
    {0x80010106, L"RPC_E_CHANGED_MODE"},
    {0x80010108, L"RPC_E_DISCONNECTED"},
    {0x8001010A, L"RPC_E_SERVERCALL_RETRYLATER"},
    {0x8001010E, L"RPC_E_WRONG_THREAD"},
    {0x80020003, L"DISP_E_MEMBERNOTFOUND"},
    {0x80020005, L"DISP_E_TYPEMISMATCH"},
    {0x80020006, L"DISP_E_UNKNOWNNAME"},
    {0x80020009, L"DISP_E_EXCEPTION"},
    {0x8002000E, L"DISP_E_BADPARAMCOUNT"},
    {0x80030002, L"STG_E_FILENOTFOUND"},
    {0x80030005, L"STG_E_ACCESSDENIED"},
    {0x80040154, L"REGDB_E_CLASSNOTREG"},
    {0x80040155, L"REGDB_E_IIDNOTREG"},
    {0x800401E3, L"MK_E_UNAVAILABLE"},
    {0x800401F0, L"CO_E_NOTINITIALIZED"},
    {0x800401F3, L"CO_E_CLASSSTRING"},
    {0x80070005, L"E_ACCESSDENIED"},
    {0x80070006, L"E_HANDLE"},
    {0x8007000E, L"E_OUTOFMEMORY"},
    {0x80070057, L"E_INVALIDARG"},
    {0x80080005, L"CO_E_SERVER_EXEC_FAILURE"},
    {0x80131500, L"COR_E_EXCEPTION"},
    {0x887A0001, L"DXGI_ERROR_INVALID_CALL"},
    {0x887A0002, L"DXGI_ERROR_NOT_FOUND"},
    {0x887A0004, L"DXGI_ERROR_UNSUPPORTED"},
    {0x887A0005, L"DXGI_ERROR_DEVICE_REMOVED"},
    {0x887A0006, L"DXGI_ERROR_DEVICE_HUNG"},
    {0x887A0007, L"DXGI_ERROR_DEVICE_RESET"},
    {0x8899000C, L"D2DERR_RECREATE_TARGET"},
};

constexpr Name kNtStatus[] = {
    {0x80000001, L"STATUS_GUARD_PAGE_VIOLATION"},
    {0x80000002, L"STATUS_DATATYPE_MISALIGNMENT"},
    {0x80000004, L"STATUS_SINGLE_STEP"},
    {0xC0000001, L"STATUS_UNSUCCESSFUL"},
    {0xC0000008, L"STATUS_INVALID_HANDLE"},
    {0xC000000D, L"STATUS_INVALID_PARAMETER"},
    {0xC0000017, L"STATUS_NO_MEMORY"},
    {0xC0000022, L"STATUS_ACCESS_DENIED"},
    {0xC0000034, L"STATUS_OBJECT_NAME_NOT_FOUND"},
    {0xC0000043, L"STATUS_SHARING_VIOLATION"},
    {0xC000009A, L"STATUS_INSUFFICIENT_RESOURCES"},
};

// What programs end with when something goes wrong, in plain words.
struct Crash {
    uint32_t code;
    const wchar_t* name;
    const wchar_t* en;
    const wchar_t* tr;
};
constexpr Crash kCrashes[] = {
    {0x40000015, L"STATUS_FATAL_APP_EXIT", L"The program called abort()", L"Program abort() çağırdı"},
    {0x80000003, L"STATUS_BREAKPOINT", L"A breakpoint or a failed assert without a debugger", L"Debugger yokken breakpoint ya da başarısız assert"},
    {0xC0000005, L"STATUS_ACCESS_VIOLATION", L"Access violation: a bad pointer was used",
     L"Erişim ihlali: geçersiz bir işaretçi kullanıldı"},
    {0xC0000006, L"STATUS_IN_PAGE_ERROR", L"A file in use could not be read (network drive or disk gone?)",
     L"Kullanılan bir dosya okunamadı (ağ sürücüsü ya da disk koptu mu?)"},
    {0xC000001D, L"STATUS_ILLEGAL_INSTRUCTION", L"An instruction this processor does not have (AVX build?)",
     L"İşlemcinin bilmediği bir komut (AVX ile mi derlendi?)"},
    {0xC0000025, L"STATUS_NONCONTINUABLE_EXCEPTION", L"An exception that cannot be continued", L"Devam edilemeyen bir istisna"},
    {0xC000007B, L"STATUS_INVALID_IMAGE_FORMAT", L"A DLL is for another architecture (32 / 64 bit)", L"Bir DLL başka mimari için (32 / 64 bit)"},
    {0xC000008C, L"STATUS_ARRAY_BOUNDS_EXCEEDED", L"Array index out of bounds", L"Dizi sınırı aşıldı"},
    {0xC000008E, L"STATUS_FLOAT_DIVIDE_BY_ZERO", L"Floating point division by zero", L"Kayan noktalı sayıda sıfıra bölme"},
    {0xC0000090, L"STATUS_FLOAT_INVALID_OPERATION", L"Invalid floating point operation", L"Geçersiz kayan nokta işlemi"},
    {0xC0000094, L"STATUS_INTEGER_DIVIDE_BY_ZERO", L"Integer division by zero", L"Tam sayıda sıfıra bölme"},
    {0xC0000096, L"STATUS_PRIVILEGED_INSTRUCTION", L"An instruction a program may not run", L"Programın çalıştıramayacağı bir komut"},
    {0xC00000FD, L"STATUS_STACK_OVERFLOW", L"Stack overflow: endless recursion or a large local array",
     L"Yığın taşması: sonsuz özyineleme ya da büyük yerel dizi"},
    {0xC0000135, L"STATUS_DLL_NOT_FOUND", L"A DLL it needs is missing (PATH, or beside the exe)", L"Gereken bir DLL yok (PATH'te ya da exe'nin yanında)"},
    {0xC0000138, L"STATUS_ORDINAL_NOT_FOUND", L"A DLL is another version than the one it was built with", L"Bir DLL derlenirken kullanılandan farklı sürümde"},
    {0xC0000139, L"STATUS_ENTRYPOINT_NOT_FOUND", L"A DLL is another version: a function is missing in it",
     L"Bir DLL farklı sürümde: içinde aranan fonksiyon yok"},
    {0xC000013A, L"STATUS_CONTROL_C_EXIT", L"Stopped with Ctrl+C, or its console was closed", L"Ctrl+C ile durduruldu ya da konsolu kapatıldı"},
    {0xC0000142, L"STATUS_DLL_INIT_FAILED", L"A DLL could not be initialised", L"Bir DLL başlatılamadı"},
    {0xC0000194, L"STATUS_POSSIBLE_DEADLOCK", L"Possible deadlock", L"Olası kilitlenme (deadlock)"},
    {0xC0000374, L"STATUS_HEAP_CORRUPTION", L"Heap corruption: written past a block, or a double free", L"Heap bozulması: blok dışına yazma ya da çift free"},
    {0xC0000409, L"STATUS_STACK_BUFFER_OVERRUN", L"Ended itself: abort(), std::terminate or a buffer overrun", L"Kendini sonlandırdı: abort(), std::terminate ya da tampon taşması"},
    {0xC0000417, L"STATUS_INVALID_CRUNTIME_PARAMETER", L"A C library function got an invalid argument", L"Bir C kütüphane fonksiyonuna geçersiz argüman verildi"},
    {0xC0000420, L"STATUS_ASSERTION_FAILURE", L"Assertion failure", L"Assert başarısız oldu"},
    {0xC000041D, L"STATUS_FATAL_USER_CALLBACK_EXCEPTION", L"An exception inside a window procedure or callback", L"Pencere yordamında ya da geri çağrıda istisna"},
    {0xC0000602, L"STATUS_FAIL_FAST_EXCEPTION", L"Ended itself (fail fast)", L"Kendini sonlandırdı (fail fast)"},
    {0xC0150002, L"STATUS_SXS_CANT_GEN_ACTCTX", L"The Visual C++ runtime or a manifest it needs is missing", L"Gereken Visual C++ çalışma zamanı ya da manifest eksik"},
    {0xC06D007E, L"", L"A delay-loaded DLL was not found", L"Geç yüklenen (delay load) bir DLL bulunamadı"},
    {0xC06D007F, L"", L"A function was not found in a delay-loaded DLL", L"Geç yüklenen (delay load) bir DLL'de fonksiyon bulunamadı"},
    {0xE0434352, L"", L"An unhandled .NET exception", L"Yakalanmamış bir .NET istisnası"},
    {0xE06D7363, L"", L"An unhandled C++ exception", L"Yakalanmamış bir C++ istisnası"},
};

// errno of the C library, as in Microsoft's <errno.h>.
struct Errno {
    uint32_t code;
    const wchar_t* name;
    const wchar_t* en;
    const wchar_t* tr;
};
constexpr Errno kErrno[] = {
    {1, L"EPERM", L"Operation not permitted", L"İşleme izin yok"},
    {2, L"ENOENT", L"No such file or directory", L"Böyle bir dosya ya da klasör yok"},
    {4, L"EINTR", L"Interrupted function call", L"Çağrı kesildi"},
    {5, L"EIO", L"Input / output error", L"Giriş / çıkış hatası"},
    {7, L"E2BIG", L"Argument list too long", L"Argüman listesi çok uzun"},
    {8, L"ENOEXEC", L"Exec format error", L"Çalıştırılabilir biçim hatası"},
    {9, L"EBADF", L"Bad file descriptor", L"Geçersiz dosya tanıtıcısı"},
    {10, L"ECHILD", L"No child processes", L"Alt süreç yok"},
    {11, L"EAGAIN", L"Resource temporarily unavailable", L"Kaynak şu an kullanılamıyor"},
    {12, L"ENOMEM", L"Not enough memory", L"Yeterli bellek yok"},
    {13, L"EACCES", L"Permission denied", L"Erişim izni yok"},
    {14, L"EFAULT", L"Bad address", L"Geçersiz adres"},
    {16, L"EBUSY", L"Device or resource busy", L"Aygıt ya da kaynak meşgul"},
    {17, L"EEXIST", L"File exists", L"Dosya zaten var"},
    {18, L"EXDEV", L"Link to another device", L"Başka bir aygıta bağlantı"},
    {19, L"ENODEV", L"No such device", L"Böyle bir aygıt yok"},
    {20, L"ENOTDIR", L"Not a directory", L"Klasör değil"},
    {21, L"EISDIR", L"Is a directory", L"Bu bir klasör"},
    {22, L"EINVAL", L"Invalid argument", L"Geçersiz argüman"},
    {23, L"ENFILE", L"Too many open files in the system", L"Sistemde çok fazla açık dosya"},
    {24, L"EMFILE", L"Too many open files", L"Çok fazla açık dosya"},
    {27, L"EFBIG", L"File too large", L"Dosya çok büyük"},
    {28, L"ENOSPC", L"No space left on device", L"Diskte yer kalmadı"},
    {29, L"ESPIPE", L"Invalid seek", L"Geçersiz konumlama"},
    {30, L"EROFS", L"Read-only file system", L"Salt okunur dosya sistemi"},
    {32, L"EPIPE", L"Broken pipe", L"Kopmuş boru (pipe)"},
    {33, L"EDOM", L"Argument out of the function's domain", L"Argüman fonksiyonun tanım kümesi dışında"},
    {34, L"ERANGE", L"Result too large", L"Sonuç aralık dışında"},
    {36, L"EDEADLK", L"Deadlock avoided", L"Kilitlenme önlendi"},
    {38, L"ENAMETOOLONG", L"File name too long", L"Dosya adı çok uzun"},
    {40, L"ENOSYS", L"Function not implemented", L"Fonksiyon desteklenmiyor"},
    {41, L"ENOTEMPTY", L"Directory not empty", L"Klasör boş değil"},
    {42, L"EILSEQ", L"Illegal byte sequence", L"Geçersiz bayt dizisi"},
};

template <typename T, size_t N>
const T* find(const T (&table)[N], uint32_t code) {
    const auto it = std::find_if(std::begin(table), std::end(table), [&](const T& t) { return t.code == code; });
    return it == std::end(table) ? nullptr : &*it;
}

int hex_digit(wchar_t c) {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return c - L'a' + 10;
    if (c >= L'A' && c <= L'F') return c - L'A' + 10;
    return -1;
}

// "0x80004005L", "5UL"
std::wstring_view without_suffix(std::wstring_view s) {
    while (s.size() > 1 && ((s.back() | 0x20) == L'l' || (s.back() | 0x20) == L'u')) s.remove_suffix(1);
    return s;
}

std::optional<uint32_t> parse_hex(std::wstring_view digits) {
    // A 64-bit variable shows a sign: 0xFFFFFFFF80070005.
    if (digits.size() == 16 && fold(digits.substr(0, 8)) == L"ffffffff") digits.remove_prefix(8);
    if (digits.empty() || digits.size() > 8) return std::nullopt;
    uint32_t v = 0;
    for (const wchar_t c : digits) {
        const int d = hex_digit(c);
        if (d < 0) return std::nullopt;
        v = v << 4 | static_cast<uint32_t>(d);
    }
    return v;
}

bool is_failure(uint32_t code) {  // HRESULT and NTSTATUS errors, and the exceptions of the C++ and .NET runtimes
    return code >> 28 == 0x8 || code >> 28 == 0xC || code >> 28 == 0xE;
}

}  // namespace

std::optional<uint32_t> parse_error_code(std::wstring_view text) {
    const std::wstring_view s = without_suffix(trim(text));
    if (s.empty()) return std::nullopt;
    if (s.size() > 2 && s[0] == L'0' && (s[1] | 0x20) == L'x') return parse_hex(s.substr(2));
    const bool negative = s[0] == L'-' || s[0] == L'\u2212';
    const std::wstring_view digits = negative ? s.substr(1) : s;
    if (digits.empty()) return std::nullopt;
    if (std::all_of(digits.begin(), digits.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) {
        if (!negative && digits.size() == 8 && digits[0] == L'8') return parse_hex(digits);  // "80070005"
        if (digits.size() > 10) return std::nullopt;
        uint64_t v = 0;
        for (const wchar_t c : digits) v = v * 10 + static_cast<uint64_t>(c - L'0');
        if (v > (negative ? 0x80000000ull : 0xFFFFFFFFull)) return std::nullopt;
        return static_cast<uint32_t>(negative ? 0 - v : v);
    }
    // Hexadecimal without 0x only with all its digits: "c0000005".
    if (negative || digits.size() != 8) return std::nullopt;
    const auto v = parse_hex(digits);
    return v && is_failure(*v) ? v : std::nullopt;
}

bool looks_like_error_code(std::wstring_view text) {
    const std::wstring_view s = without_suffix(trim(text));
    const auto code = parse_error_code(s);
    if (!code || !is_failure(*code)) return false;
    return s[0] == L'-' || s[0] == L'\u2212' || s.size() == 10 || s.size() == 18 || (s.size() == 8 && fold_char(s[0]) == L'c');
}

std::vector<ErrorMeaning> error_meanings(uint32_t code) {
    using Kind = ErrorMeaning::Kind;
    std::vector<ErrorMeaning> out;
    if (const Crash* c = find(kCrashes, code)) {
        out.push_back({Kind::NtStatus, code, c->name, loc(c->en, c->tr)});
        return out;
    }
    if (const Name* n = find(kNtStatus, code)) {
        out.push_back({Kind::NtStatus, code, n->name, {}});
        return out;
    }
    if (code < 0x10000) {
        const Name* n = find(kWin32, code);
        out.push_back({Kind::Win32, code, n ? n->name : L"", {}});
        if (const Errno* e = find(kErrno, code)) out.push_back({Kind::Errno, code, e->name, loc(e->en, e->tr)});
        return out;
    }
    if (code >> 28 == 0xC) {
        out.push_back({Kind::NtStatus, code, L"", {}});
        return out;
    }
    const Name* n = find(kHResult, code);
    std::wstring name = n ? n->name : L"";
    if (!n && code >> 16 == 0x8007)  // a Win32 error as an HRESULT
        if (const Name* w = find(kWin32, code & 0xFFFF)) name = w->name;
    out.push_back({Kind::HResult, code, std::move(name), {}});
    return out;
}

const wchar_t* error_kind_name(ErrorMeaning::Kind kind) {
    switch (kind) {
        case ErrorMeaning::Kind::HResult: return L"HRESULT";
        case ErrorMeaning::Kind::NtStatus: return L"NTSTATUS";
        case ErrorMeaning::Kind::Errno: return L"errno";
        default: return L"Win32";
    }
}

std::wstring exit_code_hint(uint32_t code) {
    const Crash* c = find(kCrashes, code);
    if (!c) return {};
    std::wstring hint = loc(c->en, c->tr);
    if (*c->name) hint += std::wstring(L"  ·  ") + c->name;
    return hint;
}

}  // namespace kamil
