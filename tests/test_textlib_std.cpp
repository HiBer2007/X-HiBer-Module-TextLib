/**
 * @file    test_textlib_std.cpp
 * @brief   X-HiBer-Module-TextLib 主机单元测试：可选真实 std::ostream 后端 StdTerminal。
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 *
 * 仅由开启 XH_TEXTLIB_ENABLE_STD_STREAM 的 CMake 构建或手动链接
 * src/xh_textlib.cpp + src/xh_textlib_std.cpp 时编译运行。输出只应出现最后一行摘要，
 * 若终端内容被误写到 stdout，运行输出中会混入 "STD"/"ref" 等文本。
 */
#include "xh_textlib_std.hpp"

#include <cstdio>
#include <cstring>
#include <iomanip>
#include <ios>
#include <ostream>
#include <type_traits>
#include <vector>

using namespace XH::TEXT::v1;

static_assert(std::is_base_of<TerminalCore, StdTerminal>::value,
              "StdTerminal inherits the terminal core");
static_assert(std::is_base_of<std::ostream, StdTerminal>::value,
              "StdTerminal is a real std::ostream");
static_assert(std::is_convertible<StdTerminal &, std::ostream &>::value,
              "StdTerminal& binds to std::ostream&");
static_assert(!std::is_copy_constructible<StdTerminal>::value &&
                  !std::is_copy_assignable<StdTerminal>::value,
              "StdTerminal is noncopyable");

namespace {

int g_failures = 0;

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

class FakeSink : public BitmapSink {
 public:
  FakeSink(uint16_t w, uint16_t h)
      : width_(w),
        height_(h),
        row_bytes_((static_cast<uint32_t>(w) + 7u) / 8u),
        primary_(h, std::vector<uint8_t>(row_bytes_, 0u)),
        accent_(h, std::vector<uint8_t>(row_bytes_, 0u))
  {
  }

  uint16_t Width() const override { return width_; }
  uint16_t Height() const override { return height_; }

  XH_Status BeginLayer(BitmapLayer layer) override
  {
    if (active_ >= 0) {
      return XH_STATUS_BUSY;
    }
    active_ = static_cast<int8_t>(layer);
    begin_count_[static_cast<uint8_t>(layer)]++;
    return XH_STATUS_OK;
  }

  XH_Status WriteRow(uint16_t y, const uint8_t *bits, uint32_t byte_count) override
  {
    if (active_ < 0) {
      return XH_STATUS_STATE_ERR;
    }
    if ((y >= height_) || (bits == nullptr) || (byte_count != row_bytes_)) {
      return XH_STATUS_ARG_ERR;
    }
    if (fail_row == y) {
      fail_row = 0xFFFFu;
      return XH_STATUS_NO_RESPONSE;
    }
    row_count_[static_cast<uint8_t>(active_)]++;
    if (active_ == 0) {
      std::memcpy(primary_[y].data(), bits, row_bytes_);
    } else {
      std::memcpy(accent_[y].data(), bits, row_bytes_);
    }
    return XH_STATUS_OK;
  }

  XH_Status EndLayer(BitmapLayer layer) override
  {
    if (active_ != static_cast<int8_t>(layer)) {
      return XH_STATUS_STATE_ERR;
    }
    active_ = -1;
    end_count_[static_cast<uint8_t>(layer)]++;
    return XH_STATUS_OK;
  }

  XH_Status Commit(bool refresh) override
  {
    if (active_ >= 0) {
      return XH_STATUS_STATE_ERR;
    }
    commit_count++;
    last_refresh = refresh;
    return fail_commit ? XH_STATUS_FAILED : XH_STATUS_OK;
  }

  bool Pixel(BitmapLayer layer, uint32_t x, uint32_t y) const
  {
    if ((x >= width_) || (y >= height_)) {
      return false;
    }
    const std::vector<uint8_t> &buf =
        (layer == BitmapLayer::Primary) ? primary_[y] : accent_[y];
    return (buf[x >> 3] & static_cast<uint8_t>(0x80u >> (x & 7u))) != 0u;
  }

  uint32_t CountBits(BitmapLayer layer) const
  {
    const auto &layers = (layer == BitmapLayer::Primary) ? primary_ : accent_;
    uint32_t count = 0;
    for (const auto &row : layers) {
      for (uint8_t b : row) {
        while (b != 0u) {
          count += b & 1u;
          b >>= 1;
        }
      }
    }
    return count;
  }

  uint16_t width_;
  uint16_t height_;
  uint32_t row_bytes_;
  std::vector<std::vector<uint8_t>> primary_;
  std::vector<std::vector<uint8_t>> accent_;
  int8_t active_ = -1;
  uint16_t begin_count_[2] = {0, 0};
  uint16_t end_count_[2] = {0, 0};
  uint16_t row_count_[2] = {0, 0};
  uint32_t commit_count = 0;
  bool last_refresh = true;
  bool fail_commit = false;
  uint16_t fail_row = 0xFFFFu;
};

uint32_t GlyphBit(const Glyph *g, uint32_t col, uint32_t row)
{
  return (g->rows[row] >> (15u - col)) & 1u;
}

/* 检查一行中的 ASCII 片段（按栅格码点，不依赖任何额外缓冲）。 */
void ExpectAscii(const TerminalCore &tty, uint16_t col, uint16_t row,
                 const char *expected)
{
  for (uint16_t i = 0; expected[i] != '\0'; ++i) {
    CHECK(tty.CodepointAt(static_cast<uint16_t>(col + i), row) ==
          static_cast<uint32_t>(static_cast<unsigned char>(expected[i])));
  }
}

/* 普通函数只看到 std::ostream&，验证 StdTerminal 可直接传入。 */
void WriteThroughOstreamRef(std::ostream &os)
{
  os << "ref " << -7 << " ";
}

void TestStdObjectIsStream()
{
  FakeSink sink(400, 300);
  StdTerminal tty;
  /* 构造函数体里的 init(&buf_) 必须把 std::ostream(nullptr) 的占位 badbit 清掉 */
  CHECK(tty.good());
  CHECK(!tty.Failed());
  CHECK(tty.rdstate() == std::ios_base::goodbit);
  CHECK(tty.rdbuf() != nullptr);
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);

  /* 对象自身直接写：字符串走 xsputn，char 单字符走 overflow */
  tty << "STD " << 42 << "\r\n";
  tty << 'X';
  CHECK(!tty.Failed());
  CHECK(tty.good());
  ExpectAscii(tty, 0, 0, "STD 42");
  CHECK(tty.CodepointAt(6, 0) == ' ');
  CHECK(tty.CodepointAt(0, 1) == 'X');
  CHECK(tty.CodepointAt(1, 1) == ' ');
  CHECK(tty.CursorColumn() == 1u && tty.CursorRow() == 1u);
  CHECK(tty.Dirty());

  /* 取 std::ostream&：与对象是同一子对象，链式返回同一流 */
  std::ostream &os = tty;
  CHECK(&os == static_cast<std::ostream *>(&tty));
  std::ostream &ret = (os << "via " << 99);
  CHECK(&ret == &os);
  ExpectAscii(tty, 1, 1, "via 99");
  WriteThroughOstreamRef(os);
  ExpectAscii(tty, 7, 1, "ref -7");
  CHECK(tty.CursorColumn() == 14u && tty.CursorRow() == 1u);
  CHECK(!tty.Failed());
  CHECK(tty.good());
}

void TestStdManipulators()
{
  FakeSink sink(400, 300);
  StdTerminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);

  /* 标准格式操纵符全部由真实 std::ostream 提供 */
  tty << std::hex << std::uppercase << 255 << ' ' << 255u << std::dec
      << std::nouppercase << std::setw(4) << 42 << '|';
  ExpectAscii(tty, 0, 0, "FF FF  42|");
  CHECK(tty.CursorColumn() == 10u && tty.CursorRow() == 0u);

  std::ostream &os = tty;
  os << std::oct << 64 << std::dec << " end" << std::flush;
  ExpectAscii(tty, 10, 0, "100 end");
  CHECK(tty.CursorColumn() == 17u && tty.CursorRow() == 0u);
  CHECK(!tty.Failed());
  CHECK(tty.good());

  /* std::endl = '\n' + flush；'\n' 只换行不回车（TTY 惯例） */
  tty << std::endl;
  CHECK(tty.CursorColumn() == 17u && tty.CursorRow() == 1u);
  CHECK(tty.good());
}

void TestStdColorsSinkAndPresent()
{
  FakeSink sink(400, 300);
  StdTerminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  std::ostream &os = tty;

  os << "\x1b[31mR\x1b[0mB";
  CHECK(tty.CodepointAt(0, 0) == 'R');
  CHECK(tty.CodepointAt(1, 0) == 'B');
  CHECK(tty.CellForeground(0, 0) == TextColor::Accent);
  CHECK(tty.CellBackground(0, 0) == TextColor::White);
  CHECK(tty.CellForeground(1, 0) == TextColor::Black);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  CHECK(!tty.Dirty());
  CHECK(!tty.Failed());
  CHECK(sink.begin_count_[0] == 1u && sink.begin_count_[1] == 1u);
  CHECK(sink.end_count_[0] == 1u && sink.end_count_[1] == 1u);
  CHECK(sink.row_count_[0] == 300u && sink.row_count_[1] == 300u);
  CHECK(sink.commit_count == 1u && sink.last_refresh == false);

  /* Primary=黑/B，Accent=红/R，逐像素对照内置字模 */
  const Font f = Font::Builtin8x8(1u);
  const Glyph *r = f.Find('R');
  const Glyph *b = f.Find('B');
  CHECK(r != nullptr && b != nullptr);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == (GlyphBit(r, x, y) != 0u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 8u + x, y) ==
            (GlyphBit(b, x, y) != 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, 8u + x, y));
    }
  }
  CHECK(sink.CountBits(BitmapLayer::Accent) > 0u);
  CHECK(sink.CountBits(BitmapLayer::Primary) > 0u);

  /* 红色背景空格：整格 Accent 全 1、Primary 全 0 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[41m \x1b[0m";
  CHECK(tty.CellBackground(0, 0) == TextColor::Accent);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y));
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
    }
  }

  /* UTF-8 分片/多字节经 std::ostream 同样进入解析器 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "A\xC3\xA9\xE4\xB8\xAD";
  CHECK(tty.CodepointAt(0, 0) == 'A');
  CHECK(tty.CodepointAt(1, 0) == 0x00E9u);
  CHECK(tty.CodepointAt(2, 0) == 0x4E2Du);
  CHECK(tty.CursorColumn() == 3u);

  /* refresh=true 透传；Present 失败不影响流状态但保持 Dirty */
  CHECK(tty.Present(true) == XH_STATUS_OK);
  CHECK(sink.last_refresh == true);
  sink.fail_row = 5u;
  CHECK(tty.Present(false) == XH_STATUS_NO_RESPONSE);
  CHECK(tty.Dirty());
  CHECK(sink.active_ == -1);
  CHECK(tty.good());
  CHECK(!tty.Failed());
  CHECK(tty.Present(false) == XH_STATUS_OK);
  CHECK(!tty.Dirty());
}

void TestStdFailedAndClearError()
{
  FakeSink sink(400, 300);
  StdTerminal unbound;
  CHECK(!unbound.Failed());
  CHECK(unbound.good());

  /* 未 Begin：Feed 返回 STATE_ERR，streambuf 报错，std::ostream 置 badbit */
  unbound << "lost";
  CHECK(unbound.Failed());
  CHECK(!unbound.good());
  CHECK((unbound.rdstate() & std::ios_base::badbit) != 0);

  /* 绑定目标不会自动清流错误；错误状态下的 << 被 std::ostream 忽略 */
  CHECK(unbound.Begin(&sink) == XH_STATUS_OK);
  CHECK(unbound.Failed());
  unbound << "ignored" << 123;
  CHECK(unbound.Failed());
  CHECK(unbound.CursorColumn() == 0u && unbound.CursorRow() == 0u);
  for (uint16_t c = 0; c < unbound.Columns(); ++c) {
    CHECK(unbound.CodepointAt(c, 0) == ' ');
  }

  /* ClearError 等价于 clear()，之后正常输出 */
  unbound.ClearError();
  CHECK(!unbound.Failed());
  CHECK(unbound.good());
  CHECK(unbound.rdstate() == std::ios_base::goodbit);
  unbound << "ok " << 7;
  ExpectAscii(unbound, 0, 0, "ok 7");
  CHECK(unbound.CursorColumn() == 4u);
  CHECK(!unbound.Failed());

  /* 在良好状态下再次 ClearError 是无害的 */
  unbound.ClearError();
  CHECK(unbound.good());
  unbound << '!';
  CHECK(unbound.CodepointAt(4, 0) == '!');
  CHECK(unbound.good());
}

void TestStdConfig()
{
  FakeSink narrow(32, 18); /* 4 列 x 2 行（默认行距 9px） */
  TerminalCore::Config cfg;
  cfg.auto_wrap = false;
  cfg.tab_width = 4u;
  StdTerminal tty(cfg);
  CHECK(tty.good());
  CHECK(tty.Begin(&narrow) == XH_STATUS_OK);
  CHECK(tty.Columns() == 4u && tty.Rows() == 2u);
  tty << "abcdef";
  CHECK(tty.CodepointAt(0, 0) == 'a');
  CHECK(tty.CodepointAt(2, 0) == 'c');
  CHECK(tty.CodepointAt(3, 0) == 'f');
  CHECK(tty.CursorColumn() == 3u && tty.CursorRow() == 0u);
  CHECK(!tty.Failed());
}

}  // namespace

int main()
{
  TestStdObjectIsStream();
  TestStdManipulators();
  TestStdColorsSinkAndPresent();
  TestStdFailedAndClearError();
  TestStdConfig();
  if (g_failures == 0) {
    std::printf("test_textlib_std: ALL PASS\n");
    return 0;
  }
  std::printf("test_textlib_std: %d FAILURE(S)\n", g_failures);
  return 1;
}
