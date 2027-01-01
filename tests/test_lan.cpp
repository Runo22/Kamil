#include "core/lan.h"
#include "core/text.h"
#include "test.h"

using namespace kamil;

namespace {

uint32_t ip(const wchar_t* text) { return *parse_ipv4(text); }
MacAddress mac(const wchar_t* text) { return *parse_mac(text); }
std::wstring range(const wchar_t* own, int prefix) {
    const auto r = lan_range({ip(own), prefix});
    return r ? ipv4_text(r->first) + L"-" + ipv4_text(r->last) + (r->part ? L" part" : L"") : L"nobody";
}

}  // namespace

TEST(lan_mac_address) {
    CHECK_EQ(mac_text(mac(L"00:80:e1:12:34:56")), std::wstring(L"00-80-E1-12-34-56"));
    CHECK(!parse_mac(L"00-80-E1-12-34"));
    CHECK(!parse_mac(L"00-80-E1-12-34-5G"));
    CHECK_EQ(maker_of(mac(L"00-80-E1-00-00-00")).name, std::wstring(L"STMicroelectronics"));
    CHECK(maker_of(mac(L"00-08-DC-01-02-03")).board);      // WIZnet
    CHECK(!maker_of(mac(L"00-15-5D-01-02-03")).board);     // Hyper-V
    CHECK_EQ(maker_of(mac(L"00-15-5D-01-02-03")).name, std::wstring(L"Hyper-V"));
    CHECK(maker_of(mac(L"02-00-00-00-00-01")).name.empty());
    CHECK(is_software_mac(mac(L"02-00-00-00-00-01")));
    CHECK(!is_software_mac(mac(L"00-80-E1-00-00-00")));
}

TEST(lan_who_is_asked) {
    CHECK_EQ(range(L"192.168.1.10", 24), std::wstring(L"192.168.1.1-192.168.1.254"));
    CHECK_EQ(range(L"10.0.4.7", 22), std::wstring(L"10.0.4.1-10.0.7.254"));
    CHECK_EQ(range(L"192.168.1.129", 28), std::wstring(L"192.168.1.129-192.168.1.142"));
    CHECK_EQ(range(L"192.168.1.1", 30), std::wstring(L"192.168.1.1-192.168.1.2"));
    // A large one: only around the own address. Its first and last number are addresses like any other there.
    CHECK_EQ(range(L"10.1.5.20", 16), std::wstring(L"10.1.5.0-10.1.5.255 part"));
    CHECK_EQ(range(L"10.1.0.20", 16), std::wstring(L"10.1.0.1-10.1.0.255 part"));
    CHECK_EQ(range(L"169.254.20.30", 16), std::wstring(L"169.254.20.0-169.254.20.255 part"));
    CHECK_EQ(range(L"192.168.1.10", 32), std::wstring(L"nobody"));
    CHECK_EQ(range(L"8.8.8.8", 24), std::wstring(L"nobody"));
    CHECK_EQ(range(L"127.0.0.1", 24), std::wstring(L"nobody"));
    CHECK_EQ(network_text({ip(L"192.168.1.10"), 24}), std::wstring(L"192.168.1.0/24"));
}

TEST(lan_who_is_new) {
    LanMemory m;
    const std::wstring net = L"192.168.1.0/24";
    const LanDevice pc{ip(L"192.168.1.20"), mac(L"A4-BB-6D-00-00-01")}, board{ip(L"192.168.1.57"), mac(L"00-80-E1-00-00-01")};
    CHECK(!m.saw(pc, net, 1000));  // the first look: nobody knows who was there before
    m.looked_through(net);
    CHECK(!m.saw(pc, net, 2000));
    CHECK(m.saw(board, net, 2000));
    CHECK_EQ(m.find(board.mac)->first, int64_t{2000});
    CHECK_EQ(m.find(pc.mac)->first, int64_t{0});
    CHECK(!m.saw({ip(L"192.168.1.58"), board.mac}, net, 2100));  // the same board with another address
    CHECK_EQ(ipv4_text(m.find(board.mac)->ip), std::wstring(L"192.168.1.58"));
    CHECK(!m.saw({ip(L"10.0.0.5"), mac(L"00-80-E1-00-00-02")}, L"10.0.0.0/24", 2200));  // in a network not looked at yet
    CHECK(!m.saw({ip(L"192.168.1.99"), mac(L"00-00-00-00-00-00")}, net, 2300));         // no card at all
    CHECK_EQ(m.entries().size(), 3u);
}

TEST(lan_memory_file) {
    LanMemory m;
    const std::wstring net = L"192.168.1.0/24";
    m.saw({ip(L"192.168.1.20"), mac(L"A4-BB-6D-00-00-01")}, net, 1000);
    m.looked_through(net);
    m.saw({ip(L"192.168.1.57"), mac(L"00-80-E1-00-00-01")}, net, 2000);
    m.name(mac(L"00-80-E1-00-00-01"), L"Motor kartı");
    LanMemory again;
    for (const std::string& line : m.lines()) again.read(line);
    CHECK(again.entries() == m.entries());
    CHECK(again.lines() == m.lines());
    CHECK(again.saw({ip(L"192.168.1.60"), mac(L"00-80-E1-00-00-03")}, net, 3000));  // the network is known
    again.read("nonsense");
    again.read("00-80-E1-00-00-09\tno address\t0\t0\t");
    CHECK_EQ(again.entries().size(), 3u);
    // Of many only the last ones are kept, and those with a name.
    for (uint32_t i = 0; i < 400; ++i) again.saw({ip(L"10.0.0.0") + i, {0, 1, 2, 3, static_cast<uint8_t>(i >> 8), static_cast<uint8_t>(i)}}, net, 4000 + i);
    CHECK_EQ(again.entries().size(), 200u);
    CHECK(again.find(mac(L"00-80-E1-00-00-01")) != nullptr);
    CHECK(again.find(mac(L"A4-BB-6D-00-00-01")) == nullptr);
}

TEST(lan_order) {
    auto row = [](const wchar_t* address, const wchar_t* card) {
        LanRow r;
        r.device = {ip(address), mac(card)};
        r.maker = maker_of(r.device.mac);
        return r;
    };
    std::vector<LanRow> rows{row(L"192.168.1.1", L"E8-94-F6-00-00-01"), row(L"192.168.1.20", L"A4-BB-6D-00-00-01"), row(L"192.168.1.100", L"00-80-E1-00-00-01"), row(L"192.168.1.9", L"02-00-00-00-00-01"),
                             row(L"192.168.1.30", L"00-0C-29-00-00-01"), row(L"192.168.1.40", L"00-08-DC-00-00-01"), row(L"192.168.1.50", L"A4-BB-6D-00-00-02")};
    rows[0].gateway = true;
    rows[4].name = L"Test";
    rows[5].arrived = 100;
    rows[6].arrived = 200;
    order_lan(rows);
    std::string text;
    for (const LanRow& r : rows) text += std::to_string(r.device.ip & 255) + " ";
    CHECK_EQ(text, std::string("50 40 30 9 100 20 1 "));
    rows[0].gone = true;  // it has left again: where it would be without having come
    order_lan(rows);
    CHECK_EQ(rows.front().device.ip & 255, 40u);
}
