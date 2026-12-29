// Local addition. With PANEL_FILES=<folder of files from the server>, also draws them to <file>.<case>.pgm to look at.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "src/util/PanelPack.h"
#include "src/util/PanelQueue.h"

namespace {
using panels::Pack;

void put32(std::vector<uint8_t>& f, const size_t at, const uint32_t v) {
  for (int i = 0; i < 4; ++i) f[at + i] = v >> (8 * i);
}

// A white picture; extras: bytes after the pixels, which start at 70 + 96000 = 96070 (2 bits).
std::vector<uint8_t> make(const int bits, const std::string& json, const std::vector<uint8_t>& extras = {}) {
  std::vector<uint8_t> f(70 + 480 * bits / 8 * 800, 0xFF);
  std::fill(f.begin(), f.begin() + 70, 0);
  f[0] = 'B', f[1] = 'M';
  put32(f, 10, 70), put32(f, 18, 480), put32(f, 22, 800);
  f[28] = bits;
  f.insert(f.end(), extras.begin(), extras.end());
  const uint32_t at = f.size();
  f.insert(f.end(), json.begin(), json.end());
  f.insert(f.end(), {'P', 'N', 'L', '1', 0, 0, 0, 0, 0, 0, 0, 0});
  put32(f, f.size() - 8, at), put32(f, f.size() - 4, json.size());
  return f;
}

// Digits of 8x8, all ink; the colon 4 wide.
std::string clockJson(const char* rest) {
  std::string g;
  for (int i = 0; i < 10; ++i) g += "\"" + std::to_string(i) + "\":[96070,8,8],";
  return std::string("{\"v\":1,\"clock\":{") + rest + ",\"g\":{" + g + "\":\":[96070,4,8]}}}";
}

int inkAt(const Pack& p, const int minutes, const bool h24, int& left, int& right, int& top, int& bottom) {
  std::vector<bool> black(480 * 800);
  p.drawTime(minutes, h24, [&](int x, int y, bool b) { black[y * 480 + x] = b; });
  int n = 0;
  left = top = 9999, right = bottom = -1;
  for (int i = 0; i < 480 * 800; ++i) {
    if (!black[i]) continue;
    ++n;
    left = std::min(left, i % 480), right = std::max(right, i % 480), top = std::min(top, i / 480), bottom = std::max(bottom, i / 480);
  }
  return n;
}
}  // namespace

TEST(PanelPack, ReadsAPage) {
  Pack p;
  p.file = make(1, R"({"v":1,"id":"lights","prev":"home","next_page":"sleep","sel":9,"items":[{"r":[12,100,456,80],"act":"a","hold":"h"},{"r":[12,790,456,80],"act":"off the screen"}]})");
  ASSERT_TRUE(p.parse());
  EXPECT_EQ(p.id, "lights");
  EXPECT_EQ(p.next, "sleep");
  ASSERT_EQ(p.items.size(), 1u);
  EXPECT_EQ(p.items[0].hold, "h");
  EXPECT_EQ(p.selected, 0);
  EXPECT_EQ(p.level(0, 0), 3);
  EXPECT_FALSE(p.clock.present);
}

TEST(PanelPack, RefusesDamagedFiles) {
  const auto good = make(2, R"({"v":1})");
  Pack p;
  p.file = good;
  EXPECT_TRUE(p.parse());
  for (const size_t cut : {size_t{0}, size_t{1}, size_t{80}, good.size() - 1, good.size() - 12}) {
    p.file.assign(good.begin(), good.begin() + cut);
    EXPECT_FALSE(p.parse()) << cut;
  }
  for (const size_t at : {size_t{0}, size_t{12}, size_t{18}, size_t{22}, size_t{28}, good.size() - 8, good.size() - 4}) {
    p.file = good;
    p.file[at] ^= 0x7F;
    EXPECT_FALSE(p.parse()) << at;
  }
  p.file = make(2, clockJson(R"("r":[0,0,480,100])"));  // no pictures: the digits are JSON bytes, but inside the file
  EXPECT_TRUE(p.parse());
  p.file = make(2, R"({"v":1,"clock":{"r":[0,0,480,100],"g":{"0":[4000000000,8,8]}}})");
  EXPECT_TRUE(p.parse());
  EXPECT_FALSE(p.clock.present);
}

TEST(PanelPack, PlacesTheTime) {
  Pack p;
  const std::vector<uint8_t> ink(8, 0xFF);
  int l, r, t, b;
  p.file = make(2, clockJson(R"("r":[100,50,60,8],"center":true)"), ink);
  ASSERT_TRUE(p.parse());
  EXPECT_EQ(inkAt(p, 14 * 60 + 45, false, l, r, t, b), (3 * 8 + 4) * 8);  // 2:45
  EXPECT_EQ(l, 116);
  EXPECT_EQ(r, 143);
  EXPECT_EQ(t, 50);
  EXPECT_EQ(b, 57);
  EXPECT_EQ(inkAt(p, 14 * 60 + 45, true, l, r, t, b), (4 * 8 + 4) * 8);  // 14:45
  EXPECT_EQ(inkAt(p, 5, false, l, r, t, b), (4 * 8 + 4) * 8);            // 12:05
  EXPECT_EQ(inkAt(p, 12 * 60, false, l, r, t, b), (4 * 8 + 4) * 8);      // 12:00
  EXPECT_EQ(inkAt(p, 5, true, l, r, t, b), (3 * 8 + 4) * 8);             // 0:05
  EXPECT_EQ(inkAt(p, -1, false, l, r, t, b), 0);
  p.file = make(2, clockJson(R"("r":[100,50,8,60],"dir":3)"), ink);  // running up: starts at the bottom
  ASSERT_TRUE(p.parse());
  inkAt(p, 60, false, l, r, t, b);
  EXPECT_EQ(b, 109);
  p.file = make(2, clockJson(R"("r":[100,50,8,60],"dir":1)"), ink);
  ASSERT_TRUE(p.parse());
  inkAt(p, 60, false, l, r, t, b);
  EXPECT_EQ(t, 50);
}

TEST(PanelPack, ReadsKeysAndAges) {
  Pack p;
  p.file = make(1, R"({"v":1,"id":"remote","keys":{"up":["a","b",1],"back":["c","go:home"]}})");
  ASSERT_TRUE(p.parse());
  EXPECT_TRUE(p.hasKeys);
  EXPECT_EQ(p.keys[panels::KEY_UP].hold, "b");
  EXPECT_TRUE(p.keys[panels::KEY_UP].repeat);
  EXPECT_FALSE(p.keys[panels::KEY_BACK].repeat);
  EXPECT_EQ(p.keys[panels::KEY_LEFT].tap, "");
  EXPECT_FALSE(p.tooOld(4000000000U));  // no age sent
  p.file = make(1, R"({"v":1,"made":1798482424,"keep":5400,"sun":[440,1010]})");
  ASSERT_TRUE(p.parse());
  EXPECT_FALSE(p.hasKeys);
  EXPECT_EQ(p.keys[panels::KEY_UP].tap, "");
  EXPECT_FALSE(p.tooOld(1798482424));
  EXPECT_FALSE(p.tooOld(1798482424 + 5400));
  EXPECT_TRUE(p.tooOld(1798482424 + 5401));
  EXPECT_FALSE(p.tooOld(1798482000));  // a clock that runs a little behind
  ASSERT_TRUE(p.hasSun());
  for (int minute = 0; minute < 1440; ++minute) {
    const int left = p.untilTurn(minute);
    ASSERT_GT(left, 0);
    EXPECT_NE(p.dayAt(minute), p.dayAt((minute + left) % 1440)) << minute;
    EXPECT_EQ(p.dayAt(minute), p.dayAt((minute + left - 1) % 1440)) << minute;
  }
}

TEST(PanelQueue, KeepsPressesInOrder) {
  using namespace panels;
  using Kind = Request::Kind;
  using V = std::vector<std::string>;
  RequestQueue q; Request r;
  q.add({Kind::Ahead, "w"}); q.add({Kind::Look, "a"}); q.add({Kind::Act, "a", "1"}); q.add({Kind::Look, "b"}); q.add({Kind::Act, "b", "1"}); EXPECT_FALSE(q.add({Kind::Ahead, "w"}));
  V got; while (q.take(1, r)) got.push_back(r.page + r.act); EXPECT_EQ(got, (V{"a1", "b", "b1", "w"}));
  q.add({Kind::Act, "a", "old", 0, 0}); q.add({Kind::Act, "a", "new", 0, 10000}); ASSERT_TRUE(q.take(16000, r)); EXPECT_EQ(r.act, "new"); EXPECT_FALSE(q.take(16000, r));
  for (size_t i = 0; i < RequestQueue::MOST; ++i) EXPECT_TRUE(q.add({Kind::Key, "", "k"})); EXPECT_FALSE(q.add({Kind::Key, "", "k"}));
}

TEST(PanelPack, ServerFiles) {
  const char* folder = std::getenv("PANEL_FILES");
  if (!folder) GTEST_SKIP();
  int seen = 0;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    if (entry.path().extension() != ".bmp") continue;
    ++seen;
    std::ifstream in(entry.path(), std::ios::binary);
    Pack p;
    p.file.assign(std::istreambuf_iterator<char>(in), {});
    ASSERT_TRUE(p.parse()) << entry.path();
    const bool sleep = p.bits == 2;
    EXPECT_EQ(p.clock.present, sleep);
    if (sleep) EXPECT_TRUE(p.items.empty());
    if (sleep) {
      ASSERT_FALSE(p.days.empty());
      for (int minute = 0; minute < 1440; ++minute) {  // every time fits into its area
        for (const bool h24 : {false, true}) {
          const int hour = h24 || minute / 60 % 12 ? minute / 60 % (h24 ? 24 : 12) : 12;
          int length = 0;
          for (const int c : {hour / 10, hour % 10, 10, minute % 60 / 10, minute % 10}) {
            if (c == 0 && hour < 10 && length == 0) continue;
            length += p.clock.direction == 0 ? p.clock.glyphs[c].w : p.clock.glyphs[c].h;
          }
          ASSERT_LE(length, p.clock.direction == 0 ? p.clock.area.w : p.clock.area.h) << minute;
        }
      }
      EXPECT_EQ(p.burn(10 * 60 + 58, false, p.days[1].date), 96070u);
    }
    std::ofstream out(entry.path().string() + ".pgm", std::ios::binary);
    out << "P5\n480 800\n3\n";
    for (int y = 0; y < 800; ++y) for (int x = 0; x < 480; ++x) out.put(static_cast<char>(p.level(x, y)));
  }
  EXPECT_GT(seen, 0);
}
