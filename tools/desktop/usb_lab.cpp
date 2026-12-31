// Tries src/platform/usb_drives.cpp on a real Windows. GitHub's computers have no USB, but some of them have a temporary
// disk that can be pulled out as well: it stands for the stick. usb_lab.exe [eject D:]
#define KAMIL_USB_DEVICE L"PCI\\VEN_1414&DEV_B111"
#include "../../src/platform/usb_drives.cpp"

#include <cstdio>

using namespace kamil;

namespace {

void print(const std::wstring& s) {
    char b[4096];
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), b, sizeof(b), nullptr, nullptr);
    printf("%.*s\n", n, b);
    fflush(stdout);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    ULONGLONG t = GetTickCount64();
    const auto drives = list_usb_drives();
    print(std::to_wstring(drives.size()) + L" drives, " + std::to_wstring(GetTickCount64() - t) + L" ms");
    for (const auto& d : drives) {
        std::wstring s = L"  " + d.name + L" (";
        for (const auto& v : d.volumes) s += v;
        print(s + L") \"" + d.label + L"\" " + std::to_wstring(d.size >> 30) + L" GB, " + std::to_wstring(d.free >> 30) + L" GB free, " + d.id);
        if (argc < 3 || d.volumes.front() != argv[2]) continue;
        t = GetTickCount64();
        const EjectResult r = eject_usb_drive(d);
        const wchar_t* names[] = {L"done", L"gone", L"in use", L"denied", L"failed"};
        std::wstring by;
        for (const auto& p : r.programs) by += L" [" + p + L"]";
        print(std::wstring(L"  eject: ") + names[static_cast<int>(r.status)] + by + L"  " + r.detail + L"  " + std::to_wstring(GetTickCount64() - t) + L" ms");
    }
    return 0;
}
