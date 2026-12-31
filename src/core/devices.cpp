#include "core/devices.h"

#include <algorithm>
#include <unordered_map>

#include "core/text.h"

namespace kamil {

namespace {

// A thing on USB, not one of its functions ("&MI_01") and no hub.
bool is_usb_device(const DeviceNode& n) {
    return n.id.starts_with(L"USB\\VID_") && n.id.find(L"&MI_") == std::wstring::npos && !fold(n.service).starts_with(L"usbhub");
}

int port_number(const std::wstring& port) {
    int n = 0;
    for (const wchar_t c : port)
        if (c >= L'0' && c <= L'9') n = n * 10 + (c - L'0');
    return n;
}

}  // namespace

std::vector<Device> plugged_in(const std::vector<DeviceNode>& nodes) {
    std::vector<Device> out;
    std::unordered_map<uint32_t, uint32_t> parent;
    std::unordered_map<uint32_t, size_t> entry;  // of a USB device
    for (const DeviceNode& n : nodes) {
        parent[n.node] = n.parent;
        if (!is_usb_device(n)) continue;
        entry[n.node] = out.size();
        Device& e = out.emplace_back();
        e.id = n.id;
        e.name = !n.reported.empty() ? n.reported : n.name;
        e.maker = n.maker;
        e.usb_id = n.id.substr(4, 17);  // "VID_0403&PID_6001"
    }
    for (const DeviceNode& n : nodes) {
        uint32_t of = n.node;  // the USB device that this one is a part of
        for (int steps = 0; steps < 32 && of && !entry.contains(of); ++steps) {
            const auto up = parent.find(of);
            of = up == parent.end() ? 0 : up->second;
        }
        const auto found = entry.find(of);
        if (found == entry.end()) {
            if (!n.problem) continue;
            Device& e = out.emplace_back();
            e.id = e.trouble_id = n.id;
            e.name = !n.name.empty() ? n.name : n.reported;
            e.maker = n.maker;
            e.problem = n.problem;
            continue;
        }
        Device& e = out[found->second];
        if (!n.port.empty()) e.ports.push_back(n.port);
        if (n.cls == L"Keyboard" || n.cls == L"Mouse") e.input = true;
        if (n.node != of && !n.name.empty() && std::find(e.parts.begin(), e.parts.end(), n.name) == e.parts.end()) e.parts.push_back(n.name);
        if (n.problem && !e.problem) {
            e.problem = n.problem;
            e.trouble_id = n.id;
        }
    }
    for (Device& e : out) std::sort(e.ports.begin(), e.ports.end(), [](const std::wstring& a, const std::wstring& b) { return port_number(a) < port_number(b); });
    auto place = [](const Device& d) { return d.problem ? 0 : !d.ports.empty() ? 1 : d.input ? 3 : 2; };
    std::stable_sort(out.begin(), out.end(), [&](const Device& a, const Device& b) {
        if (place(a) != place(b)) return place(a) < place(b);
        return fold(a.name) < fold(b.name);
    });
    return out;
}

}  // namespace kamil
