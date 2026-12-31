#include "platform/environment.h"

#include "platform/win.h"

#include <userenv.h>

#include <mutex>
#include <optional>

#include "core/log.h"
#include "core/path_input.h"
#include "core/search.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr wchar_t kUserKey[] = L"Environment";
constexpr wchar_t kComputerKey[] = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";

// A text value with its variables as they are written ("%USERPROFILE%\bin").
std::wstring read_value(HKEY root, const wchar_t* path, DWORD* type = nullptr) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS) return {};
    std::wstring value;
    DWORD kind = 0, size = 0;
    if (RegQueryValueExW(key, L"Path", nullptr, &kind, nullptr, &size) == ERROR_SUCCESS && (kind == REG_SZ || kind == REG_EXPAND_SZ)) {
        value.resize(size / sizeof(wchar_t));
        if (RegQueryValueExW(key, L"Path", nullptr, &kind, reinterpret_cast<BYTE*>(value.data()), &size) != ERROR_SUCCESS) value.clear();
        while (!value.empty() && !value.back()) value.pop_back();
        if (type) *type = kind;
    }
    RegCloseKey(key);
    return value;
}

std::wstring expand(const std::wstring& text) {
    const DWORD n = ExpandEnvironmentStringsW(text.c_str(), nullptr, 0);
    std::wstring out(n, L'\0');
    if (!n || !ExpandEnvironmentStringsW(text.c_str(), out.data(), n)) return text;
    out.resize(wcsnlen(out.c_str(), n));
    return out;
}

Environment read_block(const wchar_t* block) {
    Environment out;
    for (const wchar_t* s = block; s && *s; s += std::wcslen(s) + 1) {
        const wchar_t* equals = std::wcschr(s + 1, L'=');  // "=C:=C:\x" is one of cmd's own
        if (*s == L'=' || !equals) continue;
        std::wstring name(s, equals);
        CharUpperBuffW(name.data(), static_cast<DWORD>(name.size()));
        out[std::move(name)] = equals + 1;
    }
    return out;
}

}  // namespace

std::vector<PathFolder> read_path_folders() {
    std::vector<PathFolder> out;
    for (const bool user : {false, true}) {
        const std::wstring value = user ? read_value(HKEY_CURRENT_USER, kUserKey) : read_value(HKEY_LOCAL_MACHINE, kComputerKey);
        for (std::wstring& entry : path_entries(value)) {
            PathFolder f;
            f.user = user;
            f.folder = path_entry_folder(expand(entry));
            f.entry = std::move(entry);
            const wchar_t root[] = {f.folder.empty() ? L'C' : f.folder[0], L':', L'\\', 0};
            if (!is_unc_path(f.folder) && GetDriveTypeW(root) != DRIVE_REMOTE) {
                const DWORD attributes = GetFileAttributesW(f.folder.c_str());
                f.exists = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
            }
            out.push_back(std::move(f));
        }
    }
    return out;
}

std::wstring read_user_path() { return read_value(HKEY_CURRENT_USER, kUserKey); }

std::wstring user_path_without(const std::wstring& value, const std::wstring& folder) {
    std::vector<size_t> places;
    const std::vector<std::wstring> entries = path_entries(value);
    for (size_t i = 0; i < entries.size(); ++i)
        if (normalize_folder(path_entry_folder(expand(entries[i]))) == normalize_folder(folder)) places.push_back(i);
    return path_without(value, places);
}

std::wstring write_user_path(const std::wstring& expected, const std::wstring& value) {
    DWORD type = REG_EXPAND_SZ;
    if (read_value(HKEY_CURRENT_USER, kUserKey, &type) != expected) return win32_error_message(ERROR_RETRY);
    HKEY key = nullptr;
    LSTATUS r = RegCreateKeyExW(HKEY_CURRENT_USER, kUserKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (r == ERROR_SUCCESS) {
        r = RegSetValueExW(key, L"Path", 0, type, reinterpret_cast<const BYTE*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
    if (r != ERROR_SUCCESS) return win32_error_message(static_cast<DWORD>(r));
    // Explorer takes it over: what is started from the Start menu now has it, and so does Kamil. A program that hangs is
    // not waited for.
    DWORD_PTR answer = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 500, &answer);
    return {};
}

Environment current_environment() {
    Environment out;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token)) return out;
    void* block = nullptr;
    if (CreateEnvironmentBlock(&block, token, FALSE)) {
        out = read_block(static_cast<const wchar_t*>(block));
        DestroyEnvironmentBlock(block);
    }
    CloseHandle(token);
    return out;
}

void follow_environment() {
    static std::mutex mutex;
    static std::optional<Environment> last;
    std::lock_guard lock(mutex);
    Environment now = current_environment();
    if (now.empty()) return;
    if (last) {
        wchar_t* block = GetEnvironmentStringsW();
        const Environment own = read_block(block);
        FreeEnvironmentStringsW(block);
        for (const auto& [name, value] : environment_changes(*last, now, own)) {
            SetEnvironmentVariableW(name.c_str(), value ? value->c_str() : nullptr);
            log_line(L"[env] " + name + (value ? L" changed" : L" is gone"));
        }
    }
    last = std::move(now);
}

}  // namespace kamil
