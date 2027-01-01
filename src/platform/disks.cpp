#include "platform/disks.h"

#include "platform/win.h"

namespace kamil {

std::vector<std::wstring> fixed_drives() {
    std::vector<std::wstring> out;
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drives >> i & 1)) continue;
        const wchar_t root[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        if (GetDriveTypeW(root) == DRIVE_FIXED) out.emplace_back(root);
    }
    return out;
}

void list_folder(const std::wstring& dir, const std::function<void(const FolderEntry&)>& entry) {
    // "\\?\": also what lies deeper than MAX_PATH.
    std::wstring pattern = dir.starts_with(L"\\\\") ? dir : L"\\\\?\\" + dir;
    if (pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';
    WIN32_FIND_DATAW fd;
    const HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring_view name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        constexpr DWORD kOwn = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
        if ((fd.dwFileAttributes & kOwn) == kOwn) continue;
        const bool is_dir = fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        // Of the reparse points only those that stand for another place: files in OneDrive are ones, too.
        const bool link = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(fd.dwReserved0);
        entry({name, is_dir, link, is_dir ? 0 : static_cast<uint64_t>(fd.nFileSizeHigh) << 32 | fd.nFileSizeLow});
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}

TextSource disk_text_source() {
    return {list_folder, [](const std::wstring& path, uint64_t max_bytes, std::string& bytes) {
                const std::wstring long_path = path.starts_with(L"\\\\") ? path : L"\\\\?\\" + path;
                const HANDLE h = CreateFileW(long_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
                if (h == INVALID_HANDLE_VALUE) return TextSource::Read::Failed;
                LARGE_INTEGER size{};
                auto result = TextSource::Read::Failed;
                if (GetFileSizeEx(h, &size)) {
                    if (static_cast<uint64_t>(size.QuadPart) > max_bytes) {
                        result = TextSource::Read::Large;
                    } else {
                        bytes.resize(static_cast<size_t>(size.QuadPart));
                        DWORD got = 0;
                        if (bytes.empty() || ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &got, nullptr)) {
                            bytes.resize(got);
                            result = TextSource::Read::Ok;
                        }
                    }
                }
                CloseHandle(h);
                return result;
            }};
}

}  // namespace kamil
