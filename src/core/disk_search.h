#pragma once

// "Search all disks": looks for a name everywhere while the user waits for it. For the files that no search folder covers;
// nothing is indexed, watched or kept. The folders are listed by a function of the caller.

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace kamil {

struct DiskSearchRequest {
    std::wstring query;
    // Walked level by level, all of them at the same time: what people put somewhere is found before what programs bury
    // deep down. One may lie in another.
    std::vector<std::wstring> roots = {};
    std::vector<std::wstring> later = {};  // folders in them that come after everything else (Windows, Program Files, AppData)
    std::vector<std::wstring> later_names = {};  // ... and folders of these names anywhere, folded globs (node_modules)
    size_t limit = 1000;                   // hits; more than that, and the query is too short
    size_t threads = 4;
};

struct DiskHit {
    std::wstring path;
    bool is_dir = false;
    int score = 0;
};

struct DiskProgress {
    size_t seen = 0;    // files and folders looked at so far
    bool done = false;  // nothing more comes
    bool full = false;  // because the limit was reached
};

struct FolderEntry {
    std::wstring_view name;
    bool is_dir = false;
    bool link = false;  // a symbolic link or junction: listed, but not entered (its target is somewhere else on the disk)
    uint64_t size = 0;  // of a file, in bytes
};
using ListFolder = std::function<void(const std::wstring& dir, const std::function<void(const FolderEntry&)>& entry)>;

// Each word must be in the name in one piece or in pieces of at least three letters ("sensorconfig": sensor_config.h); of
// several words some may be in the folders above, as in the file index. What is in a .git folder is no one's file: it is not
// entered. `report` is called by the calling thread about ten times a second with what is new, best first,
// and a last time when it is done. Returns early, without that, once `cancel` is true.
void search_disks(const DiskSearchRequest& request, const ListFolder& list, const std::atomic<bool>& cancel,
                  const std::function<void(std::vector<DiskHit>&& hits, const DiskProgress& progress)>& report);

}  // namespace kamil
