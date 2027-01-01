// Preview pane (Ctrl+I): the details of the selected result.
//
// Everything here runs while the launcher draws, so it only uses what is already in memory. Files
// and folders are read on a thread of their own (a slow network share must not hold up the UI);
// the pane shows "Loading…" until the result arrives.

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <thread>

#include "app/app.h"
#include "core/i18n.h"
#include "core/path_input.h"
#include "core/text.h"
#include "platform/local_time.h"

namespace kamil {

namespace {

constexpr size_t kHeadBytes = 4096;
constexpr size_t kChildren = 12;
constexpr ULONGLONG kStaleMs = 10'000;

FilePreview read_file_preview(const std::wstring& path) {
    FilePreview p;
    p.path = path;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa)) return p;
    p.exists = true;
    p.dir = (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    p.size = (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
    p.modified = fa.ftLastWriteTime;
    if (p.dir) {
        const DirListing listing = list_directory(path, 5000);
        std::vector<const DirEntry*> entries;
        for (const auto& e : listing.entries) {
            (e.is_dir ? p.folders : p.files)++;
            entries.push_back(&e);
        }
        p.truncated = listing.truncated;
        const size_t n = std::min(kChildren, entries.size());
        std::partial_sort(entries.begin(), entries.begin() + static_cast<std::ptrdiff_t>(n), entries.end(), [](const DirEntry* a, const DirEntry* b) {
            if (a->is_dir != b->is_dir) return a->is_dir;
            return a->folded < b->folded;
        });
        for (size_t i = 0; i < n; ++i) p.children.emplace_back(entries[i]->name, entries[i]->is_dir);
        return p;
    }
    if (p.size == 0) {
        p.text = true;
        p.whole = true;
        return p;
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return p;
    std::string bytes(kHeadBytes, '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(h);
    if (!ok) return p;
    bytes.resize(read);
    p.whole = read >= p.size;
    if (auto text = text_preview(bytes, p.whole)) {
        p.text = true;
        p.head = std::move(*text);
        if (p.whole) p.lines = static_cast<size_t>(std::count(bytes.begin(), bytes.end(), '\n')) + (bytes.back() != '\n' ? 1 : 0);
    }
    return p;
}

int64_t to_unix(const FILETIME& ft) {
    const uint64_t t = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return t ? static_cast<int64_t>(t / 10'000'000ULL) - 11'644'473'600LL : 0;
}

// "today 12:30", "yesterday 17:40", "12.03.2026 10:00" (local time).
std::wstring when_text(int64_t unix_seconds) {
    if (unix_seconds <= 0) return L"—";
    const uint64_t t = (static_cast<uint64_t>(unix_seconds) + 11'644'473'600ULL) * 10'000'000ULL;
    FILETIME ft{static_cast<DWORD>(t), static_cast<DWORD>(t >> 32)}, local{};
    SYSTEMTIME st{}, now{};
    FileTimeToLocalFileTime(&ft, &local);
    FileTimeToSystemTime(&local, &st);
    GetLocalTime(&now);
    wchar_t clock[8];
    swprintf(clock, 8, L"%02u:%02u", st.wHour, st.wMinute);
    auto day_number = [](const SYSTEMTIME& s) {  // days since a fixed point, for "yesterday"
        FILETIME f{};
        SystemTimeToFileTime(&s, &f);
        return ((static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / (864'000'000'000ULL);
    };
    SYSTEMTIME d1 = st, d2 = now;
    d1.wHour = d1.wMinute = d1.wSecond = d1.wMilliseconds = 0;
    d2.wHour = d2.wMinute = d2.wSecond = d2.wMilliseconds = 0;
    const uint64_t a = day_number(d1), b = day_number(d2);
    if (a == b) return fmt(loc(L"today {}", L"bugün {}"), clock);
    if (a + 1 == b) return fmt(loc(L"yesterday {}", L"dün {}"), clock);
    wchar_t date[32];
    swprintf(date, 32, L"%02u.%02u.%04u %ls", st.wDay, st.wMonth, st.wYear, clock);
    return date;
}

std::wstring size_text(uint64_t bytes) {
    wchar_t buf[32];
    if (bytes < 1024) swprintf(buf, 32, L"%llu B", static_cast<unsigned long long>(bytes));
    else if (bytes < 1024ULL * 1024) swprintf(buf, 32, L"%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    else if (bytes < 1024ULL * 1024 * 1024) swprintf(buf, 32, L"%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    else swprintf(buf, 32, L"%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

constexpr wchar_t kGlyphFolderSmall = 0xE8B7;  // Segoe MDL2: Folder
constexpr wchar_t kGlyphPage = 0xE7C3;         // Segoe MDL2: Page

}  // namespace

// Reader threads at once: holding an arrow key must not start one thread per file. A read that
// hangs (network share) stops counting after kPreviewRetryMs.
constexpr size_t kPreviewThreads = 2;
constexpr ULONGLONG kPreviewRetryMs = 30'000;

size_t App::preview_reads() const {
    const ULONGLONG now = GetTickCount64();
    return static_cast<size_t>(std::count_if(preview_pending_.begin(), preview_pending_.end(),
                                             [&](const auto& p) { return now - p.second < kPreviewRetryMs; }));
}

void App::start_preview_read(const std::wstring& path) {
    const ULONGLONG now = GetTickCount64();
    preview_pending_[path] = now;
    const HWND target = hwnd_;
    std::thread([path, target, now] {
        auto p = new FilePreview(read_file_preview(path));
        p->tick = now;
        post_owned(target, WM_KAMIL_PREVIEW_READY, p);
    }).detach();
}

void App::on_file_preview(std::unique_ptr<FilePreview> preview) {
    preview_pending_.erase(preview->path);
    if (!preview_next_.empty() && preview_reads() < kPreviewThreads) {
        const std::wstring next = std::move(preview_next_);
        preview_next_.clear();
        if (next != preview->path) start_preview_read(next);
    }
    if (file_previews_.size() > 256) file_previews_.clear();  // a simple bound; entries are re-read on demand
    file_previews_[preview->path] = std::move(*preview);
    if (launcher_.visible()) launcher_.refresh_footer();  // redraws the pane
}

Preview App::preview_for(const Item& item) {
    Preview pv;
    auto add = [&](std::wstring key, std::wstring value, RowTag::Tone tone = RowTag::Tone::Normal) {
        if (!value.empty()) pv.meta.push_back({std::move(key), std::move(value), tone});
    };
    auto parent_of = [](const std::wstring& path) { return std::filesystem::path(path).parent_path().wstring(); };
    auto alias_of = [&]() -> std::wstring {
        for (const auto& a : search_options_.aliases)
            if (!a.alias_folded.empty() && a.target_folded == item.title_folded) return a.alias_folded;
        return {};
    };
    auto last_use = [&] {
        const int64_t last = usage_.last_used(item.key);
        return last ? when_text(last) : std::wstring(loc(L"not yet", L"henüz yok"));
    };

    if (item.kind == ItemKind::Note) {
        add_note_preview(item, pv);
        return pv;
    }
    if (add_inside_preview(item, pv) || add_system_preview(item, pv)) return pv;
    switch (item.kind) {
        case ItemKind::Repo: {
            const RepoState* state = nullptr;
            if (auto it = repo_states_.find(item.path); it != repo_states_.end()) state = &it->second;
            const bool git = std::any_of(repos_.begin(), repos_.end(), [&](const RepoInfo& r) { return r.path == item.path && r.git; });
            if (git) {
                if ((!state || !state->log_valid || GetTickCount64() - state->tick > 5000) && git_) git_->request(item.path, true);
                std::string branch = state ? state->head.display() : std::string();
                if (branch.empty())
                    for (const auto& r : repos_)
                        if (r.path == item.path) branch = r.branch;
                add(loc(L"Branch", L"Dal"), widen(branch));
                if (state && state->status.valid) {
                    const GitStatus& st = state->status;
                    if (st.conflicts) add(loc(L"Conflicts", L"Çakışma"), std::to_wstring(st.conflicts), RowTag::Tone::Orange);
                    if (st.changes() == 0) add(loc(L"Changes", L"Değişiklik"), loc(L"clean", L"temiz"), RowTag::Tone::Green);
                    else add(loc(L"Changes", L"Değişiklik"), std::to_wstring(st.changes()), RowTag::Tone::Orange);
                    add(loc(L"Remote branch", L"Uzak dal"), fmt(loc(L"↑{} to push · ↓{} to pull", L"↑{} gönderilecek · ↓{} alınacak"), std::to_wstring(st.ahead), std::to_wstring(st.behind)));
                } else {
                    pv.note = loc(L"Reading git status…", L"Git durumu okunuyor…");
                }
            }
            if (auto it = projects_.find(item.path); it != projects_.end()) {
                const ProjectView& v = it->second;
                if (v.active()) add(L"Preset", v.preset_name());
                if (!v.executables.empty()) add(loc(L"Target", L"Hedef"), v.target_name());
                if (!v.com.empty()) add(L"COM", v.com);
                if (!v.problem.empty()) add(loc(L"Note", L"Not"), v.problem, RowTag::Tone::Orange);
            }
            // Visual Studio: the job running now, else the last one that finished, as the status strip.
            using St = PreviewStatus::State;
            for (const auto& j : jobs_)
                if (j.root == item.path) {
                    pv.status.state = St::Running;
                    if (j.running) {
                        const ULONGLONG sec = (GetTickCount64() - j.started) / 1000;
                        wchar_t clock[16];
                        swprintf(clock, 16, L"%llu:%02llu", sec / 60, sec % 60);
                        pv.status.title = j.text.empty() ? job_title(j) : j.text;
                        pv.status.detail = clock;
                    } else {
                        pv.status.title = fmt(loc(L"{} queued", L"{} sırada"), job_title(j));
                    }
                    break;
                }
            if (auto pj = project_jobs_.find(item.path); pj != project_jobs_.end() && pv.status.state == St::None) {
                const ProjectJob& j = pj->second;
                pv.status.state = j.cancelled ? St::Cancelled : j.ok ? St::Success : St::Failure;
                std::wstring what = vs_job_verb(j.kind);
                if (!j.label.empty()) what += L" " + j.label;
                pv.status.title = what + L" " + std::wstring(j.cancelled ? loc(L"cancelled", L"iptal edildi") : j.ok ? loc(L"succeeded", L"başarılı") : loc(L"failed", L"başarısız"));
                std::wstring detail;
                if (!j.cancelled)
                    detail = fmt(loc(L"{} errors · {} warnings", L"{} hata · {} uyarı"), std::to_wstring(j.errors), std::to_wstring(j.warnings));
                if (j.ms >= 1000) {
                    const ULONGLONG sec = j.ms / 1000;
                    detail += (detail.empty() ? L"" : L" · ") + (sec < 60 ? fmt(loc(L"{} s", L"{} sn"), std::to_wstring(sec))
                                                                         : fmt(loc(L"{} min {} s", L"{} dk {} sn"), std::to_wstring(sec / 60), std::to_wstring(sec % 60)));
                }
                detail += (detail.empty() ? L"" : L" · ") + when_text(j.finished);
                pv.status.detail = detail;
                pv.status.code = j.first_error;
            }
            {  // what is to do there
                const std::vector<Note> notes = notes_.notes();
                const auto open = project_notes(item.title, notes);
                for (size_t i = 0; i < std::min<size_t>(3, open.size()); ++i)
                    pv.meta.push_back({i ? std::wstring() : std::wstring(loc(L"To do", L"Yapılacak")), open[i]->text,
                                       note_late(*open[i], local_now()) ? RowTag::Tone::Orange : RowTag::Tone::Normal});
            }
            add(loc(L"Folder", L"Klasör"), item.path);
            add(loc(L"Last used", L"Son kullanım"), last_use());
            if (state && !state->commits.empty()) {
                pv.list_title = loc(L"Recent commits", L"Son commit'ler");
                for (const auto& c : state->commits) pv.list.push_back({widen(c.hash), widen(c.subject), when_text(c.time), 0});
            }
            break;
        }
        case ItemKind::File:
        case ItemKind::Folder: {
            const ULONGLONG now = GetTickCount64();
            auto it = file_previews_.find(item.path);
            const bool stale = it == file_previews_.end() || now - it->second.tick > kStaleMs;
            if (stale) {
                auto pending = preview_pending_.find(item.path);
                if (pending == preview_pending_.end() || now - pending->second > kPreviewRetryMs) {  // a hung share: another try later
                    if (preview_reads() < kPreviewThreads) start_preview_read(item.path);
                    else preview_next_ = item.path;  // only the latest waits
                }
            }
            if (it == file_previews_.end()) {
                add(loc(L"Location", L"Konum"), parent_of(item.path));
                pv.note = loc(L"Loading…", L"Yükleniyor…");
                break;
            }
            const FilePreview& f = it->second;
            if (!f.exists) {
                pv.note = loc(L"Not found (moved or deleted?)", L"Bulunamadı (taşındı ya da silindi mi?)");
                break;
            }
            if (f.dir) {
                add(loc(L"Location", L"Konum"), parent_of(item.path));
                add(loc(L"Items", L"Öğe sayısı"),
                    fmt(loc(L"{} folders, {} files", L"{} klasör, {} dosya"), std::to_wstring(f.folders), std::to_wstring(f.files)) +
                        (f.truncated ? L"+" : L""));
                add(loc(L"Last modified", L"Son değişiklik"), when_text(to_unix(f.modified)));
                pv.list_title = loc(L"Contents", L"İçindekiler");
                for (const auto& [name, is_dir] : f.children) pv.list.push_back({{}, name, {}, is_dir ? kGlyphFolderSmall : kGlyphPage});
                if (f.folders + f.files > f.children.size())
                    pv.note = fmt(loc(L"and {} more", L"ve {} tane daha"), std::to_wstring(f.folders + f.files - f.children.size()));
                break;
            }
            if (f.text) pv.code = f.head;
            add(loc(L"Location", L"Konum"), parent_of(item.path));
            std::wstring ext = std::filesystem::path(item.path).extension().wstring();
            for (auto& c : ext) c = static_cast<wchar_t>(towupper(c));
            if (ext.size() > 1) add(loc(L"Type", L"Tür"), fmt(loc(L"{} file", L"{} dosyası"), ext.substr(1)));
            std::wstring size = size_text(f.size);
            if (f.whole && f.text && f.lines) size += fmt(loc(L" · {} lines", L" · {} satır"), std::to_wstring(f.lines));
            add(loc(L"Size", L"Boyut"), size);
            add(loc(L"Last modified", L"Son değişiklik"), when_text(to_unix(f.modified)));
            if (item.line > 0) add(loc(L"Line", L"Satır"), std::to_wstring(item.line));
            if (!f.text && f.size > 0) pv.note = loc(L"No text preview (binary file)", L"Metin önizlemesi yok (ikili dosya)");
            break;
        }
        case ItemKind::Conversion:  // every equivalent; Enter copies the first, Ctrl+K any of them
            if (conv_)
                for (const auto& [unit, value] : conv_->table) add(unit, value);
            break;
        case ItemKind::App:
            add(loc(L"Path", L"Yol"), item.path.empty() ? item.target : item.path);
            add(loc(L"Last used", L"Son kullanım"), last_use());
            add(loc(L"Alias", L"Takma ad"), alias_of());
            break;
        default:
            add_remote_preview(item, pv);
            add(loc(L"Last used", L"Son kullanım"), last_use());
            add(loc(L"Alias", L"Takma ad"), alias_of());
            break;
    }
    return pv;
}

}  // namespace kamil
