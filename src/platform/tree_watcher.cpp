#include "platform/tree_watcher.h"

#include <thread>

namespace kamil {

namespace {

constexpr DWORD kRetryMs = 60'000;

bool stopped(HANDLE stop, DWORD wait_ms = 0) { return WaitForSingleObject(stop, wait_ms) != WAIT_TIMEOUT; }

// The changes in a buffer filled by ReadDirectoryChangesW.
std::vector<FsChange> read_changes(const std::wstring& root, const WatchedFolder& folder, const std::vector<DWORD>& buffer) {
    std::vector<FsChange> out;
    const auto* base = reinterpret_cast<const BYTE*>(buffer.data());
    for (DWORD offset = 0;;) {
        const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(base + offset);
        const std::wstring_view name(info->FileName, info->FileNameLength / sizeof(wchar_t));
        if (folder.reports(name)) {
            std::wstring path = root + (root.back() == L'\\' ? L"" : L"\\") + std::wstring(name);
            switch (info->Action) {
                case FILE_ACTION_ADDED:
                case FILE_ACTION_RENAMED_NEW_NAME: out.push_back({FsChange::Type::Added, std::move(path)}); break;
                case FILE_ACTION_REMOVED:
                case FILE_ACTION_RENAMED_OLD_NAME: out.push_back({FsChange::Type::Removed, std::move(path)}); break;
                default: break;
            }
        }
        if (!info->NextEntryOffset) return out;
        offset += info->NextEntryOffset;
    }
}

}  // namespace

void TreeWatcher::start(const std::vector<WatchedFolder>& roots, HWND target) {
    stop();
    shared_ = std::make_shared<Shared>();
    for (const auto& root : roots) {
        std::wstring path = root.path.wstring();
        while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
        if (!path.empty()) std::thread([shared = shared_, path = std::move(path), root, target] { run(*shared, path, root, target); }).detach();
    }
}

void TreeWatcher::stop() {
    if (shared_) SetEvent(shared_->stop);
    shared_.reset();
}

void TreeWatcher::run(Shared& shared, const std::wstring& path, const WatchedFolder& folder, HWND target) {
    for (bool first = true; !stopped(shared.stop); first = false) {
        const HANDLE dir = CreateFileW(path.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (dir != INVALID_HANDLE_VALUE) {
            // It was not there when the folders were scanned: a drive that was connected later.
            if (!first && !stopped(shared.stop)) post_owned(target, WM_KAMIL_FS_CHANGES, new std::vector<FsChange>{{FsChange::Type::Overflow, path}});
            watch(shared, path, folder, dir, target);
            CloseHandle(dir);
        }
        if (stopped(shared.stop, kRetryMs)) return;
    }
}

void TreeWatcher::watch(Shared& shared, const std::wstring& path, const WatchedFolder& folder, HANDLE dir, HWND target) {
    // DWORD aligned, as required. 64 KB is the limit for network folders; on a local disk there may be more, so that
    // a program unpacking thousands of files does not outrun this thread.
    const bool local = path.size() > 2 && path[1] == L':' && GetDriveTypeW(path.substr(0, 3).c_str()) == DRIVE_FIXED;
    std::vector<DWORD> buffer((local ? 64 : 16) * 1024);
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return;
    bool counted = false;
    while (true) {
        ResetEvent(ov.hEvent);
        if (!ReadDirectoryChangesW(dir, buffer.data(), static_cast<DWORD>(buffer.size() * sizeof(DWORD)), TRUE,
                                   FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME, nullptr, &ov, nullptr))
            break;  // the folder went away
        if (!counted) ++shared.watched;
        counted = true;
        const HANDLE handles[] = {shared.stop, ov.hEvent};
        DWORD bytes = 0;
        if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) {
            CancelIoEx(dir, &ov);
            GetOverlappedResult(dir, &ov, &bytes, TRUE);  // the buffer is in use until then
            break;
        }
        std::vector<FsChange> changes;
        // Nothing to read or an error: too much happened at once, the changes were lost.
        if (!GetOverlappedResult(dir, &ov, &bytes, FALSE) || bytes == 0) changes.push_back({FsChange::Type::Overflow, path});
        else changes = read_changes(path, folder, buffer);
        if (!changes.empty() && !stopped(shared.stop)) post_owned(target, WM_KAMIL_FS_CHANGES, new std::vector<FsChange>(std::move(changes)));
    }
    if (counted) --shared.watched;
    CloseHandle(ov.hEvent);
}

}  // namespace kamil
