// Tries src/platform/usb_drives.cpp on a real Windows. The runners have no USB: a virtual disk stands for the stick, and
// its own device for the one that is pulled out. usb_lab.exe [E:]
#include "../../src/platform/usb_drives.cpp"

#include <cstdio>

using namespace kamil;

namespace {

void print(const std::wstring& s) {
    char b[2048];
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), b, sizeof(b), nullptr, nullptr);
    printf("%.*s\n", n, b);
}

UsbDrive disk_of(const std::wstring& volume) {
    UsbDrive d;
    const auto disk = disk_number(File(L"\\\\.\\" + volume, 0));
    const HDEVINFO set = SetupDiGetClassDevsW(&kDiskInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA face{};
    face.cbSize = sizeof(face);
    for (DWORD i = 0; disk && SetupDiEnumDeviceInterfaces(set, nullptr, &kDiskInterface, i, &face); ++i) {
        BYTE buffer[4096] = {};
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer);
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof(dev);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &face, detail, sizeof(buffer), nullptr, &dev)) continue;
        const auto n = disk_number(File(detail->DevicePath, 0));
        print(L"  disk " + (n ? std::to_wstring(*n) : L"?") + L" " + disk_name(set, &dev) + L"  " + device_id(dev.DevInst) + L"  usb: " + usb_device_of(dev.DevInst));
        if (n == disk) d = {device_id(dev.DevInst), disk_name(set, &dev), {volume}, L"", 0, 0};
    }
    SetupDiDestroyDeviceInfoList(set);
    return d;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    ULONGLONG t = GetTickCount64();
    const auto drives = list_usb_drives();
    print(std::to_wstring(drives.size()) + L" usb drives, " + std::to_wstring(GetTickCount64() - t) + L" ms");
    for (const auto& d : drives) print(L"  " + d.name + L" " + d.volumes.front() + L" " + d.id);
    if (argc < 2) return 0;
    const UsbDrive d = disk_of(argv[1]);
    t = GetTickCount64();
    const EjectResult r = eject_usb_drive(d);
    const wchar_t* names[] = {L"done", L"gone", L"in use", L"denied", L"failed"};
    std::wstring who;
    for (const auto& p : r.programs) who += L" [" + p + L"]";
    const bool there = (GetLogicalDrives() & (1u << (argv[1][0] - L'A'))) != 0;
    print(std::wstring(L"eject: ") + names[static_cast<int>(r.status)] + who + L"  " + r.detail + L"  " + std::to_wstring(GetTickCount64() - t) + L" ms, " + argv[1] + (there ? L" is still there" : L" has gone"));
    return 0;
}
