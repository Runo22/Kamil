#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kamil {

// Kamil's version: major.minor.patch from the git tag, build = commits since the tag
// (cmake/version.cmake). Also the layout of a Windows VERSIONINFO file version.
struct Version {
    std::array<uint16_t, 4> parts{};

    // "2.0.0", "2.0.0.3", "v2.0.0": missing parts are 0. Anything else is nullopt.
    static std::optional<Version> parse(std::string_view text);
    // VS_FIXEDFILEINFO::dwFileVersionMS / dwFileVersionLS.
    static Version from_file_version(uint32_t ms, uint32_t ls);

    // "2.0.0" when build is 0, otherwise "2.0.0.3".
    std::string to_string() const;

    auto operator<=>(const Version&) const = default;
};

}  // namespace kamil
