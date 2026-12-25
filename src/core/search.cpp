#include "core/search.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>

#include "core/fuzzy.h"

namespace kamil {

namespace {

constexpr int kAliasBoost = 100'000;
constexpr int kKeywordPenalty = 20;
constexpr int kScatteredPenalty = 60;  // "taze" in "settings.yaml'ı düzenle": behind every real match, unless it is used

}  // namespace

int learning_bonus(double frecency, double affinity) {
    // Affinity dominates: picking an item for exactly this prefix is the strongest signal.
    const double f = 12.0 * std::log2(1.0 + frecency);
    const double a = std::min(80.0, 30.0 * std::log2(1.0 + affinity));
    return static_cast<int>(f + a);
}

bool hit_better(const Hit& a, const Hit& b) {
    if (a.score != b.score) return a.score > b.score;
    if (a.item->title.size() != b.item->title.size()) return a.item->title.size() < b.item->title.size();
    if (a.item->title != b.item->title) return a.item->title < b.item->title;
    if (a.item->path.size() != b.item->path.size()) return a.item->path.size() < b.item->path.size();
    return a.item->path < b.item->path;
}

std::wstring normalize_folder(std::wstring_view path) {
    std::wstring out = fold(trim(path));
    for (auto& c : out)
        if (c == L'/') c = L'\\';
    while (out.size() > 1 && out.back() == L'\\') out.pop_back();
    return out;
}

bool is_in_folder(std::wstring_view path, std::wstring_view folder) {
    auto slash = [](wchar_t c) { return c == L'\\' || c == L'/'; };
    while (folder.size() > 1 && slash(folder.back())) folder.remove_suffix(1);
    if (folder.empty() || path.size() < folder.size()) return false;
    for (size_t i = folder.size(); i-- > 0;)  // from the end: that is where folders of one root differ
        if (path[i] != folder[i] && fold_char(path[i]) != fold_char(folder[i]) && !(slash(path[i]) && slash(folder[i]))) return false;
    return path.size() == folder.size() || slash(path[folder.size()]) || slash(folder.back());
}

int folder_bonus(std::wstring_view path, const std::vector<FolderBoost>& boosts) {
    size_t best_len = 0;
    int bonus = 0;
    for (const auto& b : boosts) {
        const size_t n = b.folder.size();
        if (n == 0 || n < best_len || path.size() < n || path.compare(0, n, b.folder) != 0) continue;
        if (path.size() > n && path[n] != L'\\' && path[n] != L'/') continue;  // "D:\\src" must not match "D:\\src2"
        best_len = n;
        bonus = b.bonus;
    }
    return bonus;
}

std::optional<std::wstring> scoped_query(std::wstring_view query, std::wstring_view scope) {
    const std::wstring_view q = trim(query);
    if (q.size() < scope.size() || fold(q.substr(0, scope.size())) != fold(scope)) return std::nullopt;
    if (q.size() == scope.size()) return std::wstring();
    if (q[scope.size()] != L' ') return std::nullopt;
    return std::wstring(trim(q.substr(scope.size())));
}

bool add_unique_hit(std::vector<Hit>& hits, Hit hit) {
    for (auto& h : hits) {
        if (h.item->key != hit.item->key) continue;
        h.score = std::max(h.score, hit.score);
        return false;
    }
    hits.push_back(std::move(hit));
    return true;
}

size_t order_recent(std::vector<Hit>& hits, const UsageStore& usage, size_t start, size_t frequent) {
    const size_t split = std::min(hits.size(), start + frequent);
    std::stable_sort(hits.begin() + static_cast<std::ptrdiff_t>(split), hits.end(), [&](const Hit& a, const Hit& b) {
        return usage.last_used(a.item->key) > usage.last_used(b.item->key);
    });
    return split;
}

std::vector<Hit> search(std::span<const Item> items, std::wstring_view query, const UsageStore& usage,
                        const SearchOptions& opt, KindCounts* counts) {
    std::vector<Hit> hits;
    FuzzyMatcher matcher(query);
    if (counts) counts->fill(0);
    auto wanted = [&](const Item& item) {
        if (counts) ++(*counts)[static_cast<size_t>(item.kind)];
        return (opt.kinds & kind_bit(item.kind)) != 0;
    };

    if (matcher.empty()) {
        if (!opt.frequent_when_empty) return hits;
        const auto keys = usage.top(opt.kinds == kAllKinds ? opt.limit : opt.limit * 20, opt.now_unix);
        if (keys.empty()) return hits;
        std::unordered_map<std::wstring_view, const Item*> by_key;
        by_key.reserve(items.size());
        for (const auto& it : items) by_key.emplace(it.key, &it);
        for (const auto& k : keys) {
            auto found = by_key.find(k);
            if (found == by_key.end() || !wanted(*found->second)) continue;
            if (hits.size() == opt.limit) break;
            hits.push_back(Hit{found->second, static_cast<int>(usage.frecency(k, opt.now_unix) * 100), {}});
        }
        return hits;
    }

    const uint64_t qmask = matcher.mask();
    const std::wstring& folded_query = matcher.folded_query();
    std::vector<uint16_t> positions;

    for (const auto& item : items) {
        std::optional<int> score;
        if ((item.mask & qmask) == qmask && (score = matcher.match(item.title, item.title_folded, &positions)) &&
            matcher.scattered(item.title, item.title_folded, positions)) {
            if (item.strict) score.reset();
            else *score -= kScatteredPenalty;
        }
        // Keywords match a little weaker than the title itself.
        // They are many words that are not shown: each word of the query must be in them in one piece.
        if (!score && !item.keywords_folded.empty() && (item.keywords_mask & qmask) == qmask &&
            std::all_of(matcher.words().begin(), matcher.words().end(),
                        [&](const std::wstring& w) { return item.keywords_folded.find(w) != std::wstring::npos; }))
            if (auto k = matcher.match(item.keywords, item.keywords_folded)) score = *k - kKeywordPenalty;
        if (!score || !wanted(item)) continue;
        int total = *score + item.bonus;
        if (opt.learning)
            total += learning_bonus(usage.frecency(item.key, opt.now_unix), usage.affinity(folded_query, item.key, opt.now_unix));
        for (const auto& a : opt.aliases)
            if (a.alias_folded == folded_query && a.target_folded == item.title_folded) total += kAliasBoost;
        if (!opt.folder_boosts.empty() && !item.path_folded.empty()) total += folder_bonus(item.path_folded, opt.folder_boosts);
        hits.push_back(Hit{&item, total, {}});
    }

    // Aliases may point at items whose title does not fuzzy-match the alias text at all.
    for (const auto& a : opt.aliases) {
        if (a.alias_folded != folded_query) continue;
        for (const auto& item : items) {
            if (item.title_folded != a.target_folded) continue;
            const bool present = std::any_of(hits.begin(), hits.end(), [&](const Hit& h) { return h.item == &item; });
            if (!present && (opt.kinds & kind_bit(item.kind))) hits.push_back(Hit{&item, kAliasBoost, {}});
        }
    }

    const size_t count = std::min(opt.limit, hits.size());
    std::partial_sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(count), hits.end(), hit_better);
    hits.resize(count);

    for (auto& h : hits) {
        if (matcher.match(h.item->title, h.item->title_folded, &h.positions))
            h.scattered = matcher.scattered(h.item->title, h.item->title_folded, h.positions);
        else h.positions.clear();  // found by its keywords
    }
    return hits;
}

}  // namespace kamil
