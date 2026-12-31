#include "core/ip_setup.h"

#include "core/text.h"

namespace kamil {

namespace {

// "192.168.1" -> {192, 168, 1}; empty: something that is no number up to 255, or more than four.
std::vector<uint32_t> octets(std::wstring_view s) {
    std::vector<uint32_t> out;
    for (size_t at = 0; at <= s.size();) {
        const size_t end = std::min(s.find(L'.', at), s.size());
        const std::wstring_view part = s.substr(at, end - at);
        if (part.empty() || part.size() > 3 || out.size() == 4) return {};
        uint32_t v = 0;
        for (const wchar_t c : part) {
            if (c < L'0' || c > L'9') return {};
            v = v * 10 + static_cast<uint32_t>(c - L'0');
        }
        if (v > 255) return {};
        out.push_back(v);
        at = end + 1;
    }
    return out;
}

bool same_network(uint32_t a, uint32_t b, int prefix) { return ((a ^ b) & ipv4_mask(prefix)) == 0; }

bool is_host(uint32_t ip, int prefix) {
    const uint32_t first = ip >> 24, host = ip & ~ipv4_mask(prefix);
    return first >= 1 && first <= 223 && first != 127 && host != 0 && host != ~ipv4_mask(prefix);
}

std::vector<std::wstring_view> words(std::wstring_view s) {
    std::vector<std::wstring_view> out;
    for (size_t at = 0; at < s.size();) {
        const size_t from = s.find_first_not_of(L" \t,;", at);
        if (from == std::wstring_view::npos) break;
        const size_t to = std::min(s.find_first_of(L" \t,;", from), s.size());
        out.push_back(s.substr(from, to - from));
        at = to;
    }
    return out;
}

}  // namespace

std::optional<uint32_t> parse_ipv4(std::wstring_view text) {
    const auto o = octets(trim(text));
    if (o.size() != 4) return std::nullopt;
    return o[0] << 24 | o[1] << 16 | o[2] << 8 | o[3];
}

std::wstring ipv4_text(uint32_t ip) {
    return std::to_wstring(ip >> 24) + L"." + std::to_wstring(ip >> 16 & 255) + L"." + std::to_wstring(ip >> 8 & 255) + L"." + std::to_wstring(ip & 255);
}

uint32_t ipv4_mask(int prefix) { return prefix <= 0 ? 0 : prefix >= 32 ? 0xFFFFFFFFu : ~(0xFFFFFFFFu >> prefix); }

std::optional<int> prefix_of_mask(uint32_t mask) {
    for (int p = 0; p <= 32; ++p)
        if (ipv4_mask(p) == mask) return p;
    return std::nullopt;
}

bool is_link_local(uint32_t ip) { return ip >> 16 == 0xA9FE; }

std::optional<IpSetup> read_ip_setup(std::wstring_view typed, const std::vector<IpSetup>& known) {
    std::vector<std::wstring_view> parts = words(typed);
    if (parts.empty()) return std::nullopt;

    // The address, alone or as "address/24".
    std::optional<int> prefix;
    auto read_prefix = [&](std::wstring_view s) {
        if (s.empty() || s.size() > 2) return false;
        int n = 0;
        for (const wchar_t c : s) {
            if (c < L'0' || c > L'9') return false;
            n = n * 10 + (c - L'0');
        }
        if (n < 8 || n > 30) return false;
        prefix = n;
        return true;
    };
    std::wstring_view first = parts.front();
    if (const size_t slash = first.find(L'/'); slash != std::wstring_view::npos) {
        if (!read_prefix(first.substr(slash + 1))) return std::nullopt;
        first = first.substr(0, slash);
    }
    std::vector<uint32_t> o = octets(first);
    if (o.size() == 1 || o.size() == 2) {  // the end of an address: the beginning is that of a network known here
        const IpSetup::Address* like = nullptr;
        for (const IpSetup& k : known)
            for (const auto& a : k.addresses)
                if (!like && !is_link_local(a.ip)) like = &a;
        if (!like) return std::nullopt;
        std::vector<uint32_t> full{like->ip >> 24, like->ip >> 16 & 255, like->ip >> 8 & 255, like->ip & 255};
        std::copy(o.begin(), o.end(), full.end() - static_cast<std::ptrdiff_t>(o.size()));
        o = std::move(full);
    }
    if (o.size() != 4) return std::nullopt;
    IpSetup setup;
    setup.automatic = false;
    const uint32_t ip = o[0] << 24 | o[1] << 16 | o[2] << 8 | o[3];

    // Then a mask ("/24", "24" would be too short to tell, "255.255.255.0") and a gateway.
    for (size_t i = 1; i < parts.size(); ++i) {
        const std::wstring_view p = parts[i];
        if (p.front() == L'/') {
            if (prefix || !read_prefix(p.substr(1))) return std::nullopt;
            continue;
        }
        const auto value = parse_ipv4(p);
        const bool typing = i + 1 == parts.size() && p.find_first_not_of(L"0123456789.") == std::wstring_view::npos;
        if (!value && typing) break;  // the beginning of a mask or a gateway: not there yet
        if (!value) return std::nullopt;
        if (*value >> 24 == 255) {
            const auto of_mask = prefix_of_mask(*value);
            if (prefix || !of_mask || *of_mask > 30) return std::nullopt;
            prefix = of_mask;
        } else if (!setup.gateway) {
            setup.gateway = *value;
        } else {
            return std::nullopt;
        }
    }

    // In a network that is known here the rest is as there.
    const IpSetup* like = nullptr;
    for (const IpSetup& k : known)
        for (const auto& a : k.addresses) {
            if (like || is_link_local(a.ip) || !same_network(ip, a.ip, a.prefix) || (prefix && *prefix != a.prefix)) continue;
            like = &k;
            prefix = a.prefix;
        }
    if (like) {
        if (!setup.gateway && like->gateway != ip) setup.gateway = like->gateway;
        setup.dns = like->dns;
    }
    if (!prefix) prefix = 24;
    if (!is_host(ip, *prefix)) return std::nullopt;
    if (setup.gateway && (setup.gateway == ip || !same_network(ip, setup.gateway, *prefix) || !is_host(setup.gateway, *prefix))) return std::nullopt;
    setup.addresses.push_back({ip, *prefix});
    return setup;
}

std::vector<std::wstring> netsh_commands(uint32_t interface_index, const IpSetup& from, const IpSetup& to) {
    std::vector<std::wstring> out;
    if (from == to) return out;
    const std::wstring name = L" name=" + std::to_wstring(interface_index);
    if (to.automatic) {
        if (!from.automatic) out.push_back(L"interface ipv4 set address" + name + L" source=dhcp");
    } else if (from.automatic || from.addresses != to.addresses || from.gateway != to.gateway) {
        for (size_t i = 0; i < to.addresses.size(); ++i) {  // "set" takes away those that are there
            const auto& a = to.addresses[i];
            const std::wstring address = L" address=" + ipv4_text(a.ip) + L" mask=" + ipv4_text(ipv4_mask(a.prefix));
            if (i == 0) out.push_back(L"interface ipv4 set address" + name + L" source=static" + address + L" gateway=" + (to.gateway ? ipv4_text(to.gateway) : L"none"));
            else out.push_back(L"interface ipv4 add address" + name + address);
        }
    }
    if (from.dns != to.dns) {
        const std::wstring set = L"interface ipv4 set dnsservers" + name;
        if (to.dns.empty()) out.push_back(to.automatic ? set + L" source=dhcp" : set + L" source=static address=none validate=no");
        for (size_t i = 0; i < to.dns.size(); ++i) {
            if (i == 0) out.push_back(set + L" source=static address=" + ipv4_text(to.dns[i]) + L" validate=no");
            else out.push_back(L"interface ipv4 add dnsservers" + name + L" address=" + ipv4_text(to.dns[i]) + L" index=" + std::to_wstring(i + 1) + L" validate=no");
        }
    }
    return out;
}

std::string ip_setup_text(const IpSetup& setup) {
    std::string s;
    if (setup.automatic) s = "auto";
    else
        for (const auto& a : setup.addresses) s += (s.empty() ? "" : ",") + narrow(ipv4_text(a.ip)) + "/" + std::to_string(a.prefix);
    if (setup.gateway) s += " gw=" + narrow(ipv4_text(setup.gateway));
    for (size_t i = 0; i < setup.dns.size(); ++i) s += (i ? "," : " dns=") + narrow(ipv4_text(setup.dns[i]));
    return s;
}

std::optional<IpSetup> parse_ip_setup(std::string_view text) {
    IpSetup s;
    const std::wstring wide = widen(text);
    size_t at = 0, n = 0;
    while (at <= wide.size()) {
        const size_t end = std::min(wide.find(L' ', at), wide.size());
        std::wstring_view part = std::wstring_view(wide).substr(at, end - at);
        at = end + 1;
        const bool gateway = part.starts_with(L"gw="), dns = part.starts_with(L"dns=");
        if (n++ == 0) {
            if (part == L"auto") continue;
            s.automatic = false;
        } else if (gateway || dns) {
            part.remove_prefix(gateway ? 3 : 4);
        } else {
            return std::nullopt;
        }
        for (const std::wstring_view value : words(part)) {
            const size_t slash = n == 1 ? value.find(L'/') : std::wstring_view::npos;
            const auto ip = parse_ipv4(value.substr(0, slash));
            if (!ip) return std::nullopt;
            if (n == 1) {
                int prefix = 0;
                for (const wchar_t c : slash == std::wstring_view::npos ? std::wstring_view() : value.substr(slash + 1)) {
                    if (c < L'0' || c > L'9' || prefix > 32) return std::nullopt;
                    prefix = prefix * 10 + (c - L'0');
                }
                if (prefix < 1 || prefix > 32) return std::nullopt;
                s.addresses.push_back({*ip, prefix});
            } else if (gateway) {
                s.gateway = *ip;
            } else {
                s.dns.push_back(*ip);
            }
        }
    }
    if (!s.automatic && s.addresses.empty()) return std::nullopt;
    return s;
}

}  // namespace kamil
