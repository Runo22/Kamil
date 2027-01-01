#pragma once

// "ip tara": the boards and computers in this computer's own network. Which addresses are asked, who made a network card,
// and what is remembered of each, so that the board that was plugged in just now is on top. platform/lan_scan.h asks.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ip_setup.h"

namespace kamil {

using MacAddress = std::array<uint8_t, 6>;
std::wstring mac_text(const MacAddress& mac);                 // "00-80-E1-12-34-56", as Windows writes it
std::optional<MacAddress> parse_mac(std::wstring_view text);  // also with colons

struct MacMaker {
    std::wstring name;  // "STMicroelectronics"; empty: not in the list
    bool board = false;  // makes boards, controllers or measuring devices, and not computers, switches or printers
};
MacMaker maker_of(const MacAddress& mac);
// Given by a program and not by a maker: what the firmware of a board does that has no address of its own yet.
bool is_software_mac(const MacAddress& mac);

// The addresses to ask in the network of `own`: all of them in one of up to 1022 (/22), in a larger one those that differ
// from `own` in the last number. nullopt: there is nobody to ask, or the network is not a private one.
struct LanRange {
    uint32_t first = 0, last = 0;  // host byte order
    bool part = false;             // of a larger network
    bool operator==(const LanRange&) const = default;
};
std::optional<LanRange> lan_range(const IpSetup::Address& own);
std::wstring network_text(const IpSetup::Address& own);  // "192.168.1.0/24"

struct LanDevice {  // one that answered
    uint32_t ip = 0;
    MacAddress mac{};
    bool operator==(const LanDevice&) const = default;
};

// What is known of them from earlier looks, by network card: a board may get another address.
class LanMemory {
public:
    struct Entry {
        MacAddress mac{};
        uint32_t ip = 0;     // the last one
        int64_t first = 0;   // when it turned up in a network that was known already; 0: it was there at the first look
        int64_t last = 0;    // when it was seen last
        std::wstring name;   // given by the user
        bool operator==(const Entry&) const = default;
    };
    // Returns whether it was never seen before, in a network that had been looked through.
    bool saw(const LanDevice& device, const std::wstring& network, int64_t now);
    void looked_through(const std::wstring& network);  // who turns up in it from now on is new
    void name(const MacAddress& mac, std::wstring name);  // empty: none any more
    const Entry* find(const MacAddress& mac) const;
    const std::vector<Entry>& entries() const { return entries_; }  // seen last first

    // For ui-state.tsv, one per line: "00-80-E1-12-34-56<TAB>192.168.1.57<TAB>first<TAB>last<TAB>name", "192.168.1.0/24".
    std::vector<std::string> lines() const;
    void read(std::string_view line);

private:
    std::vector<Entry> entries_;
    std::vector<std::wstring> networks_;
    void trim();
};

// A device as it is listed.
struct LanRow {
    LanDevice device;
    MacMaker maker;
    std::wstring name;     // given by the user
    std::wstring host;     // what it calls itself
    int64_t arrived = 0;   // when it turned up, if that was lately; 0: it was there before
    bool gone = false;     // it does not answer any more
    bool gateway = false;
};
// New ones first, then those with a name, boards, everything else, the gateway; in each part by address.
void order_lan(std::vector<LanRow>& rows);

}  // namespace kamil
