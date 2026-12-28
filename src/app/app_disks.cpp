// "Search all disks": for a file that none of the searched folders has. It runs only while the launcher shows its results;
// nothing is indexed or watched for it.

#include <algorithm>
#include <thread>

#include "app/app.h"
#include "core/fuzzy.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/path_input.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "platform/disks.h"

namespace kamil {

namespace {

constexpr size_t kDiskRowsShown = 500;
constexpr UINT kAutoStartMs = 600;           // with the type filter on Files or Folders and nothing found
constexpr ULONGLONG kRefreshMs = 400;        // while nothing new is found only the counter changes
constexpr const wchar_t* kDiskSearchKey = L"disk:search";

// "1234567" -> "1.234.567" (Turkish) / "1,234,567"
std::wstring grouped(size_t n) {
    std::wstring s = std::to_wstring(n);
    for (size_t at = s.size(); at > 3;) s.insert(at -= 3, 1, language() == Lang::Tr ? L'.' : L',');
    return s;
}

}  // namespace

bool App::is_disk_row(const Item& item) { return item.key.rfind(L"disk:", 0) == 0; }

void App::start_disk_search() {
    stop_disk_search();
    disk_.emplace();
    disk_->query = trim(std::wstring_view(launcher_.query()));
    disk_->cancel = std::make_shared<std::atomic<bool>>(false);

    DiskSearchRequest request;
    request.query = disk_->query;
    if (const std::wstring home = home_dir(); is_absolute_path(home) && !may_block(home)) {
        request.roots.push_back(home);
        request.later.push_back(home + L"\\AppData");
    }
    for (const std::wstring& drive : fixed_drives()) {
        request.roots.push_back(drive);
        for (const wchar_t* name : {L"ProgramData", L"Program Files", L"Program Files (x86)", L"Windows", L"Windows.old"}) request.later.push_back(drive + name);
    }
    // What the index leaves out (node_modules, caches in hidden folders) may be meant, but rarely is.
    for (const auto& g : store_.current()->get_list(keys::kExcludeDirs)) request.later_names.push_back(fold(widen(g)));
    request.later_names.push_back(L".*");
    log_line("[disks] search in " + std::to_string(request.roots.size()) + " places");
    // Detached: a disk that wakes up slowly holds up neither the window nor quitting.
    std::thread([request = std::move(request), cancel = disk_->cancel, target = hwnd_] {
        search_disks(request, list_folder, *cancel, [&](std::vector<DiskHit>&& hits, const DiskProgress& progress) {
            post_owned(target, WM_KAMIL_DISK_HITS, new DiskBatch{cancel, std::move(hits), progress});
        });
    }).detach();
    run_query(launcher_.query(), true);  // started from the last row: that is where its results will be
}

void App::stop_disk_search() {
    if (disk_) *disk_->cancel = true;
    disk_.reset();
}

void App::on_disk_hits(std::unique_ptr<DiskBatch> batch) {
    if (!disk_ || disk_->cancel != batch->search) return;  // of a search that was given up
    if (!launcher_.visible()) {
        stop_disk_search();
        return;
    }
    const bool news = !batch->hits.empty() || batch->progress.done;
    disk_->hits.insert(disk_->hits.end(), std::make_move_iterator(batch->hits.begin()), std::make_move_iterator(batch->hits.end()));
    disk_->progress = batch->progress;
    if (batch->progress.done)
        log_line("[disks] " + std::to_string(disk_->hits.size()) + (batch->progress.full ? "+" : "") + " hits in " + std::to_string(batch->progress.seen) +
                 " files and folders");
    const ULONGLONG now = GetTickCount64();
    if (launcher_.in_action_panel() || (!news && now - disk_->shown_at < kRefreshMs)) return;
    disk_->shown_at = now;
    run_query(launcher_.query(), true);
}

// The rows after the results: what the search over all disks found so far, or the offer to start it. `sections` gets
// their heading.
void App::add_disk_hits(const std::wstring& query, TypeFilter filter, bool only_notes, std::vector<Hit>& hits, std::vector<ListSection>& sections) {
    const bool all = filter == TypeFilter::All;
    disk_items_.clear();
    KillTimer(hwnd_, kTimerDiskSearch);
    if (disk_ && disk_->query != query) stop_disk_search();
    auto add_row = [&](const wchar_t* key, std::wstring title, std::wstring subtitle) {
        Item it;
        it.kind = ItemKind::Command;
        it.key = key;
        it.target = key;
        it.title = std::move(title);
        it.subtitle = std::move(subtitle);
        it.completion = query;  // Tab: nothing to complete
        it.glyph = 0xE721;      // MDL2 Search
        it.prepare();
        disk_items_.push_back(std::move(it));
        hits.push_back(Hit{&disk_items_.back(), 0, {}});
    };
    if (!disk_) {
        // Offered where a file is missed: at the end of the files, and when nothing at all was found.
        if (query.size() < 2 || (all && !hits.empty() && !only_notes)) return;  // a note that speaks of the file is not the file
        if (!all && hits.empty() && query.size() >= 3 && file_index_) SetTimer(hwnd_, kTimerDiskSearch, kAutoStartMs, nullptr);
        disk_items_.reserve(1);
        const bool none = hits.empty() || only_notes;
        add_row(kDiskSearchKey, loc(L"Search all disks", L"Bütün disklerde ara"),
                none ? loc(L"Not found in your folders and programs", L"Klasörlerinde ve programlarda bulunamadı")
                     : loc(L"If it is none of these", L"Aradığın bunlardan biri değilse"));
        return;
    }
    const size_t first = hits.size();
    disk_items_.reserve(std::min(disk_->hits.size(), kDiskRowsShown) + 1);  // hits point into it
    const FuzzyMatcher matcher(query);
    size_t found = 0;
    for (const DiskHit& h : disk_->hits) {
        if (!all && h.is_dir != (filter == TypeFilter::Folder)) continue;
        const bool listed = std::any_of(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(first), [&](const Hit& other) { return other.item->path == h.path; });
        if (listed || ++found > kDiskRowsShown) continue;
        disk_items_.push_back(make_file_item(h.path, h.is_dir, false));
        Hit hit{&disk_items_.back(), h.score, {}};
        matcher.highlight(hit.item->title, hit.item->title_folded, &hit.positions);
        hits.push_back(std::move(hit));
    }
    const DiskProgress& p = disk_->progress;
    if (found) {
        const std::wstring number = grouped(found) + (p.full ? L"+" : L"");
        sections.push_back({first, loc(L"All disks", L"Bütün diskler"), p.done ? number : fmt(loc(L"searching…  {}", L"aranıyor…  {}"), number)});
        return;
    }
    const std::wstring seen = fmt(loc(L"{} files and folders looked at", L"{} dosya ve klasöre bakıldı"), grouped(p.seen));
    add_row(L"disk:status", !p.done ? loc(L"Searching all disks…", L"Bütün disklerde aranıyor…")
                            : first ? loc(L"Nothing more on the disks", L"Disklerde başka sonuç yok")
                                    : loc(L"Not on any disk either", L"Disklerde de yok"), seen);
}

// Files that were opened before but are in none of the searched folders ("Search all disks" found them): from then on
// they are found at once. Only those that are known to exist (check_frequent_files).
std::vector<std::pair<std::wstring, bool>> App::used_files_elsewhere(const std::vector<std::wstring>& keys) const {
    std::vector<std::pair<std::wstring, bool>> out;
    for (const auto& key : keys) {
        if (key.rfind(L"file:", 0) != 0) continue;
        const std::wstring path = key.substr(5);
        if (file_index_ && file_index_->lookup(path)) continue;
        if (const auto state = file_states_.find(path); state != file_states_.end() && state->second.exists) out.emplace_back(path, state->second.is_dir);
    }
    return out;
}

}  // namespace kamil
