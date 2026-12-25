#include "core/settings_writer.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace kamil {

namespace {

bool plain_ok(const std::string& s) {
    if (s.empty()) return false;
    if (s.front() == ' ' || s.back() == ' ' || s.back() == ':') return false;
    if (std::string_view("-?:,[]{}#&*!|>'\"%@`").find(s.front()) != std::string_view::npos) return false;
    if (s.find(": ") != std::string::npos || s.find(" #") != std::string::npos) return false;
    if (s.find_first_of("\t\r\n") != std::string::npos) return false;
    std::string lower;
    for (char c : s) lower += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    for (const char* word : {"true", "false", "yes", "no", "on", "off", "y", "n", "null", "~"})
        if (lower == word) return false;
    // Numbers (and things YAML 1.1 might read as numbers) stay strings only when quoted.
    bool numeric = true;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (!((c >= '0' && c <= '9') || c == '.' || c == '_' || ((c == '+' || c == '-') && i == 0))) numeric = false;
    }
    return !numeric;
}

std::string quoted(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        out += c;
        if (c == '\'') out += '\'';
    }
    return out + "'";
}

size_t indent_of(std::string_view line) {
    size_t n = 0;
    while (n < line.size() && line[n] == ' ') ++n;
    return n;
}

bool blank(std::string_view line) { return indent_of(line) == line.size(); }

bool comment_only(std::string_view line) {
    const size_t i = indent_of(line);
    return i < line.size() && line[i] == '#';
}

// "name:" at the start of `text`, followed by the end, a space or a tab.
bool starts_with_key(std::string_view text, std::string_view name) {
    if (text.size() <= name.size() || text.substr(0, name.size()) != name || text[name.size()] != ':') return false;
    return text.size() == name.size() + 1 || text[name.size() + 1] == ' ' || text[name.size() + 1] == '\t';
}

// Start of the trailing comment of a value ("…  # note"), outside quotes; npos if none.
size_t comment_start(std::string_view rest) {
    char quote = 0;
    for (size_t i = 0; i < rest.size(); ++i) {
        const char c = rest[i];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"') {
            quote = c;
        } else if (c == '#' && (i == 0 || rest[i - 1] == ' ' || rest[i - 1] == '\t')) {
            return i;
        }
    }
    return std::string_view::npos;
}

// The new value of a key: what follows "key:" on its line (" scalar", " []" or nothing) and the
// lines below it ("- item"), which get the key's indent plus the list's own.
struct NewValue {
    std::string inline_part;
    std::vector<std::string> items;
    bool append = false;  // the items go below the ones that are there
};

std::optional<std::string> set_value(std::string_view yaml, std::string_view key, const std::optional<NewValue>& value);

}  // namespace

std::optional<std::string> set_yaml_scalar(std::string_view yaml, std::string_view key, const std::optional<std::string>& scalar) {
    if (!scalar) return set_value(yaml, key, std::nullopt);
    return set_value(yaml, key, NewValue{" " + *scalar, {}});
}

std::optional<std::string> set_yaml_list(std::string_view yaml, std::string_view key, const std::vector<std::string>& items) {
    NewValue v;
    if (items.empty()) v.inline_part = " []";
    for (const auto& item : items) v.items.push_back("- " + yaml_scalar(Kind::String, Value(item)));
    return set_value(yaml, key, v);
}

std::optional<std::string> add_yaml_object(std::string_view yaml, std::string_view key,
                                           const std::vector<std::pair<std::string, Value>>& fields) {
    std::string item = "- {";
    for (const auto& [name, value] : fields) {
        std::string text;
        if (std::holds_alternative<int64_t>(value.data)) text = yaml_scalar(Kind::Int, value);
        // Inside { } these characters end a plain text.
        else if (value.as_string().find_first_of(",[]{}") == std::string::npos) text = yaml_scalar(Kind::String, value);
        else text = quoted(value.as_string());
        item += (item.back() == '{' ? " " : ", ") + name + ": " + text;
    }
    return set_value(yaml, key, NewValue{{}, {item + " }"}, true});
}

std::string yaml_scalar(Kind kind, const Value& value) {
    switch (kind) {
        case Kind::Bool: return std::holds_alternative<bool>(value.data) && value.as_bool() ? "true" : "false";
        case Kind::Int: return std::holds_alternative<int64_t>(value.data) ? std::to_string(value.as_int()) : "0";
        case Kind::Duration: return std::holds_alternative<int64_t>(value.data) ? format_duration(value.as_int()) : "0s";
        case Kind::Float: {
            if (!std::holds_alternative<double>(value.data)) return "0";
            char buf[32];
            std::snprintf(buf, sizeof buf, "%g", value.as_float());
            return buf;
        }
        case Kind::String:
        case Kind::Enum:
        case Kind::Path:
        case Kind::Hotkey:
        case Kind::Color: {
            const std::string s = std::holds_alternative<std::string>(value.data) ? value.as_string() : std::string();
            return plain_ok(s) ? s : quoted(s);
        }
        default: return {};
    }
}

namespace {

std::optional<std::string> set_value(std::string_view yaml, std::string_view key, const std::optional<NewValue>& scalar) {
    const size_t dot = key.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= key.size()) return std::nullopt;
    const std::string_view section = key.substr(0, dot), name = key.substr(dot + 1);

    constexpr std::string_view kBom = "\xEF\xBB\xBF";
    const bool bom = yaml.substr(0, 3) == kBom;
    if (bom) yaml.remove_prefix(3);
    const std::string nl = yaml.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";

    std::vector<std::string> lines;
    for (size_t pos = 0; pos < yaml.size();) {
        size_t end = yaml.find('\n', pos);
        if (end == std::string_view::npos) end = yaml.size();
        std::string_view line = yaml.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        lines.emplace_back(line);
        pos = end + 1;
    }

    // The section's header line, "general:" at column 0.
    size_t header = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        if (!starts_with_key(lines[i], section)) continue;
        const std::string_view rest = std::string_view(lines[i]).substr(section.size() + 1);
        const size_t c = comment_start(rest);
        if (!blank(rest.substr(0, c))) return std::nullopt;  // "general: {…}" or a scalar section
        header = i;
        break;
    }

    if (header == lines.size()) {
        if (!scalar) return std::string(bom ? kBom : "") + std::string(yaml);
        while (!lines.empty() && blank(lines.back())) lines.pop_back();
        lines.push_back(std::string(section) + ":");
        lines.push_back("  " + std::string(name) + ":" + scalar->inline_part);
        for (const auto& item : scalar->items) lines.push_back("    " + item);
    } else {
        // The block: indented lines (and blank or column-0 comment lines between them) up to the
        // next line at column 0.
        size_t end = header + 1, last_child = header;
        size_t child_indent = 0;
        for (; end < lines.size(); ++end) {
            const std::string& l = lines[end];
            if (blank(l)) continue;
            if (l[0] == ' ') {
                last_child = end;
                if (!child_indent && !comment_only(l)) child_indent = indent_of(l);
                continue;
            }
            if (l[0] == '#') continue;
            break;
        }
        if (!child_indent) child_indent = 2;
        const std::string pad(child_indent, ' ');

        size_t k = lines.size();
        for (size_t i = header + 1; i <= last_child && i < lines.size(); ++i)
            if (indent_of(lines[i]) == child_indent && starts_with_key(std::string_view(lines[i]).substr(child_indent), name)) {
                k = i;
                break;
            }

        if (k == lines.size()) {
            if (!scalar) return std::string(bom ? kBom : "") + std::string(yaml);
            std::vector<std::string> add{pad + std::string(name) + ":" + scalar->inline_part};
            for (const auto& item : scalar->items) add.push_back(pad + "  " + item);
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(last_child + 1), add.begin(), add.end());
        } else {
            // Lines that belong to the old value (a block list or map below the key).
            size_t last = k;
            for (size_t j = k + 1; j <= last_child; ++j) {
                if (blank(lines[j]) || comment_only(lines[j])) continue;  // a comment between items: the list goes on
                const size_t in = indent_of(lines[j]);
                // Deeper lines, and "- item" lines at the key's own indent (valid YAML for a list).
                if (in > child_indent || (in == child_indent && lines[j][in] == '-')) last = j;
                else break;
            }
            if (scalar) {
                const std::string head = pad + std::string(name) + ":";
                const std::string_view rest = std::string_view(lines[k]).substr(head.size());
                const size_t c = comment_start(rest);
                std::string comment;
                if (c != std::string_view::npos) {
                    size_t gap = c;
                    while (gap > 0 && (rest[gap - 1] == ' ' || rest[gap - 1] == '\t')) --gap;
                    const std::string_view spaces = rest.substr(gap, c - gap);
                    // After a value it keeps its gap; a key that had none gets two spaces after the new one.
                    std::string_view sep = spaces;
                    if (gap == 0) sep = scalar->inline_part.empty() ? (spaces.empty() ? std::string_view(" ") : spaces) : std::string_view("  ");
                    comment = std::string(sep) + std::string(rest.substr(c));
                }
                // A list keeps the indent its items had ("  - a" or "    - a").
                std::string item_pad = pad + "  ";
                bool has_items = false;
                for (size_t j = k + 1; j <= last && !has_items; ++j) {
                    const size_t in = indent_of(lines[j]);
                    if (in < lines[j].size() && lines[j][in] == '-') {
                        item_pad.assign(in, ' ');
                        has_items = true;
                    }
                }
                if (scalar->append) {
                    std::string_view old = rest.substr(0, c);
                    while (!old.empty() && (old.front() == ' ' || old.front() == '\t')) old.remove_prefix(1);
                    while (!old.empty() && (old.back() == ' ' || old.back() == '\t')) old.remove_suffix(1);
                    if (has_items || (old != "" && old != "[]" && old != "~" && old != "null")) {
                        if (!has_items || !old.empty()) return std::nullopt;  // "[{…}]", or an anchor or a tag before the items
                        std::vector<std::string> add;
                        for (const auto& item : scalar->items) add.push_back(item_pad + item);
                        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(last + 1), add.begin(), add.end());
                        std::string all = bom ? std::string(kBom) : std::string();
                        for (const auto& l : lines) all += l + nl;
                        return all;
                    }
                }
                lines[k] = head + scalar->inline_part + comment;
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(k + 1), lines.begin() + static_cast<std::ptrdiff_t>(last + 1));
                std::vector<std::string> add;
                for (const auto& item : scalar->items) add.push_back(item_pad + item);
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(k + 1), add.begin(), add.end());
            } else {
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(k), lines.begin() + static_cast<std::ptrdiff_t>(last + 1));
                // A section left without keys would read as null: drop its header too.
                bool any_key = false;
                for (size_t i = header + 1; i < lines.size(); ++i) {
                    const std::string& l = lines[i];
                    if (blank(l) || comment_only(l)) continue;
                    any_key = l[0] == ' ';
                    break;
                }
                if (!any_key) lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(header));
            }
        }
    }

    // Every line ends with a newline, also the last one of a file that had none.
    std::string out = bom ? std::string(kBom) : std::string();
    for (const auto& l : lines) out += l + nl;
    return out;
}

}  // namespace

}  // namespace kamil
