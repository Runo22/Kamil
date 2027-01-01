#include "platform/lan_scan.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include "platform/win.h"

#include <iphlpapi.h>
#include <netioapi.h>

#include <algorithm>
#include <system_error>
#include <thread>
#include <vector>

namespace kamil {

namespace {

constexpr size_t kAtOnce = 256;  // a /24 in one go: nobody waits for those that say nothing

bool who_has(uint32_t interface_index, uint32_t own, uint32_t ip, MacAddress* mac) {
    SOCKADDR_INET from{};
    from.Ipv4.sin_family = AF_INET;
    from.Ipv4.sin_addr.s_addr = htonl(own);
    MIB_IPNET_ROW2 row{};
    row.InterfaceIndex = interface_index;
    row.Address.Ipv4.sin_family = AF_INET;
    row.Address.Ipv4.sin_addr.s_addr = htonl(ip);
    // This one forgets what Windows knew of the address and asks again: a board that was pulled out a minute ago is gone.
    DWORD r = ResolveIpNetEntry2(&row, &from);
    if (r == NO_ERROR && row.PhysicalAddressLength == mac->size()) {
        std::copy_n(row.PhysicalAddress, mac->size(), mac->begin());
        return true;
    }
    if (r != ERROR_ACCESS_DENIED) return false;
    ULONG address[2]{}, size = static_cast<ULONG>(mac->size());
    r = SendARP(htonl(ip), htonl(own), address, &size);
    if (r != NO_ERROR || size != mac->size()) return false;
    std::copy_n(reinterpret_cast<const uint8_t*>(address), mac->size(), mac->begin());
    return true;
}

}  // namespace

void ask_lan(uint32_t interface_index, uint32_t own, const LanRange& range, const std::atomic<bool>& cancel, const std::function<void(const LanDevice&)>& found) {
    std::atomic<uint32_t> next = range.first;
    const size_t count = range.last >= range.first ? range.last - range.first + 1 : 0;
    std::vector<std::thread> threads;
    threads.reserve(std::min(count, kAtOnce));
    auto work = [&] {
        for (uint32_t ip = next++; ip <= range.last && !cancel; ip = next++) {
            MacAddress mac{};
            if (ip != own && who_has(interface_index, own, ip, &mac) && !cancel) found({ip, mac});
        }
    };
    try {
        while (threads.size() < std::min(count, kAtOnce)) threads.emplace_back(work);
    } catch (const std::system_error&) {  // no more threads: those that are there do it
        if (threads.empty()) work();
    }
    for (std::thread& t : threads) t.join();
}

std::wstring lan_host_name(uint32_t ip) {
    static const bool winsock = [] {  // for the life of the process
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(ip);
    wchar_t name[NI_MAXHOST]{};
    if (!winsock || GetNameInfoW(reinterpret_cast<const sockaddr*>(&address), sizeof(address), name, NI_MAXHOST, nullptr, 0, NI_NAMEREQD) != 0) return {};
    const std::wstring_view all = name;
    if (parse_ipv4(all)) return {};
    return std::wstring(all.substr(0, all.find(L'.')));
}

}  // namespace kamil
