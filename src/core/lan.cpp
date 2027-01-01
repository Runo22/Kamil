#include "core/lan.h"

#include <algorithm>
#include <cstdlib>
#include <tuple>

#include "core/mac_makers.h"
#include "core/remote.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr size_t kRemembered = 200, kNetworks = 12;
constexpr int kWholeNetwork = 22;  // prefixes from here on are asked completely

bool no_card(const MacAddress& mac) {
    return (mac[0] & 1) || std::all_of(mac.begin(), mac.end(), [](uint8_t b) { return b == 0; });  // everybody, nobody
}

}  // namespace

std::wstring mac_text(const MacAddress& mac) {
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring s;
    for (const uint8_t b : mac) {
        if (!s.empty()) s += L'-';
        s += kHex[b >> 4];
        s += kHex[b & 15];
    }
    return s;
}

std::optional<MacAddress> parse_mac(std::wstring_view text) {
    MacAddress mac{};
    if (text.size() != 17) return std::nullopt;
    for (size_t i = 0; i < 6; ++i) {
        int value = 0;
        for (size_t k = 0; k < 2; ++k) {
            const wchar_t c = text[i * 3 + k];
            const int digit = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
            if (digit < 0) return std::nullopt;
            value = value * 16 + digit;
        }
        if (i < 5 && text[i * 3 + 2] != L'-' && text[i * 3 + 2] != L':') return std::nullopt;
        mac[i] = static_cast<uint8_t>(value);
    }
    return mac;
}

MacMaker maker_of(const MacAddress& mac) {
    const uint32_t prefix = static_cast<uint32_t>(mac[0]) << 16 | static_cast<uint32_t>(mac[1]) << 8 | mac[2];
    const auto* at = std::lower_bound(std::begin(mac_makers::kPrefixes), std::end(mac_makers::kPrefixes), prefix << 8);
    if (at == std::end(mac_makers::kPrefixes) || *at >> 8 != prefix) return {};
    const mac_makers::Maker& m = mac_makers::kMakers[*at & 0xFF];
    return {m.name, m.board};
}

bool is_software_mac(const MacAddress& mac) { return (mac[0] & 2) != 0; }

std::optional<LanRange> lan_range(const IpSetup::Address& own) {
    if (own.prefix < 1 || own.prefix > 30 || !is_private_address(own.ip) || own.ip >> 24 == 127) return std::nullopt;
    LanRange r;
    r.part = own.prefix < kWholeNetwork;
    const uint32_t mask = ipv4_mask(r.part ? 24 : own.prefix), whole = ipv4_mask(own.prefix);
    r.first = own.ip & mask;
    r.last = r.first | ~mask;
    if (r.first == (own.ip & whole)) ++r.first;        // the network's own address
    if (r.last == ((own.ip & whole) | ~whole)) --r.last;  // everybody
    return r;
}

std::wstring network_text(const IpSetup::Address& own) { return ipv4_text(own.ip & ipv4_mask(own.prefix)) + L"/" + std::to_wstring(own.prefix); }

// ---------------------------------------------------------------------------------------------

bool LanMemory::saw(const LanDevice& device, const std::wstring& network, int64_t now) {
    if (no_card(device.mac)) return false;
    auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.mac == device.mac; });
    const bool known_network = std::find(networks_.begin(), networks_.end(), network) != networks_.end();
    const bool fresh = it == entries_.end() && known_network;
    if (it == entries_.end()) {
        entries_.insert(entries_.begin(), Entry{device.mac, device.ip, fresh ? now : 0, now, {}});
        trim();
    } else {
        it->ip = device.ip;
        it->last = now;
        std::rotate(entries_.begin(), it, it + 1);
    }
    return fresh;
}

void LanMemory::looked_through(const std::wstring& network) {
    std::erase(networks_, network);
    networks_.insert(networks_.begin(), network);
    if (networks_.size() > kNetworks) networks_.resize(kNetworks);
}

void LanMemory::name(const MacAddress& mac, std::wstring name) {
    for (Entry& e : entries_)
        if (e.mac == mac) e.name = std::move(name);
}

const LanMemory::Entry* LanMemory::find(const MacAddress& mac) const {
    for (const Entry& e : entries_)
        if (e.mac == mac) return &e;
    return nullptr;
}

// Those with a name are kept.
void LanMemory::trim() {
    for (size_t i = entries_.size(); entries_.size() > kRemembered && i-- > 0;)
        if (entries_[i].name.empty()) entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
}

std::vector<std::string> LanMemory::lines() const {
    std::vector<std::string> out;
    for (const std::wstring& n : networks_) out.push_back(narrow(n));
    for (const Entry& e : entries_) out.push_back(narrow(mac_text(e.mac) + L"\t" + ipv4_text(e.ip)) + "\t" + std::to_string(e.first) + "\t" + std::to_string(e.last) + "\t" + narrow(e.name));
    return out;
}

void LanMemory::read(std::string_view line) {
    std::vector<std::string_view> f;
    for (size_t at = 0; at <= line.size();) {
        const size_t tab = std::min(line.find('\t', at), line.size());
        f.push_back(line.substr(at, tab - at));
        at = tab + 1;
    }
    if (f.size() == 1 && line.find('/') != std::string_view::npos) {
        networks_.push_back(widen(line));
        return;
    }
    if (f.size() < 5) return;
    const auto mac = parse_mac(widen(f[0]));
    const auto ip = parse_ipv4(widen(f[1]));
    if (!mac || !ip || no_card(*mac) || find(*mac)) return;
    entries_.push_back({*mac, *ip, std::strtoll(std::string(f[2]).c_str(), nullptr, 10), std::strtoll(std::string(f[3]).c_str(), nullptr, 10), widen(f[4])});
    trim();
}

void order_lan(std::vector<LanRow>& rows) {
    auto part = [](const LanRow& r) {
        if (r.arrived && !r.gone) return 0;
        if (!r.name.empty()) return 1;
        if (r.gateway) return 4;
        return r.maker.board || is_software_mac(r.device.mac) ? 2 : 3;
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const LanRow& a, const LanRow& b) {
        const int pa = part(a), pb = part(b);
        if (pa != pb) return pa < pb;
        if (pa == 0 && a.arrived != b.arrived) return a.arrived > b.arrived;
        return a.device.ip < b.device.ip;
    });
}

}  // namespace kamil
