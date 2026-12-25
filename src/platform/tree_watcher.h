#pragma once

// Watches whole folder trees (ReadDirectoryChangesW, recursive) and posts the names of added and
// removed entries to a window as WM_KAMIL_FS_CHANGES (lParam: std::vector<FsChange>*). Used to
// keep the file index current without rescanning.

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/file_index.h"
#include "platform/win.h"

namespace kamil {

struct FsChange {
    enum class Type { Added, Removed, Overflow };  // Overflow: changes were lost, rescan
    Type type = Type::Added;
    std::wstring path;  // absolute
};

class TreeWatcher {
public:
    ~TreeWatcher() { stop(); }
    // One thread for each root, which also opens it: a network folder that does not answer holds up neither
    // the window, nor quitting, nor the other roots. A missing one is tried again every minute. What a folder does
    // not report (WatchedFolder::reports) is dropped by its thread.
    void start(const std::vector<WatchedFolder>& roots, HWND target);
    void stop();                // does not wait for the threads; nothing is posted from here on
    size_t watched() const { return shared_ ? shared_->watched.load() : 0; }  // roots watched at the moment

private:
    struct Shared {  // lives as long as the last thread
        HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::atomic<size_t> watched{0};
        ~Shared() {
            if (stop) CloseHandle(stop);
        }
    };
    static void run(Shared& shared, const std::wstring& path, const WatchedFolder& folder, HWND target);
    static void watch(Shared& shared, const std::wstring& path, const WatchedFolder& folder, HANDLE dir, HWND target);
    std::shared_ptr<Shared> shared_;
};

}  // namespace kamil
