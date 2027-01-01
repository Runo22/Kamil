#include <algorithm>
#include <filesystem>
#include <fstream>

#include "core/file_index.h"
#include "core/text.h"
#include "test.h"

using namespace kamil;
namespace fs = std::filesystem;

TEST(file_index_build_and_search) {
    const fs::path root = fs::temp_directory_path() / "kamil_test_index";
    fs::remove_all(root);
    auto touch = [&](const fs::path& rel) {
        fs::create_directories((root / rel).parent_path());
        std::ofstream(root / rel) << "x";
    };
    touch("tools/deploy.bat");
    touch("tools/deploy_notes.txt");
    touch("tools/py/flash_device.pyw");
    touch("tools/py/sub/deep/deeper/too_deep.py");
    touch("tools/node_modules/pkg/index.js");
    touch("repo/.git/HEAD");  // not in tools: a repository has no depth limit
#ifndef __MINGW32__  // the MinGW compile-check build under Wine cannot create non-ANSI names; MSVC CI covers it
    fs::create_directories(root / L"belgeler" / widen("Çalışma Planı"));
#else
    fs::create_directories(root / L"belgeler");
#endif

    IndexRoot r;
    r.path = root;
    r.bonus = 30;
    r.max_depth = 4;
    IndexOptions opt;
    opt.exclude_dirs = {L"node_modules"};
    FileIndex idx = FileIndex::build({r}, opt);

    auto find = [&](std::wstring_view q) {
        FuzzyMatcher m(q);
        return idx.search(m, 10);
    };
    auto names = [&](const std::vector<FileIndex::Match>& ms) {
        std::vector<std::wstring> out;
        for (const auto& m : ms) out.emplace_back(idx.name(m.entry));
        return out;
    };

    auto hits = find(L"deploy");
    CHECK(hits.size() >= 2);
    CHECK(std::wstring(idx.name(hits[0].entry)) == L"deploy.bat");  // runnable script first
    CHECK(idx.is_script(hits[0].entry));
    CHECK(idx.path(hits[0].entry) == (root / "tools" / "deploy.bat").wstring());
    CHECK_EQ(hits[0].score >= 30, true);  // includes the folder priority

    CHECK(!find(L"flash").empty());
    CHECK(find(L"too_deep").empty());     // beyond max_depth
    CHECK(find(L"index.js").empty());     // excluded directory
    CHECK(find(L"HEAD").empty());         // hidden .git directory
#ifndef __MINGW32__
    auto plan = names(find(L"calisma plan"));
    CHECK(!plan.empty() && plan[0] == widen("Çalışma Planı"));
#else
    (void)names;
#endif

    // Folders are indexed too.
    bool folder = false;
    for (const auto& m : find(L"belgeler")) folder |= idx.is_dir(m.entry);
    CHECK(folder);

    // include filter: only scripts
    r.include = {L"*.bat", L"*.pyw"};
    FileIndex scripts = FileIndex::build({r}, opt);
    FuzzyMatcher m(L"deploy");
    auto only = scripts.search(m, 10);
    CHECK_EQ(only.size(), 1u);

    fs::remove_all(root);
}

TEST(file_index_incremental_and_cache) {
    const fs::path root = fs::temp_directory_path() / "kamil_test_index_inc";
    fs::remove_all(root);
    fs::create_directories(root / "tools" / "node_modules");
    std::ofstream(root / "tools" / "old.bat") << "x";

    IndexRoot r;
    r.path = root;
    r.max_depth = 4;
    IndexOptions opt;
    opt.exclude_dirs = {L"node_modules"};
    FileIndex idx = FileIndex::build({r}, opt);
    auto count = [&](FileIndex& i, std::wstring_view q) { return i.search(FuzzyMatcher(q), 10).size(); };
    CHECK_EQ(count(idx, L"newscript"), 0u);

    const std::wstring added = (root / "tools" / "newscript.ps1").wstring();
    CHECK(idx.add_file(added));
    CHECK(!idx.add_file(added));  // no duplicates
    CHECK_EQ(count(idx, L"newscript"), 1u);
    CHECK(!idx.add_file((root / "tools" / "node_modules" / "x.js").wstring()));  // excluded folder is not indexed
    CHECK(!idx.add_file((root / "elsewhere" / "y.txt").wstring()));
    CHECK(idx.is_indexed_dir((root / "tools").wstring()));
    CHECK(idx.under_root((root / "anything" / "deeper").wstring()));
    CHECK(!idx.under_root((fs::temp_directory_path() / "kamil_other").wstring()));

    CHECK(idx.remove((root / "tools" / "old.bat").wstring()));
    CHECK_EQ(count(idx, L"old.bat"), 0u);
    CHECK(!idx.remove((root / "tools" / "old.bat").wstring()));

    // Disk cache round trip keeps the incremental state; other settings reject it.
    const uint64_t hash = FileIndex::config_hash({r}, opt);
    const std::string blob = idx.serialize(hash);
    auto loaded = FileIndex::deserialize(blob, hash, {r}, opt);
    CHECK(loaded.has_value());
    CHECK_EQ(loaded->size(), idx.size());
    CHECK_EQ(count(*loaded, L"newscript"), 1u);
    CHECK_EQ(count(*loaded, L"old.bat"), 0u);
    CHECK(loaded->add_file((root / "tools" / "later.py").wstring()));  // still updatable after loading
    IndexOptions other = opt;
    other.max_entries = 10;
    CHECK(!FileIndex::deserialize(blob, FileIndex::config_hash({r}, other), {r}, other).has_value());
    CHECK(!FileIndex::deserialize(blob.substr(0, blob.size() / 2), hash, {r}, opt).has_value());

    fs::remove_all(root);
}

TEST(file_index_narrowing_matches_full_search) {
    std::vector<std::wstring> paths;
    const wchar_t* const words[] = {L"build", L"deploy", L"sensor", L"flash", L"Çalışma", L"notes", L"debug"};
    for (int i = 0; i < 60'000; ++i)  // above the parallel threshold
        paths.push_back(std::wstring(L"C:\\src\\d") + std::to_wstring(i % 97) + L"\\" + words[i % 7] + L"_" + words[(i / 7) % 7] +
                        std::to_wstring(i) + L".txt");
    IndexRoot root;
    root.path = L"C:\\src";
    const FileIndex idx = FileIndex::from_paths(paths, root);
    CHECK_EQ(idx.size(), 60'000u);
    FileIndex::SearchState state;
    const std::wstring typed = L"dep fla 12";
    for (size_t n = 1; n <= typed.size(); ++n) {
        const std::wstring q = typed.substr(0, n);
        const auto narrowed = idx.search(FuzzyMatcher(q), 20, &state);
        const auto full = idx.search(FuzzyMatcher(q), 20);
        CHECK_EQ(narrowed.size(), full.size());
        for (size_t i = 0; i < narrowed.size() && i < full.size(); ++i) CHECK_EQ(narrowed[i].score, full[i].score);
    }
    CHECK(!state.matched.empty());
    // A query that does not extend the previous one searches everything again.
    CHECK(!idx.search(FuzzyMatcher(L"calisma"), 5, &state).empty());
}

namespace {

std::vector<std::wstring> found(const FileIndex& idx, std::wstring_view q, size_t limit = 50, FileIndex::Want want = FileIndex::Want::All,
                                FileIndex::Totals* totals = nullptr) {
    std::vector<std::wstring> out;
    for (const auto& m : idx.search(FuzzyMatcher(q), limit, nullptr, want, totals)) out.push_back(fs::path(idx.path(m.entry)).generic_wstring());
    return out;
}

bool contains(const std::vector<std::wstring>& list, std::wstring_view path) { return std::find(list.begin(), list.end(), path) != list.end(); }

IndexRoot root_at(const wchar_t* path) {
    IndexRoot r;
    r.path = path;
    return r;
}

// An empty folder in the temp directory; removed at the end.
struct TempTree {
    fs::path root;
    explicit TempTree(const char* name) : root(fs::temp_directory_path() / name) {
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~TempTree() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    fs::path touch(const fs::path& rel) const {
        fs::create_directories((root / rel).parent_path());
        std::ofstream(root / rel) << "x";
        return root / rel;
    }
    std::wstring at(const char* rel) const { return (root / rel).generic_wstring(); }
};

}  // namespace

TEST(file_index_shortened_name) {
    // Letters from all over the name: not junk to be dropped but a last resort. The file must be found.
    const FileIndex idx = FileIndex::from_paths({L"C:/w/sensor/sensor_config.h", L"C:/w/notes/about_sensorcfg.txt", L"C:/w/log/AC_180626-203635_O_ks.png"},
                                                root_at(L"C:/w"));
    const auto one = found(idx, L"snsrconfig");
    CHECK(one.size() == 1 && one[0] == L"C:/w/sensor/sensor_config.h");
    const auto both = idx.search(FuzzyMatcher(L"sensorcfg"), 10);
    CHECK_EQ(both.size(), 2u);
    CHECK(idx.name(both[0].entry) == L"about_sensorcfg.txt" && !both[0].scattered);  // in one piece: first
    CHECK(idx.name(both[1].entry) == L"sensor_config.h" && both[1].scattered);
    CHECK(found(idx, L"120").empty());  // a number is never put together from 1 and 20
}

TEST(file_index_same_name) {
    std::vector<std::wstring> paths;
    for (int i = 0; i < 200; ++i) paths.push_back(L"C:/w/sdk/examples/example" + std::to_wstring(i) + L"/main.cpp");
    paths.push_back(L"C:/w/sdk/examples/ble/peripheral/with/a/long/path/main.cpp");
    paths.push_back(L"C:/w/motor/main.cpp");
    const FileIndex idx = FileIndex::from_paths(paths, root_at(L"C:/w"));
    const auto list = found(idx, L"main.cpp", 50);
    CHECK_EQ(list.size(), 50u);
    CHECK(list[0] == L"C:/w/motor/main.cpp");  // the shortest path first
    CHECK(list[1] == L"C:/w/sdk/examples/example0/main.cpp" && list[2] == L"C:/w/sdk/examples/example1/main.cpp");
    // One beyond the limit still gets its score: the App adds the files that are used often.
    const auto used = idx.lookup(L"C:/w/sdk/examples/ble/peripheral/with/a/long/path/main.cpp");
    CHECK(used.has_value());
    const uint32_t entries[] = {used.value_or(0)};
    const auto m = idx.match(FuzzyMatcher(L"main.cpp"), entries);
    CHECK(m.size() == 1 && m[0].score == idx.search(FuzzyMatcher(L"main.cpp"), 1)[0].score);
    CHECK(idx.match(FuzzyMatcher(L"other"), entries).empty());
}

TEST(file_index_words_in_folders) {
    const FileIndex idx = FileIndex::from_paths({L"C:/w/sensor/main.cpp", L"C:/w/motor/main.cpp", L"C:/w/motor/sensor_main.cpp", L"C:/w/sensor/readme.md"},
                                                root_at(L"C:/w"));
    const auto list = found(idx, L"sensor main");
    CHECK_EQ(list.size(), 2u);
    CHECK(list[0] == L"C:/w/motor/sensor_main.cpp");  // both words in the name
    CHECK(list[1] == L"C:/w/sensor/main.cpp");
    CHECK(found(idx, L"main motor") == (std::vector<std::wstring>{L"C:/w/motor/main.cpp", L"C:/w/motor/sensor_main.cpp"}));
    CHECK(found(idx, L"sensor motor").size() == 1u);  // one word at least is in the name: sensor_main.cpp
    CHECK(found(idx, L"w sensor main").size() >= 1u);  // the search folder's own name counts too
    CHECK(found(idx, L"sensor xyz").empty());
    // Typed letter by letter: the same as at once. The folder first, the file first, a word inside a folder's name.
    const FileIndex more = FileIndex::from_paths({L"C:/w/sensor/main.cpp", L"C:/w/mysensor/main.cpp", L"C:/w/motor/main.cpp", L"C:/w/motor/sensor_main.cpp",
                                                  L"C:/w/12_a/x.txt", L"C:/w/x/1_2_a.txt"},
                                                 root_at(L"C:/w"));
    for (const std::wstring typed : {L"sensor main", L"main motor", L"main sensor", L"mo se ma", L"12a", L"x 12"}) {
        FileIndex::SearchState state;
        for (size_t n = 1; n <= typed.size(); ++n) {
            const FuzzyMatcher m(std::wstring_view(typed).substr(0, n));
            const auto narrowed = more.search(m, 10, &state), full = more.search(m, 10);
            CHECK_EQ(narrowed.size(), full.size());
            for (size_t i = 0; i < std::min(narrowed.size(), full.size()); ++i) CHECK_EQ(narrowed[i].entry, full[i].entry);
        }
    }
    CHECK_EQ(found(more, L"sensor main").size(), 3u);
}

TEST(file_index_types) {
    const TempTree t("kamil_test_index_types");
    for (int i = 0; i < 30; ++i) t.touch(fs::path("sensor" + std::to_string(i)) / "x.txt");  // thirty folders of that name
    t.touch("docs/my sensor notes.txt");
    IndexRoot r;
    r.path = t.root;
    const FileIndex idx = FileIndex::build({r}, {});
    FileIndex::Totals totals;
    CHECK(!contains(found(idx, L"sensor", 20, FileIndex::Want::All, &totals), t.at("docs/my sensor notes.txt")));  // pushed out by the folders ...
    CHECK_EQ(totals.folders, 30u);
    CHECK_EQ(totals.files, 1u);
    const auto files = found(idx, L"sensor", 20, FileIndex::Want::Files);
    CHECK(files.size() == 1 && files[0] == t.at("docs/my sensor notes.txt"));  // ... but found when files are asked for
    CHECK_EQ(found(idx, L"sensor", 20, FileIndex::Want::Folders).size(), 20u);
}

TEST(file_index_build_outputs_last) {
    const TempTree t("kamil_test_index_last");
    t.touch("app/src/firmware.cpp");
    t.touch("app/docs/old firmware notes.txt");
    t.touch("app/out/build/x64-debug/firmware.exe");
    t.touch("app/out/build/x64-debug/firmware.pdb");
    t.touch("app/out/build/x64-debug/CMakeFiles/firmware.dir/firmware.cpp.obj");
    t.touch("app/out/build/x64-debug/node_modules/firmware.js");
    t.touch("app/node_modules/firmware.js");
    IndexRoot r;
    r.path = t.root;
    r.max_depth = 8;
    IndexOptions opt;
    opt.exclude_dirs = {L"node_modules", L"out", L"build"};  // as in settings files written before last_dirs
    CHECK_EQ(found(FileIndex::build({r}, opt), L"firmware").size(), 2u);
    opt.last_dirs = {L"out", L"build"};
    const FileIndex idx = FileIndex::build({r}, opt);
    const auto list = found(idx, L"firmware");
    CHECK_EQ(list.size(), 4u);  // no object file, nothing from node_modules
    if (list.size() == 4) {
        CHECK(contains({list[0], list[1]}, t.at("app/src/firmware.cpp")) && contains({list[0], list[1]}, t.at("app/docs/old firmware notes.txt")));
        CHECK(list[2] == t.at("app/out/build/x64-debug/firmware.exe"));
    }
    CHECK(found(idx, L"firmware.exe").front() == t.at("app/out/build/x64-debug/firmware.exe"));  // nothing else has that name
    CHECK(idx.is_last_dir(t.at("app/out/build")) && !idx.is_last_dir(t.at("app/src")));
    // They never take room from the others.
    opt.max_last = 1;
    CHECK(found(FileIndex::build({r}, opt), L"firmware").size() >= 2u);
}

TEST(file_index_limit_cuts_the_deepest) {
    const TempTree t("kamil_test_index_limit");
    for (int i = 0; i < 40; ++i) t.touch(fs::path("big/a/b/c/d") / ("deep" + std::to_string(i) + ".txt"));
    t.touch("big/a/b/c/d/e/deeper.txt");
    t.touch("big/top.txt");
    t.touch("second/wanted.txt");
    IndexRoot big, second;
    big.path = t.root / "big";
    second.path = t.root / "second";
    IndexOptions opt;
    opt.max_entries = 10;
    const FileIndex idx = FileIndex::build({big, second}, opt);
    CHECK(idx.truncated());
    CHECK_EQ(found(idx, L"wanted").size(), 1u);  // the second search folder is not left out
    CHECK_EQ(found(idx, L"top.txt").size(), 1u);
}

TEST(file_index_folder_inside_another) {
    const TempTree t("kamil_test_index_nested");
    t.touch("tools/scripts/flash.py");
    t.touch("tools/scripts/flash.txt");
    t.touch("tools/other.txt");
    IndexRoot outer, inner;
    outer.path = t.root;
    inner.path = t.root / "tools" / "scripts";
    inner.bonus = 60;
    inner.include = {L"*.py"};
    const FileIndex idx = FileIndex::build({outer, inner}, {});
    FileIndex::Totals totals;
    const auto list = found(idx, L"flash", 10, FileIndex::Want::All, &totals);
    CHECK_EQ(list.size(), 2u);  // each file once
    CHECK_EQ(totals.files, 2u);
    CHECK(list[0] == t.at("tools/scripts/flash.py"));  // with the inner folder's priority
    CHECK_EQ(found(idx, L"scripts").size(), 1u);
}

TEST(file_index_project_files) {
    const TempTree t("kamil_test_index_projects");
    // GitHub\Sensor is a repository, GitHub\tools\calc a CMake project, the rest belongs to neither.
    t.touch("GitHub/Sensor/.git/HEAD");
    t.touch("GitHub/Sensor/src/hal/drivers/uart/v2/impl/detail/uart_dma.cpp");  // far deeper than the 4 levels projects are looked for
    t.touch("GitHub/Sensor/.github/workflows/release.yml");
    t.touch("GitHub/Sensor/build/sensor.elf");
    t.touch("GitHub/tools/calc/CMakeLists.txt");
    t.touch("GitHub/tools/calc/main.cpp");
    t.touch("GitHub/tools/CMakeCache.txt");  // CMake was once started in the wrong folder: calc is a project all the same
    t.touch("GitHub/calc-debug/_deps/gtest-src/CMakeLists.txt");
    t.touch("GitHub/calc-debug/_deps/gtest-src/gtest_main.cc");
    t.touch("GitHub/stray.txt");
    t.touch("GitHub/photos/holiday.jpg");
    IndexRoot projects;
    projects.path = t.root / "GitHub";
    projects.bonus = -15;
    projects.max_depth = 4;
    projects.kind = RootKind::Projects;
    IndexOptions opt;
    opt.exclude_dirs = {L"build"};
    opt.last_dirs = {L"build"};
    FileIndex idx = FileIndex::build({projects}, opt);
    CHECK_EQ(found(idx, L"uart_dma").size(), 1u);
    CHECK_EQ(found(idx, L"release.yml").size(), 1u);
    CHECK_EQ(found(idx, L"sensor.elf").size(), 1u);
    CHECK(contains(found(idx, L"main.cpp"), t.at("GitHub/tools/calc/main.cpp")) && !idx.is_last(idx.lookup(t.at("GitHub/tools/calc/main.cpp")).value()));
    CHECK(found(idx, L"gtest").empty());
    CHECK(found(idx, L"stray").empty() && found(idx, L"holiday").empty() && found(idx, L"HEAD").empty());
    // New files and folders in a project count at once, beside it they do not.
    CHECK(idx.add_folder(t.at("GitHub/Sensor/src/new")) && idx.add_file(t.at("GitHub/Sensor/src/new/adc.cpp")));
    CHECK(!idx.wants(t.at("GitHub/other.txt")) && !idx.add_folder(t.at("GitHub/Another")));
    // Projects are looked for where the list of projects looks for them: dev.scan_exclude, not search.exclude_dirs.
    opt.project_exclude = {L"tools"};
    CHECK(found(FileIndex::build({projects}, opt), L"main.cpp").empty());
    opt.project_exclude = {};

    // The same folder below a search folder of little depth (Documents\GitHub\Sensor): a repository is searched to its end,
    // each file is listed once, and everything beside it is found as before.
    IndexRoot documents;
    documents.path = t.root;
    documents.max_depth = 3;
    for (const auto& roots : {std::vector<IndexRoot>{documents}, std::vector<IndexRoot>{documents, projects}, std::vector<IndexRoot>{projects, documents}}) {
        const FileIndex both = FileIndex::build(roots, opt);
        CHECK_EQ(found(both, L"uart_dma").size(), 1u);
        CHECK_EQ(found(both, L"release.yml").size(), 1u);
        CHECK_EQ(found(both, L"holiday").size(), 1u);
        FileIndex::Totals totals;
        found(both, L"sensor", 50, FileIndex::Want::All, &totals);
        CHECK_EQ(totals.files, 1u);
        CHECK_EQ(totals.folders, 1u);
    }
    // Only scripts are wanted from the search folder: the project's other files are there all the same.
    documents.include = {L"*.yml"};
    const FileIndex scripts = FileIndex::build({documents, projects}, opt);
    CHECK_EQ(found(scripts, L"uart_dma").size(), 1u);
    CHECK_EQ(found(scripts, L"release.yml").size(), 1u);
    CHECK(found(scripts, L"holiday").empty());

    // They never take the place of what search.folders asks for: with too many files it is the projects that are cut.
    documents.include = {};
    documents.path = t.root / "Documents";
    documents.max_depth = 6;
    t.touch("Documents/a/b/c/d/letter.txt");
    for (int i = 0; i < 40; ++i) t.touch(fs::path("GitHub/Sensor/src") / ("driver" + std::to_string(i) + ".cpp"));
    opt.max_entries = 20;
    const FileIndex full = FileIndex::build({projects, documents}, opt);
    CHECK(full.truncated());
    CHECK_EQ(found(full, L"letter").size(), 1u);
}

TEST(file_index_dot_folders) {
    const TempTree t("kamil_test_index_dot_folders");
    t.touch(".vscode/extensions/cpptools/package.json");  // as in the user's folder
    t.touch(".github/notes.md");
    t.touch("app/.git/HEAD");
    t.touch("app/.vscode/tasks.json");
    t.touch("app/.vs/app/v17/state.json");
    IndexRoot r;
    r.path = t.root;
    r.max_depth = 8;
    const FileIndex idx = FileIndex::build({r}, {});
    CHECK_EQ(found(idx, L"tasks.json").size(), 1u);
    CHECK(found(idx, L"package.json").empty() && found(idx, L"notes").empty() && found(idx, L"state.json").empty() && found(idx, L"HEAD").empty());
}

TEST(file_index_build_folders_of_other_names) {
    const TempTree t("kamil_test_index_build_names");
    t.touch("app/CMakeLists.txt");
    t.touch("app/src/sensor.cpp");
    t.touch("app/build-debug/CMakeCache.txt");
    t.touch("app/build-debug/sensor.exe");
    t.touch("app/build-debug/CMakeFiles/sensor.dir/sensor.cpp.obj");
    t.touch("app/build-debug/_deps/gtest-src/sensor_test.cc");
    t.touch("plugin/plugin.vcxproj");
    t.touch("plugin/sensor.def");
    t.touch("plugin/x64/Debug/plugin.tlog/CL.read.1.tlog");
    t.touch("plugin/x64/Debug/sensor.obj");
    t.touch("plugin/x64/Debug/sensor.log");
    t.touch("insource/CMakeLists.txt");  // configured in place: the sources are there as well
    t.touch("insource/CMakeCache.txt");
    t.touch("insource/sensor_main.cpp");
    IndexRoot r;
    r.path = t.root;
    r.max_depth = 8;
    IndexOptions opt;
    opt.last_dirs = {L"build"};
    FileIndex idx = FileIndex::build({r}, opt);
    auto last = [&](const char* p) {
        const auto e = idx.lookup(t.at(p));
        return e && idx.is_last(*e);
    };
    CHECK(last("app/build-debug") && last("app/build-debug/sensor.exe") && last("app/build-debug/_deps/gtest-src/sensor_test.cc") && last("plugin/x64/Debug/sensor.log"));
    CHECK(idx.lookup(t.at("app/src/sensor.cpp")) && !last("app/src/sensor.cpp") && !last("plugin/sensor.def"));
    CHECK(idx.lookup(t.at("insource/sensor_main.cpp")) && !last("insource/sensor_main.cpp"));
    CHECK(found(idx, L"sensor.obj").empty() && found(idx, L"sensor.cpp.obj").empty() && found(idx, L"CL.read").empty());
    CHECK(!idx.wants(t.at("app/build-debug/new.obj")) && idx.wants(t.at("app/build-debug/new.exe")));  // while it is being built
    // One that is a search folder itself is wanted.
    IndexRoot asked;
    asked.path = t.root / "app" / "build-debug";
    asked.max_depth = 3;
    const FileIndex direct = FileIndex::build({asked}, opt);
    const auto exe = direct.lookup(t.at("app/build-debug/sensor.exe"));
    CHECK(exe && !direct.is_last(*exe));
    // Without last_dirs build outputs are not searched, these neither; and no trace of them is left.
    opt.last_dirs = {};
    const FileIndex none = FileIndex::build({r}, opt);
    CHECK(!none.lookup(t.at("app/build-debug")) && !none.lookup(t.at("app/build-debug/sensor.exe")) && !none.lookup(t.at("plugin/x64/Debug/sensor.log")));
    CHECK(none.lookup(t.at("app/src/sensor.cpp")));
    FileIndex::Totals totals;
    found(none, L"build", 10, FileIndex::Want::All, &totals);
    CHECK_EQ(totals.folders, 0u);
}

TEST(file_index_home_folder) {
    const TempTree t("kamil_test_index_home");
    t.touch("Downloads/invoice.pdf");
    t.touch("own/a/b/c/notes.txt");
    t.touch("AppData/Local/Temp/invoice.tmp");
    t.touch("ntuser.dat");
    t.touch("Documents/letters/2026/deep/down/invoice letter.docx");
    t.touch("source/app/.git/HEAD");
    t.touch("source/app/src/invoice.cpp");
    IndexRoot documents, projects, home;
    documents.path = t.root / "Documents";
    documents.max_depth = 2;
    projects.path = t.root / "source";
    projects.kind = RootKind::Projects;
    projects.bonus = -15;
    home.path = t.root;
    home.kind = RootKind::Home;
    home.max_depth = 8;
    home.bonus = -25;
    home.skip = {L"appdata", L"ntuser*"};
    FileIndex idx = FileIndex::build({home, documents, projects}, {});  // the order they are given in does not matter
    const auto list = found(idx, L"invoice");
    CHECK_EQ(list.size(), 3u);  // each once, nothing from AppData
    if (list.size() == 3) CHECK(list[0] == t.at("source/app/src/invoice.cpp"));  // a project comes before the rest of the folder
    CHECK(contains(list, t.at("Downloads/invoice.pdf")) && contains(list, t.at("Documents/letters/2026/deep/down/invoice letter.docx")));
    CHECK(found(idx, L"notes").size() == 1 && found(idx, L"ntuser").empty() && found(idx, L"appdata").empty());
    // The same when something changes later.
    CHECK(!idx.wants(t.at("ntuser.ini")) && !idx.add_folder(t.at("AppData")) && !idx.wants(t.at("AppData/Local/x.txt")));
    CHECK(idx.add_file(t.at("Downloads/new.zip")) && idx.add_file(t.at("own/ntuser notes.txt")));
    // Another root that asks for AppData gets it.
    IndexRoot data;
    data.path = t.root / "AppData" / "Local";
    CHECK_EQ(found(FileIndex::build({home, data}, {}), L"invoice.tmp").size(), 1u);

    // Files of the user's folder never take the place of the others.
    for (int i = 0; i < 40; ++i) t.touch(fs::path("Downloads") / ("photo" + std::to_string(i) + ".jpg"));
    IndexOptions few;
    few.max_entries = 12;
    const FileIndex cut = FileIndex::build({home, documents, projects}, few);
    CHECK(cut.truncated());
    CHECK_EQ(found(cut, L"invoice.cpp").size(), 1u);
}

TEST(file_index_folder_nobody_may_open) {
    const TempTree t("kamil_test_index_denied");
    t.touch("mine/a.txt");
    t.touch("My Music/b.txt");
    std::error_code ec;
    fs::permissions(t.root / "My Music", fs::perms::none, ec);
    fs::directory_iterator probe(t.root / "My Music", ec);
    const bool denied = ec == std::errc::permission_denied;  // not for root, nor on Windows
    IndexRoot r;
    r.path = t.root;
    const FileIndex idx = FileIndex::build({r}, {});
    CHECK_EQ(found(idx, L"mine").size(), 1u);
    CHECK_EQ(found(idx, L"music").size(), denied ? 0u : 1u);
    fs::permissions(t.root / "My Music", fs::perms::owner_all, ec);
}

TEST(file_index_watched_folders) {
    auto root = [](const wchar_t* path, std::vector<std::wstring> skip = {}) {
        IndexRoot r;
        r.path = path;
        r.skip = std::move(skip);
        return r;
    };
    const auto list = watched_folders({root(L"C:\\Users\\me\\Documents"), root(L"c:\\users\\ME\\source\\repos\\"), root(L"C:\\Users\\me", {L"appdata", L"ntuser*"}),
                                       root(L"C:\\Users\\me\\AppData\\Roaming\\tool"), root(L"C:\\Users\\me2"), root(L"D:\\src"), root(L"D:\\src\\")});
    CHECK_EQ(list.size(), 6u);  // each folder once
    if (list.size() != 6) return;
    // Every change is reported by one watch: Documents may be a link to another disk, so it has its own.
    const WatchedFolder& home = list[2];
    CHECK(home.reports(L"Downloads\\a.pdf") && home.reports(L"notes.txt") && home.reports(L"Documents old\\a.txt"));
    CHECK(!home.reports(L"Documents\\a.txt") && !home.reports(L"SOURCE\\Repos\\app\\main.cpp") && home.reports(L"source\\other.txt"));
    CHECK(home.reports(L"Documents"));  // the folder itself was renamed or deleted: its own watch cannot tell
    CHECK(!home.reports(L"AppData\\Local\\Temp\\x.tmp") && !home.reports(L"NTUSER.DAT"));
    CHECK(list[0].reports(L"a.txt") && list[3].reports(L"x.json") && list[4].reports(L"AppData\\y") && list[5].inner.empty());
    // The user's folder as a search folder as well: watched once, and all of it.
    const auto twice = watched_folders({root(L"C:\\Users\\me", {L"appdata"}), root(L"C:\\Users\\me")});
    CHECK(twice.size() == 1 && twice[0].skip.empty());
    // A whole drive and a folder on it.
    const auto drive = watched_folders({root(L"D:\\"), root(L"D:\\src")});
    CHECK(drive.size() == 2 && !drive[0].reports(L"src\\a.txt") && drive[0].reports(L"other\\a.txt"));
}

TEST(file_index_live_changes) {
    const TempTree t("kamil_test_index_live");
    t.touch("src/main.cpp");
    t.touch("out/app.exe");
    IndexRoot r;
    r.path = t.root;
    r.max_depth = 3;
    IndexOptions opt;
    opt.exclude_dirs = {L"node_modules"};
    opt.last_dirs = {L"out"};
    FileIndex idx = FileIndex::build({r}, opt);
    // A new folder takes files at once, without a new scan.
    CHECK(!idx.add_file(t.at("src/drivers/uart.cpp")));
    CHECK(idx.add_folder(t.at("src/drivers")));
    CHECK(!idx.add_folder(t.at("src/drivers")));
    CHECK(idx.add_file(t.at("src/drivers/uart.cpp")));
    CHECK_EQ(found(idx, L"uart").size(), 1u);
    CHECK(!idx.add_folder(t.at("src/node_modules")) && !idx.add_folder(t.at("src/.git")));
    CHECK(idx.add_folder(t.at("src/drivers/deeper")));
    CHECK(!idx.is_indexed_dir(t.at("src/drivers/deeper")));  // beyond the depth: only its name
    // Below a build folder: listed last, without what only the compiler reads. Asked before touching the disk.
    CHECK(idx.wants(t.at("out/new.exe")) && !idx.wants(t.at("out/main.obj")) && !idx.wants(t.at("out/CMakeFiles")) && !idx.wants(t.at("elsewhere/x.txt")));
    CHECK(idx.add_file(t.at("out/new.exe")));
    CHECK(!idx.add_file(t.at("out/main.obj")));
    CHECK(idx.is_last(idx.lookup(t.at("out/new.exe")).value()));
    // A folder goes with everything in it, and can come back.
    CHECK(idx.remove(t.at("src")));
    CHECK(found(idx, L"uart").empty() && found(idx, L"main.cpp").empty());
    CHECK(!idx.is_indexed_dir(t.at("src/drivers")));
    CHECK(!idx.remove(t.at("src")));
    CHECK(idx.add_folder(t.at("src")) && idx.add_file(t.at("src/main.cpp")));
    CHECK_EQ(found(idx, L"main.cpp").size(), 1u);
    // All of it survives the cache.
    const uint64_t hash = FileIndex::config_hash({r}, opt);
    auto loaded = FileIndex::deserialize(idx.serialize(hash), hash, {r}, opt);
    CHECK(loaded.has_value());
    if (!loaded) return;
    CHECK_EQ(loaded->size(), idx.size());
    CHECK(found(*loaded, L"main.cpp") == found(idx, L"main.cpp"));
    CHECK(!loaded->is_indexed_dir(t.at("src/drivers")) && loaded->is_last_dir(t.at("out")));
    CHECK(loaded->add_file(t.at("src/again.cpp")) && !loaded->add_file(t.at("out/x.obj")));
}

TEST(file_index_dot_files) {
    const TempTree t("kamil_test_index_dot");
    t.touch(".clang-format");
    t.touch(".git/config");
    t.touch("~$plan.docx");
    t.touch("desktop.ini");
    IndexRoot r;
    r.path = t.root;
    const FileIndex idx = FileIndex::build({r}, {});
    CHECK_EQ(idx.size(), 1u);
    CHECK_EQ(found(idx, L"clang-format").size(), 1u);
}

TEST(file_index_leaves_out_what_the_user_does_not_want_to_see) {
    IndexRoot root;
    root.path = L"C:/w";
    FileIndex idx = FileIndex::from_paths({L"C:/w/sensor/uart.c", L"C:/w/sensor/uart.map", L"C:/w/sensor/third_party/hal/uart_hal.c", L"C:/w/sensor/drivers/uart_drv.c",
                                           L"C:/w/motor/drivers/uart_motor.c"},
                                          root);
    auto names = [&](bool all, FileIndex::Totals* totals, FileIndex::SearchState* state = nullptr, std::wstring_view query = L"uart") {
        std::vector<std::wstring> out;
        for (const auto& m : idx.search(FuzzyMatcher(query), 50, state, FileIndex::Want::All, totals, all)) out.emplace_back(idx.name(m.entry));
        std::sort(out.begin(), out.end());
        return out;
    };
    FileIndex::Totals totals;
    CHECK_EQ(names(false, &totals).size(), 5u);
    CHECK_EQ(totals.ignored, 0u);
    idx.set_ignore(IgnoreRules({L"third_party", L"*.map", L"sensor/drivers"}));
    CHECK((names(false, &totals) == std::vector<std::wstring>{L"uart.c", L"uart_motor.c"}));
    CHECK_EQ(totals.ignored, 3u);
    CHECK_EQ(names(true, &totals).size(), 5u);
    // While typing on, what was left out is still counted.
    FileIndex::SearchState state;
    names(false, &totals, &state);
    CHECK((names(false, &totals, &state, L"uart_") == std::vector<std::wstring>{L"uart_motor.c"}));
    CHECK_EQ(totals.ignored, 2u);
    // A file that appears later.
    CHECK(idx.add_file(L"C:/w/sensor/third_party/hal/uart_ll.c"));
    CHECK(idx.add_file(L"C:/w/sensor/uart_ll.c"));
    CHECK((names(false, &totals) == std::vector<std::wstring>{L"uart.c", L"uart_ll.c", L"uart_motor.c"}));
    idx.set_ignore(IgnoreRules({L"w"}));  // where the projects are is not what is meant
    CHECK_EQ(names(false, &totals).size(), 7u);
    idx.set_ignore({});
    CHECK_EQ(names(false, &totals).size(), 7u);
}

TEST(file_index_folders_by_name) {
    IndexRoot root;
    root.path = L"C:/w";
    const FileIndex idx = FileIndex::from_paths({L"C:/w/a/third_party/x.c", L"C:/w/a/third_party/sub/y.c", L"C:/w/b/Third_Party/z.c", L"C:/w/b/Middlewares/Third_Party/FreeRTOS/tasks.c",
                                                 L"C:/w/b/Drivers/STM32F4xx_HAL_Driver/uart.c", L"C:/w/b/main.c"},
                                                root);
    const std::wstring_view names[] = {L"third_party", L"middlewares", L"stm32*_hal_driver", L"vendor"};
    std::string text;
    for (const auto& f : idx.folders_named(names)) text += narrow(f.name) + " " + std::to_string(f.files) + "; ";
    CHECK_EQ(text, std::string("third_party 3; Middlewares 1; STM32F4xx_HAL_Driver 1; "));  // FreeRTOS is in Middlewares: counted there
}
