#include "core/teamviewer.h"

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

}  // namespace

std::wstring normalize_teamviewer_id(std::wstring_view text) {
    std::wstring digits;
    for (const wchar_t c : trim(text)) {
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

std::vector<TeamViewerDevice> parse_teamviewer(const Value::Objects& objects, std::vector<std::wstring>* problems) {
    std::vector<TeamViewerDevice> out;
    std::set<std::wstring> seen;
    auto text = [](const Object& o, const char* field) {
        const Value* v = o.find(field);
        return v && !v->is_null() ? std::wstring(trim(std::wstring_view(widen(v->as_string())))) : std::wstring();
    };
    size_t index = 0;
    for (const auto& obj : objects) {
        ++index;
        TeamViewerDevice d;
        d.name = text(obj, "name");
        const std::wstring raw_id = text(obj, "id");
        d.id = normalize_teamviewer_id(raw_id);
        if (d.id.empty()) {
            if (problems) {
                const std::wstring who = d.name.empty() ? std::to_wstring(index) + L"." : d.name;
                problems->push_back(who + L": '" + raw_id + L"' is not a TeamViewer ID (8-12 digits)");
            }
            continue;
        }
        if (!seen.insert(d.id).second) continue;
        if (d.name.empty()) d.name = format_teamviewer_id(d.id);
        d.keyword_folded = fold(text(obj, "keyword"));
        out.push_back(std::move(d));
    }
    return out;
}

std::wstring teamviewer_args(const std::wstring& id, TeamViewerMode mode, const std::wstring& password) {
    std::wstring args = L"-i " + id;
    if (!password.empty()) args += L" --Password " + quote(password);
    if (mode == TeamViewerMode::FileTransfer) args += L" -m fileTransfer";
    return args;
}

std::wstring teamviewer_credential_name(const std::wstring& id) { return L"Kamil:TeamViewer:" + id; }

}  // namespace kamil
