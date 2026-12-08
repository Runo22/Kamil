#include <cstdio>

#include "core/remote.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "test.h"

using namespace kamil;

TEST(remote_teamviewer_id) {
    CHECK_EQ(normalize_teamviewer_id(L"123 456 789"), std::wstring(L"123456789"));
    CHECK_EQ(normalize_teamviewer_id(L" 1-650-942-520 "), std::wstring(L"1650942520"));
    CHECK_EQ(normalize_teamviewer_id(L"1.650.942.520"), std::wstring(L"1650942520"));
    CHECK(normalize_teamviewer_id(L"192.168.100.200").empty());  // an address, not an ID
    CHECK(normalize_teamviewer_id(L"1234567").empty());
    CHECK(normalize_teamviewer_id(L"1234567890123").empty());
    CHECK(normalize_teamviewer_id(L"ofis").empty());
    CHECK_EQ(format_teamviewer_id(L"123456789"), std::wstring(L"123 456 789"));
    CHECK_EQ(format_teamviewer_id(L"1650942520"), std::wstring(L"1 650 942 520"));
    CHECK_EQ(format_remote_host(L"1650942520"), std::wstring(L"1 650 942 520"));
    CHECK_EQ(format_remote_host(L"192.168.1.5"), std::wstring(L"192.168.1.5"));
}

TEST(remote_lan_prefix) {
    CHECK_EQ(normalize_lan_prefix(L"192.168.1."), std::wstring(L"192.168.1."));
    CHECK_EQ(normalize_lan_prefix(L"192.168.1"), std::wstring(L"192.168.1."));
    CHECK_EQ(normalize_lan_prefix(L"192.168.1.x"), std::wstring(L"192.168.1."));
    CHECK_EQ(normalize_lan_prefix(L"192.168.1.0/24"), std::wstring(L"192.168.1."));
    CHECK_EQ(normalize_lan_prefix(L"10.0"), std::wstring(L"10.0."));
    CHECK(normalize_lan_prefix(L"192.168.1.7").empty());
    CHECK(normalize_lan_prefix(L"300.1").empty());
    CHECK(normalize_lan_prefix(L"ofis").empty());
}

TEST(remote_expand_address) {
    const std::vector<std::wstring> lan{L"192.168.1.", L"10.0.5."};
    CHECK((expand_remote_address(L"50", lan) == std::vector<std::wstring>{L"192.168.1.50", L"10.0.5.50"}));
    CHECK((expand_remote_address(L"2.50", lan) == std::vector<std::wstring>{L"192.168.2.50", L"10.0.2.50"}));
    CHECK((expand_remote_address(L"172.16.0.9", lan) == std::vector<std::wstring>{L"172.16.0.9"}));
    CHECK((expand_remote_address(L"123 456 789", lan) == std::vector<std::wstring>{L"123456789"}));
    CHECK((expand_remote_address(L"1.2.50", {L"10."}) == std::vector<std::wstring>{L"10.1.2.50"}));
    CHECK((expand_remote_address(L"1.2.50", {L"10.0."}) == std::vector<std::wstring>{L"10.1.2.50"}));  // one octet of the prefix
    CHECK(expand_remote_address(L"2.50", {L"10."}).empty());          // needs 2 octets, the prefix has 1
    CHECK(expand_remote_address(L"50", {}).empty());
    CHECK(expand_remote_address(L"ofis", lan).empty());
    CHECK(expand_remote_address(L"256", lan).empty());
}

TEST(remote_command_line) {
    CHECK_EQ(teamviewer_args(L"192.168.1.50", TeamViewerMode::Control, L""), std::wstring(L"-i 192.168.1.50"));
    CHECK_EQ(teamviewer_args(L"123456789", TeamViewerMode::FileTransfer, L"abc"),
             std::wstring(L"-i 123456789 --Password abc -m fileTransfer"));
    CHECK_EQ(teamviewer_args(L"1", TeamViewerMode::Control, L"a b\"c"), std::wstring(L"-i 1 --Password \"a b\\\"c\""));
    CHECK_EQ(rdp_args(L"buildpc", false), std::wstring(L"/v:buildpc"));
    CHECK_EQ(rdp_args(L"192.168.1.5", true), std::wstring(L"/v:192.168.1.5 /f"));
    CHECK_EQ(teamviewer_credential_name(L"192.168.1.50"), std::wstring(L"Kamil:TeamViewer:192.168.1.50"));
}

TEST(remote_settings) {
    const char* yaml =
        "remote:\n"
        "  lan: ['192.168.1.']\n"
        "  devices:\n"
        "    - { name: Ofis, host: 50, keyword: OF }\n"                 // last octet
        "    - { name: Build, host: buildpc, with: rdp }\n"             // computer name
        "    - { name: Müşteri, host: '123 456 789', with: rdp }\n"     // an ID cannot use RDP
        "    - { host: '10.0.0.7' }\n"                                  // no name: the host
        "    - { name: Bad, host: 'a b' }\n"                            // dropped, reported
        "    - { name: Again, host: '192.168.1.50' }\n";                // same host: dropped
    auto r = load_settings_text(builtin_schema(), yaml, "settings.yaml");
    for (const auto& d : r.diagnostics) std::printf("    %s\n", d.to_string().c_str());
    CHECK(r.diagnostics.empty());
    std::vector<std::wstring> lan;
    for (const auto& p : r.settings->get_list(keys::kRemoteLan)) lan.push_back(normalize_lan_prefix(widen(p)));
    std::vector<std::wstring> problems;
    const auto list = parse_remote_devices(r.settings->get_objects(keys::kRemoteDevices), lan, &problems);
    CHECK_EQ(list.size(), 4u);
    CHECK_EQ(problems.size(), 1u);
    if (!problems.empty()) CHECK(problems[0].find(L"Bad:") == 0);
    if (list.size() != 4) return;
    CHECK_EQ(list[0].host, std::wstring(L"192.168.1.50"));
    CHECK_EQ(list[0].keyword_folded, std::wstring(L"of"));
    CHECK(list[0].via == RemoteVia::TeamViewer);
    CHECK_EQ(list[1].host, std::wstring(L"buildpc"));
    CHECK(list[1].via == RemoteVia::Rdp);
    CHECK_EQ(list[2].host, std::wstring(L"123456789"));
    CHECK(list[2].via == RemoteVia::TeamViewer);
    CHECK_EQ(list[3].name, std::wstring(L"10.0.0.7"));
}
