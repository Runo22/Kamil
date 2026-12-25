#pragma once

// Is a computer in the LAN on, and does it accept TeamViewer, Remote Desktop and file sharing? For the
// state shown beside the remote devices. Opens and closes one connection per port and sends one ARP
// request, only to that host.

#include <optional>
#include <string>

namespace kamil {

struct HostState {
    bool up = false;          // something answered: a port, or its network card
    bool teamviewer = false;  // TCP 5938: TeamViewer accepts connections from the LAN
    bool rdp = false;         // TCP 3389
    bool folders = false;     // TCP 445
};

// `host`: an IPv4 address or a computer name. Waits up to 3 seconds (longer for a name nobody knows): not
// on the UI thread. nullopt: an address outside private networks, which is left alone.
std::optional<HostState> probe_host(const std::wstring& host);

}  // namespace kamil
