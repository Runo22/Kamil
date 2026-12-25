#include <cstdio>

#include "core/remote.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "test.h"

using namespace kamil;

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
    CHECK(expand_remote_address(L"123 456 789", lan).empty());  // TeamViewer IDs are not used
    CHECK(expand_remote_address(L"123456789", lan).empty());
    CHECK((expand_remote_address(L"1.2.50", {L"10."}) == std::vector<std::wstring>{L"10.1.2.50"}));
    CHECK((expand_remote_address(L"1.2.50", {L"10.0."}) == std::vector<std::wstring>{L"10.1.2.50"}));  // one octet of the prefix
    CHECK(expand_remote_address(L"2.50", {L"10."}).empty());          // needs 2 octets, the prefix has 1
    CHECK(expand_remote_address(L"50", {}).empty());
    CHECK(expand_remote_address(L"ofis", lan).empty());
    CHECK(expand_remote_address(L"256", lan).empty());
}

TEST(remote_private_addresses) {
    auto ip = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; };
    CHECK(is_private_address(ip(192, 168, 1, 50)));
    CHECK(is_private_address(ip(10, 0, 5, 7)));
    CHECK(is_private_address(ip(172, 16, 0, 1)));
    CHECK(is_private_address(ip(172, 31, 255, 254)));
    CHECK(is_private_address(ip(169, 254, 3, 4)));
    CHECK(is_private_address(ip(100, 100, 1, 1)));  // a VPN such as Tailscale
    CHECK(is_private_address(ip(127, 0, 0, 1)));
    CHECK(!is_private_address(ip(8, 8, 8, 8)));
    CHECK(!is_private_address(ip(172, 32, 0, 1)));
    CHECK(!is_private_address(ip(192, 169, 1, 1)));
    CHECK(!is_private_address(ip(100, 128, 0, 1)));
    CHECK(!is_private_address(ip(11, 0, 0, 1)));
}

TEST(remote_command_line) {
    CHECK_EQ(teamviewer_args(L"192.168.1.50", TeamViewerMode::Control, L""), std::wstring(L"-i 192.168.1.50"));
    CHECK_EQ(teamviewer_args(L"10.0.0.7", TeamViewerMode::FileTransfer, L"abc"),
             std::wstring(L"-i 10.0.0.7 --Password abc -m fileTransfer"));
    CHECK_EQ(teamviewer_args(L"1", TeamViewerMode::Control, L"a b\"c"), std::wstring(L"-i 1 --Password \"a b\\\"c\""));
    // As Base64 when asked for, and always for a password that would be read as an option.
    CHECK_EQ(teamviewer_args(L"10.0.0.7", TeamViewerMode::Control, L"a b\"c", true), std::wstring(L"-i 10.0.0.7 --PasswordB64 YSBiImM="));
    CHECK_EQ(teamviewer_args(L"10.0.0.7", TeamViewerMode::FileTransfer, L"-gizli\u015f"),
             std::wstring(L"-i 10.0.0.7 --PasswordB64 LWdpemxpxZ8= -m fileTransfer"));
    CHECK_EQ(teamviewer_args(L"10.0.0.7", TeamViewerMode::Control, L"", true), std::wstring(L"-i 10.0.0.7"));
    CHECK_EQ(rdp_args(L"buildpc", false), std::wstring(L"/v:buildpc"));
    CHECK_EQ(rdp_args(L"192.168.1.5", true), std::wstring(L"/v:192.168.1.5 /f"));
    CHECK_EQ(remote_share_path(L"192.168.1.20"), std::wstring(L"\\\\192.168.1.20"));
    CHECK_EQ(teamviewer_credential_name(L"192.168.1.50"), std::wstring(L"Kamil:TeamViewer:192.168.1.50"));
    CHECK_EQ(teamviewer_credential_name(L""), std::wstring(L"Kamil:TeamViewer"));  // for every other host
}

TEST(remote_computer_name) {
    CHECK(is_computer_name(L"buildpc"));
    CHECK(is_computer_name(L"nas-2.local"));
    CHECK(is_computer_name(L"3dprinter"));
    CHECK(!is_computer_name(L"192.168.1"));  // digits only: an address being typed
    CHECK(!is_computer_name(L"build pc"));
    CHECK(!is_computer_name(L"a/b"));
    CHECK(!is_computer_name(L""));
}

TEST(remote_settings) {
    const char* yaml =
        "remote:\n"
        "  lan: ['192.168.1.']\n"
        "  devices:\n"
        "    - { name: Ofis, host: 50, keyword: OF }\n"                 // last octet
        "    - { name: Build, host: buildpc, with: rdp }\n"             // computer name
        "    - { name: Müşteri, host: '123 456 789' }\n"               // a TeamViewer ID: not used, reported
        "    - { host: '10.0.0.7', with: folder }\n"                    // no name: the host
        "    - { name: Bad, host: 'a b' }\n"                            // dropped, reported
        "    - { name: Again, host: '192.168.1.50' }\n";                // same host: dropped
    auto r = load_settings_text(builtin_schema(), yaml, "settings.yaml");
    for (const auto& d : r.diagnostics) std::printf("    %s\n", d.to_string().c_str());
    CHECK(r.diagnostics.empty());
    std::vector<std::wstring> lan;
    for (const auto& p : r.settings->get_list(keys::kRemoteLan)) lan.push_back(normalize_lan_prefix(widen(p)));
    std::vector<std::wstring> problems;
    const auto list = parse_remote_devices(r.settings->get_objects(keys::kRemoteDevices), lan, &problems);
    CHECK_EQ(list.size(), 3u);
    CHECK_EQ(problems.size(), 2u);
    if (problems.size() == 2) CHECK(problems[1].find(L"Bad:") == 0);
    if (list.size() != 3) return;
    CHECK_EQ(list[0].host, std::wstring(L"192.168.1.50"));
    CHECK_EQ(list[0].keyword_folded, std::wstring(L"of"));
    CHECK(list[0].via == RemoteVia::TeamViewer);
    CHECK_EQ(list[1].host, std::wstring(L"buildpc"));
    CHECK(list[1].via == RemoteVia::Rdp);
    CHECK_EQ(list[2].name, std::wstring(L"10.0.0.7"));
    CHECK(list[2].via == RemoteVia::Folder);
}
