// "Search inside": what the files of a project say, and what they are called, without what the user does not want to see. The
// list of what is left out (search.ignore) is made here, mostly by clicking; it holds for the search by name as well.

#include <algorithm>
#include <map>
#include <set>
#include <thread>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/settings_schema.h"
#include "core/settings_writer.h"
#include "core/text.h"
#include "platform/disks.h"
#include "platform/process.h"

namespace kamil {

namespace {

constexpr UINT kTypingMs = 90;                  // after the last letter
constexpr size_t kMinText = 2;                  // one letter is in every line
constexpr ULONGLONG kLastMs = 30 * 60'000;      // how long the way back to a search is offered
constexpr size_t kFinds = 8, kRemembered = 15;  // earlier searches; patterns that are switched off
constexpr UINT kSaveMs = 1500;
constexpr int kAround = 40;  // lines before and after a hit, for the preview

// Rows of the lists here that are no files.
constexpr std::wstring_view kHit = L"inside:hit:";             // + path:line
constexpr const wchar_t* kStartRow = L"inside:start";          // after the results by name: the same words inside files
constexpr const wchar_t* kLastRow = L"inside:last";            // in the empty list: back to the last search
constexpr const wchar_t* kIgnoredRow = L"inside:ignored";      // how much there is in what is left out
constexpr const wchar_t* kHiddenRow = L"inside:hidden-names";  // ... the same for the search by name
constexpr std::wstring_view kFindRow = L"inside:find:";        // + index: an earlier search
constexpr const wchar_t* kPlaces = L"inside:places";           // the list behind the chip
constexpr const wchar_t* kLeftOut = L"inside:left-out";        // the list behind the button

std::wstring last_part(std::wstring_view path) { return std::wstring(path.substr(path.find_last_of(L"\\/") + 1)); }

// Folders that every project has: the name alone would leave out too much. With the folder above it is clear which one.
bool common_name(const std::wstring& folded) {
    static constexpr std::wstring_view kNames[] = {L"src", L"source", L"sources", L"inc", L"include", L"includes", L"lib", L"libs", L"core", L"common", L"main", L"app", L"apps", L"shared",
                                                   L"util", L"utils", L"code", L"data", L"config", L"driver", L"drivers", L"modules", L"components", L"public", L"private", L"internal"};
    return std::find(std::begin(kNames), std::end(kNames), folded) != std::end(kNames);
}

bool same_pattern(const std::wstring& a, const std::wstring& b) { return fold(clean_ignore_pattern(a)) == fold(clean_ignore_pattern(b)); }

Item row(const wchar_t* key, std::wstring title, std::wstring subtitle, wchar_t glyph) {
    Item it;
    it.kind = ItemKind::Command;
    it.key = it.target = key;
    it.title = std::move(title);
    it.subtitle = std::move(subtitle);
    it.glyph = glyph;
    it.prepare();
    return it;
}

}  // namespace

bool App::is_inside_row(const Item& item) { return item.key.rfind(L"inside:", 0) == 0; }

// ---------------------------------------------------------------------------------------------
// Where

App::InsidePlace App::all_projects() const { return {{}, loc(L"All projects", L"Bütün projeler")}; }

// What a result stands for: a project, a folder, a file's project.
App::InsidePlace App::inside_place(const Item& item) const {
    if (item.kind == ItemKind::Repo || item.kind == ItemKind::Folder) return {item.path, item.title.empty() ? last_part(item.path) : item.title};
    if (item.kind != ItemKind::File || item.path.empty()) return all_projects();
    const RepoInfo* best = nullptr;
    for (const RepoInfo& r : repos_)
        if (is_in_folder(item.path, r.path) && (!best || r.path.size() > best->path.size())) best = &r;
    if (best) return {best->path, best->name};
    const std::wstring folder = item.path.substr(0, item.path.find_last_of(L"\\/"));
    return {folder, last_part(folder)};
}

// The project used last first.
std::vector<TextSearchRequest::Root> App::inside_roots() const {
    if (!inside_->place.root.empty()) return {{inside_->place.root}};
    std::vector<std::pair<double, std::wstring>> order;
    for (const RepoInfo& r : repos_)
        if (!may_block(r.path)) order.emplace_back(usage_.frecency(L"repo:" + r.path, search_options_.now_unix), r.path);
    if (order.empty() && file_index_)  // no projects: what Kamil knows besides the user's own folder
        for (const IndexRoot& r : file_index_->roots())
            if (r.kind != RootKind::Home) order.emplace_back(0, r.path.wstring());
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<TextSearchRequest::Root> roots;
    for (const auto& [use, path] : order)
        if (std::none_of(order.begin(), order.end(), [&](const auto& o) { return o.second.size() < path.size() && is_in_folder(path, o.second); })) roots.push_back({path, true});
    return roots;
}

SearchScope App::inside_scope() const {
    SearchScope s;
    s.label = inside_->place.label;
    s.placeholder = loc(L"Text or file name…", L"Metin ya da dosya adı…");
    s.other_of_row = inside_->place.root.empty();
    s.other = s.other_of_row ? loc(L"Only its project", L"Yalnız bu proje") : loc(L"All projects", L"Bütün projeler");
    s.ignoring = !ignore_on_.empty();
    s.ignore = s.ignoring ? fmt(loc(L"Left out {}", L"Hariç {}"), std::to_wstring(ignore_on_.size())) : std::wstring(loc(L"Leave out", L"Hariç tut"));
    return s;
}

void App::enter_inside(InsidePlace place, std::wstring text) {
    stop_disk_search();
    InsideSearch s;
    s.place = std::move(place);
    std::vector<Item> shown;  // the window draws them until type() has brought others
    if (inside_) {  // from one place to another: Esc leads to where it began
        shown = std::move(inside_->rows);
        s.back_query = inside_->back_query;
        s.back_key = inside_->back_key;
        stop_inside();
    } else {
        s.back_query = launcher_.query();
        s.back_key = launcher_.moved_key();
    }
    inside_ = std::move(s);
    launcher_.set_scope(inside_scope());
    launcher_.type(std::move(text));  // -> inside_query()
}

void App::leave_inside() {
    if (!inside_) return;
    stop_inside();
    const std::wstring query = inside_->back_query, key = inside_->back_key;
    launcher_.set_scope(std::nullopt);
    last_inside_ = std::move(*inside_);  // its rows are shown until the next list is there
    inside_.reset();
    launcher_.type(query);
    launcher_.select_key(key);
    const bool many = last_inside_->read > 1000;
    if (last_inside_->opened.empty()) last_inside_.reset();  // no line of it was opened: nothing to come back to
    else last_inside_->rows = {};                            // they are made anew then
    if (many) executor_->post([] { give_back_memory(); });
}

// The window closed: the next time it begins with the search by name, which offers the way back.
void App::on_hidden() {
    stop_lan();
    if (inside_) leave_inside();
    leave_dialog();
}

void App::on_scope(ScopeAction action, const Item* selected) {
    switch (action) {
        case ScopeAction::Enter: {
            const std::wstring typed(trim(std::wstring_view(launcher_.query())));
            const bool place = selected && !selected->path.empty() && (selected->kind == ItemKind::Repo || selected->kind == ItemKind::Folder || selected->kind == ItemKind::File);
            // The first row of the empty list is there by itself: nobody chose it.
            if (place && (!typed.empty() || launcher_.selected_index() > 0)) enter_inside(inside_place(*selected), {});
            else enter_inside(all_projects(), typed);
            break;
        }
        case ScopeAction::Leave: leave_inside(); break;
        case ScopeAction::Switch: {
            if (!inside_) break;
            const std::wstring text = launcher_.query();
            if (!inside_->place.root.empty()) enter_inside(all_projects(), text);
            else if (selected && !selected->path.empty()) enter_inside(inside_place(*selected), text);
            break;
        }
        case ScopeAction::Pick: show_places(); break;
        case ScopeAction::Ignore: show_left_out(nullptr); break;
    }
}

void App::show_places() {
    if (!inside_) return;
    std::vector<Item> items;
    size_t now = 0;
    auto add = [&](const std::wstring& root, const std::wstring& label, const std::wstring& path) {
        const bool here = inside_->place.root == root;
        if (here) now = items.size();
        items.push_back(make_action(L"place:" + root, label, {}, here ? kGlyphCheck : root.empty() ? kGlyphApps : kGlyphFolder, path));
    };
    add({}, all_projects().label, {});
    std::vector<std::pair<double, const RepoInfo*>> order;
    for (const RepoInfo& r : repos_) order.emplace_back(usage_.frecency(L"repo:" + r.path, search_options_.now_unix), &r);
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [use, r] : order) add(r->path, r->name, r->path);
    if (!inside_->place.root.empty() && now == 0) add(inside_->place.root, inside_->place.label, inside_->place.root);  // a folder
    Item parent = row(kPlaces, loc(L"Where to search", L"Nerede aransın"), {}, kGlyphInside);
    launcher_.show_list(parent, std::move(items), loc(L"Project…", L"Proje…"), {}, {}, now);
}

// ---------------------------------------------------------------------------------------------
// Searching

void App::stop_inside() {
    KillTimer(hwnd_, kTimerInside);
    if (inside_ && inside_->cancel) {
        *inside_->cancel = true;
        inside_->cancel.reset();
    }
}

// The search box while it looks into files. Also how it gets there by typing: "bul uart_init", "grep uart_init".
bool App::inside_query(const std::wstring& query) {
    if (!inside_) {
        const std::wstring folded = fold(query);
        for (const std::wstring_view word : {std::wstring_view(L"bul "), std::wstring_view(L"grep ")})
            if (folded.starts_with(word)) {
                const std::wstring text = query.substr(word.size());  // `query` is what the search box holds: it changes now
                launcher_.type({});  // what Esc goes back to
                enter_inside(all_projects(), text);
                return true;
            }
        return false;
    }
    InsideSearch& s = *inside_;
    const std::wstring text(trim(std::wstring_view(query)));
    if (text.size() < kMinText) {
        stop_inside();
        s.text.clear();
        s.files.clear();
        s.folded.clear();
        s.names.clear();
        s.waiting = false;
        show_earlier_finds();
        return true;
    }
    const bool news = text != s.text || s.stale;
    if (news && (text != s.asked || s.stale)) {  // not for every refresh of the list that comes meanwhile
        s.asked = text;
        SetTimer(hwnd_, kTimerInside, s.rows.empty() ? 10 : kTypingMs, nullptr);
    }
    if (!news || s.rows.empty()) show_inside(false);  // else the lines found so far stay until the next ones are there
    return true;
}

void App::start_inside() {
    KillTimer(hwnd_, kTimerInside);
    if (!inside_ || !launcher_.visible()) return;
    InsideSearch& s = *inside_;
    const std::wstring text(trim(std::wstring_view(s.asked)));
    if (text.size() < kMinText) return;
    stop_inside();
    s.cancel = std::make_shared<std::atomic<bool>>(false);
    s.text = text;
    s.stale = false;
    s.waiting = true;
    s.done = s.main_done = s.full = false;
    s.read = 0;
    s.roots = inside_roots();
    s.started = GetTickCount64();

    TextSearchRequest r;
    r.text = text;
    r.match_case = inside_case_;
    r.whole_word = inside_word_;
    r.roots = s.roots;
    // Build folders are in both lists: only when what .gitignore names is wanted as well. node_modules and the like never.
    const std::vector<std::string> built = store_.current()->get_list(keys::kLastDirs);
    for (const auto& g : store_.current()->get_list(keys::kExcludeDirs))
        if (gitignore_ || std::find(built.begin(), built.end(), g) == built.end()) r.skip.push_back(fold(widen(g)));
    if (gitignore_)
        for (const auto& g : built) r.skip.push_back(fold(widen(g)));
    r.ignore = ignore_rules_;
    r.gitignore = gitignore_;
    r.threads = std::clamp<size_t>(std::thread::hardware_concurrency(), 2, 8);
    // Detached: a disk that wakes up slowly holds up neither the window nor quitting.
    std::thread([this, r = std::move(r), cancel = s.cancel, target = hwnd_] {
        search_text(r, disk_text_source(), *cancel, [&](TextBatch&& b) {
            post_owned(target, WM_KAMIL_CALL, new std::function<void()>([this, cancel, batch = std::make_shared<TextBatch>(std::move(b))] { on_inside(cancel, *batch); }));
        });
    }).detach();
}

void App::on_inside(const std::shared_ptr<std::atomic<bool>>& search, TextBatch& b) {
    if (!inside_ || inside_->cancel != search) return;  // of a search that was given up
    InsideSearch& s = *inside_;
    s.read = b.read;
    s.large = b.large;
    const bool first = s.waiting;
    if (first) {
        if (b.files.empty() && b.names.empty() && !b.main_done) {  // nothing yet: what was there before stays for the moment
            if (s.rows.empty()) show_inside(true);
            else launcher_.refresh_footer();
            return;
        }
        s.waiting = false;
        s.files.clear();
        s.folded.clear();
        s.show_ignored = false;
    }
    for (TextFile& f : b.files) {
        const TextSearchRequest::Root& root = s.roots[f.root];
        const size_t from = root.one_of_many ? root.path.find_last_of(L"\\/") + 1 : root.path.size() + (root.path.ends_with(L'\\') ? 0 : 1);
        s.folded.emplace_back(fold(f.path), from);
        s.files.push_back(std::move(f));
    }
    s.names = std::move(b.names);
    s.main_done = b.main_done;
    s.done = b.done;
    s.full = b.full;
    if (b.done) s.cancel.reset();
    show_inside(!first);
    if (b.done)
        log_line("[inside] " + std::to_string(s.lines) + (b.full ? "+" : "") + " lines in " + std::to_string(s.in_files) + " files, left out " + std::to_string(s.hidden_lines) + "; " +
                 std::to_string(b.read) + " files read in " + std::to_string(GetTickCount64() - s.started) + " ms");
    if (first && !s.keep.empty()) select_inside(std::exchange(s.keep, {}));
    if (const Item* open = launcher_.action_parent(); b.done && open && open->key == kLeftOut) {  // its numbers are those of the new lines
        auto [items, sections] = left_out_items();
        launcher_.update_list(std::move(items), std::move(sections));
    }
}

// The line that was opened last, or the one that is there now after the file was changed.
void App::select_inside(const std::wstring& key) {
    const size_t colon = key.rfind(L':');
    if (colon == std::wstring::npos) return;
    const std::wstring_view file = std::wstring_view(key).substr(0, colon);
    const long line = std::wcstol(key.c_str() + colon + 1, nullptr, 10);
    const Item* best = nullptr;
    for (const Item& it : inside_->rows)
        if (it.code && std::wstring_view(it.key).substr(0, it.key.rfind(L':')) == file && (!best || std::abs(it.line - line) < std::abs(best->line - line))) best = &it;
    if (best) launcher_.select_key(best->key);
}

// The list of what was found, as the rules say it now: switching one on or off needs no new search.
void App::show_inside(bool extended) {
    InsideSearch& s = *inside_;
    std::vector<size_t> shown, hidden;
    bool phrase = false, hidden_phrase = false;
    for (size_t i = 0; i < s.files.size(); ++i) {
        const bool out = ignore_rules_.covers(s.folded[i].first, s.folded[i].second);
        (out ? hidden : shown).push_back(i);
        bool& any = out ? hidden_phrase : phrase;
        for (const TextHit& h : s.files[i].hits) any |= h.phrase;
    }
    // The words one by one only when they are nowhere as they were typed.
    const bool words = !phrase && s.main_done;
    if (!phrase && !words) shown.clear();
    auto lines_of = [](const TextFile& f, bool only_phrase) {
        return only_phrase ? static_cast<size_t>(std::count_if(f.hits.begin(), f.hits.end(), [](const TextHit& h) { return h.phrase; })) : f.hits.size();
    };
    s.lines = s.in_files = s.hidden_lines = 0;
    std::set<std::wstring_view> seen;
    s.twice.clear();
    for (const size_t i : shown)
        if (const size_t n = lines_of(s.files[i], phrase)) {
            s.lines += n;
            ++s.in_files;
            const std::wstring_view name = std::wstring_view(s.folded[i].first).substr(s.folded[i].first.rfind(L'\\') + 1);
            if (!seen.insert(name).second) s.twice.emplace(name);
        }
    for (const size_t i : hidden) s.hidden_lines += lines_of(s.files[i], phrase || hidden_phrase);

    std::vector<const TextName*> names;
    for (const TextName& n : s.names) {
        const TextSearchRequest::Root& root = s.roots[n.root];
        if (names.size() < 4 && !ignore_rules_.covers(fold(n.path), root.one_of_many ? root.path.find_last_of(L"\\/") + 1 : root.path.size() + 1)) names.push_back(&n);
    }

    std::vector<Item> rows;
    rows.reserve(names.size() + s.lines + s.hidden_lines + 1);  // hits point into it
    std::vector<Hit> hits;
    std::vector<ListSection> sections;
    const bool all = s.place.root.empty();
    auto below = [&](const std::wstring& path, size_t root) {  // "src\\drivers\\uart.c"; of all projects: "sensor\\src\\..."
        const std::wstring& r = s.roots[root].path;
        const size_t from = all ? r.find_last_of(L"\\/") + 1 : r.size() + 1;
        return path.substr(std::min(from, path.size()));
    };
    if (!names.empty()) {
        sections.push_back({0, loc(L"Files", L"Dosyalar"), {}});
        const FuzzyMatcher matcher(s.text);
        for (const TextName* n : names) {
            rows.push_back(make_file_item(n->path, false, false));
            Item& it = rows.back();
            const std::wstring where = below(n->path, n->root);
            it.subtitle = where.size() > it.title.size() ? where.substr(0, where.size() - it.title.size() - 1) : std::wstring();
            Hit hit{&it, 0, {}};
            matcher.highlight(it.title, it.title_folded, &hit.positions);
            hits.push_back(std::move(hit));
        }
    }
    auto add_lines = [&](const std::vector<size_t>& files, bool only_phrase) {
        for (const size_t i : files) {
            const TextFile& f = s.files[i];
            Item base = make_file_item(f.path, false, false);
            base.subtitle = below(f.path, f.root);
            base.code = true;
            for (const TextHit& h : f.hits) {
                if (only_phrase && !h.phrase) continue;
                Item it = base;
                it.key = std::wstring(kHit) + f.path + L":" + std::to_wstring(h.line);
                it.title = h.text;
                it.line = h.line;
                it.column = h.column;
                it.prepare();
                rows.push_back(std::move(it));
                hits.push_back(Hit{&rows.back(), 0, h.positions});
            }
        }
    };
    auto counted = [&](size_t n, bool more) { return fmt(loc(L"{} lines", L"{} satır"), grouped(n) + (more ? L"+" : L"")); };
    if (s.lines && (!names.empty() || words)) sections.push_back({hits.size(), words && s.text.find(L' ') != std::wstring::npos ? loc(L"Lines with these words", L"Bu sözcüklerin geçtiği satırlar") : loc(L"Lines", L"Satırlar"), counted(s.lines, s.full)});
    add_lines(shown, phrase);
    if (s.hidden_lines && s.show_ignored) {
        sections.push_back({hits.size(), loc(L"Left out of searches", L"Hariç tutulanlar"), counted(s.hidden_lines, false)});
        add_lines(hidden, phrase || hidden_phrase);
    } else if (s.hidden_lines) {
        rows.push_back(row(kIgnoredRow, fmt(loc(L"{} more lines in what is left out", L"Hariç tutulan yerlerde {} satır daha"), grouped(s.hidden_lines)), {}, kGlyphIgnore));
        hits.push_back(Hit{&rows.back(), 0, {}});
    }

    if (hits.empty()) {
        const std::wstring seen = fmt(loc(L"{} files looked into", L"{} dosyaya bakıldı"), grouped(s.read));
        if (!s.done) launcher_.set_empty_hint(s.read ? seen : std::wstring(), loc(L"Searching…", L"Aranıyor…"));
        else launcher_.set_empty_hint(seen + (gitignore_ ? loc(L"  ·  not build folders, nor what .gitignore names", L"  ·  derleme klasörlerine ve .gitignore'dakilere bakılmadı") : L""));
    }
    launcher_.set_results(std::move(hits), std::move(sections), std::nullopt, extended);
    s.rows = std::move(rows);
}

// Nothing typed yet: what was looked for before.
void App::show_earlier_finds() {
    InsideSearch& s = *inside_;
    std::vector<Item> rows;
    rows.reserve(finds_.size());
    std::vector<Hit> hits;
    for (size_t i = 0; i < finds_.size(); ++i) {
        const Find& f = finds_[i];
        Item it = row(L"", f.text, f.root.empty() ? all_projects().label : last_part(f.root), kGlyphHistory);
        it.key = it.target = std::wstring(kFindRow) + std::to_wstring(i);
        it.completion = f.text;
        rows.push_back(std::move(it));
        hits.push_back(Hit{&rows.back(), 0, {}});
    }
    std::vector<ListSection> sections;
    if (!hits.empty()) sections.push_back({0, loc(L"Earlier searches", L"Son aramalar"), {}});
    launcher_.set_empty_hint(loc(L"A word of the code, or the name of a file. Several words: lines that have all of them.",
                                 L"Koddan bir sözcük ya da dosya adı. Birden çok sözcük: hepsinin geçtiği satırlar."),
                             loc(L"At least two letters", L"En az iki harf yaz"));
    launcher_.set_results(std::move(hits), std::move(sections));
    s.rows = std::move(rows);
    s.asked.clear();
}

void App::remember_find() {
    const Find f{inside_->place.root, inside_->text};
    if (f.text.size() < kMinText) return;
    std::erase_if(finds_, [&](const Find& o) { return o.root == f.root && fold(o.text) == fold(f.text); });
    finds_.insert(finds_.begin(), f);
    if (finds_.size() > kFinds) finds_.resize(kFinds);
    write_ui_state();
}

// ---------------------------------------------------------------------------------------------
// From the search by name

// In the empty list, after a line was opened: back to the others, where one left off.
const Item* App::last_inside_row() {
    if (!last_inside_ || last_inside_->opened.empty()) return nullptr;
    if (GetTickCount64() - last_inside_->opened_at > kLastMs) {
        last_inside_.reset();
        return nullptr;
    }
    last_row_ = row(kLastRow, last_inside_->text, last_inside_->place.label + L"  ·  " + fmt(loc(L"{} lines", L"{} satır"), grouped(last_inside_->lines)), kGlyphInside);
    return &*last_row_;
}

// At the end of the results: the same words inside files, and how many files the user's list keeps from sight.
void App::add_inside_rows(const std::wstring& query, TypeFilter filter, bool nothing, size_t ignored, std::vector<Hit>& hits) {
    inside_items_.clear();
    inside_items_.reserve(2);  // hits point into it
    const bool files = filter == TypeFilter::File || filter == TypeFilter::Folder;
    if (query.size() < 2 || (!files && !nothing)) return;
    auto add = [&](Item it, size_t at) {
        it.completion = query;  // Tab: nothing to complete
        inside_items_.push_back(std::move(it));
        hits.insert(hits.begin() + static_cast<std::ptrdiff_t>(std::min(at, hits.size())), Hit{&inside_items_.back(), 0, {}});
    };
    if (ignored) add(row(kHiddenRow, fmt(loc(L"{} more in what is left out", L"Hariç tutulan yerlerde {} sonuç daha"), grouped(ignored)), {}, kGlyphIgnore), nothing ? 0 : hits.size());
    if (filter != TypeFilter::Folder && query.size() >= 3) {
        size_t at = hits.size();
        for (size_t i = 0; !disk_ && i < hits.size(); ++i)
            if (is_disk_row(*hits[i].item)) at = i + 1;  // below "search all disks"
        add(row(kStartRow, fmt(loc(L"Search inside files: {}", L"Dosyaların içinde ara: {}"), query), loc(L"In all projects", L"Bütün projelerde"), kGlyphInside), at);
    }
}

bool App::activate_inside(const Item& item, LaunchMode mode) {
    if (!is_inside_row(item)) {
        if (inside_ && item.kind == ItemKind::File) {  // one of the names above the lines
            inside_->opened = std::wstring(kHit) + item.path + L":0";
            inside_->opened_at = GetTickCount64();
            remember_find();
        }
        return false;
    }
    if (item.code) {
        if (inside_) {
            inside_->opened = item.key;
            inside_->opened_at = GetTickCount64();
            remember_find();
        }
        if (search_options_.learning) {  // the file was used, whatever led to it
            usage_.record(L"file:" + item.path, {}, search_options_.now_unix);
            schedule_usage_save();
        }
        if (mode == LaunchMode::OpenLocation) {
            open_file(item, mode);
            return true;
        }
        launcher_.hide();
        open_at_line(item.path, item.line, item.column);
        return true;
    }
    if (item.key == kStartRow) {
        enter_inside(all_projects(), std::wstring(trim(std::wstring_view(launcher_.query()))));
    } else if (item.key == kIgnoredRow) {
        if (inside_) {
            inside_->show_ignored = true;
            show_inside(true);
        }
    } else if (item.key == kHiddenRow) {
        show_hidden_for_ = std::wstring(trim(std::wstring_view(launcher_.query())));
        run_query(launcher_.query(), true);
    } else if (item.key == kLastRow && last_inside_) {
        InsideSearch s = std::move(*last_inside_);
        last_inside_.reset();
        s.back_query.clear();
        s.back_key.clear();
        s.keep = s.opened;
        s.asked = s.text;
        const std::wstring text = s.text, opened = s.opened;
        inside_ = std::move(s);
        launcher_.set_scope(inside_scope());
        launcher_.type(text);    // what is known is there at once ...
        select_inside(opened);
        inside_->asked = text;  // ... and is looked up again: the files were worked on
        SetTimer(hwnd_, kTimerInside, 30, nullptr);
    } else if (item.key.starts_with(kFindRow)) {
        const size_t i = std::wcstoul(item.key.c_str() + kFindRow.size(), nullptr, 10);
        if (i < finds_.size()) {
            const Find f = finds_[i];
            enter_inside(f.root.empty() ? all_projects() : InsidePlace{f.root, last_part(f.root)}, f.text);
        }
    }
    return true;
}

std::optional<std::vector<Item>> App::inside_actions(const Item& item) const {
    if (!is_inside_row(item)) return std::nullopt;
    std::vector<Item> list;
    if (!item.code) return list;
    list.push_back(make_action(L"inside-open", fmt(loc(L"Open at line {}", L"{}. satırda aç"), std::to_wstring(item.line)), {}, kGlyphPlay, item.subtitle));
    list.push_back(make_action(L"inside-leave-out", loc(L"Leave out…", L"Hariç tut…"), {}, kGlyphIgnore, loc(L"its folder, its type or the file", L"klasörünü, türünü ya da dosyayı")));
    list.push_back(make_action(L"copy-inside-line", loc(L"Copy the line", L"Satırı kopyala"), {}, kGlyphCopy, item.title));
    for (Item& a : file_actions(item))
        if (a.target == L"file-copy" || a.target == L"file-location" || a.target == L"file-terminal" || a.target == L"file-openas") list.push_back(std::move(a));
    return list;
}

bool App::run_inside_action(const Item& parent, const std::wstring& action) {
    if (action == L"inside") {
        enter_inside(inside_place(parent), {});
        return true;
    }
    if (action == L"inside-leave-out") {
        show_left_out(&parent);
        return true;
    }
    if (parent.key == kPlaces) {
        const std::wstring root = action.substr(6), text = launcher_.query();  // "place:"
        InsidePlace place = all_projects();
        if (!root.empty()) {
            place = {root, last_part(root)};
            for (const RepoInfo& r : repos_)
                if (r.path == root) place.label = r.name;
        }
        launcher_.back_to_results();
        enter_inside(std::move(place), text);
        return true;
    }
    if (parent.key == kLeftOut) {
        change_left_out(action);
        return true;
    }
    if (!parent.code) return false;
    if (action == L"inside-open") {
        activate_inside(parent, LaunchMode::Normal);
    } else if (action == L"copy-inside-line") {
        copy_to_clipboard(hwnd_, parent.title);
        launcher_.back_to_results();
        launcher_.flash(fmt(loc(L"Copied: {}", L"Kopyalandı: {}"), parent.title));
    } else {
        return false;  // what any file can do
    }
    return true;
}

bool App::inside_footer(const Item& item, Footer& f) const {
    using Do = FooterHint::Do;
    if (!inside_) {
        if (!is_inside_row(item)) return false;
        f.left = item.subtitle;
        f.hints = {{L"Enter", item.key == kHiddenRow ? loc(L"Show", L"Göster") : item.key == kLastRow ? loc(L"Go on", L"Devam et") : loc(L"Search", L"Ara"), Do::Activate}};
        return true;
    }
    const InsideSearch& s = *inside_;
    std::wstring count;
    if (!s.done && !s.text.empty()) count = fmt(loc(L"searching…  {} files", L"aranıyor…  {} dosya"), grouped(s.read));
    else if (s.lines) count = fmt(loc(L"{} lines, {} files", L"{} satır, {} dosya"), grouped(s.lines) + (s.full ? L"+" : L""), grouped(s.in_files));
    f.left = count;
    if (const std::wstring where = item.code ? item.subtitle.substr(0, std::min(item.subtitle.rfind(L'\\'), item.subtitle.size())) : item.kind == ItemKind::File ? item.subtitle : std::wstring();
        !where.empty() && where != last_part(item.path))
        f.left += (f.left.empty() ? L"" : L"  ·  ") + where;
    if (item.kind != ItemKind::File) {
        f.hints = {{L"Enter", item.key == kIgnoredRow ? loc(L"Show", L"Göster") : loc(L"Search", L"Ara"), Do::Activate}};
        return true;
    }
    FooterHint out{L"Alt+X", loc(L"Leave out", L"Hariç tut"), Do::Quick, L'X'};
    out.button = true;
    f.hints = {{L"Enter", loc(L"Open", L"Aç"), Do::Activate}, out, {L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions}};
    return true;
}

bool App::inside_row_info(const Item& item, RowInfo& info) const {
    if (!is_inside_row(item)) return false;
    if (!item.code) {
        info.kind = L" ";
    } else if (inside_) {
        const std::wstring& where = item.subtitle;  // "sensor\\src\\uart.c"; of one project: "src\\uart.c"
        if (inside_->place.root.empty()) info.kind = where.substr(0, where.find(L'\\'));
        // One of ten files called CMakeLists.txt: which one. "src" does not say much, "uart\\src" does.
        if (const size_t name = where.rfind(L'\\'); name != std::wstring::npos && inside_->twice.contains(fold(where.substr(name + 1)))) {
            size_t from = where.rfind(L'\\', name - 1) + 1;
            while (from > 0 && common_name(fold(where.substr(from, where.find(L'\\', from) - from)))) from = from > 1 ? where.rfind(L'\\', from - 2) + 1 : 0;
            const std::wstring folder = where.substr(from, name - from);
            if (from == 0 || info.kind.empty()) info.kind = folder;
            else info.kind += (where.find(L'\\') + 1 == from ? L"\\" : L"\\…\\") + folder;
        }
    }
    return true;
}

// The lines around a hit. Read when it is selected; while an arrow key is held down only the last one counts.
bool App::add_inside_preview(const Item& item, Preview& pv) {
    if (!item.code) return false;
    for (const Around& a : around_)
        if (a.key == item.key) {
            if (a.code.lines.empty()) {
                pv.note = loc(L"The file cannot be read", L"Dosya okunamıyor");
                return true;
            }
            pv.around = a.code;
            // What was found, in the line as it is shown here: with its indentation, tabs as four spaces.
            const size_t at = static_cast<size_t>(a.code.line - a.code.first);
            if (inside_ && at < a.code.lines.size()) {
                const std::wstring& line = a.code.lines[at];
                const FuzzyMatcher words(inside_->text);
                const bool whole = find_folded(line, fold(inside_->text)) != std::wstring::npos;
                for (const std::wstring& w : whole ? std::vector<std::wstring>{fold(inside_->text)} : words.words())
                    for (size_t p = find_folded(line, w); p != std::wstring::npos; p = find_folded(line, w, p + w.size()))
                        for (size_t k = p; k < p + w.size(); ++k) pv.around->positions.push_back(static_cast<uint16_t>(k));
                std::sort(pv.around->positions.begin(), pv.around->positions.end());
            }
            return true;
        }
    around_next_ = {item.key, item.path, item.line};
    if (!around_busy_) read_around();
    return true;
}

void App::read_around() {
    const AroundWanted want = std::exchange(around_next_, {});
    if (want.key.empty()) return;
    around_busy_ = true;
    in_background([this, want]() -> std::function<void()> {
        Around a{want.key, {}};
        a.code.line = want.line;
        std::string bytes;
        if (disk_text_source().read(want.path, 32u << 20, bytes) == TextSource::Read::Ok && text_as_utf8(bytes))
            a.code.lines = lines_around(bytes, want.line, kAround, kAround, &a.code.first);
        return [this, a = std::move(a)] {
            around_busy_ = false;
            around_.push_back(a);
            if (around_.size() > 24) around_.erase(around_.begin());
            if (launcher_.visible()) launcher_.refresh_footer();  // redraws the pane
            read_around();
        };
    });
}

// ---------------------------------------------------------------------------------------------
// What is left out: one list, with a tick for what counts now. What is switched off stays in it.

void App::load_ignore(const Settings& s) {
    std::vector<std::wstring> list;
    for (const auto& p : s.get_list(keys::kIgnore)) list.push_back(widen(p));
    gitignore_ = s.get_bool(keys::kGitignore);
    if (list == ignore_on_ && !ignore_rules_.empty() == !list.empty()) return;  // what was written from here
    for (const std::wstring& p : ignore_on_)  // taken out in settings.yaml: remembered like any other
        if (std::none_of(list.begin(), list.end(), [&](const std::wstring& o) { return same_pattern(o, p); })) ignore_off_.insert(ignore_off_.begin(), p);
    ignore_on_ = std::move(list);
    apply_ignore();
}

void App::apply_ignore() {
    std::erase_if(ignore_off_, [&](const std::wstring& p) {
        return std::any_of(ignore_on_.begin(), ignore_on_.end(), [&](const std::wstring& o) { return same_pattern(o, p); });
    });
    if (ignore_off_.size() > kRemembered) ignore_off_.resize(kRemembered);
    ignore_rules_ = IgnoreRules(ignore_on_);
    if (file_index_) file_index_->set_ignore(ignore_rules_);
}

void App::save_ignore() {
    KillTimer(hwnd_, kTimerIgnore);
    if (!std::exchange(ignore_dirty_, false)) return;
    std::vector<std::string> list;
    for (const std::wstring& p : ignore_on_) list.push_back(narrow(p));
    std::optional<std::string> text = settings_text_;
    if (store_.current()->get_list(keys::kIgnore) != list) text = set_yaml_list(*text, keys::kIgnore, list);
    if (text && store_.current()->get_bool(keys::kGitignore) != gitignore_) text = set_yaml_scalar(*text, keys::kGitignore, std::string(gitignore_ ? "true" : "false"));
    if (!text) log_line("[inside] search is written on one line in settings.yaml: what is left out counts until Kamil closes");
    else if (*text != settings_text_) commit_settings_text(keys::kIgnore, *text, std::string(keys::kIgnore) + ": " + std::to_string(list.size()) + " entries");
    write_ui_state();
}

// The parts of a path that a rule can name, from the outside in: "Middlewares", "FreeRTOS", "tasks.c", "*.c".
std::vector<App::LeftOutRow> App::left_out_choices(const std::wstring& path, size_t from, bool is_dir) const {
    std::vector<LeftOutRow> out;
    std::vector<std::wstring> parts;
    for (size_t at = from; at < path.size();) {
        const size_t slash = std::min(path.find(L'\\', at), path.size());
        parts.push_back(path.substr(at, slash - at));
        at = slash + 1;
    }
    if (parts.empty()) return out;
    const std::wstring above = from > 1 ? last_part(std::wstring_view(path).substr(0, from - 1)) : std::wstring();
    const size_t folders = is_dir ? parts.size() : parts.size() - 1;
    for (size_t i = 0; i < folders; ++i) {
        const std::wstring& parent = i ? parts[i - 1] : above;
        out.push_back({common_name(fold(parts[i])) && !parent.empty() ? parent + L"/" + parts[i] : parts[i], loc(L"folder", L"klasör")});
    }
    if (out.size() > 4) out.erase(out.begin() + 2, out.end() - 2);  // the outer ones and the nearest
    if (is_dir) return out;
    const std::wstring& name = parts.back();
    const size_t dot = name.rfind(L'.');
    const LeftOutRow type{dot != std::wstring::npos && dot > 0 ? L"*" + name.substr(dot) : std::wstring(), loc(L"all files of this type", L"bu türdeki bütün dosyalar")};
    const bool code = is_code_file(fold(name));  // a type of source code is hardly what is in the way
    if (!code && !type.pattern.empty()) out.push_back(type);
    out.push_back({name, loc(L"files of this name", L"bu addaki dosyalar")});
    if (code && !type.pattern.empty()) out.push_back(type);
    return out;
}

// Where most of the lines are: of folders in folders with the same lines only the outer one.
std::vector<App::LeftOutRow> App::most_lines() const {
    struct Place {
        size_t lines = 0;
        LeftOutRow row;
    };
    std::map<std::wstring, Place> places;  // by folder; types as "*.map"
    for (size_t i = 0; i < inside_->files.size(); ++i) {
        const auto& [folded, from] = inside_->folded[i];
        if (ignore_rules_.covers(folded, from)) continue;
        const std::wstring& path = inside_->files[i].path;
        const size_t n = inside_->files[i].hits.size();
        const size_t project = inside_->place.root.empty() ? folded.find(L'\\', from) : std::wstring::npos;  // its name is no folder among others
        for (size_t slash = folded.find(L'\\', from); slash != std::wstring::npos; slash = folded.find(L'\\', slash + 1)) {
            if (slash == project) continue;
            Place& p = places[folded.substr(0, slash)];
            p.lines += n;
            if (p.row.pattern.empty()) p.row = left_out_choices(path.substr(0, slash), from, true).back();
        }
        if (const size_t dot = folded.rfind(L'.'); dot != std::wstring::npos && dot > folded.rfind(L'\\') + 1 && !is_code_file(std::wstring_view(folded).substr(folded.rfind(L'\\') + 1))) {
            Place& p = places[L"*" + folded.substr(dot)];
            p.lines += n;
            p.row = {L"*" + path.substr(dot), loc(L"all files of this type", L"bu türdeki bütün dosyalar")};
        }
    }
    std::vector<std::pair<std::wstring, Place>> order(places.begin(), places.end());
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second.lines != b.second.lines ? a.second.lines > b.second.lines : a.first.size() < b.first.size(); });
    std::vector<LeftOutRow> out;
    std::vector<const std::pair<std::wstring, Place>*> taken;
    for (const auto& p : order) {
        if (out.size() == 6 || p.second.lines * 20 < inside_->lines) break;
        const bool inner = std::any_of(taken.begin(), taken.end(), [&](const auto* t) { return is_in_folder(p.first, t->first) && p.second.lines * 5 >= t->second.lines * 4; });
        if (inner) continue;
        taken.push_back(&p);
        if (std::none_of(out.begin(), out.end(), [&](const LeftOutRow& o) { return same_pattern(o.pattern, p.second.row.pattern); })) out.push_back(p.second.row);
    }
    return out;
}

// Nothing was looked for yet: folders of other people's code, by the names they usually have.
std::vector<App::LeftOutRow> App::library_folders() const {
    static constexpr std::wstring_view kNames[] = {L"third_party", L"thirdparty", L"third-party", L"3rdparty", L"3rd_party", L"external", L"externals", L"extern", L"vendor", L"vendors", L"deps",
                                                   L"dependencies", L"submodules", L"middlewares", L"cmsis*", L"stm32*_hal_driver", L"*_ll_driver", L"freertos*", L"lwip*", L"mbedtls*", L"nanopb*",
                                                   L"googletest*", L"gtest", L"generated"};
    std::vector<LeftOutRow> rows;
    if (!file_index_) return rows;
    for (const FileIndex::NamedFolder& f : file_index_->folders_named(kNames)) {
        if (rows.size() == 5 || f.files < 3) break;
        rows.push_back({f.name, fmt(loc(L"folder  ·  {} files", L"klasör  ·  {} dosya"), grouped(f.files))});
    }
    return rows;
}

// `from`: the result it is about: its folders, its type and itself come first. Without one: where most of the lines are.
// The rows stay where they are while the list is open; only their ticks and numbers change.
void App::show_left_out(const Item* from) {
    if (const Item* open = launcher_.action_parent(); open && open->key == kLeftOut) {  // the button again
        launcher_.back_to_results();
        return;
    }
    left_out_.clear();
    auto add = [&](std::wstring title, std::vector<LeftOutRow> rows) {
        for (const LeftOutPart& p : left_out_)
            std::erase_if(rows, [&](const LeftOutRow& r) { return std::any_of(p.rows.begin(), p.rows.end(), [&](const LeftOutRow& o) { return same_pattern(o.pattern, r.pattern); }); });
        if (!rows.empty()) left_out_.push_back({std::move(title), std::move(rows)});
    };
    if (from && (from->kind == ItemKind::File || from->kind == ItemKind::Folder)) {
        size_t begin = from->path.find_last_of(L"\\/") + 1, longest = 0;  // the parts that count: below the project, else below a searched folder
        auto below = [&](const std::wstring& root, size_t at) {
            if (root.size() > longest && is_in_folder(from->path, root)) longest = root.size(), begin = at;
        };
        if (inside_)
            for (const auto& r : inside_->roots) below(r.path, r.one_of_many ? r.path.find_last_of(L"\\/") + 1 : r.path.size() + 1);
        else if (file_index_)
            for (const IndexRoot& r : file_index_->roots()) below(r.path.wstring(), r.path.wstring().size() + (r.path.wstring().ends_with(L'\\') ? 0 : 1));
        longest = 0;
        for (const RepoInfo& r : repos_) below(r.path, r.path.size() + 1);
        std::vector<LeftOutRow> rows = left_out_choices(from->path, begin, from->kind == ItemKind::Folder);
        if (longest && (!inside_ || inside_->place.root.empty())) rows.push_back({last_part(std::wstring_view(from->path).substr(0, longest)), loc(L"the whole project", L"bütün proje")});  // last: seldom meant
        add(loc(L"Of the selected result", L"Seçili sonuçtan"), std::move(rows));
    }
    std::vector<LeftOutRow> known;
    for (const auto* list : {&ignore_on_, &ignore_off_})
        for (const std::wstring& p : *list) known.push_back({p, {}});
    add(loc(L"Left out", L"Hariç tutulanlar"), std::move(known));
    if (inside_ && !inside_->files.empty()) add(loc(L"Most lines are in", L"En çok satır buralarda"), most_lines());
    else if (!from) add(loc(L"Found in your projects", L"Projelerinde bulunanlar"), library_folders());

    auto [items, sections] = left_out_items();
    const Item parent = row(kLeftOut, loc(L"Left out of searches", L"Aramalarda hariç tutulanlar"), loc(L"By name and inside files. What is switched off is remembered.", L"Ada göre ve dosya içinde aramada. İşareti kalkan hatırlanır."), kGlyphIgnore);
    launcher_.show_list(parent, std::move(items), loc(L"Folder, file or *.type…", L"Klasör, dosya ya da *.uzantı…"), std::move(sections), [](const std::wstring& typed) -> std::optional<Item> {
        const std::wstring pattern = clean_ignore_pattern(typed);
        if (pattern.empty()) return std::nullopt;
        return make_action(L"out+:" + pattern, fmt(loc(L"Leave out {}", L"Hariç tut: {}"), pattern), {}, kGlyphAdd);
    });
}

std::pair<std::vector<Item>, std::vector<ListSection>> App::left_out_items() const {
    std::vector<Item> items;
    std::vector<ListSection> sections;
    for (const LeftOutPart& part : left_out_) {
        sections.push_back({items.size(), part.title, {}});
        for (const LeftOutRow& r : part.rows) {
            const bool on = std::any_of(ignore_on_.begin(), ignore_on_.end(), [&](const std::wstring& o) { return same_pattern(o, r.pattern); });
            size_t lines = 0;  // of those that were found, how many it takes away
            if (inside_) {
                const IgnoreRules rule({r.pattern});
                for (size_t i = 0; i < inside_->files.size(); ++i)
                    if (rule.covers(inside_->folded[i].first, inside_->folded[i].second)) lines += inside_->files[i].hits.size();
            }
            std::wstring note = r.what;
            if (lines) note += (note.empty() ? L"" : L"  ·  ") + fmt(loc(L"{} lines", L"{} satır"), grouped(lines));
            items.push_back(make_action(L"out:" + r.pattern, r.pattern, {}, on ? kGlyphOn : kGlyphOff, std::move(note)));
        }
    }
    if (inside_) {
        sections.push_back({items.size(), loc(L"Inside files", L"Dosya içinde ararken"), {}});
        items.push_back(make_action(L"out-git", loc(L"Not build folders, nor what .gitignore names", L"Derleme klasörlerine ve .gitignore'dakilere bakma"), {}, gitignore_ ? kGlyphOn : kGlyphOff));
        items.push_back(make_action(L"out-word", loc(L"Whole words only", L"Yalnız tam sözcük"), {}, inside_word_ ? kGlyphOn : kGlyphOff));
        items.push_back(make_action(L"out-case", loc(L"Match upper and lower case", L"Büyük/küçük harfe bak"), {}, inside_case_ ? kGlyphOn : kGlyphOff));
    }
    return {std::move(items), std::move(sections)};
}

// A row of that list: a pattern is added, or switched on or off; or one of the options.
void App::change_left_out(const std::wstring& action) {
    bool again = false;  // the files have to be looked into once more
    std::wstring select = action;
    if (action == L"out-git") {
        gitignore_ = !gitignore_;
        again = ignore_dirty_ = true;
    } else if (action == L"out-word") {
        inside_word_ = !inside_word_;
        again = true;
    } else if (action == L"out-case") {
        inside_case_ = !inside_case_;
        again = true;
    } else {
        const bool add = action.starts_with(L"out+:");
        const std::wstring pattern = action.substr(add ? 5 : 4);
        const bool was_on = std::any_of(ignore_on_.begin(), ignore_on_.end(), [&](const std::wstring& o) { return same_pattern(o, pattern); });
        auto same = [&](const std::wstring& o) { return same_pattern(o, pattern); };
        std::erase_if(ignore_on_, same);
        std::erase_if(ignore_off_, same);
        if (add || !was_on) ignore_on_.insert(ignore_on_.begin(), pattern);
        else ignore_off_.insert(ignore_off_.begin(), pattern);
        if (std::none_of(left_out_.begin(), left_out_.end(), [&](const LeftOutPart& p) { return std::any_of(p.rows.begin(), p.rows.end(), [&](const LeftOutRow& r) { return same(r.pattern); }); })) {
            // Typed: on top of the list.
            auto part = std::find_if(left_out_.begin(), left_out_.end(), [](const LeftOutPart& p) { return p.title == loc(L"Left out", L"Hariç tutulanlar"); });
            if (part == left_out_.end()) part = left_out_.insert(left_out_.begin(), {loc(L"Left out", L"Hariç tutulanlar"), {}});
            part->rows.insert(part->rows.begin(), {pattern, {}});
        }
        apply_ignore();
        log_line(L"[inside] " + pattern + (add || !was_on ? L" is left out" : L" is searched again"));
        ignore_dirty_ = true;
        again = inside_ && inside_->full;  // there may be others in the place of those that go
        select = L"out:" + pattern;
    }
    SetTimer(hwnd_, kTimerIgnore, kSaveMs, nullptr);
    if (inside_) {
        launcher_.set_scope(inside_scope());
        if (again && !inside_->text.empty()) {
            inside_->asked = inside_->text;
            inside_->stale = true;
            SetTimer(hwnd_, kTimerInside, 10, nullptr);
        }
        if (!inside_->text.empty()) show_inside(true);
    }
    auto [items, sections] = left_out_items();
    launcher_.update_list(std::move(items), std::move(sections), select);
}

}  // namespace kamil
