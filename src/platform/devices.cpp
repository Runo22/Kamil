#include "platform/devices.h"

#include "platform/win.h"

#include <initguid.h>  // the property key below is defined and not only declared

#include <cfgmgr32.h>
#include <devpropdef.h>
#include <setupapi.h>

#include <cwctype>

#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

namespace {

// DEVPKEY_Device_BusReportedDeviceDesc: the name that is in the device itself
const DEVPROPKEY kReportedName = {{0x540b947e, 0x8b40, 0x45bc, {0xa8, 0xa2, 0x6a, 0x0b, 0x89, 0x4c, 0xbd, 0xa2}}, 4};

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
    const HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return {};
    std::vector<DeviceNode> nodes;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        DeviceNode n;
        wchar_t id[MAX_DEVICE_ID_LEN] = {};
        if (!SetupDiGetDeviceInstanceIdW(set, &dev, id, MAX_DEVICE_ID_LEN, nullptr)) continue;
        n.node = dev.DevInst;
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
        if (n.id.starts_with(L"USB\\") || n.problem) {
            wchar_t name[256] = {};
            DEVPROPTYPE type = 0;
            if (SetupDiGetDevicePropertyW(set, &dev, &kReportedName, &type, reinterpret_cast<BYTE*>(name), sizeof(name) - sizeof(wchar_t), nullptr, 0) && type == DEVPROP_TYPE_STRING)
                n.reported = std::wstring(trim(std::wstring_view(name)));
        }
        nodes.push_back(std::move(n));
    }
    SetupDiDestroyDeviceInfoList(set);
    std::vector<Device> out = plugged_in(nodes);
    for (Device& d : out)
        if (d.name.empty()) d.name = loc(L"Unknown device", L"Bilinmeyen aygıt");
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
