#include "core/ip_setup.h"
#include "test.h"

using namespace kamil;

namespace {

uint32_t ip(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; }

IpSetup by_hand(uint32_t address, int prefix, uint32_t gateway = 0, std::vector<uint32_t> dns = {}) {
    IpSetup s;
    s.automatic = false;
    s.addresses = {{address, prefix}};
    s.gateway = gateway;
    s.dns = std::move(dns);
    return s;
}

}  // namespace

TEST(ip_text_and_masks) {
    CHECK(parse_ipv4(L" 192.168.1.10 ") == ip(192, 168, 1, 10));
    CHECK(!parse_ipv4(L"192.168.1"));
    CHECK(!parse_ipv4(L"192.168.1.256"));
    CHECK(!parse_ipv4(L"192.168.1.10."));
    CHECK(!parse_ipv4(L"1.2.3.4.5"));
    CHECK(!parse_ipv4(L""));
    CHECK_EQ(ipv4_text(ip(10, 0, 255, 1)), std::wstring(L"10.0.255.1"));
    CHECK(ipv4_mask(24) == ip(255, 255, 255, 0));
    CHECK(ipv4_mask(0) == 0);
    CHECK(ipv4_mask(32) == 0xFFFFFFFFu);
    CHECK(prefix_of_mask(ip(255, 255, 0, 0)) == 16);
    CHECK(prefix_of_mask(ip(255, 255, 255, 252)) == 30);
    CHECK(!prefix_of_mask(ip(255, 0, 255, 0)));
    CHECK(is_link_local(ip(169, 254, 12, 7)));
    CHECK(!is_link_local(ip(169, 253, 12, 7)));
}

TEST(ip_setup_typed) {
    CHECK(read_ip_setup(L"192.168.1.10", {}) == by_hand(ip(192, 168, 1, 10), 24));
    CHECK(read_ip_setup(L"10.0.0.5/16", {}) == by_hand(ip(10, 0, 0, 5), 16));
    CHECK(read_ip_setup(L"10.0.0.5 /8", {}) == by_hand(ip(10, 0, 0, 5), 8));
    CHECK(read_ip_setup(L"10.0.0.5 255.255.0.0", {}) == by_hand(ip(10, 0, 0, 5), 16));
    CHECK(read_ip_setup(L"192.168.1.10 192.168.1.1", {}) == by_hand(ip(192, 168, 1, 10), 24, ip(192, 168, 1, 1)));
    CHECK(read_ip_setup(L"192.168.1.10, 255.255.255.0, 192.168.1.1", {}) == by_hand(ip(192, 168, 1, 10), 24, ip(192, 168, 1, 1)));
    CHECK(read_ip_setup(L"192.168.1.10/24 192.168.1.1", {}) == by_hand(ip(192, 168, 1, 10), 24, ip(192, 168, 1, 1)));
    // The gateway is being typed.
    for (const wchar_t* typing : {L"192.168.1.10 1", L"192.168.1.10 192.168.1", L"192.168.1.10 192.168.1.", L"192.168.1.10/24 255.255"})
        CHECK(read_ip_setup(typing, {}) == by_hand(ip(192, 168, 1, 10), 24));
    CHECK(!read_ip_setup(L"192.168.1.10 x", {}));
    CHECK(!read_ip_setup(L"192.168.1.10 1 192.168.1.1", {}));
    // Not an address a computer can have, or a gateway it could not reach.
    for (const wchar_t* bad : {L"", L"ofis", L"192.168.1.0", L"192.168.1.255", L"127.0.0.1", L"0.0.0.1", L"224.0.0.1", L"255.255.255.0", L"192.168.1", L"192.168.1.10/33",
                               L"192.168.1.10/x", L"192.168.1.10 10.0.0.1", L"192.168.1.10 192.168.1.10", L"192.168.1.10 255.0.255.0", L"192.168.1.10/24 /24",
                               L"192.168.1.10 192.168.1.1 192.168.1.2", L"10"})
        CHECK(!read_ip_setup(bad, {}));
}

TEST(ip_setup_typed_in_a_known_network) {
    // The network gave 192.168.1.34; before, a board was at 10.0.0.x.
    IpSetup now;
    now.addresses = {{ip(192, 168, 1, 34), 24}};
    now.gateway = ip(192, 168, 1, 1);
    now.dns = {ip(192, 168, 1, 2)};
    const std::vector<IpSetup> known{now, by_hand(ip(10, 0, 0, 5), 16)};
    CHECK(read_ip_setup(L"10", known) == by_hand(ip(192, 168, 1, 10), 24, ip(192, 168, 1, 1), {ip(192, 168, 1, 2)}));
    CHECK(read_ip_setup(L"2.10", known) == by_hand(ip(192, 168, 2, 10), 24));
    CHECK(read_ip_setup(L"192.168.1.50", known) == by_hand(ip(192, 168, 1, 50), 24, ip(192, 168, 1, 1), {ip(192, 168, 1, 2)}));
    CHECK(read_ip_setup(L"192.168.1.50 192.168.1.254", known) == by_hand(ip(192, 168, 1, 50), 24, ip(192, 168, 1, 254), {ip(192, 168, 1, 2)}));
    CHECK(read_ip_setup(L"10.0.7.7", known) == by_hand(ip(10, 0, 7, 7), 16));
    CHECK(read_ip_setup(L"10.0.7.7/24", known) == by_hand(ip(10, 0, 7, 7), 24));  // said otherwise
    const std::vector<IpSetup> lab{now, by_hand(ip(10, 0, 0, 5), 16, ip(10, 0, 0, 1))};
    CHECK(read_ip_setup(L"10.0.7.7/16", lab) == by_hand(ip(10, 0, 7, 7), 16, ip(10, 0, 0, 1)));  // the second one counts too
    CHECK(read_ip_setup(L"172.16.0.9", known) == by_hand(ip(172, 16, 0, 9), 24));
    CHECK(!read_ip_setup(L"0", known));
    CHECK(!read_ip_setup(L"255", known));
    CHECK(!read_ip_setup(L"300", known));
    // The gateway itself is not its own gateway.
    CHECK(read_ip_setup(L"1", known) == by_hand(ip(192, 168, 1, 1), 24, 0, {ip(192, 168, 1, 2)}));
    // No address was given: 169.254.x.x says nothing about the network.
    IpSetup none;
    none.addresses = {{ip(169, 254, 7, 8), 16}};
    CHECK(!read_ip_setup(L"10", {none}));
    CHECK(read_ip_setup(L"10", {none, by_hand(ip(10, 0, 0, 5), 24)}) == by_hand(ip(10, 0, 0, 10), 24));
}

TEST(ip_setup_netsh) {
    const IpSetup automatic, board = by_hand(ip(192, 168, 1, 10), 24);
    CHECK(netsh_commands(12, automatic, automatic).empty());
    CHECK((netsh_commands(12, automatic, board) ==
           std::vector<std::wstring>{L"interface ipv4 set address name=12 source=static address=192.168.1.10 mask=255.255.255.0 gateway=none"}));
    CHECK((netsh_commands(12, board, automatic) == std::vector<std::wstring>{L"interface ipv4 set address name=12 source=dhcp"}));
    // With DNS servers, and back.
    const IpSetup office = by_hand(ip(10, 0, 0, 5), 16, ip(10, 0, 0, 1), {ip(10, 0, 0, 2), ip(10, 0, 0, 3)});
    CHECK((netsh_commands(7, automatic, office) ==
           std::vector<std::wstring>{L"interface ipv4 set address name=7 source=static address=10.0.0.5 mask=255.255.0.0 gateway=10.0.0.1",
                                     L"interface ipv4 set dnsservers name=7 source=static address=10.0.0.2 validate=no",
                                     L"interface ipv4 add dnsservers name=7 address=10.0.0.3 index=2 validate=no"}));
    CHECK((netsh_commands(7, office, automatic) ==
           std::vector<std::wstring>{L"interface ipv4 set address name=7 source=dhcp", L"interface ipv4 set dnsservers name=7 source=dhcp"}));
    CHECK((netsh_commands(7, office, board) ==
           std::vector<std::wstring>{L"interface ipv4 set address name=7 source=static address=192.168.1.10 mask=255.255.255.0 gateway=none",
                                     L"interface ipv4 set dnsservers name=7 source=static address=none validate=no"}));
    // Two addresses at once come back both.
    IpSetup two = board;
    two.addresses.push_back({ip(192, 168, 2, 10), 24});
    CHECK((netsh_commands(7, automatic, two) ==
           std::vector<std::wstring>{L"interface ipv4 set address name=7 source=static address=192.168.1.10 mask=255.255.255.0 gateway=none",
                                     L"interface ipv4 add address name=7 address=192.168.2.10 mask=255.255.255.0"}));
}

TEST(ip_setup_saved) {
    IpSetup two = by_hand(ip(192, 168, 1, 10), 24, ip(192, 168, 1, 1), {ip(1, 1, 1, 1), ip(8, 8, 8, 8)});
    two.addresses.push_back({ip(10, 0, 0, 5), 16});
    CHECK_EQ(ip_setup_text(two), std::string("192.168.1.10/24,10.0.0.5/16 gw=192.168.1.1 dns=1.1.1.1,8.8.8.8"));
    CHECK(parse_ip_setup(ip_setup_text(two)) == two);
    CHECK_EQ(ip_setup_text(IpSetup{}), std::string("auto"));
    CHECK(parse_ip_setup("auto") == IpSetup{});
    IpSetup own_dns;
    own_dns.dns = {ip(1, 1, 1, 1)};
    CHECK(parse_ip_setup(ip_setup_text(own_dns)) == own_dns);
    for (const char* bad : {"", "x", "192.168.1.10", "192.168.1.10/0", "192.168.1.10/40", "192.168.1.10/24 x=1", "192.168.1.10/24 gw=1", "auto dns=1.1"}) CHECK(!parse_ip_setup(bad));
}
