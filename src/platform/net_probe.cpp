#include "platform/net_probe.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include "platform/win.h"

#include <iphlpapi.h>

#include <atomic>
#include <memory>
#include <thread>

#include "core/remote.h"

namespace kamil {

namespace {

constexpr ULONGLONG kOthersMs = 500;     // one port answered: the others have this long
constexpr ULONGLONG kUpMs = 1000;        // the computer is on, but no port has answered yet
constexpr ULONGLONG kNothingMs = 3000;   // nothing at all

bool resolve(const std::wstring& host, IN_ADDR* address) {
    if (InetPtonW(AF_INET, host.c_str(), address) == 1) return true;
    ADDRINFOW hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    ADDRINFOW* found = nullptr;
    if (GetAddrInfoW(host.c_str(), nullptr, &hints, &found) != 0 || !found) return false;
    *address = reinterpret_cast<const sockaddr_in*>(found->ai_addr)->sin_addr;
    FreeAddrInfoW(found);
    return true;
}

// A connection being opened without waiting for it; INVALID_SOCKET when it failed at once.
SOCKET start_connect(const IN_ADDR& address, u_short port) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return s;
    u_long non_blocking = 1;
    ioctlsocket(s, FIONBIO, &non_blocking);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr = address;
    if (connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == 0 || WSAGetLastError() == WSAEWOULDBLOCK) return s;
    closesocket(s);
    return INVALID_SOCKET;
}

}  // namespace

std::optional<HostState> probe_host(const std::wstring& host) {
    HostState state;
    static const bool winsock = [] {  // for the life of the process
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    IN_ADDR address{};
    if (!winsock || !resolve(host, &address)) return state;
    if (!is_private_address(ntohl(address.s_addr))) return std::nullopt;

    // The network card answers even when a firewall drops everything else (inside the subnet only).
    // On its own thread: SendARP cannot be cancelled and takes seconds when nobody has the address.
    auto card = std::make_shared<std::atomic<bool>>(false);
    std::thread([card, address] {
        ULONG mac[2]{}, size = 6;
        if (SendARP(address.S_un.S_addr, 0, mac, &size) == NO_ERROR && size > 0) *card = true;
    }).detach();

    struct Port {
        bool* open;
        SOCKET socket;
    } ports[] = {{&state.teamviewer, start_connect(address, 5938)},
                 {&state.rdp, start_connect(address, 3389)},
                 {&state.folders, start_connect(address, 445)}};
    const ULONGLONG start = GetTickCount64();
    while (true) {
        fd_set connected, failed;
        FD_ZERO(&connected);
        FD_ZERO(&failed);
        int waiting = 0;
        for (const Port& p : ports)
            if (p.socket != INVALID_SOCKET) {
                FD_SET(p.socket, &connected);
                FD_SET(p.socket, &failed);
                ++waiting;
            }
        if (!waiting && (state.up || *card)) break;
        if (waiting) {
            timeval wait{0, 50'000};
            if (const int ready = select(0, nullptr, &connected, &failed, &wait); ready <= 0) {
                FD_ZERO(&connected);
                FD_ZERO(&failed);
                if (ready < 0) Sleep(50);
            }
            for (Port& p : ports) {
                if (p.socket == INVALID_SOCKET) continue;
                if (FD_ISSET(p.socket, &connected)) {
                    *p.open = state.up = true;
                } else if (FD_ISSET(p.socket, &failed)) {
                    int error = 0, size = sizeof(error);
                    getsockopt(p.socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
                    if (error == WSAECONNREFUSED) state.up = true;  // closed, but somebody said so
                } else {
                    continue;
                }
                closesocket(p.socket);
                p.socket = INVALID_SOCKET;
            }
        } else {
            Sleep(50);  // no route for the ports; the network card may still answer
        }
        const bool open = state.teamviewer || state.rdp || state.folders;
        if (GetTickCount64() - start > (open ? kOthersMs : state.up || *card ? kUpMs : kNothingMs)) break;
    }
    for (const Port& p : ports)
        if (p.socket != INVALID_SOCKET) closesocket(p.socket);
    state.up = state.up || *card;
    return state;
}

}  // namespace kamil
