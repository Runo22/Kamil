#include "core/disk_search.h"

#include <algorithm>
#include <map>
#include <mutex>

#include "test.h"

using namespace kamil;

namespace {

// A disk that exists in memory only: "C:\a\b.txt" lines, a folder ends with '\', a link with '>'.
class Disk {
public:
    explicit Disk(std::initializer_list<const wchar_t*> paths) {
        for (const std::wstring path : paths) add(path);
    }
    void add(const std::wstring& path) {
        for (size_t at = path.find(L'\\'); at != std::wstring::npos;) {
            const size_t next = path.find(L'\\', at + 1);
            const std::wstring dir = at == 2 ? path.substr(0, 3) : path.substr(0, at);
            std::wstring name = path.substr(at + 1, next == std::wstring::npos ? next : next - at - 1);
            if (!name.empty()) {
                const bool link = name.back() == L'>';
                if (link) name.pop_back();
                folders_[dir][name] = {next != std::wstring::npos || link, link};
            }
            at = next;
        }
    }
    ListFolder list() {
        return [this](const std::wstring& dir, const std::function<void(const FolderEntry&)>& entry) {
            {
                const std::lock_guard lock(mutex_);
                opened.push_back(dir);
            }
            if (const auto it = folders_.find(dir); it != folders_.end())
                for (const auto& [name, e] : it->second) entry({name, e.first, e.second});
        };
    }
    std::vector<std::wstring> opened;

private:
    std::mutex mutex_;
    std::map<std::wstring, std::map<std::wstring, std::pair<bool, bool>>> folders_;
};

struct Outcome {
    std::vector<std::wstring> paths;  // in the order they came
    DiskProgress last;
    bool has(const wchar_t* path) const { return std::count(paths.begin(), paths.end(), path) == 1; }
};

Outcome run(Disk& disk, DiskSearchRequest request) {
    Outcome out;
    const std::atomic<bool> cancel{false};
    search_disks(request, disk.list(), cancel, [&](std::vector<DiskHit>&& hits, const DiskProgress& p) {
        for (auto& h : hits) out.paths.push_back(std::move(h.path));
        out.last = p;
    });
    return out;
}

}  // namespace

TEST(disk_search_finds_files_anywhere) {
    Disk disk{L"C:\\Users\\me\\Downloads\\invoice_2026.pdf", L"C:\\old\\backup\\2019\\Invoice.docx", L"D:\\archive\\invoices\\", L"D:\\archive\\x.txt", L"C:\\Windows\\invoice.dll"};
    const Outcome o = run(disk, {.query = L"invoice", .roots = {L"C:\\Users\\me", L"C:\\", L"D:\\"}, .later = {L"C:\\Windows"}});
    CHECK(o.has(L"C:\\Users\\me\\Downloads\\invoice_2026.pdf") && o.has(L"C:\\old\\backup\\2019\\Invoice.docx") && o.has(L"D:\\archive\\invoices") && o.has(L"C:\\Windows\\invoice.dll"));
    CHECK_EQ(o.paths.size(), 4u);
    CHECK(o.last.done && !o.last.full);
    CHECK_EQ(o.last.seen, 13u);
    // Every folder is opened once, although C:\Users\me and C:\Windows lie in C:\.
    std::sort(disk.opened.begin(), disk.opened.end());
    CHECK(std::adjacent_find(disk.opened.begin(), disk.opened.end()) == disk.opened.end());
}

TEST(disk_search_order) {
    // One thread, so that the order is certain: near the top first, what Windows and the programs have at the end.
    Disk disk{L"C:\\Program Files\\Vendor\\config.ini", L"C:\\Program Files\\config.txt", L"C:\\a\\b\\c\\d\\config.json", L"C:\\work\\config.yaml"};
    const Outcome o = run(disk, {.query = L"config", .roots = {L"C:\\"}, .later = {L"C:\\Program Files"}, .threads = 1});
    CHECK_EQ(o.paths.size(), 4u);
    std::vector<size_t> at;
    for (const wchar_t* last : {L"config.yaml", L"config.json", L"config.txt", L"config.ini"})
        at.push_back(static_cast<size_t>(std::find_if(disk.opened.begin(), disk.opened.end(), [&](const std::wstring& d) {
                                             return std::any_of(o.paths.begin(), o.paths.end(), [&](const std::wstring& p) { return p == d + L"\\" + last; });
                                         }) - disk.opened.begin()));
    CHECK(std::is_sorted(at.begin(), at.end()) && at.back() < disk.opened.size());
}

TEST(disk_search_folders_nobody_means) {
    Disk disk{L"C:\\web\\node_modules\\lib\\config.js", L"C:\\web\\.git\\config", L"C:\\web\\.cache\\config.bin", L"C:\\web\\a\\b\\c\\d\\config.json"};
    const Outcome o = run(disk, {.query = L"config", .roots = {L"C:\\"}, .later_names = {L"node_modules", L".*"}, .threads = 1});
    CHECK_EQ(o.paths.size(), 3u);
    CHECK(!o.has(L"C:\\web\\.git\\config"));
    auto at = [&](const wchar_t* dir) { return std::find(disk.opened.begin(), disk.opened.end(), dir) - disk.opened.begin(); };
    CHECK(at(L"C:\\web\\a\\b\\c\\d") < at(L"C:\\web\\node_modules") && at(L"C:\\web\\a\\b\\c\\d") < at(L"C:\\web\\.cache"));
    CHECK(static_cast<size_t>(at(L"C:\\web\\node_modules\\lib")) < disk.opened.size());  // later, but not left out
}

TEST(disk_search_matching) {
    Disk disk{L"C:\\work\\sensor\\src\\main.cpp", L"C:\\work\\motor\\src\\main.cpp", L"C:\\work\\sensor\\uart_dma.cpp", L"C:\\x\\harmonica_tin.cpp", L"C:\\x\\hostname.service", L"C:\\x\\hosts"};
    const Outcome words = run(disk, {.query = L"sensor main", .roots = {L"C:\\"}});
    CHECK(words.has(L"C:\\work\\sensor\\src\\main.cpp") && !words.has(L"C:\\work\\motor\\src\\main.cpp"));  // a word may be a folder
    const Outcome joined = run(disk, {.query = L"uartdma", .roots = {L"C:\\"}});
    CHECK(joined.has(L"C:\\work\\sensor\\uart_dma.cpp"));
    CHECK_EQ(joined.paths.size(), 1u);
    CHECK_EQ(run(disk, {.query = L"hosts", .roots = {L"C:\\"}}).paths.size(), 1u);  // not "host" + "s" of hostname.service
    CHECK_EQ(run(disk, {.query = L"ma", .roots = {L"C:\\"}}).paths.size(), 3u);     // two letters: side by side as well (twice main, uart_dma)
    CHECK(!run(disk, {.query = L"main", .roots = {L"C:\\"}}).has(L"C:\\x\\harmonica_tin.cpp"));  // letters from all over the name
    CHECK(run(disk, {.query = L"  ", .roots = {L"C:\\"}}).paths.empty());
}

TEST(disk_search_links_limit_and_cancel) {
    Disk disk{L"C:\\loop>", L"C:\\a\\back>", L"C:\\a\\loop.txt"};
    const Outcome links = run(disk, {.query = L"loop", .roots = {L"C:\\"}});
    CHECK(links.has(L"C:\\loop") && links.has(L"C:\\a\\loop.txt"));
    CHECK(std::find(disk.opened.begin(), disk.opened.end(), L"C:\\loop") == disk.opened.end());  // listed, not entered

    Disk many{};
    for (int d = 0; d < 30; ++d)
        for (int f = 0; f < 30; ++f) many.add(L"C:\\d" + std::to_wstring(d) + L"\\file" + std::to_wstring(f) + L".txt");
    const Outcome cut = run(many, {.query = L"file", .roots = {L"C:\\"}, .limit = 100});
    CHECK_EQ(cut.paths.size(), 100u);
    CHECK(cut.last.full && cut.last.done);
    CHECK_EQ(run(many, {.query = L"file", .roots = {L"C:\\"}}).paths.size(), 900u);

    std::atomic<bool> cancel{false};
    bool reported = false;
    search_disks({.query = L"file", .roots = {L"C:\\"}},
                 [&](const std::wstring& dir, const std::function<void(const FolderEntry&)>& entry) {
                     cancel = true;
                     many.list()(dir, entry);
                 },
                 cancel, [&](std::vector<DiskHit>&&, const DiskProgress& p) { reported |= p.done; });
    CHECK(!reported);  // given up: nobody waits for the end
}
