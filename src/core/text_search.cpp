#include "core/text_search.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "core/fuzzy.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr auto kFirstReport = std::chrono::milliseconds(35);  // a small project is there at once
constexpr auto kReportEvery = std::chrono::milliseconds(100);
constexpr size_t kNames = 6;
constexpr size_t kMaxDepth = 40;
constexpr size_t kMaxText = 260, kBefore = 60;  // of a line: a long one begins this far before the match

// ---------------------------------------------------------------------------------------------
// Bytes

void put_utf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Windows-1254 (Turkish): what older sources and terminals write.
char32_t from_1254(unsigned char c) {
    static constexpr char16_t k80[32] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0xFFFD, 0xFFFD,
                                         0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0xFFFD, 0x0178};
    if (c < 0x80 || c >= 0xA0) {
        switch (c) {
            case 0xD0: return 0x011E;  // Ğ
            case 0xDD: return 0x0130;  // İ
            case 0xDE: return 0x015E;  // Ş
            case 0xF0: return 0x011F;  // ğ
            case 0xFD: return 0x0131;  // ı
            case 0xFE: return 0x015F;  // ş
            default: return c;
        }
    }
    return k80[c - 0x80];
}

// The length of the UTF-8 sequence that begins at `i`, and its character; 0: it is none.
size_t sequence(const unsigned char* s, size_t i, size_t size, char32_t& cp) {
    const unsigned char b = s[i];
    const size_t n = b >= 0xC2 && b < 0xE0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
    if (!n || i + n > size) return 0;
    cp = b & (0x7F >> n);
    for (size_t k = 1; k < n; ++k) {
        if ((s[i + k] & 0xC0) != 0x80) return 0;
        cp = cp << 6 | (s[i + k] & 0x3F);
    }
    if ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp < 0xE000)) return 0;
    return n;
}

// How often a byte occurs in code, roughly: the rarest one of the text is looked for first.
int commonness(unsigned char c) {
    static constexpr std::string_view kCommon = "qzxjkvwybgpmfuhdcl rnisaote";  // rare ones first
    if (c >= 0x80) return 1;
    const size_t at = kCommon.find(static_cast<char>(c));
    return at != std::string_view::npos ? static_cast<int>(at) + 3 : 6;  // digits and signs
}

// ---------------------------------------------------------------------------------------------
// The text that is looked for

bool is_word(wchar_t c) { return c == L'_' || is_digit(c) || is_lower(c) || is_upper(c); }

struct Query {
    std::vector<std::wstring> words;  // folded, or with match_case as they are typed
    std::wstring phrase;              // ... and all of it, when there are several words
    bool match_case, whole_word;
    std::string needle;  // the longest word as it is in a folded file
    size_t rare = 0;     // its rarest byte

    explicit Query(const TextSearchRequest& r) : match_case(r.match_case), whole_word(r.whole_word) {
        std::wstring_view text = trim(std::wstring_view(r.text));
        const bool quoted = text.size() > 2 && text.front() == L'"' && text.back() == L'"';
        if (quoted) text = text.substr(1, text.size() - 2);
        const std::wstring all = match_case ? std::wstring(text) : fold(text);
        if (quoted) {
            words.push_back(all);
        } else {
            for (size_t from = 0; from < all.size();) {
                const size_t to = std::min(all.find(L' ', from), all.size());
                if (to > from) words.push_back(all.substr(from, to - from));
                from = to + 1;
            }
            if (words.size() > 1) phrase = all;
        }
        for (const std::wstring& w : words)
            if (std::string bytes = narrow(fold(w)); bytes.size() > needle.size()) needle = std::move(bytes);
        for (size_t i = 1; i < needle.size(); ++i)
            if (commonness(static_cast<unsigned char>(needle[i])) < commonness(static_cast<unsigned char>(needle[rare]))) rare = i;
    }
    bool empty() const { return needle.empty(); }

    size_t find(std::wstring_view line, std::wstring_view word, size_t from) const {
        for (size_t at = line.find(word, from); at != std::wstring_view::npos; at = line.find(word, at + 1)) {
            if (!whole_word) return at;
            const size_t end = at + word.size();
            if ((at == 0 || !is_word(line[at - 1]) || !is_word(word.front())) && (end == line.size() || !is_word(line[end]) || !is_word(word.back()))) return at;
        }
        return std::wstring_view::npos;
    }
};

size_t find_bytes(const std::string& data, size_t from, const Query& q) {
    const size_t n = q.needle.size();
    if (data.size() < n) return std::string::npos;
    const size_t last = data.size() - n + q.rare;  // where the rare byte may be at most
    for (size_t at = from + q.rare; at <= last; ++at) {
        const void* p = std::memchr(data.data() + at, static_cast<unsigned char>(q.needle[q.rare]), last - at + 1);
        if (!p) return std::string::npos;
        at = static_cast<size_t>(static_cast<const char*>(p) - data.data());
        if (std::memcmp(data.data() + at - q.rare, q.needle.data(), n) == 0) return at - q.rare;
    }
    return std::string::npos;
}

// Looks into one file after the other, in one thread: the buffers are used again.
class Scanner {
public:
    explicit Scanner(const Query& query) : q_(query) {}
    std::string bytes;  // the file

    // `file` receives the lines; false: there are none.
    bool scan(size_t per_file, TextFile& file) {
        if (bytes.empty() || !text_as_utf8(bytes) || !fold_utf8(bytes, folded_)) return false;
        size_t counted = 0, raw = 0, raw_line = 1;  // lines are counted in the folded text and then found in the file itself
        int line = 1;
        for (size_t at = find_bytes(folded_, 0, q_); at != std::string::npos;) {
            size_t begin = at;
            while (begin > 0 && folded_[begin - 1] != '\n') --begin;
            const void* nl = std::memchr(folded_.data() + at, '\n', folded_.size() - at);
            const size_t end = nl ? static_cast<size_t>(static_cast<const char*>(nl) - folded_.data()) : folded_.size();
            line += static_cast<int>(std::count(folded_.begin() + static_cast<std::ptrdiff_t>(counted), folded_.begin() + static_cast<std::ptrdiff_t>(begin), '\n'));
            counted = begin;
            while (raw_line < static_cast<size_t>(line)) {
                raw = bytes.find('\n', raw) + 1;
                ++raw_line;
            }
            const size_t raw_end = std::min(bytes.find('\n', raw), bytes.size());
            if (std::optional<TextHit> hit = look(std::string_view(bytes).substr(raw, raw_end - raw))) {
                hit->line = line;
                ++file.lines;
                if (file.hits.size() < per_file) file.hits.push_back(std::move(*hit));
            }
            if (end >= folded_.size()) break;
            at = find_bytes(folded_, end + 1, q_);
        }
        return file.lines > 0;
    }

private:
    std::optional<TextHit> look(std::string_view raw) const {
        if (raw.ends_with('\r')) raw.remove_suffix(1);
        std::wstring line = widen(raw);
        const std::wstring text = q_.match_case ? line : fold(line);
        TextHit hit;
        std::vector<std::pair<size_t, size_t>> found;  // where, how long
        auto mark = [&](const std::wstring& word) {
            for (size_t at = q_.find(text, word, 0); at != std::wstring::npos && found.size() < 64; at = q_.find(text, word, at + word.size())) found.emplace_back(at, word.size());
        };
        if (!q_.phrase.empty()) mark(q_.phrase);
        if (found.empty()) {
            hit.phrase = q_.phrase.empty();
            for (const std::wstring& w : q_.words) {
                const size_t before = found.size();
                mark(w);
                if (found.size() == before) return std::nullopt;
            }
        }
        std::sort(found.begin(), found.end());
        const size_t first = found.front().first;
        hit.column = static_cast<int>(first) + 1;
        size_t from = line.find_first_not_of(L" \t");
        const bool cut = first > from + kMaxText - kBefore;  // the match would not be seen
        if (cut) from = first - kBefore;
        hit.text = line.substr(from, kMaxText);
        for (wchar_t& c : hit.text)
            if (c < 0x20) c = L' ';
        while (!hit.text.empty() && hit.text.back() == L' ') hit.text.pop_back();
        if (cut) hit.text.front() = L'…';
        for (const auto& [at, n] : found)
            for (size_t i = at; i < at + n; ++i)
                if (i >= from && i - from < hit.text.size() && (hit.positions.empty() || hit.positions.back() < i - from)) hit.positions.push_back(static_cast<uint16_t>(i - from));
        return hit;
    }

    const Query& q_;
    std::string folded_;
};

// ---------------------------------------------------------------------------------------------
// Files

std::wstring_view extension(std::wstring_view name) {
    const size_t dot = name.rfind(L'.');
    return dot == std::wstring_view::npos ? std::wstring_view() : name.substr(dot + 1);
}

template <size_t N>
bool one_of(std::wstring_view s, const std::wstring_view (&list)[N]) {
    return std::find(std::begin(list), std::end(list), s) != std::end(list);
}

// Nothing to read in them, or nothing that anybody typed.
bool is_binary(std::wstring_view ext) {
    static constexpr std::wstring_view kList[] = {
        L"exe", L"dll", L"obj", L"o",   L"lib",  L"a",   L"pdb",  L"ilk", L"exp",  L"idb",  L"pch", L"ipch", L"res", L"sys", L"ocx", L"elf", L"axf", L"bin", L"hex", L"s19",  L"srec",  L"dfu",
        L"png", L"jpg", L"jpeg", L"gif", L"bmp", L"ico", L"cur",  L"tif", L"tiff", L"webp", L"psd", L"svgz", L"mp3", L"wav", L"ogg", L"mp4", L"avi", L"mkv", L"mov", L"webm", L"flac",
        L"zip", L"7z",  L"rar", L"gz",  L"tgz",  L"bz2", L"xz",   L"zst", L"tar",  L"cab",  L"msi", L"iso",  L"jar", L"war", L"apk", L"whl", L"nupkg", L"vsix",
        L"pdf", L"doc", L"docx", L"xls", L"xlsx", L"ppt", L"pptx", L"odt", L"ods", L"epub", L"chm", L"one",
        L"pyc", L"pyd", L"class", L"so", L"dylib", L"ttf", L"otf", L"woff", L"woff2", L"eot", L"db", L"sqlite", L"sqlite3", L"mdb", L"sdf", L"suo", L"ncb", L"tlog", L"dmp", L"step", L"stp", L"stl", L"schlib", L"pcblib", L"pcbdoc", L"npy", L"npz", L"onnx", L"pt", L"lnk"};
    return one_of(ext, kList);
}

enum Tier : uint8_t { kCode, kOther, kIgnored, kTiers };

struct Slot {
    std::wstring path;
    size_t root = 0;
    bool done = false;
    TextFile file;
};

struct Shared {
    std::mutex mutex;
    std::condition_variable work, news;
    std::deque<Slot> slots[kTiers];  // a file's place among the results
    size_t next[kTiers] = {};        // the first one that nobody has taken
    size_t read = 0, large = 0, running = 0;
    bool walked = false, stop = false;
    std::vector<TextName> names;
    bool new_names = false;
};

// One thread goes through the folders, so that the order of the results is theirs and not that of chance.
class Walk {
public:
    Walk(const TextSearchRequest& request, const TextSource& source, const std::atomic<bool>& cancel, Shared& shared)
        : r_(request), source_(source), cancel_(cancel), s_(shared), matcher_(request.text) {}

    void run() {
        for (size_t i = 0; i < r_.roots.size() && !cancel_; ++i) {
            root_ = i;
            std::wstring path = r_.roots[i].path;
            while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
            const size_t name = path.find_last_of(L"\\/") + 1;
            // Only what is below the folder counts, and the folder's own name when it is one of many.
            const bool ignored = r_.roots[i].one_of_many && r_.ignore.names(fold(path), name);
            folder(path, fold(path), ignored, r_.gitignore ? above(path) : nullptr, 0);
        }
        flush();
        const std::lock_guard lock(s_.mutex);
        s_.walked = true;
        s_.work.notify_all();
        s_.news.notify_all();
    }

private:
    struct Git {
        GitIgnore rules;
        size_t base;  // what is below the folder begins here in a path
        std::shared_ptr<const Git> up;
    };
    using GitPtr = std::shared_ptr<const Git>;
    struct Entry {
        std::wstring name, folded;
        uint64_t size;
    };

    GitPtr read_git(const std::wstring& file, size_t base, GitPtr up) {
        std::string text;
        if (source_.read(file, 1u << 20, text) != TextSource::Read::Ok) return up;
        GitIgnore rules = GitIgnore::parse(text);
        return rules.empty() ? up : std::make_shared<const Git>(Git{std::move(rules), base, std::move(up)});
    }

    // The .gitignore files of the folders above: a folder in a repository is searched as it would be from the top.
    GitPtr above(const std::wstring& path) {
        std::vector<std::wstring> folders;
        bool repository = false;
        for (size_t slash = path.find_last_of(L"\\/"); !repository && slash != std::wstring::npos && slash > 2; slash = path.find_last_of(L"\\/", slash - 1)) {
            folders.push_back(path.substr(0, slash));
            source_.list(folders.back(), [&](const FolderEntry& e) { repository |= e.name == L".git"; });
            if (slash == 0) break;
        }
        GitPtr git;
        if (repository)
            for (auto it = folders.rbegin(); it != folders.rend(); ++it) git = read_git(*it + L"\\.gitignore", it->size() + 1, std::move(git));
        return git;
    }

    static bool git_ignores(const GitPtr& git, std::wstring_view folded_path, bool is_dir) {
        for (const Git* g = git.get(); g; g = g->up.get()) {
            const auto says = g->rules.match(folded_path.substr(g->base), is_dir);
            if (says != GitIgnore::Says::Nothing) return says == GitIgnore::Says::Ignore;
        }
        return false;
    }

    void folder(const std::wstring& path, const std::wstring& folded, bool ignored, GitPtr git, size_t depth) {
        if (cancel_ || depth > kMaxDepth) return;
        std::vector<Entry> files, folders;
        bool has_git = false, has_rules = false, built = false;
        source_.list(path, [&](const FolderEntry& e) {
            if (e.name == L".git") has_git = true;
            if (e.name == L".gitignore") has_rules = true;
            if (e.name == L"CMakeCache.txt") built = true;
            if (e.is_dir && e.link) return;
            (e.is_dir ? folders : files).push_back({std::wstring(e.name), fold(e.name), e.size});
        });
        if (built && depth > 0 && r_.gitignore) return;  // a build folder, whatever it is called
        if (r_.gitignore) {
            if (has_git) git = read_git(path + L"\\.git\\info\\exclude", path.size() + 1, nullptr);  // a repository of its own
            if (has_rules) git = read_git(path + L"\\.gitignore", path.size() + 1, std::move(git));
        }
        auto by_name = [](const Entry& a, const Entry& b) { return a.folded < b.folded; };
        std::sort(files.begin(), files.end(), by_name);
        std::sort(folders.begin(), folders.end(), by_name);
        std::wstring below = folded + L'\\';
        const size_t base = below.size();
        for (const Entry& f : files) {
            if (f.size > r_.max_bytes) ++large_;
            if (is_binary(extension(f.folded)) || f.size > r_.max_bytes) continue;
            below.resize(base);
            below += f.folded;
            if (git && git_ignores(git, below, false)) continue;
            const bool out = ignored || r_.ignore.names(below, base);
            add(out ? kIgnored : is_code_file(f.folded) ? kCode : kOther, path + L'\\' + f.name);
            if (!out) name(f, path);
        }
        flush();
        for (const Entry& d : folders) {
            if (d.folded.front() == L'.' && d.folded != L".github" && d.folded != L".vscode") continue;
            if (std::any_of(r_.skip.begin(), r_.skip.end(), [&](const std::wstring& glob) { return glob_match(glob, d.folded); })) continue;
            below.resize(base);
            below += d.folded;
            if (git && git_ignores(git, below, true)) continue;
            folder(path + L'\\' + d.name, below, ignored || r_.ignore.names(below, base), git, depth + 1);
        }
    }

    void add(Tier tier, std::wstring path) { found_[tier].push_back({std::move(path), root_, false, {}}); }

    void name(const Entry& f, const std::wstring& folder) {
        if (matcher_.empty()) return;
        const auto score = matcher_.match(f.name, f.folded, &positions_);
        if (!score || matcher_.scattered(f.name, f.folded, positions_)) return;
        names_.push_back({folder + L'\\' + f.name, root_, *score});
        std::stable_sort(names_.begin(), names_.end(), [](const TextName& a, const TextName& b) { return a.score != b.score ? a.score > b.score : a.path.size() < b.path.size(); });
        if (names_.size() > kNames) names_.pop_back();
        new_names_ = true;
    }

    void flush() {
        const std::lock_guard lock(s_.mutex);
        bool any = false;
        for (size_t t = 0; t < kTiers; ++t) {
            any |= !found_[t].empty();
            for (Slot& slot : found_[t]) s_.slots[t].push_back(std::move(slot));
            found_[t].clear();
        }
        s_.large = large_;
        if (new_names_) {
            s_.names = names_;
            s_.new_names = true;
            new_names_ = false;
        }
        if (any) s_.work.notify_all();
    }

    const TextSearchRequest& r_;
    const TextSource& source_;
    const std::atomic<bool>& cancel_;
    Shared& s_;
    FuzzyMatcher matcher_;
    std::vector<uint16_t> positions_;
    size_t root_ = 0, large_ = 0;
    std::vector<Slot> found_[kTiers];
    std::vector<TextName> names_;
    bool new_names_ = false;
};

}  // namespace

bool is_code_file(std::wstring_view name) {
    static constexpr std::wstring_view kList[] = {
        L"c",   L"cc",  L"cpp", L"cxx", L"c++", L"h",   L"hh",  L"hpp", L"hxx", L"inl", L"ipp", L"tpp", L"ino", L"s",    L"asm",  L"ld",   L"icf",  L"sct",  L"dts",   L"dtsi",  L"overlay", L"cs",
        L"java", L"kt", L"py",  L"pyw", L"pyi", L"js",  L"jsx", L"ts",  L"tsx", L"mjs", L"go",  L"rs",  L"swift", L"m",  L"mm",   L"lua",  L"pl",   L"rb",   L"php",   L"sh",    L"bash",    L"bat",
        L"cmd", L"ps1", L"psm1", L"cmake", L"qml", L"vhd", L"vhdl", L"v", L"sv",  L"svh", L"cl",  L"hlsl", L"glsl", L"vert", L"frag", L"comp", L"proto", L"fbs", L"idl", L"rc", L"def", L"mk", L"vue", L"sql"};
    return one_of(extension(name), kList) || name == L"cmakelists.txt" || name == L"makefile" || name == L"kconfig";
}

bool text_as_utf8(std::string& bytes) {
    const auto at = [&](size_t i) { return static_cast<unsigned char>(bytes[i]); };
    if (bytes.size() >= 2 && ((at(0) == 0xFF && at(1) == 0xFE) || (at(0) == 0xFE && at(1) == 0xFF))) {
        const size_t low = at(0) == 0xFF ? 0 : 1;
        std::string out;
        out.reserve(bytes.size() / 2 + 16);
        auto unit = [&](size_t i) { return static_cast<char32_t>(at(i + low) | at(i + 1 - low) << 8); };
        for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
            char32_t cp = unit(i);
            if (cp >= 0xD800 && cp < 0xDC00 && i + 3 < bytes.size())
                if (const char32_t second = unit(i + 2); second >= 0xDC00 && second < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (second - 0xDC00);
                    i += 2;
                }
            put_utf8(out, cp >= 0xD800 && cp < 0xE000 ? 0xFFFD : cp);
        }
        bytes = std::move(out);
        return true;
    }
    if (std::memchr(bytes.data(), 0, std::min<size_t>(bytes.size(), 8192))) return false;
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.erase(0, 3);
    const auto* s = reinterpret_cast<const unsigned char*>(bytes.data());
    for (size_t i = 0; i < bytes.size();) {
        uint64_t eight;
        if (i + 8 <= bytes.size() && (std::memcpy(&eight, s + i, 8), (eight & 0x8080808080808080ull) == 0)) {
            i += 8;
            continue;
        }
        char32_t cp = 0;
        const size_t n = s[i] < 0x80 ? 1 : sequence(s, i, bytes.size(), cp);
        if (!n) {  // not UTF-8: as Turkish Windows wrote it
            std::string out(bytes, 0, i);
            out.reserve(bytes.size() + bytes.size() / 8 + 16);
            for (size_t k = i; k < bytes.size(); ++k) put_utf8(out, from_1254(s[k]));
            // What came before was plain, or happened to look like UTF-8: read it again from the start.
            if (std::any_of(s, s + i, [](unsigned char c) { return c >= 0x80; })) {
                out.clear();
                for (size_t k = 0; k < bytes.size(); ++k) put_utf8(out, from_1254(s[k]));
            }
            bytes = std::move(out);
            return true;
        }
        i += n;
    }
    return true;
}

bool fold_utf8(std::string_view text, std::string& folded) {
    folded.resize(text.size() + 8);  // never longer than the text; eight bytes are written at a time
    const auto* s = reinterpret_cast<const unsigned char*>(text.data());
    char* out = folded.data();
    size_t i = 0;
    const size_t size = text.size();
    while (i < size) {
        uint64_t x;
        if (i + 8 <= size && (std::memcpy(&x, s + i, 8), (x & 0x8080808080808080ull) == 0)) {
            // A-Z: bit 7 of the sum is set from 'A' on, and not any more after 'Z'.
            const uint64_t upper = (x + 0x3F3F3F3F3F3F3F3Full) & ~(x + 0x2525252525252525ull) & 0x8080808080808080ull;
            x |= upper >> 2;
            std::memcpy(out, &x, 8);
            out += 8;
            i += 8;
            continue;
        }
        if (s[i] < 0x80) {
            *out++ = static_cast<char>(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
            ++i;
            continue;
        }
        char32_t cp = 0;
        const size_t n = sequence(s, i, size, cp);
        if (!n) return false;
        const char32_t f = cp < 0x10000 ? static_cast<char32_t>(fold_char(static_cast<wchar_t>(cp))) : cp;
        if (f == cp) {
            std::memcpy(out, s + i, n);
            out += n;
        } else if (f < 0x80) {
            *out++ = static_cast<char>(f);
        } else {
            *out++ = static_cast<char>(0xC0 | (f >> 6));  // Latin, Greek, Cyrillic: two bytes, as before
            *out++ = static_cast<char>(0x80 | (f & 0x3F));
        }
        i += n;
    }
    folded.resize(static_cast<size_t>(out - folded.data()));
    return true;
}

std::vector<std::wstring> lines_around(std::string_view utf8, int line, int before, int after, int* first) {
    std::vector<std::wstring> out;
    const int from = std::max(1, line - before);
    size_t at = 0;
    for (int n = 1; n < from; ++n) {
        const size_t nl = utf8.find('\n', at);
        if (nl == std::string_view::npos) return out;
        at = nl + 1;
    }
    *first = from;
    for (int n = from; n <= line + after && at < utf8.size(); ++n) {
        const size_t nl = std::min(utf8.find('\n', at), utf8.size());
        std::string_view raw = utf8.substr(at, nl - at);
        if (raw.ends_with('\r')) raw.remove_suffix(1);
        std::wstring text;
        for (const wchar_t c : widen(raw.substr(0, 1000))) {
            if (c == L'\t') text += L"    ";
            else text += c < 0x20 ? L' ' : c;
        }
        out.push_back(std::move(text));
        at = nl + 1;
    }
    return out;
}

void search_text(const TextSearchRequest& request, const TextSource& source, const std::atomic<bool>& cancel, const std::function<void(TextBatch&& batch)>& report) {
    const Query query(request);
    if (query.empty()) {
        if (!cancel) report(TextBatch{.main_done = true, .done = true});
        return;
    }
    Shared s;
    auto look = [&] {
        Scanner scanner(query);
        std::unique_lock lock(s.mutex);
        for (;;) {
            // What is ignored waits until everything else has been looked into.
            auto tier = [&]() -> std::optional<size_t> {
                for (size_t t = 0; t < kTiers; ++t)
                    if (s.next[t] < s.slots[t].size() && (t != kIgnored || s.walked)) return t;
                return std::nullopt;
            };
            s.work.wait(lock, [&] { return s.stop || s.walked || tier(); });
            const auto t = tier();
            if (s.stop || !t) break;
            Slot& slot = s.slots[*t][s.next[*t]++];  // a deque: it stays where it is
            lock.unlock();

            TextFile file;
            bool found = false;
            if (!cancel && source.read(slot.path, request.max_bytes, scanner.bytes) == TextSource::Read::Ok) found = scanner.scan(request.per_file, file);
            if (found) {
                file.path = slot.path;
                file.root = slot.root;
                file.ignored = *t == kIgnored;
            }

            lock.lock();
            if (found) slot.file = std::move(file);
            slot.path.clear();
            slot.path.shrink_to_fit();
            slot.done = true;
            ++s.read;
            if (cancel) s.stop = true;
        }
        if (--s.running == 0) s.news.notify_all();
    };

    s.running = std::clamp<size_t>(request.threads, 1, 16);
    std::vector<std::thread> threads;
    for (size_t i = s.running; i-- > 0;) threads.emplace_back(look);
    threads.emplace_back([&] { Walk(request, source, cancel, s).run(); });

    size_t given[kTiers] = {}, lines = 0, ignored_lines = 0, last_read = 0;
    bool full = false;
    auto wait = kFirstReport;
    std::unique_lock lock(s.mutex);
    for (bool done = false; !done;) {
        s.news.wait_for(lock, wait, [&] { return s.running == 0; });
        wait = kReportEvery;
        if (cancel) break;
        TextBatch batch;
        for (size_t t = 0; t < kTiers && !done; ++t) {
            size_t& count = t == kIgnored ? ignored_lines : lines;
            while (given[t] < s.slots[t].size() && s.slots[t][given[t]].done && !done) {
                TextFile file = std::move(s.slots[t][given[t]++].file);
                if (file.hits.empty()) continue;
                if (count + file.hits.size() > request.limit) {
                    file.hits.resize(request.limit - count);
                    if (t != kIgnored) full = true;
                    done = true;
                }
                count += file.hits.size();
                if (!file.hits.empty()) batch.files.push_back(std::move(file));
            }
            if (!s.walked || given[t] < s.slots[t].size()) break;  // the next ones wait for these
            if (t == kOther) batch.main_done = true;
            if (t == kIgnored) done = true;
        }
        batch.main_done |= done;
        batch.names = s.names;
        batch.read = s.read;
        batch.large = s.large;
        batch.done = done;
        batch.full = full;
        const bool news = done || !batch.files.empty() || s.new_names || s.read != last_read;
        s.new_names = false;
        last_read = s.read;
        if (done) {
            s.stop = true;
            s.work.notify_all();
        }
        lock.unlock();
        if (news) report(std::move(batch));
        lock.lock();
    }
    s.stop = true;
    s.work.notify_all();
    lock.unlock();
    for (auto& t : threads) t.join();
}

}  // namespace kamil
