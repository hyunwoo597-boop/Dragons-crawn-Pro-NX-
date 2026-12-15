// Host tests for the gift list display layer (DisplayRow / BlockReason /
// Inventory::startPage). Build:
//   g++ -std=c++20 -I../gift-source/DQP-NX_15.1_gift_test_source/src \
//       gift_display_tests.cpp -o /tmp/gift_display_tests
#include "gift_items.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <string>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

// A minimal record Inspect() accepts as Unworn: id 187, bit29 only,
// durability 100/200, p77=1, p82=255, grade byte 0, no options.
static std::array<uint8_t, 84> good_record() {
    std::array<uint8_t, 84> p{};
    for (int i = 0; i < 8; ++i) { p[8*i] = 0xff; p[8*i+1] = 0xff; }
    auto put32 = [&](int off, uint32_t v) {
        p[off] = v; p[off+1] = v >> 8; p[off+2] = v >> 16; p[off+3] = v >> 24;
    };
    put32(64, 0x20000000u | 187u);
    put32(68, 100); put32(72, 200);
    p[77] = 1; p[78] = 9; p[82] = 255; p[83] = 0;
    return p;
}
static uint32_t get32(const std::array<uint8_t,84>& p, int off) {
    return dcgift::load32(p.data() + off);
}
static void set32(std::array<uint8_t,84>& p, int off, uint32_t v) {
    p[off] = v; p[off+1] = v >> 8; p[off+2] = v >> 16; p[off+3] = v >> 24;
}
static std::string reason(std::array<uint8_t,84> p) {
    auto row = dcgift::DisplayRow(p.data());
    CHECK(row.kind == dcgift::Kind::Unknown);
    return dcgift::BlockReason(row);
}

int main() {
    using namespace dcgift;
    // Baseline: accepted as Unworn, display row keeps it.
    {
        auto p = good_record();
        auto row = DisplayRow(p.data());
        CHECK(row.kind == Kind::Unworn);
        CHECK(row.level == 10);
        CHECK(!row.name.empty());
    }
    // Just-unequipped weapon hypotheses, one field at a time.
    { auto p = good_record(); set32(p, 64, get32(p,64) | 0x80000000u);
      // Bit31 = starter gear: hard-blocked, not a signature criterion.
      CHECK(DisplayRow(p.data()).kind == Kind::Unknown);
      CHECK(reason(p) == "생성초기장비");
      CHECK(!AbnormalItem(p.data()));
      dcp::gift::Bag bag{0, 0, 0, "t", {}, {}, 0, 99};
      bag.rows[0] = DisplayRow(p.data());
      bag.pockets.verified_capacity = 10;
      CHECK(!dcp::gift::can_offer_trade(bag, 0, true)); }
    { auto p = good_record(); set32(p, 64, get32(p,64) & ~0x20000000u);
      CHECK(reason(p) == "상태 확인 F29"); }
    { auto p = good_record(); p[82] = 0;
      CHECK(reason(p) == "상태 확인 S82"); }
    { auto p = good_record(); set32(p, 68, 0);
      CHECK(reason(p) == "내구도 확인"); }
    { auto p = good_record(); p[79] = 6;
      CHECK(reason(p) == "장비 정보 확인"); }
    { auto p = good_record(); set32(p, 64, get32(p,64) | (9u << 25));
      CHECK(reason(p) == "옵션 개수 확인"); }
    { auto p = good_record(); p[0] = 0x34; p[1] = 0x12;  // unused slot residue
      CHECK(reason(p) == "미사용 옵션 칸 확인"); }
    { auto p = good_record();
      set32(p, 64, get32(p,64) | (1u << 25));
      p[0] = 0xfe; p[1] = 0xff;  // option id 0xfffe, beyond known table
      CHECK(reason(p) == "알 수 없는 옵션"); }
    // Unknown rows still show name and level, never become offerable.
    {
        auto p = good_record(); set32(p, 64, get32(p,64) & ~0x20000000u);
        auto row = DisplayRow(p.data());
        CHECK(row.kind == Kind::Unknown);
        CHECK(!row.name.empty() && row.level == 10);
        dcp::gift::Bag bag{0, 0, 0, "t", {}, {}, 0, 99};
        bag.rows[0] = row;
        bag.pockets.verified_capacity = 10;
        CHECK(!dcp::gift::can_offer(bag, 0));
    }
    // Abnormal criteria (trade14): strength >200 / negative /
    // non-integer, duplicate option ID, green+purple >2,
    // yellow+green+purple >3. Strength 150/200 is legit (bonus).
    {
        auto with_options = [](std::initializer_list<std::pair<unsigned,float>> opts,
                               unsigned level = 99) {
            auto p = good_record();
            p[78] = level - 1;
            set32(p, 64, get32(p,64) | (unsigned(opts.size()) << 25));
            unsigned i = 0;
            for (auto [id, v] : opts) {
                p[8*i] = id; p[8*i+1] = id >> 8;
                uint32_t bits; std::memcpy(&bits, &v, 4); set32(p, 8*i+4, bits);
                ++i;
            }
            return p;
        };
        auto with_strength = [&](float v) { return with_options({{0x21, v}}); };
        CHECK(!AbnormalItem(with_strength(0.f).data()));
        CHECK(!AbnormalItem(with_strength(100.f).data()));
        CHECK(!AbnormalItem(with_strength(150.f).data()));
        CHECK(!AbnormalItem(with_strength(200.f).data()));
        CHECK(AbnormalItem(with_strength(201.f).data()));
        CHECK(AbnormalItem(with_strength(100.5f).data())); // non-integer
        CHECK(AbnormalItem(with_strength(-1.f).data()));
        CHECK(std::string(AbnormalReason(with_strength(201.f).data())) == "강도 초과");
        CHECK(DisplayRow(with_strength(200.f).data()).kind == Kind::Unworn);
        // Duplicate option ID.
        CHECK(AbnormalItem(with_options({{0x21,50.f},{0x21,60.f}}).data()));
        CHECK(std::string(AbnormalReason(
            with_options({{0x21,50.f},{0x21,60.f}}).data())) == "옵션 중복");
        CHECK(!AbnormalItem(with_options({{0x21,50.f},{0x22,60.f}}).data()));
        // Colors: yellow 117-120, green 533-535, purple 645-647.
        CHECK(!AbnormalItem(with_options({{533,50.f},{645,50.f}}).data())); // gp=2
        CHECK(AbnormalItem(with_options({{533,50.f},{534,50.f},{645,50.f}}).data())); // gp=3
        CHECK(!AbnormalItem(with_options({{117,50.f},{118,50.f},{119,50.f}}).data())); // colored=3
        CHECK(AbnormalItem(with_options({{117,50.f},{118,50.f},{119,50.f},{120,50.f}}).data())); // colored=4
        CHECK(!AbnormalItem(with_options({{117,50.f},{533,50.f},{645,50.f}}).data())); // 1y+gp2=3
        CHECK(AbnormalItem(with_options({{117,50.f},{118,50.f},{533,50.f},{645,50.f}}).data())); // 2y+gp2=4
        CHECK(std::string(AbnormalReason(
            with_options({{533,50.f},{534,50.f},{645,50.f}}).data())) == "색상 옵션 개수");
        // White options unlimited.
        CHECK(!AbnormalItem(with_options({{0,50.f},{1,50.f},{2,50.f},{3,50.f},{4,50.f}}).data()));
        // Colored-option level gates (trade16): green/purple and
        // elite yellow (583) are Lv99-only; normal yellow (117) Lv30+.
        CHECK(!AbnormalItem(with_options({{645,50.f}}, 99).data())); // purple
        CHECK(AbnormalItem(with_options({{645,50.f}}, 98).data()));
        CHECK(!AbnormalItem(with_options({{533,50.f}}, 99).data())); // green
        CHECK(AbnormalItem(with_options({{533,50.f}}, 98).data()));
        CHECK(!AbnormalItem(with_options({{583,50.f}}, 99).data())); // elite yellow
        CHECK(AbnormalItem(with_options({{583,50.f}}, 98).data()));
        CHECK(!AbnormalItem(with_options({{117,50.f}}, 30).data())); // normal yellow
        CHECK(AbnormalItem(with_options({{117,50.f}}, 29).data()));
        CHECK(!AbnormalItem(with_options({{0,50.f}}, 1).data()));    // white any level
        CHECK(std::string(AbnormalReason(
            with_options({{645,50.f}}, 98).data())) == "색상 옵션 레벨");
        CHECK(std::string(AbnormalReason(
            with_options({{117,50.f}}, 29).data())) == "색상 옵션 레벨");
    }
    // Abnormal caps (trade15): attack/defense/option-count game caps.
    // good_record: weapon id 187, Lv10, S grade.
    {
        auto weapon = [](unsigned level, unsigned grade, unsigned mn, unsigned mx) {
            auto p = good_record();
            p[78] = level - 1; p[83] = grade; p[80] = mn; p[81] = mx;
            return p;
        };
        CHECK(!AbnormalItem(weapon(99,0,255,255).data())); // S 255/255 legit
        CHECK(AbnormalItem(weapon(99,1,255,255).data()));  // A 255/255 no
        CHECK(!AbnormalItem(weapon(99,1,242,255).data())); // A min cap 242
        CHECK(AbnormalItem(weapon(99,1,243,255).data()));
        CHECK(std::string(AbnormalReason(weapon(99,1,243,255).data())) == "공격 상한");
        CHECK(!AbnormalItem(weapon(50,0,156,156).data())); // Lv50 cap 156
        CHECK(AbnormalItem(weapon(50,0,157,157).data()));
        CHECK(AbnormalItem(weapon(99,0,200,199).data()));  // min > max
        CHECK(AbnormalItem(weapon(100,0,1,5).data()));     // level > 99
        auto defense = [](unsigned level, unsigned def, unsigned p81) {
            auto p = good_record();
            set32(p, 64, 0x20000000u | 349u); // first defense id
            p[78] = level - 1; p[80] = def; p[81] = p81;
            return p;
        };
        CHECK(!AbnormalItem(defense(99,75,5).data()));
        CHECK(AbnormalItem(defense(99,76,5).data()));
        CHECK(AbnormalItem(defense(99,75,6).data())); // p[81] must stay 5
        CHECK(std::string(AbnormalReason(defense(99,76,5).data())) == "방어 상한");
        CHECK(!AbnormalItem(defense(10,14,5).data())); // Lv10 cap 14
        CHECK(AbnormalItem(defense(10,15,5).data()));
        // Option count per grade: S8/A7/B6/C5/D4/E4.
        auto with_count = [](unsigned grade, unsigned n) {
            auto p = good_record(); p[83] = grade;
            set32(p, 64, get32(p,64) | (n << 25));
            for (unsigned i = 0; i < n; ++i) {
                p[8*i] = i; p[8*i+1] = 0;
                float v = 50.f; uint32_t bits; std::memcpy(&bits, &v, 4);
                set32(p, 8*i+4, bits);
            }
            return p;
        };
        const unsigned caps[6] = {8,7,6,5,4,4};
        for (unsigned g = 0; g < 6; ++g) {
            CHECK(!AbnormalItem(with_count(g, caps[g]).data()));
            if (caps[g] < 8) {
                CHECK(AbnormalItem(with_count(g, caps[g]+1).data()));
                CHECK(std::string(AbnormalReason(
                    with_count(g, caps[g]+1).data())) == "옵션 개수");
            }
        }
    }
    // Out-of-range id stays nameless.
    {
        auto p = good_record(); set32(p, 64, 0x20000000u | 100u);
        auto row = DisplayRow(p.data());
        CHECK(row.kind == Kind::Unknown && row.name.empty());
        CHECK(std::string(BlockReason(row)) == "형식 확인 필요");
    }
    // startPage picks the active DATA, not DATA 1.
    {
        dcp::gift::Inventory inv;
        inv.loaded = true; inv.active = 2;
        for (int d = 0; d < 3; ++d) {
            dcp::gift::Bag bag{d, 0, 0, "bag", {}, {}, 0, 1};
            inv.bags.push_back(bag);
        }
        for (int d = 0; d < 3; ++d) {
            dcp::gift::Bag wh{d, 16, 0, "wh", {}, {}, 6, 0};
            inv.bags.push_back(wh);
        }
        CHECK(inv.startPage(false) == 2);
        CHECK(inv.startPage(true) == 5);
        inv.active = -1;
        CHECK(inv.startPage(true) == -1);
    }
    // Option text: id 0x21 attack damage +5..20%, strength 100 -> +20.
    {
        auto p = good_record();
        set32(p, 64, get32(p,64) | (1u << 25));
        p[0] = 0x21; p[1] = 0;
        float v = 100.f; uint32_t bits; std::memcpy(&bits, &v, 4);
        set32(p, 4, bits);
        auto lines = dcgift::OptionLines(p.data());
        CHECK(lines.size() == 1);
        CHECK(lines[0].text.find("20") != std::string::npos);
        CHECK(lines[0].color == 0);
        v = 0.f; std::memcpy(&bits, &v, 4); set32(p, 4, bits);
        CHECK(dcgift::OptionLines(p.data())[0].text.find("5") != std::string::npos);
    }
    // Prefix names (docs/접두사-조사.md rule): first yellow-or-above
    // option decides, else highest value (ties: first), tier=value/20.
    {
        auto with_options = [](std::initializer_list<std::pair<int,float>> opts) {
            auto p = good_record();
            set32(p, 64, get32(p,64) | (uint32_t(opts.size()) << 25));
            int i = 0;
            for (auto [id, v] : opts) {
                p[8*i] = uint8_t(id); p[8*i+1] = uint8_t(id >> 8);
                uint32_t bits; std::memcpy(&bits, &v, 4); set32(p, 8*i+4, bits);
                ++i;
            }
            return p;
        };
        auto prefix = [&](std::array<uint8_t,84> p) {
            return std::string(dcgift::ItemPrefix(p.data()));
        };
        // No options: base name only.
        CHECK(prefix(good_record()).empty());
        CHECK(DisplayName(DisplayRow(good_record().data())) ==
              std::string(DisplayRow(good_record().data()).name));
        // Highest value decides (id 0 독의/맹독의 vs id 1 불꽃의/화염의).
        CHECK(prefix(with_options({{0,10.f},{1,50.f}})) == "화염의 ");
        CHECK(prefix(with_options({{0,50.f},{1,10.f}})) == "맹독의 ");
        // Tie: first option wins.
        CHECK(prefix(with_options({{1,50.f},{0,50.f}})) == "화염의 ");
        // Yellow-or-above (110 귀신의) beats a higher white value, and
        // the first such option wins over later ones (295 also 귀신의,
        // so use value/tier via 532 부정한 as second to prove order).
        CHECK(prefix(with_options({{0,100.f},{110,0.f}})) == "귀신의 ");
        CHECK(prefix(with_options({{110,0.f},{532,100.f}})) == "귀신의 ");
        CHECK(prefix(with_options({{532,100.f},{110,0.f}})) == "부정한 ");
        // Tier boundaries on id 8: 거친/검소한 /양질의/고품질의/지고의.
        CHECK(prefix(with_options({{8,0.f}})) == "거친 ");
        CHECK(prefix(with_options({{8,19.f}})) == "거친 ");
        CHECK(prefix(with_options({{8,20.f}})) == "검소한  ");
        CHECK(prefix(with_options({{8,79.f}})) == "고품질의 ");
        CHECK(prefix(with_options({{8,80.f}})) == "지고의 ");
        CHECK(prefix(with_options({{8,100.f}})) == "지고의 ");
        CHECK(prefix(with_options({{8,200.f}})) == "지고의 ");
        // Full display name = prefix + base name.
        {
            auto p = with_options({{0,80.f}});
            auto row = DisplayRow(p.data());
            CHECK(DisplayName(row) == "맹독의 " + std::string(row.name));
        }
        // Fixed-prefix gear (p[82]!=255): base name only, no guessing.
        {
            auto p = with_options({{0,80.f}});
            p[82] = 3;
            CHECK(prefix(p).empty());
            auto row = DisplayRow(p.data());
            CHECK(DisplayName(row) == std::string(row.name));
        }
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("all gift display tests passed\n");
    return 0;
}
// (option text checks are in main via the block below)
