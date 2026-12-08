#include <cstdio>

#include "core/settings_schema.h"
#include "core/teamviewer.h"
#include "test.h"

using namespace kamil;

TEST(teamviewer_id) {
    CHECK_EQ(normalize_teamviewer_id(L"123 456 789"), std::wstring(L"123456789"));
    CHECK_EQ(normalize_teamviewer_id(L" 1-650-942-520 "), std::wstring(L"1650942520"));
    CHECK_EQ(normalize_teamviewer_id(L"1.650.942.520"), std::wstring(L"1650942520"));
    CHECK(normalize_teamviewer_id(L"1234567").empty());        // too short
    CHECK(normalize_teamviewer_id(L"1234567890123").empty());  // too long
    CHECK(normalize_teamviewer_id(L"12345678x").empty());
    CHECK(normalize_teamviewer_id(L"ofis").empty());
    CHECK_EQ(format_teamviewer_id(L"123456789"), std::wstring(L"123 456 789"));
    CHECK_EQ(format_teamviewer_id(L"1650942520"), std::wstring(L"1 650 942 520"));
}

TEST(teamviewer_command_line) {
    CHECK_EQ(teamviewer_args(L"123456789", TeamViewerMode::Control, L""), std::wstring(L"-i 123456789"));
    CHECK_EQ(teamviewer_args(L"123456789", TeamViewerMode::FileTransfer, L"abc"),
             std::wstring(L"-i 123456789 --Password abc -m fileTransfer"));
    CHECK_EQ(teamviewer_args(L"1", TeamViewerMode::Control, L"a b\"c"), std::wstring(L"-i 1 --Password \"a b\\\"c\""));
    CHECK_EQ(teamviewer_credential_name(L"123456789"), std::wstring(L"Kamil:TeamViewer:123456789"));
}

TEST(teamviewer_settings) {
    const char* yaml =
        "teamviewer:\n"
        "  - { name: Ofis, id: '123 456 789', keyword: OF }\n"
        "  - { name: Test bench, id: 987654321 }\n"   // a YAML number
        "  - { id: '1 650 942 520' }\n"              // no name: the ID
        "  - { name: Bad, id: '12ab' }\n"             // dropped, reported
        "  - { name: Again, id: '123-456-789' }\n";   // same ID: dropped
    auto r = load_settings_text(builtin_schema(), yaml, "settings.yaml");
    for (const auto& d : r.diagnostics) std::printf("    %s\n", d.to_string().c_str());
    CHECK(r.diagnostics.empty());
    std::vector<std::wstring> problems;
    const auto list = parse_teamviewer(r.settings->get_objects(keys::kTeamViewer), &problems);
    CHECK_EQ(list.size(), 3u);
    CHECK_EQ(problems.size(), 1u);
    if (!problems.empty()) CHECK(problems[0].find(L"Bad:") == 0);
    if (list.size() != 3) return;
    CHECK_EQ(list[0].name, std::wstring(L"Ofis"));
    CHECK_EQ(list[0].id, std::wstring(L"123456789"));
    CHECK_EQ(list[0].keyword_folded, std::wstring(L"of"));
    CHECK_EQ(list[1].id, std::wstring(L"987654321"));
    CHECK_EQ(list[2].name, std::wstring(L"1 650 942 520"));
}
