#pragma once

// The IPv4 set-up of a network adapter: what was typed for it ("192.168.1.10", "10", "10.0.0.5/16 10.0.0.1"), the netsh
// commands that make it so, and its form in ui-state.tsv. Text work only: platform/net_adapters.h asks Windows.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kamil {

struct IpSetup {
    struct Address {
        uint32_t ip = 0;  // host byte order, as every address here
        int prefix = 24;
        bool operator==(const Address&) const = default;
    };
    bool automatic = true;           // the network gives the address (DHCP)
    std::vector<Address> addresses;  // not automatic: at least one
    uint32_t gateway = 0;            // 0: none
    std::vector<uint32_t> dns;       // set by hand; empty: from the network, or none
    bool operator==(const IpSetup&) const = default;
};

std::optional<uint32_t> parse_ipv4(std::wstring_view text);
std::wstring ipv4_text(uint32_t ip);
uint32_t ipv4_mask(int prefix);                    // 24 -> 255.255.255.0
std::optional<int> prefix_of_mask(uint32_t mask);  // nullopt: its ones are not in one piece
// What Windows takes when the network gives no address: 169.254.x.x. Other computers do not find it.
bool is_link_local(uint32_t ip);

// An address set by hand, as typed: "192.168.1.10", "192.168.1.10/24", "192.168.1.10 255.255.255.0 192.168.1.1" (mask and
// gateway are optional). `known`: set-ups of this adapter, the present one first, with the gateway and the DNS servers in
// use. They complete a short address ("10", "1.10"); in a network one of them is in, its size, gateway and DNS are taken
// too, and any other network is a /24 without a gateway. A last part that is still being typed does not count yet.
// nullopt: no address, or none that a computer can have there.
std::optional<IpSetup> read_ip_setup(std::wstring_view typed, const std::vector<IpSetup>& known);

// What netsh has to do, in this order, to turn one set-up into the other; empty when they are the same.
std::vector<std::wstring> netsh_commands(uint32_t interface_index, const IpSetup& from, const IpSetup& to);

// "auto", "192.168.1.10/24 gw=192.168.1.1 dns=192.168.1.1,10.0.0.1"
std::string ip_setup_text(const IpSetup& setup);
std::optional<IpSetup> parse_ip_setup(std::string_view text);

}  // namespace kamil
