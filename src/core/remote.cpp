#include "core/remote.h"

#include <set>

#include "core/text.h"

namespace kamil {

namespace {

// Same quoting as platform/process.cpp quote_arg (CommandLineToArgvW rules); core has no platform code.
std::wstring quote(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    out += L'"';
    return out;
}

// "192.168.1.50" -> {192,168,1,50}; empty when a part is not a number 0..255 or there are more than 4.
std::vector<std::wstring> octets(std::wstring_view s) {
    std::vector<std::wstring> out;
    if (s.empty()) return {};
    size_t start = 0;
    while (true) {
        const size_t dot = s.find(L'.', start);
        const std::wstring_view part = s.substr(start, dot == std::wstring_view::npos ? std::wstring_view::npos : dot - start);
        if (part.empty() || part.size() > 3) return {};
        int v = 0;
        for (const wchar_t c : part) {
            if (c < L'0' || c > L'9') return {};
            v = v * 10 + (c - L'0');
        }
        if (v > 255) return {};
        out.push_back(std::to_wstring(v));
        if (out.size() > 4) return {};
        if (dot == std::wstring_view::npos) break;
        start = dot + 1;
    }
    return out;
}

std::wstring join(const std::vector<std::wstring>& parts, size_t n) {
    std::wstring out;
    for (size_t i = 0; i < n; ++i) {
        if (i) out += L'.';
        out += parts[i];
    }
    return out;
}

bool is_computer_name(std::wstring_view s) {
    if (s.empty() || s.size() > 253) return false;
    bool letter = false;
    for (const wchar_t c : s) {
        const bool alpha = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
        letter |= alpha;
        if (!alpha && !(c >= L'0' && c <= L'9') && c != L'-' && c != L'.' && c != L'_') return false;
    }
    return letter;
}

}  // namespace

std::wstring normalize_teamviewer_id(std::wstring_view text) {
    const std::wstring_view t = trim(text);
    if (t.find(L'.') != std::wstring_view::npos && !octets(t).empty()) return {};  // "1.650.942.520" is not an address, but "10.0.0.5" is
    std::wstring digits;
    for (const wchar_t c : t) {
        if (c >= L'0' && c <= L'9') digits += c;
        else if (c != L' ' && c != L'-' && c != L'.' && c != 0x00A0) return {};
    }
    return digits.size() >= 8 && digits.size() <= 12 ? digits : std::wstring();
}

std::wstring format_teamviewer_id(std::wstring_view id) {
    std::wstring out;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i > 0 && (id.size() - i) % 3 == 0) out += L' ';
        out += id[i];
    }
    return out;
}

bool is_teamviewer_id(const std::wstring& host) {
    if (host.size() < 8 || host.size() > 12) return false;
    for (const wchar_t c : host)
        if (c < L'0' || c > L'9') return false;
    return true;
}

std::wstring format_remote_host(const std::wstring& host) { return is_teamviewer_id(host) ? format_teamviewer_id(host) : host; }

std::wstring normalize_lan_prefix(std::wstring_view text) {
    std::wstring_view t = trim(text);
    if (const auto slash = t.find(L'/'); slash != std::wstring_view::npos) t = t.substr(0, slash);  // "/24"
    for (const std::wstring_view tail : {std::wstring_view(L".x"), std::wstring_view(L".X"), std::wstring_view(L".*")})
        if (t.size() > tail.size() && t.substr(t.size() - tail.size()) == tail) {
            t.remove_suffix(tail.size());
            break;
        }
    while (!t.empty() && t.back() == L'.') t.remove_suffix(1);
    auto parts = octets(t);
    if (parts.size() == 4 && parts[3] == L"0") parts.pop_back();  // "192.168.1.0": the network address
    if (parts.empty() || parts.size() > 3) return {};
    return join(parts, parts.size()) + L".";
}

std::vector<std::wstring> expand_remote_address(std::wstring_view typed, const std::vector<std::wstring>& lan) {
    const std::wstring_view t = trim(typed);
    if (const std::wstring id = normalize_teamviewer_id(t); !id.empty()) return {id};
    const auto parts = octets(t);
    if (parts.empty()) return {};
    if (parts.size() == 4) return {join(parts, 4)};
    std::vector<std::wstring> out;
    for (const auto& prefix : lan) {
        const auto p = octets(std::wstring_view(prefix).substr(0, prefix.empty() ? 0 : prefix.size() - 1));
        const size_t need = 4 - parts.size();
        if (p.size() < need) continue;
        std::vector<std::wstring> full(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(need));
        full.insert(full.end(), parts.begin(), parts.end());
        const std::wstring address = join(full, 4);
        bool seen = false;
        for (const auto& a : out) seen |= a == address;
        if (!seen) out.push_back(address);
    }
    return out;
}

std::wstring normalize_remote_host(std::wstring_view text, const std::vector<std::wstring>& lan) {
    const std::wstring_view t = trim(text);
    if (const auto a = expand_remote_address(t, lan); !a.empty()) return a.front();
    return is_computer_name(t) ? std::wstring(t) : std::wstring();
}

std::vector<RemoteDevice> parse_remote_devices(const Value::Objects& objects, const std::vector<std::wstring>& lan,
                                               std::vector<std::wstring>* problems) {
    std::vector<RemoteDevice> out;
    std::set<std::wstring> seen;
    auto text = [](const Object& o, const char* field) {
        const Value* v = o.find(field);
        return v && !v->is_null() ? std::wstring(trim(std::wstring_view(widen(v->as_string())))) : std::wstring();
    };
    size_t index = 0;
    for (const auto& obj : objects) {
        ++index;
        RemoteDevice d;
        d.name = text(obj, "name");
        const std::wstring raw = text(obj, "host");
        d.host = normalize_remote_host(raw, lan);
        if (d.host.empty()) {
            if (problems) {
                const std::wstring who = d.name.empty() ? std::to_wstring(index) + L"." : d.name;
                problems->push_back(who + L": '" + raw + L"' is not an IP address, computer name or TeamViewer ID" +
                                    (lan.empty() && !octets(raw).empty() ? L" (set remote.lan to use the last octet)" : L""));
            }
            continue;
        }
        if (!seen.insert(fold(d.host)).second) continue;
        if (d.name.empty()) d.name = format_remote_host(d.host);
        d.via = text(obj, "with") == L"rdp" && !is_teamviewer_id(d.host) ? RemoteVia::Rdp : RemoteVia::TeamViewer;
        d.keyword_folded = fold(text(obj, "keyword"));
        out.push_back(std::move(d));
    }
    return out;
}

std::wstring teamviewer_args(const std::wstring& host, TeamViewerMode mode, const std::wstring& password) {
    std::wstring args = L"-i " + quote(host);
    if (!password.empty()) args += L" --Password " + quote(password);
    if (mode == TeamViewerMode::FileTransfer) args += L" -m fileTransfer";
    return args;
}

std::wstring rdp_args(const std::wstring& host, bool full_screen) {
    std::wstring args = L"/v:" + quote(host);
    if (full_screen) args += L" /f";
    return args;
}

std::wstring teamviewer_credential_name(const std::wstring& host) { return L"Kamil:TeamViewer:" + host; }

}  // namespace kamil
