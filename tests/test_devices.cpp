#include "core/devices.h"
#include "test.h"

using namespace kamil;

namespace {

// As Windows lists them on a developer's desk.
std::vector<DeviceNode> desk() {
    std::vector<DeviceNode> t;
    auto add = [&](uint32_t node, uint32_t parent, const wchar_t* id, const wchar_t* name, const wchar_t* reported, const wchar_t* service, const wchar_t* cls, const wchar_t* port = L"",
                   unsigned long problem = 0) { t.push_back({node, parent, id, name, reported, L"", service, cls, port, problem}); };
    add(10, 1, L"USB\\ROOT_HUB30\\5&1&0&0", L"USB Root Hub (USB 3.0)", L"", L"USBHUB3", L"USB");
    add(11, 10, L"USB\\VID_05E3&PID_0610\\6&1", L"Generic USB Hub", L"USB2.0 Hub", L"USBHUB3", L"USB");
    // A Nucleo: debugger, a small disk and a serial port in one.
    add(20, 11, L"USB\\VID_0483&PID_374B\\066DFF535155878281152127", L"USB Composite Device", L"STM32 STLink", L"usbccgp", L"USB");
    add(21, 20, L"USB\\VID_0483&PID_374B&MI_00\\7&1&0&0000", L"ST-Link Debug", L"", L"WINUSB", L"USBDevice");
    add(22, 20, L"USB\\VID_0483&PID_374B&MI_01\\7&1&0&0001", L"USB Mass Storage Device", L"", L"USBSTOR", L"USB");
    add(23, 22, L"USBSTOR\\DISK&VEN_MBED&PROD_MICROCONTROLLER\\8&1", L"MBED microcontroller USB Device", L"", L"disk", L"DiskDrive");
    add(24, 20, L"USB\\VID_0483&PID_374B&MI_02\\7&1&0&0002", L"STMicroelectronics STLink Virtual COM Port (COM5)", L"", L"usbser", L"Ports", L"COM5");
    // An adapter that is its serial port itself, and one whose port hangs below it.
    add(30, 11, L"USB\\VID_10C4&PID_EA60\\0001", L"Silicon Labs CP210x USB to UART Bridge (COM17)", L"CP2102N USB to UART Bridge Controller", L"silabser", L"Ports", L"COM17");
    add(40, 10, L"USB\\VID_0403&PID_6010\\6&2", L"USB Composite Device", L"Dual RS232", L"usbccgp", L"USB");
    add(41, 40, L"USB\\VID_0403&PID_6010&MI_01\\7&2&0&0001", L"USB Serial Converter B", L"", L"FTDIBUS", L"USB");
    add(42, 41, L"FTDIBUS\\VID_0403+PID_6010+6&2&B\\0000", L"USB Serial Port (COM12)", L"", L"FTSER2K", L"Ports", L"COM12");
    add(43, 40, L"USB\\VID_0403&PID_6010&MI_00\\7&2&0&0000", L"USB Serial Converter A", L"", L"FTDIBUS", L"USB");
    add(44, 43, L"FTDIBUS\\VID_0403+PID_6010+6&2&A\\0000", L"USB Serial Port (COM9)", L"", L"FTSER2K", L"Ports", L"COM9");
    // A receiver for keyboard and mouse, a board whose driver is missing, and a chip on the mainboard without one.
    add(50, 10, L"USB\\VID_046D&PID_C52B\\6&3", L"USB Composite Device", L"USB Receiver", L"usbccgp", L"USB");
    add(51, 50, L"USB\\VID_046D&PID_C52B&MI_00\\7&3&0&0000", L"USB Input Device", L"", L"HidUsb", L"HIDClass");
    add(52, 51, L"HID\\VID_046D&PID_C52B&MI_00\\8&3", L"HID Keyboard Device", L"", L"kbdhid", L"Keyboard");
    add(60, 10, L"USB\\VID_1A86&PID_7523\\6&4", L"", L"USB Serial", L"", L"", L"", 28);
    add(70, 1, L"PCI\\VEN_8086&DEV_A0E8&SUBSYS_0A2B1028\\3&1", L"PCI Data Acquisition and Signal Processing Controller", L"", L"", L"", L"", 28);
    add(80, 1, L"ACPI\\PNP0501\\2", L"Communications Port (COM1)", L"", L"Serial", L"Ports", L"COM1");  // works, not on USB
    return t;
}

}  // namespace

TEST(devices_one_for_each_thing) {
    const auto d = plugged_in(desk());
    CHECK_EQ(d.size(), 6u);
    if (d.size() != 6) return;
    // What does not work first.
    CHECK_EQ(d[0].name, std::wstring(L"PCI Data Acquisition and Signal Processing Controller"));
    CHECK_EQ(d[0].problem, 28ul);
    CHECK(d[0].usb_id.empty());
    CHECK_EQ(d[1].name, std::wstring(L"USB Serial"));
    CHECK_EQ(d[1].usb_id, std::wstring(L"VID_1A86&PID_7523"));
    CHECK_EQ(d[1].trouble_id, std::wstring(L"USB\\VID_1A86&PID_7523\\6&4"));
    // Then the serial ports.
    CHECK_EQ(d[2].name, std::wstring(L"CP2102N USB to UART Bridge Controller"));
    CHECK((d[2].ports == std::vector<std::wstring>{L"COM17"}));
    CHECK(d[2].parts.empty());
    CHECK_EQ(d[3].name, std::wstring(L"Dual RS232"));
    CHECK((d[3].ports == std::vector<std::wstring>{L"COM9", L"COM12"}));
    CHECK_EQ(d[4].name, std::wstring(L"STM32 STLink"));
    CHECK_EQ(d[4].usb_id, std::wstring(L"VID_0483&PID_374B"));
    CHECK((d[4].ports == std::vector<std::wstring>{L"COM5"}));
    CHECK((d[4].parts == std::vector<std::wstring>{L"ST-Link Debug", L"USB Mass Storage Device", L"MBED microcontroller USB Device", L"STMicroelectronics STLink Virtual COM Port (COM5)"}));
    CHECK_EQ(d[5].name, std::wstring(L"USB Receiver"));
    CHECK(d[5].input);
}

TEST(devices_a_part_with_a_problem) {
    // Only the debugger of a board lacks its driver: the board has the problem, and its properties are those of that part.
    auto t = desk();
    for (auto& n : t)
        if (n.node == 21) n.problem = 28, n.name.clear();
    const auto d = plugged_in(t);
    CHECK_EQ(d[1].name, std::wstring(L"STM32 STLink"));
    CHECK_EQ(d[1].problem, 28ul);
    CHECK_EQ(d[1].trouble_id, std::wstring(L"USB\\VID_0483&PID_374B&MI_00\\7&1&0&0000"));
    CHECK(plugged_in({}).empty());
}
