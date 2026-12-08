#include "core/version.h"
#include "test.h"

using namespace kamil;

namespace {

std::string parsed(std::string_view s) {
    const auto v = Version::parse(s);
    return v ? v->to_string() : "(none)";
}

}  // namespace

TEST(version_parse) {
    CHECK_EQ(parsed("2.0.0"), std::string("2.0.0"));
    CHECK_EQ(parsed("2.0.0.0"), std::string("2.0.0"));
    CHECK_EQ(parsed("2.0.0.3"), std::string("2.0.0.3"));
    CHECK_EQ(parsed("v1.3.0"), std::string("1.3.0"));
    CHECK_EQ(parsed("1.2"), std::string("1.2.0"));
    CHECK_EQ(parsed("2"), std::string("(none)"));
    CHECK_EQ(parsed(""), std::string("(none)"));
    CHECK_EQ(parsed("2.0."), std::string("(none)"));
    CHECK_EQ(parsed("2.0.0.0.1"), std::string("(none)"));
    CHECK_EQ(parsed("2.x"), std::string("(none)"));
    CHECK_EQ(parsed("70000.0"), std::string("(none)"));
}

TEST(version_order) {
    const auto v = [](std::string_view s) { return *Version::parse(s); };
    CHECK(v("2.0.0") < v("2.0.0.1"));
    CHECK(v("2.0.0.9") < v("2.0.0.10"));
    CHECK(v("1.3.0.23") < v("2.0.0"));
    CHECK(v("2.0.1") > v("2.0.0.40"));
    CHECK(v("2.0.0.0") == v("2.0.0"));
}

TEST(version_file_version) {
    // FILEVERSION 2,0,1,3 -> dwFileVersionMS 0x00020000, dwFileVersionLS 0x00010003
    CHECK_EQ(Version::from_file_version(0x00020000, 0x00010003).to_string(), std::string("2.0.1.3"));
}
