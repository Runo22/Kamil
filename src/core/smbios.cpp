#include "core/smbios.h"

#include <vector>

#include "core/text.h"

namespace kamil {

SystemProduct read_smbios_system(std::span<const uint8_t> t) {
    // Each structure: type, length, handle (2), fields up to `length`; then its texts, each ended by 0, and one more 0.
    for (size_t at = 0; at + 4 <= t.size();) {
        const uint8_t type = t[at], length = t[at + 1];
        if (length < 4 || at + length > t.size()) break;
        std::vector<std::string> texts;
        size_t p = at + length;
        while (p < t.size() && t[p]) {
            std::string s;
            for (; p < t.size() && t[p]; ++p) s += static_cast<char>(t[p]);
            texts.push_back(std::move(s));
            ++p;
        }
        if (texts.empty()) ++p;  // without texts there are two zeros
        if (type == 1) {
            auto text = [&](size_t field) -> std::string {
                if (field >= length) return {};
                const uint8_t n = t[at + field];
                if (!n || n > texts.size()) return {};
                const std::string s(trim(std::string_view(texts[n - 1])));
                const std::string low = to_lower_ascii(s);
                for (const char* none : {"to be filled by o.e.m.", "system manufacturer", "system product name", "system serial number", "default string", "none", "not specified", "0", "o.e.m."})
                    if (low == none) return {};
                return s;
            };
            return {text(4), text(5), text(7)};
        }
        if (type == 127) break;  // the end
        at = p + 1;
    }
    return {};
}

}  // namespace kamil
