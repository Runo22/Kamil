#pragma once

// Asks the addresses of this computer's own network who is there. One question each on the lowest level (ARP), which a
// firewall does not stop; no port is tried and nothing else is sent to them.

#include <atomic>
#include <functional>
#include <string>

#include "core/lan.h"

namespace kamil {

// Every address once, `own` not. `found` is called from several threads as they answer, most of them within some
// milliseconds. Returns when all have been asked: silence takes about three seconds. The same once `cancel` is true.
void ask_lan(uint32_t interface_index, uint32_t own, const LanRange& range, const std::atomic<bool>& cancel, const std::function<void(const LanDevice&)>& found);

// What it calls itself, without a domain: from the DNS server, or it is asked itself. Empty: it says nothing, as most
// boards. Takes up to some seconds.
std::wstring lan_host_name(uint32_t ip);

}  // namespace kamil
