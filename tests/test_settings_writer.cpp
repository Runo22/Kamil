#include <cstdio>
#include <string>

#include "core/settings.h"
#include "core/settings_schema.h"
#include "core/settings_writer.h"
#include "test.h"

using namespace kamil;

static std::string set(const std::string& yaml, const char* key, const char* scalar) {
    return set_yaml_scalar(yaml, key, std::string(scalar)).value_or("<nullopt>");
}
static std::string reset(const std::string& yaml, const char* key) { return set_yaml_scalar(yaml, key, std::nullopt).value_or("<nullopt>"); }

TEST(writer_scalar_formatting) {
    CHECK_EQ(yaml_scalar(Kind::Bool, Value(true)), std::string("true"));
    CHECK_EQ(yaml_scalar(Kind::Int, Value(int64_t{12})), std::string("12"));
    CHECK_EQ(yaml_scalar(Kind::Enum, Value("dark")), std::string("dark"));
    CHECK_EQ(yaml_scalar(Kind::Hotkey, Value("Alt+Space")), std::string("Alt+Space"));
    CHECK_EQ(yaml_scalar(Kind::Color, Value("#0078D4")), std::string("'#0078D4'"));
    CHECK_EQ(yaml_scalar(Kind::Path, Value("C:\\Tools\\python.exe")), std::string("C:\\Tools\\python.exe"));
    CHECK_EQ(yaml_scalar(Kind::String, Value("")), std::string("''"));
    CHECK_EQ(yaml_scalar(Kind::String, Value("yes")), std::string("'yes'"));
    CHECK_EQ(yaml_scalar(Kind::String, Value("007")), std::string("'007'"));
    CHECK_EQ(yaml_scalar(Kind::String, Value("a: b")), std::string("'a: b'"));
    CHECK_EQ(yaml_scalar(Kind::String, Value("it's")), std::string("it's"));
    CHECK_EQ(yaml_scalar(Kind::String, Value("'x'")), std::string("'''x'''"));
    CHECK_EQ(yaml_scalar(Kind::Duration, Value(int64_t{14} * 86'400'000)), std::string("14d"));
}

TEST(writer_replaces_value_keeps_comments) {
    const std::string yaml =
        "# my settings\n"
        "general:\n"
        "  language: tr   # Türkçe\n"
        "  hide_on_focus_loss: false\n"
        "\n"
        "appearance:\n"
        "  theme: dark\n";
    CHECK_EQ(set(yaml, "general.language", "en"),
             std::string("# my settings\ngeneral:\n  language: en   # Türkçe\n  hide_on_focus_loss: false\n\nappearance:\n  theme: dark\n"));
    CHECK_EQ(set(yaml, "appearance.theme", "light"),
             std::string("# my settings\ngeneral:\n  language: tr   # Türkçe\n  hide_on_focus_loss: false\n\nappearance:\n  theme: light\n"));
}

TEST(writer_adds_missing_key_and_section) {
    const std::string yaml = "general:\n  language: tr\n\n# dev settings\ndev:\n  scan_depth: 3\n";
    // Inserted after the section's last key, before the blank line and the next section's comment.
    CHECK_EQ(set(yaml, "general.start_with_windows", "true"),
             std::string("general:\n  language: tr\n  start_with_windows: true\n\n# dev settings\ndev:\n  scan_depth: 3\n"));
    CHECK_EQ(set(yaml, "appearance.width", "900"), yaml + "appearance:\n  width: 900\n");
    // A file without a final newline gets one.
    CHECK_EQ(set("general:\n  language: tr", "appearance.theme", "dark"), std::string("general:\n  language: tr\nappearance:\n  theme: dark\n"));
    CHECK_EQ(set("", "general.language", "en"), std::string("general:\n  language: en\n"));
}

TEST(writer_follows_indentation) {
    const std::string yaml = "search:\n    max_results: 50\n    learning: true\n";
    CHECK_EQ(set(yaml, "search.max_files", "1000"), std::string("search:\n    max_results: 50\n    learning: true\n    max_files: 1000\n"));
}

TEST(writer_replaces_block_value) {
    // A scalar written over a nested value removes the old block lines.
    const std::string yaml = "dev:\n  python:\n    - a\n    - b\n  scan_depth: 3\n";
    CHECK_EQ(set(yaml, "dev.python", "py.exe"), std::string("dev:\n  python: py.exe\n  scan_depth: 3\n"));
}

TEST(writer_reset_removes_line) {
    const std::string yaml = "general:\n  language: tr\n  hide_on_focus_loss: false\nappearance:\n  theme: dark\n";
    CHECK_EQ(reset(yaml, "general.language"), std::string("general:\n  hide_on_focus_loss: false\nappearance:\n  theme: dark\n"));
    // The last key of a section takes the header with it (an empty section reads as null).
    CHECK_EQ(reset(yaml, "appearance.theme"), std::string("general:\n  language: tr\n  hide_on_focus_loss: false\n"));
    // Not in the file: nothing changes.
    CHECK_EQ(reset(yaml, "search.learning"), yaml);
    CHECK_EQ(reset(yaml, "general.start_with_windows"), yaml);
}

TEST(writer_keeps_crlf_and_bom) {
    const std::string yaml = "\xEF\xBB\xBFgeneral:\r\n  language: tr\r\n";
    CHECK_EQ(set(yaml, "general.language", "en"), std::string("\xEF\xBB\xBFgeneral:\r\n  language: en\r\n"));
    CHECK_EQ(set(yaml, "general.hotkey", "Ctrl+Space"), std::string("\xEF\xBB\xBFgeneral:\r\n  language: tr\r\n  hotkey: Ctrl+Space\r\n"));
}

TEST(writer_refuses_flow_sections) {
    CHECK(!set_yaml_scalar("general: {language: tr}\n", "general.language", std::string("en")).has_value());
    CHECK(!set_yaml_scalar("general:\n", "nodot", std::string("x")).has_value());
}

TEST(writer_does_not_match_prefixes) {
    // "lan" must not match "language", "dev" must not match "devices".
    const std::string yaml = "general:\n  language: tr\ndevices:\n  x: 1\n";
    CHECK_EQ(set(yaml, "general.lan", "1"), std::string("general:\n  language: tr\n  lan: 1\ndevices:\n  x: 1\n"));
    CHECK_EQ(set(yaml, "dev.scan_depth", "2"), yaml + "dev:\n  scan_depth: 2\n");
}

TEST(writer_output_loads_back) {
    // Round trip through the real loader: the written value is what the settings read.
    std::string yaml = "general:\n  language: tr  # comment\nappearance:\n  theme: dark\n";
    const Schema& schema = builtin_schema();
    yaml = set(yaml, keys::kAccent, yaml_scalar(Kind::Color, Value("#FF8800")).c_str());
    yaml = set(yaml, keys::kMaxRows, "12");
    yaml = set(yaml, keys::kStartWithWindows, "true");
    LoadResult r = load_settings_text(schema, yaml);
    CHECK(r.diagnostics.empty());
    CHECK_EQ(r.settings->get_string(keys::kAccent), std::string("#ff8800"));  // colours read back in lower case
    CHECK_EQ(r.settings->get_int(keys::kMaxRows), 12);
    CHECK(r.settings->get_bool(keys::kStartWithWindows));
    CHECK_EQ(r.settings->get_string(keys::kLanguage), std::string("tr"));
    yaml = reset(yaml, keys::kTheme);
    r = load_settings_text(schema, yaml);
    CHECK(r.diagnostics.empty());
    CHECK_EQ(r.settings->get_string(keys::kTheme), std::string("auto"));
}

TEST(every_choice_has_a_title) {
    // The settings page shows labels, not raw values: a new Enum setting needs its kChoiceTitles rows.
    for (const auto& def : builtin_schema().all()) {
        if (def.kind != Kind::Enum) continue;
        for (const auto& c : def.choices) {
            const bool titled = choice_title(def, c) != c || c == "cmd";  // "cmd" is its own label
            if (!titled) std::printf("  no title: %s = %s\n", def.key.c_str(), c.c_str());
            CHECK(titled);
        }
    }
}

static std::string list(const std::string& yaml, const char* key, std::vector<std::string> items) {
    return set_yaml_list(yaml, key, items).value_or("<nullopt>");
}

TEST(writer_list_replaces_items_keeps_the_rest) {
    const std::string yaml =
        "dev:\n"
        "  project_roots:   # where projects are\n"
        "    - C:\\src\n"
        "    # old one\n"
        "    - D:\\work\n"
        "  vs_wait_seconds: 30\n";
    CHECK_EQ(list(yaml, "dev.project_roots", {"C:\\src", "%USERPROFILE%\\repos"}),
             std::string("dev:\n"
                         "  project_roots:   # where projects are\n"
                         "    - C:\\src\n"
                         "    - '%USERPROFILE%\\repos'\n"
                         "  vs_wait_seconds: 30\n"));
    CHECK_EQ(list(yaml, "dev.project_roots", {}),
             std::string("dev:\n"
                         "  project_roots: []  # where projects are\n"
                         "  vs_wait_seconds: 30\n"));
}

TEST(writer_list_keeps_item_indent_and_adds_missing) {
    // Items at the key's own indent ("  - a") stay there.
    CHECK_EQ(list("spell:\n  languages:\n  - en-US\n  keywords: [spell]\n", "spell.languages", {"tr-TR", "*.yes"}),
             std::string("spell:\n  languages:\n  - tr-TR\n  - '*.yes'\n  keywords: [spell]\n"));
    // A flow list is replaced by a block list.
    CHECK_EQ(list("spell:\n  keywords: [spell]\n", "spell.keywords", {"sp", "yes"}),
             std::string("spell:\n  keywords:\n    - sp\n    - 'yes'\n"));
    CHECK_EQ(list("spell:\n  hotkey: Ctrl+F7\n", "spell.languages", {"en-US"}),
             std::string("spell:\n  hotkey: Ctrl+F7\n  languages:\n    - en-US\n"));
    CHECK_EQ(list("general:\n  language: tr\n", "spell.languages", {"en-US"}),
             std::string("general:\n  language: tr\nspell:\n  languages:\n    - en-US\n"));
    CHECK_EQ(list("dev:\r\n  project_roots:\r\n    - a\r\n", "dev.project_roots", {"b"}), std::string("dev:\r\n  project_roots:\r\n    - b\r\n"));
}

TEST(writer_list_reads_back) {
    const std::vector<std::string> items{"C:\\a b\\c", "it's", "#hash", "- dash", "007", "x: y", "%APPDATA%"};
    const std::string yaml = list("dev:\n  vs_wait_seconds: 30\n", "dev.project_roots", items);
    LoadResult r = load_settings_text(builtin_schema(), yaml, "t.yaml");
    CHECK(r.diagnostics.empty());
    const Value v = r.settings->get(keys::kProjectRoots);
    CHECK(std::holds_alternative<Value::List>(v.data));
    if (std::holds_alternative<Value::List>(v.data)) {
        const auto& got = std::get<Value::List>(v.data);
        CHECK_EQ(got.size(), items.size());
        for (size_t i = 0; i < got.size() && i < items.size(); ++i) CHECK_EQ(got[i], items[i]);
    }
}

TEST(writer_adds_an_object) {
    using Fields = std::vector<std::pair<std::string, Value>>;
    auto add = [](const std::string& yaml, const Fields& f) { return add_yaml_object(yaml, "remote.devices", f).value_or("<nullopt>"); };
    const Fields lab{{"name", "Lab"}, {"host", "192.168.1.50"}};
    const std::string line = "- { name: Lab, host: '192.168.1.50' }\n";
    // Below the devices that are there; their comments and layout stay.
    CHECK_EQ(add("remote:\n  lan: ['192.168.1.']\n  devices:   # mine\n    # the office\n    - { name: Ofis, host: 50 }  # upstairs\n    - name: NAS\n      host: 20\nspell:\n  hotkey: ''\n", lab),
             std::string("remote:\n  lan: ['192.168.1.']\n  devices:   # mine\n    # the office\n    - { name: Ofis, host: 50 }  # upstairs\n    - name: NAS\n      host: 20\n    ") +
                 line + "spell:\n  hotkey: ''\n");
    // The empty list of a new settings.yaml, a missing key, a missing section, an empty file.
    CHECK_EQ(add("remote:\n  devices: []  # none yet\n", lab), "remote:\n  devices:  # none yet\n    " + line);
    CHECK_EQ(add("remote:\n  lan: []\n", lab), "remote:\n  lan: []\n  devices:\n    " + line);
    CHECK_EQ(add("general:\n  language: tr\n", lab), "general:\n  language: tr\nremote:\n  devices:\n    " + line);
    CHECK_EQ(add("", lab), "remote:\n  devices:\n    " + line);
    CHECK_EQ(add("remote:\r\n  devices:\r\n  - { name: A, host: a }\r\n", lab),
             std::string("remote:\r\n  devices:\r\n  - { name: A, host: a }\r\n  - { name: Lab, host: '192.168.1.50' }\r\n"));
    // On one line: not touched.
    CHECK_EQ(add("remote:\n  devices: [{ name: A, host: a }]\n", lab), std::string("<nullopt>"));
    // Whatever the name is, it reads back.
    const std::string odd = add("", {{"name", "Üst kat, {oda}: 5 # 'x'"}, {"host", "buildpc"}, {"with", "rdp"}});
    LoadResult r = load_settings_text(builtin_schema(), odd, "t.yaml");
    CHECK(r.diagnostics.empty());
    const auto devices = r.settings->get_objects(keys::kRemoteDevices);
    CHECK_EQ(devices.size(), 1u);
    if (devices.size() == 1) CHECK_EQ(devices[0].find("name")->as_string(), std::string("Üst kat, {oda}: 5 # 'x'"));
    // A folder for the file search: a path as it is written on Windows, and a number.
    r = load_settings_text(builtin_schema(), add_yaml_object("search:\n  max_results: 50\n", "search.folders", {{"path", "D:\\my work\\GitHub"}, {"depth", int64_t{8}}}).value_or(""), "t.yaml");
    CHECK(r.diagnostics.empty());
    const auto folders = r.settings->get_objects(keys::kSearchFolders);
    CHECK_EQ(folders.size(), 1u);
    if (folders.size() == 1) CHECK(folders[0].find("path")->as_string() == "D:\\my work\\GitHub" && folders[0].find("depth")->as_int() == 8);
}

TEST(writer_list_comment_between_items) {
    // A comment inside the list does not end it: the items after it are replaced too.
    const std::string yaml = "dev:\n  project_roots:\n  - C:\\a\n  # - C:\\old\n  - C:\\b\n  vs_wait_seconds: 30\n";
    CHECK_EQ(list(yaml, "dev.project_roots", {"C:\\a"}), std::string("dev:\n  project_roots:\n  - C:\\a\n  vs_wait_seconds: 30\n"));
    CHECK_EQ(reset(yaml, "dev.project_roots"), std::string("dev:\n  vs_wait_seconds: 30\n"));
}
