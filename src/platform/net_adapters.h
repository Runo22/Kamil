#pragma once

// The network adapters of this computer and their IPv4 set-up. Reading it needs no rights, changing it an administrator:
// Windows asks, and its own netsh does the work.

#include <cstdint>
#include <string>
#include <vector>

#include "core/ip_setup.h"

namespace kamil {

struct NetAdapter {
    std::wstring id;       // "{GUID}"
    uint32_t index = 0;    // of its interface: what netsh knows it by
    std::wstring name;     // "Ethernet"
    std::wstring device;   // "Intel(R) Ethernet Connection I219-LM"
    std::wstring mac;      // "A4-BB-6D-12-34-56"
    bool hardware = true;  // else a program made it: Hyper-V, VirtualBox, a VPN
    bool wifi = false;
    bool connected = false;
    bool checking = false;   // Windows still asks whether another computer has the address
    bool duplicate = false;  // one has it: it cannot be used
    uint64_t speed = 0;    // bits a second; 0: not known
    IpSetup set;           // as it is set
    IpSetup now;           // what is in use: addresses, gateway, DNS servers

    bool operator==(const NetAdapter&) const = default;
};

// Hardware first, and what is connected before what is not. Takes some milliseconds: not for the UI thread.
std::vector<NetAdapter> list_net_adapters();

enum class NetChange { Done, Cancelled, Failed };  // Cancelled: the user said no to Windows' question
// Waits until it is done: on a thread of its own.
NetChange change_ip_setup(const NetAdapter& adapter, const IpSetup& to, std::wstring* error);

}  // namespace kamil
