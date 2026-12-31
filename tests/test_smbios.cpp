#include "core/smbios.h"
#include "test.h"

#include <vector>

using namespace kamil;

namespace {

void add(std::vector<uint8_t>& t, uint8_t type, std::vector<uint8_t> fields, const std::vector<std::string>& texts) {
    t.push_back(type);
    t.push_back(static_cast<uint8_t>(4 + fields.size()));
    t.push_back(0);
    t.push_back(0);
    t.insert(t.end(), fields.begin(), fields.end());
    for (const auto& s : texts) {
        t.insert(t.end(), s.begin(), s.end());
        t.push_back(0);
    }
    if (texts.empty()) t.push_back(0);
    t.push_back(0);
}

}  // namespace

TEST(smbios_system) {
    std::vector<uint8_t> t;
    add(t, 0, {1, 2}, {"Dell Inc.", "1.32.1"});
    add(t, 2, {}, {});
    add(t, 1, {1, 2, 0, 3, 9, 9}, {"Dell Inc.", "Latitude 5420 ", "7ABC123"});
    add(t, 127, {}, {});
    SystemProduct p = read_smbios_system(t);
    CHECK_EQ(p.maker, std::string("Dell Inc."));
    CHECK_EQ(p.model, std::string("Latitude 5420"));
    CHECK_EQ(p.serial, std::string("7ABC123"));

    t.clear();
    add(t, 1, {1, 2, 0, 3}, {"To Be Filled By O.E.M.", "X570 GAMING", "Default string"});
    p = read_smbios_system(t);
    CHECK(p.maker.empty());
    CHECK_EQ(p.model, std::string("X570 GAMING"));
    CHECK(p.serial.empty());
    // Cut off, or not such a table at all: nothing, and no reading behind the end.
    for (size_t n = 0; n < t.size(); ++n) read_smbios_system(std::span(t).first(n));
    CHECK(read_smbios_system({}).model.empty());
    const std::vector<uint8_t> noise(300, 0x41);
    CHECK(read_smbios_system(noise).model.empty());
}
