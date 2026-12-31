#pragma once

// What is plugged into this computer, one entry for each thing one can hold in the hand: a board with a debugger and a
// serial port is one USB device. And whatever Windows reports a problem with, on USB or not.

#include <string>
#include <vector>

namespace kamil {

struct Device {
    std::wstring id;                  // of the device in Windows: "USB\VID_10C4&PID_EA60\0001"
    std::wstring name;                // "CP2102N USB to UART Bridge Controller", as it calls itself
    std::wstring maker;
    std::wstring usb_id;              // "VID_10C4&PID_EA60"; empty: not on USB
    std::vector<std::wstring> ports;  // "COM7"
    std::vector<std::wstring> parts;  // what Windows made of it: "ST-Link Debug", "STLink Virtual COM Port (COM5)"
    std::wstring trouble_id;          // the part with the problem
    unsigned long problem = 0;        // the code that the Device Manager shows; 0: it works
    bool input = false;               // a keyboard or a mouse

    bool operator==(const Device&) const = default;
};

// Those with a problem first, then the ones with a serial port, keyboards and mice last. Takes a tenth of a second: not for
// the UI thread.
std::vector<Device> list_devices();

// "The driver is not installed", for the codes one meets; empty for the others.
std::wstring device_problem_text(unsigned long problem);

}  // namespace kamil
