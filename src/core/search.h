#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/item.h"
#include "core/usage.h"

namespace kamil {

struct Alias {
    std::wstring alias_folded;
    std::wstring target_folded;
};

// Results under `folder` (folded, backslash separated, no trailing separator) get `bonus` points;
// a negative bonus pushes them down. The longest matching folder wins.
struct FolderBoost {
    std::wstring folder;
    int bonus = 0;
};

// Normalizes a path for FolderBoost: folds case/diacritics, '/' -> '\\', strips trailing separators.
std::wstring normalize_folder(std::wstring_view path);
// Whether `path` is the folder or lies in it: any case, either slash. No allocation: asked for every file a build writes.
bool is_in_folder(std::wstring_view path, std::wstring_view folder);
int folder_bonus(std::wstring_view path_folded, const std::vector<FolderBoost>& boosts);

// A set of item kinds (Ctrl+P: only files, only apps ...), one bit for each.
constexpr uint32_t kind_bit(ItemKind kind) { return 1u << static_cast<unsigned>(kind); }
inline constexpr uint32_t kAllKinds = ~0u;
using KindCounts = std::array<size_t, 8>;  // by ItemKind

struct SearchOptions {
    size_t limit = 50;
    uint32_t kinds = kAllKinds;  // part of the search and not of the result: `limit` counts only these
    bool frequent_when_empty = true;
    bool learning = true;
    int64_t now_unix = 0;
    std::vector<Alias> aliases;
    std::vector<FolderBoost> folder_boosts;
};

struct Hit {
    const Item* item = nullptr;
    int score = 0;
    std::vector<uint16_t> positions;  // matched character indices in item->title (for highlighting)
    bool scattered = false;           // only letters from all over the title (FuzzyMatcher::scattered)
};

// Score added for what the user picked before (frecency + "this prefix -> this item").
int learning_bonus(double frecency, double affinity);
// Result order: score, then shorter title, then title, then the shorter path.
bool hit_better(const Hit& a, const Hit& b);

// Adds `hit` unless an item with the same key is already listed. Then the listed hit stays (with its
// title: a bookmark keeps its own name over the file index's file name) and takes the better score.
// Returns whether `hit` was added.
bool add_unique_hit(std::vector<Hit>& hits, Hit hit);

// A search scoped by its first word: "conan" -> "" and "conan fmt" -> "fmt" for scope "conan"
// (case and accent insensitive); nullopt for any other query ("conanfile", "my conan").
std::optional<std::wstring> scoped_query(std::wstring_view query, std::wstring_view scope);

// The empty search shows two groups: the first `frequent` hits after `start` keep their frecency
// order ("most likely now"), the rest are ordered by last use, most recent first ("recently used").
// Returns the index where the recent group starts (hits.size() when it is empty).
size_t order_recent(std::vector<Hit>& hits, const UsageStore& usage, size_t start, size_t frequent);

// Ranks `items` for `query`. Score = fuzzy match + learned affinity + frecency (+ alias boost).
// With an empty query it returns the most frequently/recently used items. `counts` receives the number of
// matches of every kind, whatever options.kinds and the limit leave out.
std::vector<Hit> search(std::span<const Item> items, std::wstring_view query, const UsageStore& usage,
                        const SearchOptions& options, KindCounts* counts = nullptr);

}  // namespace kamil
