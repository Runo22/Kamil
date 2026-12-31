#include "platform/devices.h"

#include "platform/win.h"

#include <initguid.h>  // the property key below is defined and not only declared

#include <cfgmgr32.h>
#include <devpropdef.h>
#include <setupapi.h>

#include <algorithm>
#include <cwctype>
#include <unordered_map>

#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

namespace {

// DEVPKEY_Device_BusReportedDeviceDesc: the name that is in the device itself
const DEVPROPKEY kReportedName = {{0x540b947e, 0x8b40, 0x45bc, {0xa8, 0xa2, 0x6a, 0x0b, 0x89, 0x4c, 0xbd, 0xa2}}, 4};

struct Node {
    std::wstring id, name, reported, maker, service, cls, port;
    DEVINST parent = 0;
    unsigned long problem = 0;
};

std::wstring text_property(HDEVINFO set, SP_DEVINFO_DATA& dev, DWORD prop) {
    wchar_t buf[512] = {};
    DWORD type = 0;
    if (!SetupDiGetDeviceRegistryPropertyW(set, &dev, prop, &type, reinterpret_cast<BYTE*>(buf), sizeof(buf) - sizeof(wchar_t), nullptr)) return {};
    return type == REG_SZ || type == REG_MULTI_SZ ? std::wstring(buf) : std::wstring();
}

std::wstring upper(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towupper(c));
    return s;
}

// A thing on USB, not one of its functions ("&MI_01") and no hub.
bool is_usb_device(const Node& n) {
    return n.id.starts_with(L"USB\\VID_") && n.id.find(L"&MI_") == std::wstring::npos && !upper(n.service).starts_with(L"USBHUB");
}

std::wstring port_name(HDEVINFO set, SP_DEVINFO_DATA& dev) {
    const HKEY key = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    if (key == INVALID_HANDLE_VALUE) return {};
    wchar_t buf[64] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t);
    const bool ok = RegGetValueW(key, nullptr, L"PortName", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS;
    RegCloseKey(key);
    return ok && std::wstring_view(buf).starts_with(L"COM") ? std::wstring(buf) : std::wstring();
}

}  // namespace

std::vector<Device> list_devices() {
    std::vector<Device> out;
    const HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return out;
    std::unordered_map<DEVINST, Node> nodes;
    std::vector<DEVINST> order;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        Node n;
        wchar_t id[MAX_DEVICE_ID_LEN] = {};
        if (!SetupDiGetDeviceInstanceIdW(set, &dev, id, MAX_DEVICE_ID_LEN, nullptr)) continue;
        n.id = upper(id);
        ULONG status = 0, problem = 0;
        if (CM_Get_DevNode_Status(&status, &problem, dev.DevInst, 0) == CR_SUCCESS && (status & DN_HAS_PROBLEM)) n.problem = problem;
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, dev.DevInst, 0) == CR_SUCCESS) n.parent = parent;
        n.cls = text_property(set, dev, SPDRP_CLASS);
        n.service = text_property(set, dev, SPDRP_SERVICE);
        n.name = text_property(set, dev, SPDRP_FRIENDLYNAME);
        if (n.name.empty()) n.name = text_property(set, dev, SPDRP_DEVICEDESC);
        n.maker = text_property(set, dev, SPDRP_MFG);
        if (n.cls == L"Ports") n.port = port_name(set, dev);
        if (is_usb_device(n) || n.problem) {
            wchar_t name[256] = {};
            DEVPROPTYPE type = 0;
            if (SetupDiGetDevicePropertyW(set, &dev, &kReportedName, &type, reinterpret_cast<BYTE*>(name), sizeof(name) - sizeof(wchar_t), nullptr, 0) && type == DEVPROP_TYPE_STRING)
                n.reported = std::wstring(trim(std::wstring_view(name)));
        }
        order.push_back(dev.DevInst);
        nodes.emplace(dev.DevInst, std::move(n));
    }
    SetupDiDestroyDeviceInfoList(set);

    std::unordered_map<DEVINST, size_t> entry;  // of a USB device
    for (const DEVINST d : order) {
        const Node& n = nodes[d];
        if (!is_usb_device(n)) continue;
        entry[d] = out.size();
        Device& e = out.emplace_back();
        e.id = n.id;
        e.name = !n.reported.empty() ? n.reported : !n.name.empty() ? n.name : std::wstring(loc(L"Unknown USB device", L"Bilinmeyen USB aygıtı"));
        e.maker = n.maker;
        e.usb_id = n.id.substr(4, n.id.find(L'\\', 4) - 4).substr(0, 17);  // "VID_0403&PID_6001"
    }
    for (const DEVINST d : order) {
        const Node& n = nodes[d];
        DEVINST of = d;  // the USB device that this one is a part of
        for (int steps = 0; steps < 32 && of && !entry.contains(of); ++steps) {
            const auto up = nodes.find(of);
            of = up == nodes.end() ? 0 : up->second.parent;
        }
        const auto found = entry.find(of);
        if (found == entry.end()) {
            if (!n.problem) continue;
            Device& e = out.emplace_back();
            e.id = e.trouble_id = n.id;
            e.name = !n.name.empty() ? n.name : !n.reported.empty() ? n.reported : std::wstring(loc(L"Unknown device", L"Bilinmeyen aygıt"));
            e.maker = n.maker;
            e.problem = n.problem;
            continue;
        }
        Device& e = out[found->second];
        if (!n.port.empty()) e.ports.push_back(n.port);
        if (n.cls == L"Keyboard" || n.cls == L"Mouse") e.input = true;
        if (d != of && !n.name.empty() && std::find(e.parts.begin(), e.parts.end(), n.name) == e.parts.end()) e.parts.push_back(n.name);
        if (n.problem && !e.problem) {
            e.problem = n.problem;
            e.trouble_id = n.id;
        }
    }
    auto place = [](const Device& d) { return d.problem ? 0 : !d.ports.empty() ? 1 : d.input ? 3 : 2; };
    std::stable_sort(out.begin(), out.end(), [&](const Device& a, const Device& b) {
        if (place(a) != place(b)) return place(a) < place(b);
        return fold(a.name) < fold(b.name);
    });
    return out;
}

std::wstring device_problem_text(unsigned long problem) {
    switch (problem) {
        case 0: return {};
        case 1: case 28: return loc(L"no driver", L"sürücüsü yok");
        case 10: return loc(L"cannot start", L"başlatılamıyor");
        case 14: return loc(L"needs a restart", L"yeniden başlatma istiyor");
        case 22: return loc(L"switched off", L"devre dışı");
        case 24: case 45: return loc(L"not connected", L"bağlı değil");
        case 31: case 37: case 39: return loc(L"driver does not load", L"sürücüsü yüklenmiyor");
        case 43: return loc(L"reported a fault", L"arıza bildirdi");
        case 48: return loc(L"driver blocked", L"sürücüsü engellendi");
        case 52: return loc(L"driver not signed", L"sürücüsü imzasız");
        default: return loc(L"has a problem", L"sorunlu");
    }
}

}  // namespace kamil
