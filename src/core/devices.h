#pragma once

// What is plugged into a computer, one entry for each thing one can hold in the hand: a board with a debugger and a serial
// port is one USB device, although Windows makes four of it. And whatever Windows reports a problem with, on USB or not.
// platform/devices.h asks Windows.

#include <cstdint>
#include <string>
#include <vector>

namespace kamil {

// One node of Windows' device tree.
struct DeviceNode {
    uint32_t node = 0, parent = 0;
    std::wstring id;       // "USB\VID_0483&PID_374B&MI_02\6&1A2B3C4D&0&0002", in capitals
    std::wstring name;     // what its driver calls it: "USB Composite Device"
    std::wstring reported; // what it calls itself: "STM32 STLink"
    std::wstring maker, service, cls, port;
    unsigned long problem = 0;
};

struct Device {
    std::wstring id;                  // of the device in Windows: "USB\VID_10C4&PID_EA60\0001"
    std::wstring name;                // "CP2102N USB to UART Bridge Controller", as it calls itself; empty: nobody knows
    std::wstring maker;
    std::wstring usb_id;              // "VID_10C4&PID_EA60"; empty: not on USB
    std::vector<std::wstring> ports;  // "COM7"
    std::vector<std::wstring> parts;  // what Windows made of it: "ST-Link Debug", "STLink Virtual COM Port (COM5)"
    std::wstring trouble_id;          // the part with the problem
    unsigned long problem = 0;        // the code that the Device Manager shows; 0: it works
    bool input = false;               // a keyboard or a mouse

    bool operator==(const Device&) const = default;
};

// Those with a problem first, then the ones with a serial port, keyboards and mice last. Hubs are left out.
std::vector<Device> plugged_in(const std::vector<DeviceNode>& nodes);

}  // namespace kamil
