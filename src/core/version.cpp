#include "core/version.h"

namespace kamil {

std::optional<Version> Version::parse(std::string_view text) {
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
    Version v;
    size_t i = 0;
    for (size_t part = 0; part < v.parts.size(); ++part) {
        if (i >= text.size() || text[i] < '0' || text[i] > '9') return std::nullopt;
        uint32_t n = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
            n = n * 10 + static_cast<uint32_t>(text[i++] - '0');
            if (n > 0xFFFF) return std::nullopt;
        }
        v.parts[part] = static_cast<uint16_t>(n);
        if (i == text.size()) return part >= 1 ? std::optional<Version>(v) : std::nullopt;  // at least "X.Y"
        if (text[i++] != '.') return std::nullopt;
    }
    return std::nullopt;  // a fifth part or a trailing dot
}

Version Version::from_file_version(uint32_t ms, uint32_t ls) {
    Version v;
    v.parts = {static_cast<uint16_t>(ms >> 16), static_cast<uint16_t>(ms & 0xFFFF), static_cast<uint16_t>(ls >> 16),
               static_cast<uint16_t>(ls & 0xFFFF)};
    return v;
}

std::string Version::to_string() const {
    std::string s = std::to_string(parts[0]) + "." + std::to_string(parts[1]) + "." + std::to_string(parts[2]);
    if (parts[3] != 0) s += "." + std::to_string(parts[3]);
    return s;
}

}  // namespace kamil
