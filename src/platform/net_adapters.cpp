#include "platform/net_adapters.h"

// winsock2.h has to come before windows.h
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include <algorithm>
#include <utility>

#include "platform/process.h"
#include "platform/win.h"

namespace kamil {

namespace {

uint32_t ip_of(const SOCKET_ADDRESS& a) {
    if (!a.lpSockaddr || a.lpSockaddr->sa_family != AF_INET) return 0;
    return ntohl(reinterpret_cast<const sockaddr_in*>(a.lpSockaddr)->sin_addr.s_addr);
}

std::vector<std::wstring> registry_texts(HKEY key, const wchar_t* name) {  // REG_SZ or REG_MULTI_SZ; also "a,b" and "a b"
    std::vector<std::wstring> out;
    wchar_t buf[1024] = {};
    DWORD size = sizeof(buf) - 2 * sizeof(wchar_t);
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ | RRF_RT_REG_MULTI_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return out;
    std::wstring one;
    for (size_t i = 0; i < size / sizeof(wchar_t); ++i) {
        const wchar_t c = buf[i];
        if (c && c != L',' && c != L' ' && c != L';') one += c;
        else if (!one.empty()) out.push_back(std::exchange(one, {}));
    }
    if (!one.empty()) out.push_back(std::move(one));
    return out;
}

// How it is set: what is in use says nothing about it while no cable is plugged in.
void read_setup(NetAdapter& a) {
    a.set.automatic = a.now.automatic;
    HKEY key = nullptr;
    const std::wstring path = L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\" + a.id;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_READ, &key) == ERROR_SUCCESS) {
        DWORD dhcp = a.now.automatic, size = sizeof(dhcp);
        RegGetValueW(key, nullptr, L"EnableDHCP", RRF_RT_REG_DWORD, nullptr, &dhcp, &size);
        a.set.automatic = dhcp != 0;
        if (!a.set.automatic) {
            const auto ips = registry_texts(key, L"IPAddress"), masks = registry_texts(key, L"SubnetMask"), gateways = registry_texts(key, L"DefaultGateway");
            for (size_t i = 0; i < ips.size(); ++i) {
                const auto ip = parse_ipv4(ips[i]);
                const auto mask = i < masks.size() ? parse_ipv4(masks[i]) : std::nullopt;
                const auto prefix = mask ? prefix_of_mask(*mask) : std::nullopt;
                if (ip && *ip && prefix && *prefix) a.set.addresses.push_back({*ip, *prefix});
            }
            if (!gateways.empty()) a.set.gateway = parse_ipv4(gateways.front()).value_or(0);
        }
        for (const auto& s : registry_texts(key, L"NameServer"))
            if (const auto ip = parse_ipv4(s)) a.set.dns.push_back(*ip);
        RegCloseKey(key);
    }
    if (!a.set.automatic && a.set.addresses.empty()) {
        a.set.addresses = a.now.addresses;
        a.set.gateway = a.now.gateway;
    }
    if (a.set.addresses.empty()) a.set.automatic = true;
    a.now.automatic = a.set.automatic;
    if (!a.set.automatic && a.now.addresses.empty()) a.now = a.set;  // no cable: these come back with it
}

}  // namespace

std::vector<NetAdapter> list_net_adapters() {
    std::vector<NetAdapter> out;
    std::vector<BYTE> buf;
    ULONG size = 16 * 1024, result = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 4 && result == ERROR_BUFFER_OVERFLOW; ++i) {
        buf.resize(size);
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST, nullptr,
                                      reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
    }
    if (result != ERROR_SUCCESS) return out;
    for (const auto* p = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buf.data()); p; p = p->Next) {
        if ((p->IfType != IF_TYPE_ETHERNET_CSMACD && p->IfType != IF_TYPE_IEEE80211) || !p->IfIndex || !p->FriendlyName) continue;
        NetAdapter a;
        a.name = p->FriendlyName;
        if (a.name.find(L'*') != std::wstring::npos) continue;  // "Local Area Connection* 3": Windows hides them too
        MIB_IF_ROW2 row{};
        row.InterfaceLuid = p->Luid;
        if (GetIfEntry2(&row) == NO_ERROR) {
            if (row.PhysicalMediumType == NdisPhysicalMediumBluetooth) continue;
            a.hardware = row.InterfaceAndOperStatusFlags.HardwareInterface;
        }
        for (const char* c = p->AdapterName; c && *c; ++c) a.id += static_cast<wchar_t>(*c);
        a.index = p->IfIndex;
        if (p->Description) a.device = p->Description;
        for (ULONG i = 0; i < p->PhysicalAddressLength; ++i) {
            wchar_t hex[4];
            swprintf(hex, 4, L"%02X", p->PhysicalAddress[i]);
            a.mac += (i ? L"-" : L"") + std::wstring(hex);
        }
        a.wifi = p->IfType == IF_TYPE_IEEE80211;
        a.connected = p->OperStatus == IfOperStatusUp;
        if (a.connected && p->TransmitLinkSpeed != ~0ull) a.speed = p->TransmitLinkSpeed;
        a.now.automatic = (p->Flags & IP_ADAPTER_DHCP_ENABLED) != 0;
        for (const auto* u = p->FirstUnicastAddress; u; u = u->Next) {
            const uint32_t ip = ip_of(u->Address);
            if (!ip) continue;
            a.now.addresses.push_back({ip, u->OnLinkPrefixLength});
            a.checking |= a.connected && u->DadState == IpDadStateTentative;
            a.duplicate |= u->DadState == IpDadStateDuplicate;
        }
        // The one Windows took while it had none stays for a while.
        if (std::any_of(a.now.addresses.begin(), a.now.addresses.end(), [](const auto& x) { return !is_link_local(x.ip); }))
            std::erase_if(a.now.addresses, [](const auto& x) { return is_link_local(x.ip); });
        if (p->FirstGatewayAddress) a.now.gateway = ip_of(p->FirstGatewayAddress->Address);
        for (const auto* d = p->FirstDnsServerAddress; d; d = d->Next)
            if (const uint32_t ip = ip_of(d->Address)) a.now.dns.push_back(ip);
        read_setup(a);
        out.push_back(std::move(a));
    }
    std::stable_sort(out.begin(), out.end(), [](const NetAdapter& a, const NetAdapter& b) {
        if (a.hardware != b.hardware) return a.hardware;
        return a.connected && !b.connected;
    });
    return out;
}

NetChange change_ip_setup(const NetAdapter& adapter, const IpSetup& to, std::wstring* error) {
    const std::vector<std::wstring> commands = netsh_commands(adapter.index, adapter.set, to);
    if (commands.empty()) return NetChange::Done;
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    const std::wstring system(dir, n < MAX_PATH ? n : 0), netsh = system + L"\\netsh.exe";
    // One question of Windows for all of them. What is put together here is made of numbers only.
    std::wstring exe = netsh, args = commands.front();
    if (commands.size() > 1) {
        exe = system + L"\\cmd.exe";
        args = L"/d /s /c \"";
        for (size_t i = 0; i < commands.size(); ++i) args += (i ? L" && " : L"") + quote_arg(netsh) + L" " + commands[i];
        args += L"\"";
    }
    const AdminResult r = run_as_admin(exe, args, 30'000);
    if (r.cancelled) return NetChange::Cancelled;
    if (r.exit_code == 0) return NetChange::Done;
    if (error) *error = r.error;
    return NetChange::Failed;
}

}  // namespace kamil
