// Files and folders under search.folders: background indexing, merging file hits into the
// result list, running scripts (Enter) and editing them (Alt+E).

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <unordered_set>

#include "app/action_item.h"
#include "app/app.h"

#include <shlobj.h>  // after app.h, which brings windows.h

#include "core/i18n.h"
#include "core/log.h"
#include "core/settings_schema.h"
#include "core/settings_writer.h"
#include "core/text.h"
#include "platform/process.h"
#include "providers/path_programs.h"

namespace kamil {

namespace {

constexpr wchar_t kGlyphOpenWith = 0xE7AC;  // "OpenWith"
constexpr wchar_t kGlyphFind = 0xE721;      // "Search"
constexpr int kProjectFilesBonus = -15;     // source files come just behind equally good apps, commands and documents
constexpr int kHomeBonus = -25;             // the rest of the user's folder: behind the folders and projects that were named
constexpr size_t kHomeDepth = 8;
constexpr UINT kSaveIndexMs = 5 * 60'000;   // after the last change: the saved index is only for a quick start
constexpr size_t kUsedFiles = 500;          // of what is used most: files that are found whatever else has their name
constexpr size_t kFilesShown = 500;         // with the type filter on Files: whoever looks for one file may scroll
constexpr int kSameName = 5;                // of each name that come first among all types ("main.cpp", "test") ...
constexpr int kRepeatPenalty = 60;          // ... before the others get their turn

std::wstring lower_ext(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return ext;
}

bool is_folder(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

// A console program that ends by itself: started on its own, its window would be gone before anyone can read it. Not the
// shells and interpreters, which wait for input.
bool closes_its_console(const std::wstring& exe) {
    static constexpr std::wstring_view kWait[] = {L"cmd.exe", L"powershell.exe", L"pwsh.exe", L"wsl.exe", L"bash.exe", L"python.exe", L"py.exe", L"node.exe"};
    const std::wstring name = fold(last_path_part(exe));
    if (std::find(std::begin(kWait), std::end(kWait), name) != std::end(kWait)) return false;
    // "PE" in the low word and no Windows version in the high one: a console program.
    const DWORD_PTR type = SHGetFileInfoW(exe.c_str(), 0, nullptr, 0, SHGFI_EXETYPE);
    return LOWORD(type) == IMAGE_NT_SIGNATURE && HIWORD(type) == 0;
}

bool own_icon(const std::wstring& ext) {
    // Files whose icon is specific to the file itself, not to its type.
    return ext == L".exe" || ext == L".lnk" || ext == L".ico" || ext == L".url" || ext == L".appref-ms";
}

}  // namespace

std::wstring expand_env(const std::wstring& raw) {
    std::wstring expanded(32768, L'\0');
    const DWORD n = ExpandEnvironmentStringsW(raw.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
    if (n == 0 || n > expanded.size()) return raw;
    expanded.resize(n - 1);
    return expanded;
}

// ---------------------------------------------------------------------------------------------
// Indexing

void App::scan_files() {
    cmake_dirs_.clear();
    const auto s = store_.current();
    std::vector<IndexRoot> roots;
    auto add_root = [&](const std::wstring& raw, int bonus, size_t depth, std::vector<std::wstring> include) {
        IndexRoot r;
        r.path = expand_env(raw);
        r.bonus = bonus;
        r.max_depth = depth;
        r.include = std::move(include);
        const std::wstring norm = normalize_folder(r.path.wstring());
        for (const auto& existing : roots)
            if (normalize_folder(existing.path.wstring()) == norm) return;
        roots.push_back(std::move(r));
    };
    for (const auto& o : s->get_objects(keys::kSearchFolders)) {
        const Value* path = o.find("path");
        if (!path) continue;
        std::vector<std::wstring> include;
        if (const Value* inc = o.find("include"))
            for (const auto& g : inc->as_list()) include.push_back(fold(widen(g)));
        add_root(widen(path->as_string()), static_cast<int>(o.find("priority")->as_int()), static_cast<size_t>(o.find("depth")->as_int()),
                 std::move(include));
    }
    // Folders given only a priority are searched as well: that is what they are for.
    for (const auto& o : s->get_objects(keys::kFolderPriority)) {
        const Value* path = o.find("path");
        const Value* prio = o.find("priority");
        if (path && prio) add_root(widen(path->as_string()), static_cast<int>(prio->as_int()), 6, {});
    }
    // The files of the projects need no setting of their own: who has the project in the list looks for them too.
    if (s->get_bool(keys::kProjectFiles)) {
        for (const auto& p : s->get_list(keys::kProjectRoots)) {
            IndexRoot r;
            r.path = expand_env(widen(p));
            r.bonus = kProjectFilesBonus;
            r.max_depth = static_cast<size_t>(s->get_int(keys::kScanDepth));
            r.kind = RootKind::Projects;
            roots.push_back(std::move(r));
        }
    }
    // Nor does the user's own folder. What lies directly in it and is not the user's: AppData, the registry's files, and
    // the names older programs know (links into AppData and Documents that may not be opened).
    if (const std::wstring home = home_dir(); s->get_bool(keys::kHomeFolder) && is_absolute_path(home) && !may_block(home)) {
        IndexRoot r;
        r.path = home;
        r.bonus = kHomeBonus;
        r.max_depth = kHomeDepth;
        r.kind = RootKind::Home;
        r.skip = {L"appdata",   L"ntuser*", L"application data", L"cookies", L"local settings", L"my documents", L"nethood",
                  L"printhood", L"recent",  L"sendto",           L"start menu", L"templates"};
        roots.push_back(std::move(r));
    }
    IndexOptions opt;
    for (const auto& g : s->get_list(keys::kExcludeDirs)) opt.exclude_dirs.push_back(fold(widen(g)));
    for (const auto& g : s->get_list(keys::kLastDirs)) opt.last_dirs.push_back(fold(widen(g)));
    for (const auto& g : s->get_list(keys::kScanExclude)) opt.project_exclude.push_back(fold(widen(g)));
    opt.max_entries = static_cast<size_t>(s->get_int(keys::kMaxFiles));

    const uint64_t hash = FileIndex::config_hash(roots, opt);
    if (file_scan_ && hash == index_hash_) {  // these folders are being scanned: once more afterwards
        file_scan_again_ = true;
        return;
    }
    if (file_scan_) *file_scan_ = true;  // other folders: its result is not wanted any more
    file_scan_again_ = false;
    fs_during_scan_.clear();
    // New settings (or the first scan): show the index saved for these settings right away and
    // watch the roots; the scan below then brings it up to date.
    if (hash != index_hash_) {
        index_hash_ = hash;  // the old index stays in use until the new one is there
        std::ifstream in(paths_.cache_dir / "files.bin", std::ios::binary | std::ios::ate);
        if (in) {
            std::string data(static_cast<size_t>(std::max<std::streamoff>(in.tellg(), 0)), '\0');
            in.seekg(0);
            in.read(data.data(), static_cast<std::streamsize>(data.size()));
            if (auto cached = in ? FileIndex::deserialize(data, hash, roots, opt) : std::nullopt) {
                file_index_ = std::make_unique<FileIndex>(std::move(*cached));
                file_index_->set_ignore(ignore_rules_);
                log_line("[files] cached index loaded: " + std::to_string(file_index_->size()) + " entries");
            }
        }
        index_roots_.clear();
        for (const auto& r : roots) index_roots_.push_back(r.path);
        const std::vector<WatchedFolder> watch = watched_folders(roots);
        index_watches_ = watch.size();
        fs_watcher_.start(watch, hwnd_);
    }
    files_scanned_at_ = GetTickCount64();
    const HWND target = hwnd_;
    // Detached: a network folder that does not answer holds up neither the window nor quitting.
    file_scan_ = std::make_shared<std::atomic<bool>>(false);
    std::thread([scan = file_scan_, roots = std::move(roots), opt = std::move(opt), target, nothing_yet = !file_index_] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        // The first start of a version, or other settings: nothing can be found until the scan is done, and the user's
        // folder may take a while. The folders that were named and the projects do not wait for it.
        std::vector<IndexRoot> named;
        std::copy_if(roots.begin(), roots.end(), std::back_inserter(named), [](const IndexRoot& r) { return r.kind != RootKind::Home; });
        if (nothing_yet && !named.empty() && named.size() < roots.size()) {
            auto* part = new FilesReady{scan, FileIndex::build(named, opt, scan.get()), true};
            if (*scan) delete part;
            else post_owned(target, WM_KAMIL_FILES_READY, part);
        }
        auto* ready = new FilesReady{scan, FileIndex::build(roots, opt, scan.get())};
        if (*scan) delete ready;
        else post_owned(target, WM_KAMIL_FILES_READY, ready);
    }).detach();
}

// `replay`: the change happened a while ago, during a scan.
void App::apply_fs_change(const FsChange& c, bool replay, bool* changed, bool* rescan) {
    switch (c.type) {
        case FsChange::Type::Overflow:
            *rescan = true;
            break;
        case FsChange::Type::Added: {
            if (!file_index_->wants(c.path)) break;  // most of what a build writes: without a look at the disk
            const DWORD attr = GetFileAttributesW(c.path.c_str());
            if (attr == INVALID_FILE_ATTRIBUTES) break;  // already gone again
            if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                if (!file_index_->add_folder(c.path)) break;
                *changed = true;
                // Moved here with its contents (or filled in the meantime): only a scan finds those.
                std::error_code ec;
                if (file_index_->is_indexed_dir(c.path) && !file_index_->is_last_dir(c.path) && !std::filesystem::is_empty(c.path, ec) && !ec)
                    *rescan = true;
            } else {
                *changed |= file_index_->add_file(c.path);
            }
            break;
        }
        case FsChange::Type::Removed:
            if (replay && GetFileAttributesW(c.path.c_str()) != INVALID_FILE_ATTRIBUTES) break;  // it is back
            *changed |= file_index_->remove(c.path);
            break;
    }
}

// Whether the list of projects may be out of date, and with it whose files are searched: a clone, a "git init", a first
// CMakeLists.txt, a project (or the folder it is in) that was moved or deleted. Asked for every file a build writes:
// names first.
bool App::projects_touched(const FsChange& c) const {
    if (c.type == FsChange::Type::Overflow) return true;  // nobody knows what was lost
    if (c.type == FsChange::Type::Removed)
        return std::any_of(repos_.begin(), repos_.end(), [&](const RepoInfo& r) { return is_in_folder(r.path, c.path); });
    const std::filesystem::path path(c.path);
    const std::wstring name = path.filename().wstring();
    const bool git = name == L".git", cmake = _wcsicmp(name.c_str(), L"CMakeLists.txt") == 0;
    const std::wstring dir = git || cmake ? path.parent_path().wstring() : c.path;
    if (!repo_scan_reaches(dir, project_roots_, project_scan_)) return false;
    for (const auto& r : repos_) {
        if (!is_in_folder(dir, r.path)) continue;
        // Inside a project nothing is a project of its own; and a CMakeLists.txt that is saved again is nothing new.
        if (dir.size() > r.path.size() || (git && r.git) || (cmake && r.cmake)) return false;
    }
    return git || cmake || is_folder(dir);
}

void App::on_fs_changes(const std::vector<FsChange>& changes) {
    for (const auto& c : changes) {  // a CMakeLists.txt / CMakePresets.json appeared, changed name or went away
        const std::wstring name = std::filesystem::path(c.path).filename().wstring();
        if (_wcsicmp(name.c_str(), L"CMakeLists.txt") == 0 || _wcsicmp(name.c_str(), L"CMakePresets.json") == 0)
            cmake_dirs_.erase(std::filesystem::path(c.path).parent_path().wstring());
        if (projects_touched(c)) {
            projects_changed_ = true;
            SetTimer(hwnd_, kTimerFileRescan, 2000, nullptr);
        }
    }
    // A running scan may have passed this folder already: its index gets the change too, when it is ready.
    if (file_scan_) {
        constexpr size_t kMaxReplay = 5000;
        if (fs_during_scan_.size() + changes.size() <= kMaxReplay) fs_during_scan_.insert(fs_during_scan_.end(), changes.begin(), changes.end());
        else file_scan_again_ = true;
    }
    if (!file_index_) return;
    bool changed = false, rescan = false;
    for (const auto& c : changes) apply_fs_change(c, false, &changed, &rescan);
    if (rescan) SetTimer(hwnd_, kTimerFileRescan, 2000, nullptr);  // debounced: folder operations come in bursts
    if (changed) SetTimer(hwnd_, kTimerSaveIndex, kSaveIndexMs, nullptr);
}

void App::save_index_cache() {
    if (!file_index_) return;
    auto blob = std::make_shared<std::string>(file_index_->serialize(index_hash_));
    const auto file = paths_.cache_dir / "files.bin";
    executor_->post([blob = std::move(blob), file]() mutable {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        auto tmp = file;
        tmp += L".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(blob->data(), static_cast<std::streamsize>(blob->size()));
            if (!out) return;
        }
        std::filesystem::rename(tmp, file, ec);  // atomic replace: a crash never leaves half a cache
        blob.reset();
        // The scan went through hundreds of thousands of small blocks: the heap keeps their room unless it is asked.
        struct {
            DWORD version = 1, flags = 0;
        } optimize;  // HEAP_OPTIMIZE_RESOURCES_INFORMATION
        HeapSetInformation(nullptr, static_cast<HEAP_INFORMATION_CLASS>(3 /* HeapOptimizeResources */), &optimize, sizeof(optimize));
    });
}

void App::on_files_ready(std::unique_ptr<FilesReady> ready) {
    if (ready->scan != file_scan_) return;  // of a scan that was given up
    if (ready->more) {
        file_index_ = std::make_unique<FileIndex>(std::move(ready->index));
        file_index_->set_ignore(ignore_rules_);
        log_line("[files] first " + std::to_string(file_index_->size()) + " entries after " + std::to_string(GetTickCount64() - files_scanned_at_) + " ms");
        if (launcher_.visible() && !launcher_.in_action_panel() && !launcher_.query().empty()) run_query(launcher_.query());
        return;
    }
    file_scan_.reset();
    files_scan_ms_ = GetTickCount64() - files_scanned_at_;
    const bool first = !file_index_;
    file_index_ = std::make_unique<FileIndex>(std::move(ready->index));
    file_index_->set_ignore(ignore_rules_);
    log_line("[files] scan: " + std::to_string(file_index_->size()) + " entries in " + std::to_string(files_scan_ms_) + " ms, watching " +
             std::to_string(fs_watcher_.watched()) + " of " + std::to_string(index_watches_) + " folders" +
             (file_index_->truncated() ? " (truncated at search.max_files)" : ""));
    bool changed = false, rescan = file_scan_again_;
    for (const auto& c : fs_during_scan_) apply_fs_change(c, true, &changed, &rescan);
    fs_during_scan_.clear();
    file_scan_again_ = false;
    if (rescan) SetTimer(hwnd_, kTimerFileRescan, 2000, nullptr);
    SetTimer(hwnd_, kTimerSaveIndex, 5000, nullptr);
    // A list that is being read does not change under the hand that is about to press Enter: the next keystroke
    // uses the new index. Unless there was none so far, or nothing was found.
    if (launcher_.visible() && (launcher_.in_action_panel() || (!first && launcher_.has_results()))) return;
    const std::wstring keep = launcher_.moved_key();
    run_query(launcher_.query());
    launcher_.select_key(keep);
}

// ---------------------------------------------------------------------------------------------
// Known folders: the user folder, Downloads, AppData ... as results with their own shell icons

namespace {

struct KnownFolder {
    const KNOWNFOLDERID* id;  // nullptr: the temp folder
    const wchar_t* en;
    const wchar_t* tr;
    const wchar_t* keywords;  // extra search words (environment variable names, other spellings)
};

const KnownFolder kKnownFolders[] = {
    {&FOLDERID_Profile, nullptr, nullptr, L"user home profile kullanıcı ev %userprofile%"},
    {&FOLDERID_Desktop, L"Desktop", L"Masaüstü", L"desktop masaustu"},
    {&FOLDERID_Downloads, L"Downloads", L"İndirilenler", L"downloads indirilenler"},
    {&FOLDERID_Documents, L"Documents", L"Belgeler", L"documents belgeler my documents"},
    {&FOLDERID_Pictures, L"Pictures", L"Resimler", L"pictures resimler"},
    {&FOLDERID_Music, L"Music", L"Müzik", L"music muzik"},
    {&FOLDERID_Videos, L"Videos", L"Videolar", L"videos videolar"},
    {&FOLDERID_RoamingAppData, L"AppData Roaming", L"AppData Roaming", L"%appdata% appdata roaming"},
    {&FOLDERID_LocalAppData, L"AppData Local", L"AppData Local", L"%localappdata% appdata local"},
    {&FOLDERID_LocalAppDataLow, L"AppData LocalLow", L"AppData LocalLow", L"appdata locallow"},
    {nullptr, L"Temp", L"Temp (geçici dosyalar)", L"%temp% %tmp% temp gecici"},
    {&FOLDERID_ProgramFiles, L"Program Files", L"Program Files", L"%programfiles% program files"},
    {&FOLDERID_ProgramFilesX86, L"Program Files (x86)", L"Program Files (x86)", L"%programfiles(x86)% program files x86"},
    {&FOLDERID_ProgramData, L"ProgramData", L"ProgramData", L"%programdata% programdata"},
    {&FOLDERID_Programs, L"Start Menu Programs", L"Başlat Menüsü Programları", L"start menu baslat menusu programs"},
    {&FOLDERID_Startup, L"Startup", L"Başlangıç", L"startup baslangic autostart shell:startup"},
    {&FOLDERID_SendTo, L"SendTo", L"Gönder", L"sendto shell:sendto"},
    {&FOLDERID_Windows, L"Windows", L"Windows", L"%windir% windows"},
    {&FOLDERID_SkyDrive, L"OneDrive", L"OneDrive", L"onedrive %onedrive%"},
};

std::wstring known_folder_path(const KnownFolder& f) {
    if (!f.id) {
        wchar_t buf[MAX_PATH + 1];
        const DWORD n = GetTempPathW(MAX_PATH + 1, buf);
        std::wstring p(buf, n);
        while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
        return p;
    }
    PWSTR raw = nullptr;
    std::wstring p;
    if (SUCCEEDED(SHGetKnownFolderPath(*f.id, KF_FLAG_DONT_VERIFY, nullptr, &raw)) && raw) p = raw;
    CoTaskMemFree(raw);
    return p;
}

}  // namespace

void App::add_known_folder_items(std::vector<Item>& items) const {
    static const std::vector<std::wstring> paths = [] {  // fixed for the session
        std::vector<std::wstring> out;
        for (const auto& f : kKnownFolders) out.push_back(known_folder_path(f));
        return out;
    }();
    const bool tr = language() == Lang::Tr;
    for (size_t i = 0; i < std::size(kKnownFolders); ++i) {
        const KnownFolder& f = kKnownFolders[i];
        const std::wstring& path = paths[i];
        std::error_code ec;
        if (path.empty() || !std::filesystem::is_directory(path, ec)) continue;  // e.g. no OneDrive
        Item it;
        it.kind = ItemKind::Folder;
        it.key = L"folder:" + path;
        // The user folder is titled with the user name ("tuna"), the others with their usual name.
        it.title = f.en ? std::wstring(tr ? f.tr : f.en) : std::filesystem::path(path).filename().wstring();
        it.subtitle = path;
        it.target = path;
        it.path = path;
        it.icon_source = path;  // the folder's own shell icon (Downloads arrow, Desktop, ...)
        it.keywords = std::wstring(f.keywords) + L" " + (f.en ? (tr ? f.en : f.tr) : loc(L"User folder", L"Kullanıcı klasörü"));
        if (!f.en) it.title += loc(L"  (user folder)", L"  (kullanıcı klasörü)");
        it.prepare();
        items.push_back(std::move(it));
    }
}

// ---------------------------------------------------------------------------------------------
// Bookmarks (search.bookmarks): any folder / file / script under a name of its own

void App::add_bookmark_items(std::vector<Item>& items) const {
    for (const auto& b : bookmarks_) {
        bool is_dir = false;
        const bool unc = is_unc_path(b.path);
        if (unc) {
            // Not touched here: an unreachable server would block the UI. "name.ext" is taken for a file.
            is_dir = std::filesystem::path(b.path).extension().empty();
        } else {
            std::error_code ec;
            const auto status = std::filesystem::status(b.path, ec);
            if (ec || !std::filesystem::exists(status)) continue;  // reported by check_bookmarks
            is_dir = std::filesystem::is_directory(status);
        }
        // The same item a file search would give (same key, so the same actions and learned ranking),
        // titled with the bookmark's own name.
        Item it = make_file_item(b.path, is_dir, !unc);
        it.title = b.name;
        it.subtitle = b.path;
        it.keywords = bookmark_keywords(b);
        it.prepare();
        items.push_back(std::move(it));
    }
}

void App::check_bookmarks(bool notify_missing) {
    std::wstring missing;
    size_t count = 0;
    for (const auto& b : bookmarks_) {
        if (is_unc_path(b.path)) continue;
        std::error_code ec;
        if (std::filesystem::exists(b.path, ec)) continue;
        log_line("[bookmarks] not found: " + narrow(b.name) + " -> " + narrow(b.path));
        if (count++ < 3) missing += L"\n" + b.name + L":  " + b.path;
    }
    if (count > 3) missing += fmt(loc(L"\n(+{} more)", L"\n(+{} yer imi daha)"), std::to_wstring(count - 3));
    if (notify_missing && count)
        notify(loc(L"Bookmark not found", L"Yer imi bulunamadı"),
               loc(L"search.bookmarks: these paths do not exist, they are not listed:", L"search.bookmarks: bu yollar yok, listelenmiyor:") + missing,
               Tray::Balloon::Warning);
}

// ---------------------------------------------------------------------------------------------
// Paths typed or pasted into the search

std::wstring App::home_dir() const {
    static const std::wstring home = expand_env(L"%USERPROFILE%");
    return home;
}

bool App::may_block(const std::wstring& path) const {
    if (is_unc_path(path)) return true;
    if (path.size() < 2 || path[1] != L':') return false;
    const wchar_t root[] = {path[0], L':', L'\\', 0};
    return GetDriveTypeW(root) == DRIVE_REMOTE;  // a mapped network drive
}

namespace {

std::wstring without_trailing_separator(std::wstring p) {
    while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    return p;
}

std::wstring with_trailing_separator(std::wstring p) {
    p = without_trailing_separator(std::move(p));
    if (!p.empty() && p.back() != L'\\') p.push_back(L'\\');
    return p;
}

}  // namespace

std::optional<std::wstring> App::step_into(const Item& item, const std::wstring& query) const {
    if (item.kind != ItemKind::Folder && item.kind != ItemKind::Repo) return std::nullopt;
    return step_into_query(item.path, query, home_dir(), expand_env);
}

void App::start_listing(const std::wstring& dir) {
    browse_pending_ = fold(dir);
    const HWND target = hwnd_;
    // Its own thread: a slow or unreachable network folder must not hold up the executor or the UI.
    std::thread([dir, target] { post_owned(target, WM_KAMIL_DIR_LISTED, new DirListing(list_directory(dir))); }).detach();
}

void App::on_dir_listed(std::unique_ptr<DirListing> listing) {
    if (fold(listing->dir) != browse_pending_) return;  // the search moved on to another folder
    browse_pending_.clear();
    if (!listing->ok) log_line(L"[browse] cannot list " + listing->dir);
    // A few folders are kept: going back up (Backspace) shows the parent at once.
    const std::wstring key = fold(listing->dir);
    std::erase_if(browse_cache_, [&](const Listed& l) { return fold(l.listing->dir) == key; });
    browse_cache_.insert(browse_cache_.begin(), Listed{std::shared_ptr<const DirListing>(std::move(listing)), GetTickCount64()});
    if (browse_cache_.size() > 8) browse_cache_.resize(8);
    if (!launcher_.visible() || launcher_.in_action_panel()) return;
    const std::wstring keep = launcher_.moved_key();
    run_query(launcher_.query());
    launcher_.select_key(keep);
}

bool App::browse_query(const std::wstring& query, std::vector<Hit>& hits) {
    const auto pq = parse_path_query(query, home_dir(), expand_env);
    if (!pq) return false;
    const std::wstring key = fold(pq->dir);
    const Listed* cached = nullptr;
    for (const auto& l : browse_cache_)
        if (fold(l.listing->dir) == key) cached = &l;
    const bool have = cached != nullptr;
    // Listed before the window was last closed: list again (the old list shows meanwhile).
    const bool stale = have && cached->at < launcher_.hidden_at();
    if ((!have || stale) && browse_pending_ != key) start_listing(pq->dir);
    const DirListing* listing = have ? cached->listing.get() : nullptr;

    const bool remote = may_block(pq->dir);
    const size_t cap = std::max<size_t>(search_options_.limit, 300);
    query_items_.clear();
    query_items_.reserve(cap + 1);  // hits point into query_items_: it must never reallocate
    const std::wstring folder = without_trailing_separator(pq->dir);

    // Nothing typed after the separator: the folder itself comes first, so Enter opens it.
    if (pq->filter.empty() && (!listing || listing->ok)) {
        Item self = make_file_item(folder, true, !remote);
        const std::wstring part = last_path_part(folder);
        self.title = part.empty() ? folder : part;
        self.subtitle = loc(L"This folder", L"Bu klasör") + std::wstring(L"   ") + folder;
        self.completion = query;  // Tab: nothing to complete
        self.prepare();
        query_items_.push_back(std::move(self));
        hits.push_back(Hit{&query_items_.back(), 1'000'000, {}});
    }
    if (!listing) return true;  // the listing arrives in a moment

    const FuzzyMatcher matcher(pq->filter);
    size_t probed = 0;
    for (const auto& m : rank_dir_entries(*listing, pq->filter, cap)) {
        const DirEntry& e = listing->entries[m.index];
        const std::wstring path = pq->dir + e.name;
        // Only the first rows are checked for CMakeLists.txt (one file system call each).
        const bool probe = e.is_dir && !remote && probed++ < 40;
        Item it = make_file_item(path, e.is_dir, probe);
        it.completion = path;
        it.prepare();
        query_items_.push_back(std::move(it));
        Hit hit{&query_items_.back(), m.score, {}};
        if (!matcher.empty()) matcher.match(hit.item->title, hit.item->title_folded, &hit.positions);
        hits.push_back(std::move(hit));
    }
    return true;
}

bool App::location_query(const std::wstring& query, std::vector<Hit>& hits) {
    const auto fl = parse_file_location(query);
    if (!fl) return false;
    const std::wstring written = expand_user_path(fl->file, home_dir(), expand_env);
    const std::wstring name = last_path_part(written);
    std::wstring suffix = L":" + std::to_wstring(fl->line);
    if (fl->column > 0) suffix += L":" + std::to_wstring(fl->column);

    const size_t cap = search_options_.limit;
    query_items_.clear();
    query_items_.reserve(cap);  // hits point into query_items_: it must never reallocate
    const FuzzyMatcher name_matcher(name);
    auto add = [&](const std::wstring& path, int score) {
        const std::wstring key = L"file:" + path;
        for (auto& h : hits)
            if (h.item->key == key) {
                h.score = std::max(h.score, score);
                return;
            }
        if (query_items_.size() >= cap) return;
        Item it = make_file_item(path, false);
        it.title += suffix;
        it.line = fl->line;
        it.column = fl->column;
        it.completion = path + suffix;
        it.prepare();
        query_items_.push_back(std::move(it));
        Hit hit{&query_items_.back(), score, {}};
        name_matcher.match(hit.item->title, hit.item->title_folded, &hit.positions);
        hits.push_back(std::move(hit));
    };
    auto is_file = [&](const std::wstring& p) {
        std::error_code ec;
        return std::filesystem::is_regular_file(p, ec);
    };

    if (is_absolute_path(written)) {
        if (may_block(written) || is_file(written)) add(written, 1'000'000);  // network paths: not checked
    } else {
        // Relative ("src\core\a.cpp", "a.cpp"): under the project used last, then under every project.
        std::vector<std::wstring> roots;
        if (!last_project_.empty()) roots.push_back(last_project_);
        for (const auto& r : repos_) roots.push_back(r.path);
        for (const auto& root : roots) {
            if (may_block(root)) continue;
            const std::wstring p = with_trailing_separator(root) + written;
            if (is_file(p)) add(p, 500'000 + 1000 * location_match(p, written) + (root == last_project_ ? 100 : 0));
        }
    }
    // The file index: files with this name, the ones whose folders match the written path first
    // (a path from a CI log or another machine still finds the local copy).
    if (file_index_ && !name_matcher.empty()) {
        for (const auto& m : file_index_->search(name_matcher, cap * 4, nullptr, FileIndex::Want::Files)) {
            const std::wstring path = file_index_->path(m.entry);
            const int fit = location_match(path, written);
            if (fit > 0) add(path, 1000 * fit + m.score);
        }
    }
    std::sort(hits.begin(), hits.end(), hit_better);
    return true;
}

namespace {

// The clipboard text when it may be a path: nothing from password managers, nothing large.
std::wstring clipboard_text_for_suggestion(HWND owner) {
    static const UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (exclude && IsClipboardFormatAvailable(exclude)) return {};
    std::wstring out;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(owner)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (GlobalSize(h) <= 16384 * sizeof(wchar_t)) {
            if (const auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
                out.assign(p, wcsnlen(p, GlobalSize(h) / sizeof(wchar_t)));
                GlobalUnlock(h);
            }
        }
    }
    CloseClipboard();
    return out;
}

}  // namespace

void App::add_clipboard_hit(std::vector<Hit>& hits) {
    constexpr ULONGLONG kFreshMs = 120'000;  // suggested for 2 minutes after the copy
    if (!store_.current()->get_bool(keys::kClipboardSuggestion) || clip_changed_at_ == 0) return;
    if (GetTickCount64() - clip_changed_at_ > kFreshMs) return;
    if (clip_dirty_) {
        clip_dirty_ = false;
        clip_used_ = false;
        clip_item_.reset();
        if (auto c = parse_clipboard_path(clipboard_text_for_suggestion(hwnd_), home_dir(), expand_env)) {
            const bool remote = may_block(c->path);
            bool is_dir = false;
            bool exists = true;
            if (remote) {
                is_dir = c->line == 0 && std::filesystem::path(c->path).extension().empty();
            } else {
                std::error_code ec;
                const auto status = std::filesystem::status(c->path, ec);
                exists = !ec && std::filesystem::exists(status);
                is_dir = exists && std::filesystem::is_directory(status);
            }
            if (exists) {
                Item it = make_file_item(c->path, is_dir, !remote);
                if (!is_dir && c->line > 0) {
                    it.line = c->line;
                    it.column = c->column;
                    it.title += L":" + std::to_wstring(c->line);
                }
                it.subtitle = loc(L"Copied", L"Kopyalandı") + std::wstring(L"   ") + c->path;
                it.prepare();
                clip_item_ = std::move(it);
            }
        }
    }
    if (!clip_item_ || clip_used_) return;
    const std::wstring& key = clip_item_->key;
    hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const Hit& h) { return h.item->key == key; }), hits.end());
    hits.insert(hits.begin(), Hit{&*clip_item_, 1'000'000, {}});
    if (hits.size() > search_options_.limit) hits.resize(search_options_.limit);
}

// ---------------------------------------------------------------------------------------------
// Search

Item App::make_file_item(const std::wstring& path, bool is_dir, bool probe) const {
    if (is_dir && probe && is_cmake_dir(path)) {
        // A CMake project found by the file search: the same item (and actions) as a scanned project.
        Item it;
        it.kind = ItemKind::Repo;
        it.key = L"repo:" + path;
        it.title = std::filesystem::path(path).filename().wstring();
        it.subtitle = path;
        it.target = path;
        it.path = path;
        it.icon_source = path;
        it.icon_key = L"icon:folder";
        it.prepare();
        return it;
    }
    Item it;
    it.kind = is_dir ? ItemKind::Folder : ItemKind::File;
    it.key = L"file:" + path;
    const std::filesystem::path p(path);
    it.title = p.filename().wstring();
    it.subtitle = p.parent_path().wstring();
    it.target = path;
    it.path = path;
    it.icon_source = path;
    const std::wstring ext = lower_ext(path);
    // Folders share one icon. A drive or share root ("C:", "\\server\share") has its own: cached as
    // the folder icon, it turned every folder into a drive after browsing "C:\".
    const bool root = !p.has_relative_path() || (path.starts_with(L"\\\\") && !p.relative_path().has_parent_path());
    if (is_dir) {
        if (!root) it.icon_key = L"icon:folder";
    } else if (!own_icon(ext)) {
        it.icon_key = L"icon:ext" + (ext.empty() ? std::wstring(L"-none") : ext);  // one icon per type
    }
    it.prepare();
    return it;
}

void App::check_frequent_files(std::vector<std::wstring> paths) {
    const ULONGLONG now = GetTickCount64();
    if (paths.empty() || (file_check_started_ && now - file_check_started_ < 30'000)) return;  // one at a time; a hung share: retry later
    file_check_started_ = now;
    const HWND target = hwnd_;
    std::thread([target, paths = std::move(paths)] {
        auto checks = new FileChecks;
        for (const auto& path : paths) {
            std::error_code ec;
            const auto status = std::filesystem::status(path, ec);
            const bool exists = !ec && std::filesystem::exists(status);
            checks->push_back({path, {exists, exists && std::filesystem::is_directory(status)}});
        }
        post_owned(target, WM_KAMIL_FILES_CHECKED, checks);
    }).detach();
}

void App::on_files_checked(std::unique_ptr<FileChecks> checks) {
    file_check_started_ = 0;
    bool changed = false;
    for (auto& [path, state] : *checks) {
        auto it = file_states_.find(path);
        if (it == file_states_.end() || it->second.exists != state.exists || it->second.is_dir != state.is_dir) changed = true;
        file_states_[path] = state;
    }
    if (file_states_.size() > 1000) file_states_.clear();  // a simple bound; re-checked on the next empty search
    // Only the empty list uses it; a list the user is moving in is not rebuilt under them.
    if (changed && launcher_.query().empty() && !launcher_.in_action_panel()) {
        if (!launcher_.visible() || launcher_.selected_index() == 0) run_query(launcher_.query());
    }
}

void App::add_file_hits(const std::wstring& query, TypeFilter filter, bool has_card, std::vector<Hit>& hits, TypeCounts& counts) {
    names_left_out_ = 0;
    query_items_.clear();
    const size_t limit = search_options_.limit;
    const FuzzyMatcher matcher(query);
    const bool all = filter == TypeFilter::All;
    const int64_t now = search_options_.now_unix;

    if (matcher.empty()) {
        // Frequently used files show up in the empty list just like apps.
        if (!search_options_.frequent_when_empty) return;
        query_items_.reserve(limit);  // hits point into query_items_: it must never reallocate
        // Every window opens with this list: no disk here. The file index (memory) knows most files;
        // the rest come from file_states_, checked in the background (shown from the next refresh on).
        std::vector<std::wstring> paths;
        for (const auto& key : usage_.top(all ? limit : limit * 20, now)) {
            if (key.rfind(L"file:", 0) != 0 || query_items_.size() >= limit) continue;
            const std::wstring path = key.substr(5);
            paths.push_back(path);
            FileState state;
            if (auto e = file_index_ ? file_index_->lookup(path) : std::nullopt) state = {true, file_index_->is_dir(*e)};
            else if (auto it = file_states_.find(path); it != file_states_.end()) state = it->second;
            if (!state.exists) continue;
            ++counts[static_cast<size_t>(state.is_dir ? TypeFilter::Folder : TypeFilter::File)];
            if (!all && filter != (state.is_dir ? TypeFilter::Folder : TypeFilter::File)) continue;
            if (std::any_of(hits.begin(), hits.end(), [&](const Hit& h) { return h.item->key == key; })) continue;  // a bookmark
            query_items_.push_back(make_file_item(path, state.is_dir, !may_block(path)));
            hits.push_back(Hit{&query_items_.back(), static_cast<int>(usage_.frecency(key, now) * 100), {}});
        }
        // ... and the used files that no searched folder has: they are found by name as long as they exist. Not those in
        // the network: one server that does not answer would hold up the check of all.
        for (const auto& key : usage_.top(kUsedFiles, now))
            if (key.rfind(L"file:", 0) == 0 && !may_block(key.substr(5)) && !(file_index_ && file_index_->lookup(std::wstring_view(key).substr(5))))
                paths.push_back(key.substr(5));
        std::sort(paths.begin(), paths.end());
        paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        check_frequent_files(std::move(paths));
        std::sort(hits.begin(), hits.end(), hit_better);
        if (hits.size() > limit) hits.resize(limit);
        return;
    }
    if (!file_index_) return;

    // The type filter is part of the search: applied to the best results of all types, it would only show
    // what is left of them ("Files" stayed empty while fifty folders matched better).
    using Want = FileIndex::Want;
    using Match = FileIndex::Match;
    const Want want = filter == TypeFilter::File ? Want::Files : all ? Want::All : Want::Folders;
    const bool nothing_wanted = filter == TypeFilter::App || filter == TypeFilter::Command;  // only the numbers for the menu
    const size_t shown = filter == TypeFilter::File ? std::max(limit, kFilesShown) : limit;
    FileIndex::Totals totals;
    const bool with_left_out = !show_hidden_for_.empty() && show_hidden_for_ == trim(std::wstring_view(query));
    std::vector<Match> matches = file_index_->search(matcher, nothing_wanted ? 0 : all ? shown * 4 : shown, &file_search_, want, &totals, with_left_out);
    names_left_out_ = totals.ignored;
    counts[static_cast<size_t>(TypeFilter::File)] += totals.files;
    counts[static_cast<size_t>(TypeFilter::Folder)] += totals.folders;
    if (nothing_wanted) return;

    // Files that are used often must not get lost among many of the same name (main.cpp).
    const std::vector<std::wstring> used_keys = search_options_.learning ? usage_.top(kUsedFiles, now) : std::vector<std::wstring>();
    if (search_options_.learning) {
        std::vector<uint32_t> used;
        for (const auto& key : used_keys) {
            if (key.rfind(L"file:", 0) != 0) continue;
            const auto e = file_index_->lookup(std::wstring_view(key).substr(5));
            if (!e || (want != Want::All && file_index_->is_dir(*e) != (want == Want::Folders)) || (!with_left_out && file_index_->ignored(*e))) continue;
            if (std::none_of(matches.begin(), matches.end(), [&](const Match& m) { return m.entry == *e; })) used.push_back(*e);
        }
        for (const auto& m : file_index_->match(matcher, used)) matches.push_back(m);
    }

    // Letters picked from all over the name ("sensorcfg" for sensor_config.h) are a last resort: when nothing
    // else is found, and at the end of the list when only files are asked for.
    const bool last_resort = !all || (!has_card && std::all_of(hits.begin(), hits.end(), [](const Hit& h) { return h.scattered; }) &&
                                      std::all_of(matches.begin(), matches.end(), [](const Match& m) { return m.scattered; }));
    struct Found {
        std::wstring path, name;  // name: folded
        bool is_dir;
        int score;
    };
    std::vector<Found> found;
    const std::wstring folded_query = matcher.folded_query();
    auto add = [&](Found f) {
        // Projects from dev.project_roots are already in the list.
        if (f.is_dir && std::any_of(repos_.begin(), repos_.end(), [&](const RepoInfo& r) { return r.path == f.path; })) return;
        const std::wstring key = L"file:" + f.path;
        if (search_options_.learning) f.score += learning_bonus(usage_.frecency(key, now), usage_.affinity(folded_query, key, now));
        found.push_back(std::move(f));
    };
    for (const auto& m : matches)
        if (!m.scattered || last_resort)
            add({file_index_->path(m.entry), std::wstring(file_index_->folded_name(m.entry)), file_index_->is_dir(m.entry), m.score - (m.scattered ? 10'000 : 0)});
    if (search_options_.learning) {
        std::vector<uint16_t> positions;
        for (auto& [path, is_dir] : used_files_elsewhere(used_keys)) {
            if (want != Want::All && is_dir != (want == Want::Folders)) continue;
            const std::wstring name = last_path_part(path);
            std::wstring folded = fold(name);
            const auto score = matcher.match(name, folded, &positions);
            if (!score || matcher.scattered(name, folded, positions)) continue;
            ++counts[static_cast<size_t>(is_dir ? TypeFilter::Folder : TypeFilter::File)];
            add({std::move(path), std::move(folded), is_dir, *score});
        }
    }
    auto better = [](const Found& a, const Found& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.path.size() != b.path.size()) return a.path.size() < b.path.size();
        return a.path < b.path;
    };
    std::sort(found.begin(), found.end(), better);
    if (all) {
        std::unordered_map<std::wstring_view, int> seen;
        for (Found& f : found)
            if (++seen[f.name] > kSameName) f.score -= kRepeatPenalty;
        seen.clear();  // it points into `found`
        std::sort(found.begin(), found.end(), better);
    }
    if (found.size() > shown) found.resize(shown);

    // A program of PATH that lies in a searched folder: once, as the file, with that folder's priority and actions.
    if (std::any_of(hits.begin(), hits.end(), [](const Hit& h) { return h.item->key.starts_with(kPathProgram); })) {
        std::unordered_set<std::wstring> files;
        for (const Found& f : found) files.insert(fold(f.path));
        std::erase_if(hits, [&](const Hit& h) { return h.item->key.starts_with(kPathProgram) && files.contains(h.item->path_folded); });
    }

    query_items_.reserve(found.size());  // hits point into it
    for (const Found& f : found) {
        query_items_.push_back(make_file_item(f.path, f.is_dir));
        const Item& item = query_items_.back();
        if (!all && type_filter_of(item.kind) != filter) {  // a folder that is a project, or the other way round
            query_items_.pop_back();
            continue;
        }
        Hit hit{&item, f.score, {}};
        matcher.highlight(item.title, item.title_folded, &hit.positions);
        // A bookmarked file is listed once, under the bookmark's name.
        if (!add_unique_hit(hits, std::move(hit))) query_items_.pop_back();
    }
    std::sort(hits.begin(), hits.end(), hit_better);
    if (hits.size() > shown) hits.resize(shown);
}

// Where Kamil looks for files, beside the offer to search all disks.
std::wstring App::searched_places() const {
    if (!file_index_) return loc(L"The folders are being scanned…", L"Klasörler taranıyor…");
    std::wstring list;
    const std::vector<IndexRoot>& roots = file_index_->roots();
    const auto home = std::find_if(roots.begin(), roots.end(), [](const IndexRoot& r) { return r.kind == RootKind::Home; });
    for (const auto& r : roots) {
        std::wstring path = r.path.wstring();
        if (r.kind == RootKind::Home) path = loc(L"your user folder", L"kullanıcı klasörün");
        else if (home != roots.end() && is_in_folder(path, home->path.wstring())) continue;  // a part of it
        if (!r.include.empty()) {  // "D:\\src (only *.py, *.bat, …)"
            path += loc(L" (only ", L" (yalnız ");
            for (size_t i = 0; i < r.include.size() && i < 3; ++i) path += (i ? L", " : L"") + r.include[i];
            path += r.include.size() > 3 ? L", …)" : L")";
        }
        if (r.kind == RootKind::Projects) path += loc(L" (projects)", L" (projeler)");
        list += (list.empty() ? L"" : L", ") + path;
    }
    if (list.empty()) return loc(L"No folder is searched yet: add one to search.folders", L"Henüz aranan klasör yok: search.folders'a ekle");
    std::wstring out = loc(L"Searched: ", L"Aranan: ") + list;
    if (file_index_->truncated()) out += loc(L"  ·  the index is full (search.max_files)", L"  ·  indeks doldu (search.max_files)");
    return out;
}

// ---------------------------------------------------------------------------------------------
// Running and editing

void App::run_detached(std::wstring exe, std::wstring args, std::wstring dir, bool admin, std::wstring title, const wchar_t* verb, bool keep_console) {
    if (exe.empty()) {
        notify(fmt(loc(L"{} could not be run", L"{} çalıştırılamadı"), title), loc(L"The program it needs was not found.", L"Gereken program bulunamadı."),
               Tray::Balloon::Warning);
        return;
    }
    AllowSetForegroundWindow(ASFW_ANY);
    launcher_.hide();
    const HWND target = hwnd_;
    const std::wstring verb_text = verb ? verb : L"";
    const std::wstring cmd = tools_.cmd.empty() ? L"cmd.exe" : tools_.cmd;
    executor_->post([exe, args, dir, admin, title, target, verb_text, keep_console, cmd]() mutable {
        if (keep_console && closes_its_console(exe)) {
            args = L"/K \"" + quote_arg(exe) + (args.empty() ? L"" : L" " + args) + L"\"";
            exe = cmd;
        }
        const std::wstring err = run_program(exe, args, dir, admin, verb_text.empty() ? nullptr : verb_text.c_str());
        if (!err.empty())
            post_owned(target, WM_KAMIL_NOTIFY,
                       new Notification{Notification::Level::Error, fmt(loc(L"{} could not be run", L"{} çalıştırılamadı"), title), err});
    });
}

std::wstring App::python_for(bool windowed) const {
    const std::wstring configured = expand_env(widen(store_.current()->get_string(keys::kPython)));
    if (!configured.empty()) {
        if (!windowed) return configured;
        std::filesystem::path w = std::filesystem::path(configured).parent_path() / L"pythonw.exe";
        std::error_code ec;
        return std::filesystem::exists(w, ec) ? w.wstring() : configured;
    }
    if (windowed) return !tools_.pyw.empty() ? tools_.pyw : !tools_.pythonw.empty() ? tools_.pythonw : tools_.py;
    return !tools_.py.empty() ? tools_.py : tools_.python;
}

void App::run_script(const Item& item, bool admin) {
    const std::wstring& path = item.path;
    const std::wstring ext = lower_ext(path);
    // A program of PATH starts where a new terminal does, not in the folder it is installed in.
    const std::wstring dir = item.key.starts_with(kPathProgram) ? home_dir() : std::filesystem::path(path).parent_path().wstring();
    const bool keep = store_.current()->get_bool(keys::kKeepConsole);
    const std::wstring cmd = tools_.cmd.empty() ? L"cmd.exe" : tools_.cmd;
    // cmd /K ""C:\path\tool.exe" "C:\path\script"" keeps the window open after the script ends.
    auto via_cmd = [&](const std::wstring& exe, const std::wstring& args) {
        const std::wstring inner = (exe.empty() ? std::wstring() : quote_arg(exe) + L" ") + args;
        return std::wstring(keep ? L"/K \"" : L"/C \"") + inner + L"\"";
    };

    if (ext == L".bat" || ext == L".cmd") {
        run_detached(cmd, via_cmd({}, quote_arg(path)), dir, admin, item.title);
    } else if (ext == L".ps1") {
        const std::wstring ps = tools_.powershell.empty() ? L"powershell.exe" : tools_.powershell;
        run_detached(ps, std::wstring(L"-NoProfile -ExecutionPolicy Bypass ") + (keep ? L"-NoExit " : L"") + L"-File " + quote_arg(path), dir,
                     admin, item.title);
    } else if (ext == L".py") {
        const std::wstring py = python_for(false);
        if (py.empty()) {
            notify(loc(L"Python not found", L"Python bulunamadı"),
                   loc(L"No py launcher or python.exe. Set the path in settings.yaml → scripts.python.",
                       L"py launcher veya python.exe yok. settings.yaml → scripts.python ile yolu verin."),
                   Tray::Balloon::Warning);
            return;
        }
        if (keep) run_detached(cmd, via_cmd(py, quote_arg(path)), dir, admin, item.title);
        else run_detached(py, quote_arg(path), dir, admin, item.title);
    } else if (ext == L".pyw") {
        const std::wstring pyw = python_for(true);
        if (pyw.empty()) {
            notify(loc(L"Python not found", L"Python bulunamadı"),
                   loc(L"No pyw.exe / pythonw.exe. Set the path in settings.yaml → scripts.python.",
                       L"pyw.exe / pythonw.exe yok. settings.yaml → scripts.python ile yolu verin."),
                   Tray::Balloon::Warning);
            return;
        }
        run_detached(pyw, quote_arg(path), dir, admin, item.title);
    } else if (ext == L".sh") {
        if (tools_.bash.empty()) {
            notify(loc(L"bash not found", L"bash bulunamadı"), loc(L"Running .sh files needs Git for Windows.", L".sh çalıştırmak için Git for Windows gerekli."),
                   Tray::Balloon::Warning);
            return;
        }
        if (keep) run_detached(cmd, via_cmd(tools_.bash, quote_arg(path)), dir, admin, item.title);
        else run_detached(tools_.bash, quote_arg(path), dir, admin, item.title);
    } else {
        // .exe .lnk .vbs .js and anything else: what Explorer would do on double click. But the window of a console
        // program ("ipconfig") stays open to be read.
        run_detached(path, {}, dir, admin, item.title, nullptr, keep && (ext == L".exe" || ext == L".com"));
    }
}

void App::edit_file(const Item& item) {
    const std::string editor = store_.current()->get_string(keys::kScriptEditor);
    const std::wstring notepad = expand_env(L"%WINDIR%\\notepad.exe");
    const bool folder = item.kind == ItemKind::Folder;
    if (editor == "default" && !folder) {
        AllowSetForegroundWindow(ASFW_ANY);
        launcher_.hide();
        const std::wstring path = item.path;
        const HWND target = hwnd_;
        executor_->post([path, notepad, target] {
            if (!run_program(path, {}, {}, false, L"edit").empty()) run_program(notepad, quote_arg(path));
        });
        return;
    }
    std::wstring exe = editor == "notepad" ? notepad : tools_.code;
    if (exe.empty()) exe = folder ? tools_.explorer : notepad;
    run_detached(exe, quote_arg(item.path), std::filesystem::path(item.path).parent_path().wstring(), false, item.title);
}

void App::open_file(const Item& item, LaunchMode mode) {
    if (mode == LaunchMode::OpenLocation || item.kind == ItemKind::Folder) {
        if (item.kind == ItemKind::Folder && mode != LaunchMode::OpenLocation) {
            run_detached(tools_.explorer.empty() ? L"explorer.exe" : tools_.explorer, quote_arg(item.path), {}, false, item.title);
            return;
        }
        AllowSetForegroundWindow(ASFW_ANY);
        launcher_.hide();
        const Item copy = item;
        executor_->post([copy] { launch_item(copy, LaunchMode::OpenLocation); });
        return;
    }
    const std::wstring ext = lower_ext(item.path);
    if ((ext == L".sln" || ext == L".slnx") && mode == LaunchMode::Normal) {
        open_solution(item.path);  // the Visual Studio that already has it open, if any
        return;
    }
    const bool script = is_script_extension(ext);
    if (script) {
        const bool edit_first = store_.current()->get_string(keys::kScriptAction) == "edit" && ext != L".exe" && ext != L".lnk";
        if (edit_first && mode == LaunchMode::Normal) edit_file(item);
        else run_script(item, mode == LaunchMode::Admin);
        return;
    }
    run_detached(item.path, {}, std::filesystem::path(item.path).parent_path().wstring(), mode == LaunchMode::Admin, item.title);
}

// ---------------------------------------------------------------------------------------------
// Actions

std::vector<Item> App::file_actions(const Item& item) const {
    std::vector<Item> list;
    const std::string editor = store_.current()->get_string(keys::kScriptEditor);
    const std::wstring notepad = expand_env(L"%WINDIR%\\notepad.exe");
    const std::wstring editor_exe = editor == "notepad" ? notepad : (!tools_.code.empty() ? tools_.code : notepad);
    const std::wstring editor_name = editor_exe == notepad ? loc(L"Notepad", L"Not Defteri") : L"VS Code";
    const std::wstring dir = std::filesystem::path(item.path).parent_path().wstring();
    auto with_icon_of_item = [&](Item a) {
        a.icon_source = item.icon_source;
        a.icon_key = item.icon_cache_key();
        return a;
    };

    if (item.kind == ItemKind::Folder) {
        list.push_back(make_action(L"dir-open", loc(L"Open in Explorer", L"Gezgin'de aç"), tools_.explorer, 0));
        if (!tools_.code.empty()) list.push_back(make_action(L"dir-code", loc(L"Open in VS Code", L"VS Code'da aç"), tools_.code, 0));
        const std::wstring& devenv = tools_.devenv(vs_choice());
        if (!devenv.empty()) list.push_back(make_action(L"dir-vs", loc(L"Open in Visual Studio (Open Folder)", L"Visual Studio'da aç (Open Folder)"), devenv, 0));
        add_solution_actions(item.path, list);
        list.push_back(make_action(L"file-terminal", loc(L"Open in terminal", L"Terminalde aç"), {}, kGlyphTerminal, item.path));
        list.push_back(make_action(L"file-copy", loc(L"Copy path", L"Yolu kopyala"), {}, kGlyphCopy, item.path));
        list.push_back(make_action(L"inside", loc(L"Search inside…", L"İçinde ara…"), {}, kGlyphInside, loc(L"text and file names", L"metin ve dosya adı")));
        list.push_back(make_action(L"inside-leave-out", loc(L"Leave out of searches…", L"Aramalarda hariç tut…"), {}, kGlyphIgnore));
        if (bool user = false; !in_path(item.path, &user)) list.push_back(make_action(L"path-add", loc(L"Add to PATH", L"PATH'e ekle"), {}, kGlyphPathAdd));
        else if (user) list.push_back(make_action(L"path-remove", loc(L"Take out of PATH", L"PATH'ten çıkar"), {}, kGlyphDelete));
        if (file_index_ && !file_index_->is_indexed_dir(item.path))  // its files are not found yet
            list.push_back(make_action(L"search-add", loc(L"Search its files too", L"İçindeki dosyaları da ara"), {}, kGlyphFind, L"search.folders"));
        return list;
    }

    const std::wstring ext = lower_ext(item.path);
    const bool script = is_script_extension(ext);
    if ((ext == L".exe" || ext == L".lnk") && running_window(item))
        list.push_back(with_icon_of_item(make_action(L"bring-running", loc(L"Bring the running window here", L"Açık pencereyi buraya getir"), {},
                                                     0, loc(L"Current virtual desktop, same monitor", L"Bulunduğun sanal masaüstü, aynı monitör"))));
    Item run = with_icon_of_item(
        make_action(script ? L"file-run" : L"file-open", script ? loc(L"Run", L"Çalıştır") : loc(L"Open", L"Aç"), {}, kGlyphPlay, item.path));
    Item edit = make_action(L"file-edit", fmt(loc(L"Edit — {}", L"Düzenle — {}"), editor_name), editor_exe, 0, item.path);
    if (script && store_.current()->get_string(keys::kScriptAction) == "edit") {
        list.push_back(std::move(edit));
        list.push_back(std::move(run));
    } else {
        list.push_back(std::move(run));
        list.push_back(std::move(edit));
    }
    if (script) list.push_back(make_action(L"file-admin", loc(L"Run as administrator", L"Yönetici olarak çalıştır"), {}, kGlyphAdmin));
    else list.push_back(make_action(L"file-openas", loc(L"Open with…", L"Birlikte aç…"), {}, kGlyphOpenWith));
    list.push_back(make_action(L"file-location", loc(L"Show file location", L"Dosya konumunu göster"), tools_.explorer, 0, dir));
    list.push_back(make_action(L"file-terminal", loc(L"Terminal in this folder", L"Bu klasörde terminal"), {}, kGlyphTerminal, dir));
    list.push_back(make_action(L"file-copy", loc(L"Copy path", L"Yolu kopyala"), {}, kGlyphCopy, item.path));
    if ((ext == L".exe" || ext == L".lnk") && can_close(item)) list.push_back(make_action(L"app-close", loc(L"Close", L"Kapat"), {}, kGlyphEnd, loc(L"it is running", L"çalışıyor")));
    list.push_back(make_action(L"inside-leave-out", loc(L"Leave out of searches…", L"Aramalarda hariç tut…"), {}, kGlyphIgnore));
    list.push_back(make_action(L"who-uses", loc(L"Who is using it?", L"Kim kullanıyor?"), {}, kGlyphLock));
    if (ext == L".exe" && !in_path(dir)) list.push_back(make_action(L"path-add", loc(L"Add its folder to PATH", L"Klasörünü PATH'e ekle"), {}, kGlyphPathAdd, dir));
    if (file_index_ && !file_index_->is_indexed_dir(dir))  // found on the disks: the others beside it are not known yet
        list.push_back(make_action(L"search-add", loc(L"Search the files of this folder too", L"Bu klasördeki dosyaları da ara"), {}, kGlyphFind, dir));
    return list;
}

// "Search its files too": adds a folder to search.folders in settings.yaml, in place.
void App::add_search_folder(const std::wstring& path) {
    const std::wstring name = std::filesystem::path(path).filename().empty() ? path : std::filesystem::path(path).filename().wstring();
    std::optional<std::string> text = settings_text_;
    auto add = [&](const std::string& folder, int64_t priority, int64_t depth) {
        if (text) text = add_yaml_object(*text, keys::kSearchFolders, {{"path", folder}, {"priority", priority}, {"depth", depth}});
    };
    // Not in the file: the default folders are in use, and must stay.
    if (store_.current()->line(keys::kSearchFolders) == 0)
        for (const auto& o : store_.current()->get_objects(keys::kSearchFolders))
            add(o.find("path")->as_string(), o.find("priority")->as_int(), o.find("depth")->as_int());
    add(narrow(path), 0, 8);
    if (!text) {  // "folders: [{…}]"
        notify(name, loc(L"search.folders is written on one line: add the folder there by hand.", L"search.folders tek satırda yazılmış: klasörü oraya elle ekle."),
               Tray::Balloon::Warning);
        open_setting_in_file(keys::kSearchFolders);
        return;
    }
    if (commit_settings_text(keys::kSearchFolders, *text, std::string(keys::kSearchFolders) + " + " + narrow(path))) {
        notify(name, loc(L"Its files are found from now on (search.folders).", L"İçindeki dosyalar artık aranıyor (search.folders)."), Tray::Balloon::Info);
    } else {
        const auto error = setting_errors_.find(keys::kSearchFolders);
        notify(name, error == setting_errors_.end() ? std::wstring() : error->second, Tray::Balloon::Warning);
    }
    launcher_.back_to_results();
}

bool App::run_file_action(const Item& item, const std::wstring& action) {
    if (item.kind != ItemKind::File && item.kind != ItemKind::Folder) return false;
    // Folder-level actions reuse the repository implementations on the right directory.
    auto as_dir_item = [&](const std::wstring& dir) {
        Item d;
        d.kind = ItemKind::Repo;
        d.title = std::filesystem::path(dir).filename().wstring();
        d.path = dir;
        d.target = dir;
        return d;
    };
    const std::wstring dir = item.kind == ItemKind::Folder ? item.path : std::filesystem::path(item.path).parent_path().wstring();
    if (action == L"file-run") run_script(item, false);
    else if (action == L"search-add") add_search_folder(dir);
    else if (action == L"file-admin") run_script(item, true);
    else if (action == L"file-open") open_file(item, LaunchMode::Normal);
    else if (action == L"file-edit") edit_file(item);
    else if (action == L"file-location") open_file(item, LaunchMode::OpenLocation);
    else if (action == L"file-openas") run_detached(item.path, {}, dir, false, item.title, L"openas");
    else if (action == L"file-copy") {
        copy_to_clipboard(hwnd_, item.path);
        launcher_.hide();
    } else if (action == L"dir-open") open_file(item, LaunchMode::Normal);
    else if (action == L"file-terminal") run_action(as_dir_item(dir), L"terminal");
    else if (action == L"dir-code") run_action(as_dir_item(dir), L"code");
    else if (action == L"dir-vs") run_action(as_dir_item(dir), L"vs");
    else return false;
    return true;
}

// Solutions in the folder itself (not below it): Open Folder / CMake is the usual way, a
// solution is offered next to it for the projects that also have one.
void App::add_solution_actions(const std::wstring& dir, std::vector<Item>& list) const {
    if (may_block(dir)) return;  // Ctrl+K must not wait for an unreachable server
    std::vector<std::wstring> solutions;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::wstring ext = lower_ext(it->path().wstring());
        if ((ext == L".sln" || ext == L".slnx") && it->is_regular_file(ec)) solutions.push_back(it->path().wstring());
    }
    std::sort(solutions.begin(), solutions.end());
    const std::wstring& devenv = tools_.devenv(vs_choice());
    for (const auto& sln : solutions)
        list.push_back(make_action(L"vs-sln:" + sln,
                                   fmt(loc(L"Open {} in Visual Studio", L"{} — Visual Studio'da aç"), std::filesystem::path(sln).filename().wstring()),
                                   devenv.empty() ? sln : devenv, 0, loc(L"Solution; already open: brought to the front", L"Solution; zaten açıksa öne getirilir")));
}

void App::open_solution(const std::wstring& sln) {
    launcher_.hide();
    AllowSetForegroundWindow(ASFW_ANY);  // Visual Studio activates its own window
    VsJob job;
    job.kind = VsJob::Kind::OpenSolution;
    job.file = sln;
    job.dte_version = vs_choice() == "vs2022" ? L"17.0" : L"18.0";
    pending_solution_[vs_->submit(std::move(job))] = sln;
}

// ---------------------------------------------------------------------------------------------
// Running programs

std::wstring App::exe_of(const Item& item) const {
    std::wstring path = item.path;
    if (item.kind == ItemKind::File && lower_ext(path) == L".lnk") path = shortcut_target(path);
    return lower_ext(path) == L".exe" ? path : std::wstring();
}

bool App::wants_running_window(const Item& item) const {
    if (bring_running_patterns_.empty()) return false;
    const std::wstring exe = exe_of(item);
    const std::wstring exe_name = fold(std::filesystem::path(exe).filename().wstring());
    for (const auto& p : bring_running_patterns_)
        if ((!exe_name.empty() && glob_match(p, exe_name)) || glob_match(p, item.title_folded)) return true;
    return false;
}

HWND App::running_window(const Item& item) const {
    const std::wstring exe = exe_of(item);
    return exe.empty() ? nullptr : find_program_window(std::filesystem::path(exe).filename().wstring());
}

bool App::bring_running(const Item& item) {
    const HWND hwnd = running_window(item);
    if (!hwnd) return false;
    launcher_.hide();
    std::wstring note;
    bring_window_here(hwnd, &note);
    log_line(L"[apps] brought the running window of " + item.title + (note.empty() ? L"" : L": " + note));
    return true;
}

}  // namespace kamil
