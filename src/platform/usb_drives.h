#pragma once

// The USB drives that are plugged in, and "Safely remove hardware" for one of them. Everything here may take seconds (a
// disk that has to wake up, writes that are not finished): not on the UI thread.

#include <cstdint>
#include <string>
#include <vector>

namespace kamil {

struct UsbDrive {
    std::wstring id;                    // of the device that is pulled out: "USB\VID_0781&PID_5581\4C53..."
    std::wstring name;                  // "SanDisk Ultra"
    std::vector<std::wstring> volumes;  // "E:"; at least one
    std::wstring label;                 // of the first volume; may be empty
    uint64_t size = 0, free = 0;        // of all its volumes, bytes
};

std::vector<UsbDrive> list_usb_drives();

struct EjectResult {
    enum class Status {
        Done,    // it can be unplugged
        Gone,    // it was unplugged already
        InUse,   // a program has a file open there
        Denied,  // not allowed for this user
        Failed
    } status = Status::Failed;
    std::vector<std::wstring> programs;  // InUse: those that are known, "Visual Studio Code"
    std::wstring detail;                 // for the log
};
EjectResult eject_usb_drive(const UsbDrive& drive);

}  // namespace kamil
