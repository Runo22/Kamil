#include "core/disk_search.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_set>
#include <utility>

#include "core/fuzzy.h"
#include "core/search.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr int kFolderLetter = 12;  // as in the file index: a word found in the folders above the name
constexpr int kDirPenalty = 4;
constexpr auto kReportEvery = std::chrono::milliseconds(100);

// The query, for one thread (a matcher has scratch buffers).
class NameSearch {
public:
    explicit NameSearch(const std::wstring& query) : matcher_(query) {
        for (const auto& w : matcher_.words()) {
            piece_ = std::min(piece_, w.size());
            if (matcher_.words().size() > 1) words_.push_back({w, FuzzyMatcher(w)});
        }
    }

    void enter(std::wstring_view dir) { folder_ = words_.empty() ? std::wstring() : fold(dir); }

    std::optional<int> score(std::wstring_view name, bool is_dir) {
        folded_.resize(name.size());
        for (size_t i = 0; i < name.size(); ++i) folded_[i] = fold_char(name[i]);
        const uint64_t mask = char_mask(folded_);
        std::optional<int> best;
        if ((mask & matcher_.mask()) == matcher_.mask() && (best = matcher_.match(name, folded_, &positions_)))
            if (in_small_pieces() || matcher_.scattered(name, folded_, positions_)) best.reset();
        if (!best && !words_.empty()) best = by_words(name);
        if (best && is_dir) *best -= kDirPenalty;
        return best;
    }

private:
    struct Word {
        std::wstring text;
        FuzzyMatcher matcher;
    };

    // Stricter than the index, which knows only the user's own files: among a million names "host" + "s" would find
    // "systemd-hostnamed.service". "sensorconfig" still finds "sensor_config.h".
    bool in_small_pieces() const {
        size_t run = 1;
        for (size_t i = 1; i < positions_.size(); ++i) {
            if (positions_[i] == positions_[i - 1] + 1) ++run;
            else if (run < piece_) return true;
            else run = 1;
        }
        return run < piece_;
    }

    std::optional<int> by_words(std::wstring_view name) {
        int sum = 0;
        bool in_name = false;
        for (const Word& w : words_) {
            if (folded_.find(w.text) != std::wstring::npos) {
                sum += w.matcher.match(name, folded_).value_or(0);
                in_name = true;
            } else if (in_folder(w.text)) {
                sum += static_cast<int>(w.text.size()) * kFolderLetter;
            } else {
                return std::nullopt;
            }
        }
        return in_name ? std::optional(sum) : std::nullopt;
    }

    // Short words only at the start of a part of the path: "s" is somewhere in nearly every one.
    bool in_folder(std::wstring_view word) const {
        for (size_t at = folder_.find(word); at != std::wstring::npos; at = folder_.find(word, at + 1))
            if (word.size() >= 3 || at == 0 || is_separator(folder_[at - 1])) return true;
        return false;
    }

    FuzzyMatcher matcher_;
    size_t piece_ = 3;         // letters that must be found side by side
    std::vector<Word> words_;  // empty: a single word, folders do not count
    std::wstring folder_, folded_;
    std::vector<uint16_t> positions_;
};

struct Shared {
    std::mutex mutex;
    std::condition_variable work, news;
    std::deque<std::wstring> now, later;
    size_t busy = 0;     // threads that may still add folders
    size_t running = 0;  // threads
    std::vector<DiskHit> found;
    size_t hits = 0, seen = 0;
    bool stop = false, full = false;
};

}  // namespace

void search_disks(const DiskSearchRequest& request, const ListFolder& list, const std::atomic<bool>& cancel,
                  const std::function<void(std::vector<DiskHit>&& hits, const DiskProgress& progress)>& report) {
    Shared s;
    // Folders that have their own place in the queues are not entered from above as well.
    std::unordered_set<std::wstring> own;
    size_t longest = 0;
    for (const auto* folders : {&request.roots, &request.later}) {
        for (const auto& f : *folders) {
            std::wstring key = normalize_folder(f);
            if (key.empty()) continue;
            longest = std::max(longest, key.size());
            if (own.insert(std::move(key)).second) (folders == &request.roots ? s.now : s.later).push_back(f);
        }
    }
    if (FuzzyMatcher(request.query).empty()) {
        s.now.clear();
        s.later.clear();
    }

    auto walk = [&] {
        NameSearch names(request.query);
        std::vector<std::wstring> folders, postponed;
        std::vector<DiskHit> hits;
        std::unique_lock lock(s.mutex);
        for (;;) {
            s.work.wait(lock, [&] { return s.stop || !s.now.empty() || !s.later.empty() || s.busy == 0; });
            if (s.stop || (s.now.empty() && s.later.empty())) break;
            const bool late = s.now.empty();
            auto& queue = late ? s.later : s.now;
            const std::wstring dir = std::move(queue.front());
            queue.pop_front();
            ++s.busy;
            lock.unlock();

            folders.clear();
            postponed.clear();
            hits.clear();
            size_t seen = 0;
            const std::wstring base = dir.empty() || dir.back() == L'\\' || dir.back() == L'/' ? dir : dir + L'\\';
            names.enter(dir);
            if (!cancel) {
                list(dir, [&](const FolderEntry& e) {
                    ++seen;
                    const auto score = names.score(e.name, e.is_dir);
                    if (!score && !e.is_dir) return;
                    std::wstring path = base + std::wstring(e.name);
                    if (score) hits.push_back({path, e.is_dir, *score});
                    if (!e.is_dir || e.link || (path.size() <= longest && own.contains(normalize_folder(path)))) return;
                    const std::wstring name = fold(e.name);
                    if (name == L".git") return;
                    const bool wait = late || std::any_of(request.later_names.begin(), request.later_names.end(),
                                                          [&](const std::wstring& pattern) { return glob_match(pattern, name); });
                    (wait ? postponed : folders).push_back(std::move(path));
                });
            }

            lock.lock();
            --s.busy;
            s.seen += seen;
            for (auto& f : folders) s.now.push_back(std::move(f));
            for (auto& f : postponed) s.later.push_back(std::move(f));
            for (auto& h : hits) {
                if (s.hits == request.limit) {
                    s.full = s.stop = true;
                    break;
                }
                s.found.push_back(std::move(h));
                ++s.hits;
            }
            if (cancel) s.stop = true;
            s.work.notify_all();
        }
        --s.running;
        s.work.notify_all();
        s.news.notify_all();
    };

    s.running = std::max<size_t>(request.threads, 1);
    std::vector<std::thread> threads;
    for (size_t i = s.running; i-- > 0;) threads.emplace_back(walk);
    std::unique_lock lock(s.mutex);
    for (bool done = false; !done;) {
        done = s.news.wait_for(lock, kReportEvery, [&] { return s.running == 0; });
        if (cancel) {
            s.stop = true;
            s.work.notify_all();
            break;
        }
        std::vector<DiskHit> batch = std::exchange(s.found, {});
        const DiskProgress progress{s.seen, done, s.full};
        lock.unlock();
        std::stable_sort(batch.begin(), batch.end(), [](const DiskHit& a, const DiskHit& b) {
            return a.score != b.score ? a.score > b.score : a.path.size() < b.path.size();
        });
        report(std::move(batch), progress);
        lock.lock();
    }
    lock.unlock();
    for (auto& t : threads) t.join();
}

}  // namespace kamil
