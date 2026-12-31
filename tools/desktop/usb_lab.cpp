// Tries src/platform/usb_drives.cpp on a real Windows. The runners have no USB, but a temporary disk that can be pulled
// out as well: usb_lab.exe [list | chain D: | who D: | eject D:]
#include "../../src/platform/usb_drives.cpp"

#include <cstdio>
#include <memory>

using namespace kamil;

namespace {

void print(const std::wstring& s) {
    char b[4096];
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), b, sizeof(b), nullptr, nullptr);
    printf("%.*s\n", n, b);
    fflush(stdout);
}

DWORD capabilities(DEVINST dev) {
    DWORD c = 0;
    ULONG size = sizeof(c);
    CM_Get_DevNode_Registry_PropertyW(dev, CM_DRP_CAPABILITIES, nullptr, &c, &size, 0);
    return c;
}

// The device that would be pulled out: the nearest one above the disk that says it can be.
UsbDrive disk_of(const std::wstring& volume, bool talk) {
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
        if (!SetupDiGetDeviceInterfaceDetailW(set, &face, detail, sizeof(buffer), nullptr, &dev) || disk_number(File(detail->DevicePath, 0)) != disk) continue;
        if (talk) print(volume + L" is on disk " + std::to_wstring(*disk) + L", " + disk_name(set, &dev));
        for (DEVINST at = dev.DevInst; ; ) {
            const DWORD c = capabilities(at);
            wchar_t hex[16];
            swprintf(hex, 16, L"%03lx", c);
            if (talk) print(std::wstring(L"  ") + hex + (c & CM_DEVCAP_REMOVABLE ? L" removable " : L"           ") + (c & CM_DEVCAP_EJECTSUPPORTED ? L"eject " : L"      ") + device_id(at));
            if (d.id.empty() && (c & (CM_DEVCAP_REMOVABLE | CM_DEVCAP_EJECTSUPPORTED))) d = {device_id(at), disk_name(set, &dev), {volume}, L"", 0, 0};
            DEVINST up = 0;
            if (CM_Get_Parent(&up, at, 0) != CR_SUCCESS) break;
            at = up;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return d;
}

void who(const std::wstring& volume) {
    struct Way {
        std::wstring path;
        DWORD access;
        const wchar_t* name;
    };
    const Way ways[] = {{L"\\\\.\\" + volume, FILE_READ_ATTRIBUTES, L"volume, attributes"}, {L"\\\\.\\" + volume, GENERIC_READ, L"volume, read"},
                        {volume + L"\\", FILE_READ_ATTRIBUTES, L"root folder, attributes"}, {volume + L"\\", FILE_LIST_DIRECTORY, L"root folder, list"}};
    struct Ids {
        ULONG count;
        ULONG_PTR ids[1023];
    };
    using Query = NTSTATUS(NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);
    const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile")));
    for (const Way& w : ways) {
        const File f(w.path, w.access);
        const DWORD error = f ? 0 : GetLastError();
        auto ids = std::make_unique<Ids>();
        IO_STATUS_BLOCK io{};
        const NTSTATUS status = f ? query(f.get(), &io, ids.get(), sizeof(Ids), 47) : 0;
        std::wstring s = std::wstring(L"  ") + w.name + L": open error " + std::to_wstring(error) + L", status " + std::to_wstring(status) + L", " + std::to_wstring(ids->count) + L" processes";
        for (ULONG i = 0; i < std::min<ULONG>(ids->count, 14); ++i) {
            const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(ids->ids[i]));
            wchar_t file[MAX_PATH] = {};
            DWORD n = MAX_PATH;
            if (p && QueryFullProcessImageNameW(p, 0, file, &n)) s += L" [" + program_name(file) + L"]";
            else s += L" [" + std::to_wstring(ids->ids[i]) + L"]";
            if (p) CloseHandle(p);
        }
        print(s);
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring what = argc > 1 ? argv[1] : L"list", volume = argc > 2 ? argv[2] : L"C:";
    if (what == L"list") {
        const ULONGLONG t = GetTickCount64();
        const auto drives = list_usb_drives();
        print(std::to_wstring(drives.size()) + L" usb drives, " + std::to_wstring(GetTickCount64() - t) + L" ms");
        for (const auto& d : drives) print(L"  " + d.name + L" " + d.volumes.front() + L" " + d.id);
    } else if (what == L"chain") {
        print(L"  pulled out: " + disk_of(volume, true).id);
    } else if (what == L"who") {
        who(volume);
    } else if (what == L"eject") {
        const UsbDrive d = disk_of(volume, false);
        if (d.id.empty()) {
            print(L"nothing that can be removed");
            return 1;
        }
        const ULONGLONG t = GetTickCount64();
        const EjectResult r = eject_usb_drive(d);
        const wchar_t* names[] = {L"done", L"gone", L"in use", L"denied", L"failed"};
        std::wstring by;
        for (const auto& p : r.programs) by += L" [" + p + L"]";
        const std::wstring took = std::to_wstring(GetTickCount64() - t);
        Sleep(500);
        const bool there = (GetLogicalDrives() & (1u << (volume[0] - L'A'))) != 0;
        print(std::wstring(L"eject ") + d.id + L": " + names[static_cast<int>(r.status)] + by + L"  " + r.detail + L"  " + took + L" ms, " + volume + (there ? L" is still there" : L" has gone"));
    }
    return 0;
}
