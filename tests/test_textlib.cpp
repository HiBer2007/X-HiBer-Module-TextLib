/**
 * @file    test_textlib.cpp
 * @brief   X-HiBer-Module-TextLib 主机单元测试（无硬件依赖，默认轻量后端）。
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 */
#include "xh_textlib.hpp"

#include <cstdio>
#include <cstring>
#include <type_traits>
#include <vector>

using namespace XH::TEXT::v1;

static_assert(std::is_same<Terminal, LightTerminal>::value,
              "Terminal is the compatibility alias for LightTerminal");
static_assert(std::is_base_of<TerminalCore, LightTerminal>::value,
              "LightTerminal inherits the terminal core");
static_assert(std::is_base_of<TextStream, LightTerminal>::value,
              "LightTerminal itself is the writable lightweight stream");
static_assert(!std::is_copy_constructible<LightTerminal>::value &&
                  !std::is_copy_assignable<LightTerminal>::value,
              "LightTerminal is noncopyable");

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
    if (fail_begin) {
      active_ = -1;
      return XH_STATUS_FAILED;
    }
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
    const std::vector<uint8_t> &buf = (layer == BitmapLayer::Primary) ? primary_[y] : accent_[y];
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

  uint32_t RowNonZero(BitmapLayer layer, uint32_t y) const
  {
    const auto &layers = (layer == BitmapLayer::Primary) ? primary_ : accent_;
    return layers[y][0];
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
  bool fail_begin = false;
  uint16_t fail_row = 0xFFFFu;
};

uint32_t GlyphBit(const Glyph *g, uint32_t col, uint32_t row)
{
  return (g->rows[row] >> (15u - col)) & 1u;
}

void TestFont()
{
  Font f = Font::Builtin8x8(1u);
  CHECK(f.Valid());
  CHECK(f.CellWidth() == 8u && f.CellHeight() == 8u);
  CHECK(f.GlyphCount() == 95u);
  const Glyph *a = f.Find('A');
  CHECK(a != nullptr && a->codepoint == 'A');
  CHECK(a != nullptr && a->rows[0] == 0x3000u);
  const Glyph *unknown = f.Find(0x4E2Du);
  CHECK(unknown != nullptr && unknown->codepoint == '?');
  Font f2 = Font::Builtin8x8(2u);
  CHECK(f2.CellWidth() == 16u && f2.CellHeight() == 16u);
  CHECK(Font().Valid() == false);
  Font bad(nullptr, 0, 8, 8);
  CHECK(!bad.Valid());
  static const uint16_t rows[1] = {0x8000u};
  static const Glyph one[1] = {{0x4E2Du, rows}};
  Font custom(one, 1, 16, 16, 1);
  CHECK(custom.Valid() && custom.CellWidth() == 16u);
  CHECK(custom.Find(0x4E2D) == &one[0]);
  CHECK(custom.Find('A') == nullptr);
  CHECK(std::strlen(Terminal::Version()) > 0u);
}

void TestBegin()
{
  FakeSink sink(400, 300);
  Terminal tty;
  CHECK(tty.Begin(nullptr) == XH_STATUS_PTR_NULL);
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  /* 默认行距 = 8px 字形单元格 + 1px line_gap = 9px；400x300 → 50x33。 */
  CHECK(tty.Columns() == 50u && tty.Rows() == 33u);
  CHECK(tty.RowPitch() == 9u);
  CHECK(tty.CursorColumn() == 0u && tty.CursorRow() == 0u);
  CHECK(tty.Sink() == &sink);
  CHECK(tty.FontRef().CellWidth() == 8u);

  FakeSink tiny(7, 7);
  Terminal t1;
  CHECK(t1.Begin(&tiny) == XH_STATUS_SIZE_ERR);

  FakeSink wide(640, 300);
  Terminal t2;
  CHECK(t2.Begin(&wide) == XH_STATUS_OUT_OF_RANGE);

  FakeSink tall(400, 300);
  Terminal::Config cfg;
  cfg.font = nullptr;
  cfg.tab_width = 4u;
  Terminal t3(cfg);
  CHECK(t3.Begin(&tall) == XH_STATUS_OK);
  CHECK(t3.CursorVisible() == false);
  CHECK(t3.Foreground() == TextColor::Black);
  CHECK(t3.Background() == TextColor::White);
}

void TestBasicRender()
{
  FakeSink sink(400, 300);
  Terminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "A";
  CHECK(tty.Dirty());
  CHECK(tty.CodepointAt(0, 0) == 'A');
  CHECK(tty.CursorColumn() == 1u && tty.CursorRow() == 0u);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  CHECK(!tty.Dirty());
  CHECK(sink.begin_count_[0] == 1u && sink.begin_count_[1] == 1u);
  CHECK(sink.end_count_[0] == 1u && sink.end_count_[1] == 1u);
  CHECK(sink.row_count_[0] == 300u && sink.row_count_[1] == 300u);
  CHECK(sink.commit_count == 1u && sink.last_refresh == false);
  const Font f = Font::Builtin8x8(1u);
  const Glyph *a = f.Find('A');
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == (GlyphBit(a, x, y) != 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }
  CHECK(sink.CountBits(BitmapLayer::Accent) == 0u);
  uint32_t expected_primary = 0;
  for (uint32_t r = 0; r < 8u; ++r) {
    for (uint32_t c = 0; c < 8u; ++c) {
      expected_primary += GlyphBit(a, c, r);
    }
  }
  CHECK(sink.CountBits(BitmapLayer::Primary) == expected_primary);
  CHECK(!sink.Pixel(BitmapLayer::Primary, 8u, 0u)); /* 第二格空 */

  sink.Pixel(BitmapLayer::Primary, 0, 0);
  CHECK(tty.Present(true) == XH_STATUS_OK);
  CHECK(sink.last_refresh == true);

  sink.fail_row = 5u;
  CHECK(tty.Present(false) == XH_STATUS_NO_RESPONSE);
  CHECK(sink.end_count_[0] == 3u); /* 失败时已尽力收尾 Primary 层 */
  CHECK(sink.active_ == -1);
}

void TestColorsAndAttributes()
{
  FakeSink sink(400, 300);
  Terminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[31mR\x1b[0mB";
  CHECK(tty.CodepointAt(0, 0) == 'R');
  CHECK(tty.CellForeground(0, 0) == TextColor::Accent);
  CHECK(tty.CellBackground(0, 0) == TextColor::White);
  CHECK(tty.CellForeground(1, 0) == TextColor::Black);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  const Font f = Font::Builtin8x8(1u);
  const Glyph *r = f.Find('R');
  const Glyph *b = f.Find('B');
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      const bool on_r = GlyphBit(r, x, y) != 0u;
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == on_r);
      const bool on_b = GlyphBit(b, x, y) != 0u;
      CHECK(sink.Pixel(BitmapLayer::Primary, 8u + x, y) == on_b);
      CHECK(!sink.Pixel(BitmapLayer::Accent, 8u + x, y));
    }
  }

  /* 红色背景 + 空格 = 整个 8x8 单元 Accent 全 1、Primary 全 0 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[41m ";
  CHECK(tty.CellBackground(0, 0) == TextColor::Accent);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y));
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
    }
  }

  /* 黑底白字：Primary 背景全墨，字形用 0 像素挖出白字；Accent 不参与。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[40;37mA";
  CHECK(tty.CellForeground(0, 0) == TextColor::White);
  CHECK(tty.CellBackground(0, 0) == TextColor::Black);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  const Glyph *a_glyph = f.Find('A');
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) ==
            (GlyphBit(a_glyph, x, y) == 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }

  /* 黑底红字：Primary 在红字处挖空，Accent 填红字；背景保持黑。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[40;31mR";
  CHECK(tty.CellForeground(0, 0) == TextColor::Accent);
  CHECK(tty.CellBackground(0, 0) == TextColor::Black);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      const bool on_r = GlyphBit(r, x, y) != 0u;
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == !on_r);
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == on_r);
    }
  }

  /* 反显空格：默认白字黑底反转为黑底？实际：fg=黑,bg=白 -> inverse 后前景=白 背景=黑 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[7m ";
  CHECK(tty.CellForeground(0, 0) == TextColor::White);
  CHECK(tty.CellBackground(0, 0) == TextColor::Black);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }

  /* 下划线空格：Primary 最后一行整行点亮，上一行不亮 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[4m ";
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t x = 0; x < 8u; ++x) {
    CHECK(sink.Pixel(BitmapLayer::Primary, x, 7u));
    CHECK(!sink.Pixel(BitmapLayer::Primary, x, 6u));
  }

  /* 默认 line_gap=1px：首行下划线仍在字形底行 y=7，y=8 为空白间隔，
     第二行字形从 y=9 开始，因此下划线不会贴住/混入第二行。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[4mTOP\x1b[0m\r\nNEXT";
  CHECK(tty.RowPitch() == 9u);
  CHECK(tty.CodepointAt(0, 1) == 'N');
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t x = 0; x < 24u; ++x) {
    CHECK(sink.Pixel(BitmapLayer::Primary, x, 7u));  /* 下划线 */
    CHECK(!sink.Pixel(BitmapLayer::Primary, x, 8u)); /* 行间空白像素 */
  }
  CHECK(sink.Pixel(BitmapLayer::Primary, 0u, 9u));   /* 第二行 'N' 顶行左竖 */

  /* 粗体：'!' 的亮列向右扩一列 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[1m!";
  CHECK(tty.Present(false) == XH_STATUS_OK);
  const Glyph *bang = f.Find('!');
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      bool expected = GlyphBit(bang, x, y) != 0u;
      if (x > 0u) {
        expected = expected || (GlyphBit(bang, x - 1u, y) != 0u);
      }
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == expected);
    }
  }
}

void TestScrollAndControl()
{
  /* 32x18 → 4 列 x 2 行（默认行距 9px），便于测滚动 */
  FakeSink sink(32, 18);
  Terminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  CHECK(tty.Columns() == 4u && tty.Rows() == 2u);
  tty << "abcd\r\nefgh";
  CHECK(tty.CursorColumn() == 3u && tty.CursorRow() == 1u);
  for (uint16_t c = 0; c < 4u; ++c) {
    CHECK(tty.CodepointAt(c, 0) == static_cast<uint32_t>('a' + c));
    CHECK(tty.CodepointAt(c, 1) == static_cast<uint32_t>('e' + c));
  }
  /* 在第 4 列继续写：延迟换行 → 滚屏 → 新字符写到最后一行 */
  tty << "i";
  CHECK(tty.CursorColumn() == 1u && tty.CursorRow() == 1u);
  CHECK(tty.CodepointAt(0, 0) == 'e' && tty.CodepointAt(3, 0) == 'h');
  CHECK(tty.CodepointAt(0, 1) == 'i' && tty.CodepointAt(1, 1) == ' ');

  /* CR/LF/BS/HT */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "AB\bC\tD";
  CHECK(tty.CodepointAt(0, 0) == 'A');
  CHECK(tty.CodepointAt(1, 0) == 'C');
  CHECK(tty.CodepointAt(2, 0) == ' ');
  CHECK(tty.CodepointAt(3, 0) == 'D');
  CHECK(tty.CursorColumn() == 3u && tty.CursorRow() == 0u);
  tty << "\rZ";
  CHECK(tty.CodepointAt(0, 0) == 'Z');
  CHECK(tty.CodepointAt(1, 0) == 'C');

  /* LF 不回车：列保持不变 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "AB\nC";
  CHECK(tty.CodepointAt(0, 0) == 'A' && tty.CodepointAt(1, 0) == 'B');
  CHECK(tty.CodepointAt(0, 1) == ' ' && tty.CodepointAt(2, 1) == 'C');

  /* reverse index：顶行向下滚 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "abcd\x1bM";
  CHECK(tty.CodepointAt(0, 0) == ' ');
  CHECK(tty.CodepointAt(0, 1) == 'a' && tty.CodepointAt(3, 1) == 'd');

  /* auto_wrap=false：末列覆盖写 */
  Terminal::Config cfg;
  cfg.auto_wrap = false;
  Terminal nowrap(cfg);
  CHECK(nowrap.Begin(&sink) == XH_STATUS_OK);
  nowrap << "abcdef";
  CHECK(nowrap.CursorColumn() == 3u && nowrap.CursorRow() == 0u);
  CHECK(nowrap.CodepointAt(0, 0) == 'a');
  CHECK(nowrap.CodepointAt(2, 0) == 'c');
  CHECK(nowrap.CodepointAt(3, 0) == 'f');
}

void TestCsiAndErase()
{
  FakeSink sink(32, 18);
  Terminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "abcdefgh";
  CHECK(tty.CodepointAt(0, 0) == 'a' && tty.CodepointAt(3, 0) == 'd');
  CHECK(tty.CodepointAt(0, 1) == 'e' && tty.CodepointAt(3, 1) == 'h');
  tty << "\x1b[1;2HX";
  CHECK(tty.CodepointAt(0, 0) == 'a' && tty.CodepointAt(1, 0) == 'X' &&
        tty.CodepointAt(2, 0) == 'c' && tty.CodepointAt(3, 0) == 'd');
  CHECK(tty.CursorColumn() == 2u && tty.CursorRow() == 0u);
  tty << "\x1b[K";
  CHECK(tty.CodepointAt(1, 0) == 'X' && tty.CodepointAt(2, 0) == ' ' &&
        tty.CodepointAt(3, 0) == ' ');
  CHECK(tty.CursorColumn() == 2u);
  tty << "\x1b[1;4H\x1b[1K";
  CHECK(tty.CodepointAt(0, 0) == ' ' && tty.CodepointAt(3, 0) == ' ');
  CHECK(tty.CodepointAt(0, 1) == 'e'); /* 只擦当前行 */
  tty << "\x1b[2;2H\x1b[0K";
  CHECK(tty.CodepointAt(0, 1) == 'e' && tty.CodepointAt(1, 1) == ' ' &&
        tty.CodepointAt(3, 1) == ' ');

  tty << "\x1b[1;1H\x1b[2X";
  CHECK(tty.CodepointAt(0, 0) == ' ' && tty.CodepointAt(1, 0) == ' ');
  CHECK(tty.CodepointAt(0, 1) == 'e');

  tty << "\x1b[2;3HA";
  CHECK(tty.CodepointAt(2, 1) == 'A');
  tty << "\x1b[2J";
  CHECK(tty.CodepointAt(0, 0) == ' ' && tty.CodepointAt(2, 1) == ' ');
  tty << "Q\x1b[H";
  CHECK(tty.CursorColumn() == 0u && tty.CursorRow() == 0u);
  CHECK(tty.CodepointAt(0, 0) == ' ');
  CHECK(tty.CodepointAt(3, 1) == 'Q'); /* 2J 不移动光标；Q 写在原光标处，H 仅定位 */
  CHECK(tty.CodepointAt(2, 1) == ' ');

  /* 方向键与行/列定位 */
  tty << "\x1b[2;3H\x1b[A\x1b[2C\x1b[1B\x1b[G\x1b[2d";
  CHECK(tty.CursorRow() == 1u && tty.CursorColumn() == 0u);
  tty << "\x1b[3G";
  CHECK(tty.CursorColumn() == 2u && tty.CursorRow() == 1u);
  tty << "\x1b[20C\x1b[20B";
  CHECK(tty.CursorColumn() == 3u && tty.CursorRow() == 1u);

  /* 保存/恢复（CSI s/u 与 ESC 7/8） */
  tty << "\x1b[2;2H\x1b[s\x1b[1;1H\x1b[u\x1b" "8X";
  CHECK(tty.CursorColumn() == 2u && tty.CursorRow() == 1u);
  CHECK(tty.CodepointAt(1, 1) == 'X');

  /* J 模式 0/1 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "abcdefgh\x1b[1;2H\x1b[0J";
  CHECK(tty.CodepointAt(0, 0) == 'a' && tty.CodepointAt(1, 0) == ' ' &&
        tty.CodepointAt(0, 1) == ' ' && tty.CodepointAt(3, 1) == ' ');
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "abcdefgh\x1b[2;2H\x1b[1J";
  CHECK(tty.CodepointAt(0, 0) == ' ' && tty.CodepointAt(3, 0) == ' ');
  CHECK(tty.CodepointAt(0, 1) == ' ' && tty.CodepointAt(1, 1) == ' ' &&
        tty.CodepointAt(2, 1) == 'g' && tty.CodepointAt(3, 1) == 'h');
  CHECK(tty.CursorColumn() == 1u && tty.CursorRow() == 1u);

  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[41m\x1b[2J";
  CHECK(tty.CellBackground(0, 0) == TextColor::Accent);
  tty << "\x1b[0m\x1b[2J";
  CHECK(tty.CellBackground(0, 0) == TextColor::White);
}

void TestSgrParser()
{
  FakeSink sink(64, 36); /* 8 列 x 4 行（行距 9px），避免提前滚屏 */
  Terminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[31mA";
  CHECK(tty.CellForeground(0, 0) == TextColor::Accent);
  CHECK(tty.CellBackground(0, 0) == TextColor::White);
  tty << "\x1b[1;4;7mB";
  CHECK(tty.CellForeground(1, 0) == TextColor::White);
  CHECK(tty.CellBackground(1, 0) == TextColor::Accent);
  tty << "\x1b[22;24;27;39;49mC";
  CHECK(tty.CellForeground(2, 0) == TextColor::Black);
  CHECK(tty.CellBackground(2, 0) == TextColor::White);
  tty << "\x1b[38;5;196mD";
  CHECK(tty.CellForeground(3, 0) == TextColor::Accent);
  tty << "\x1b[38;2;255;255;255mE\x1b[48;5;196mF";
  CHECK(tty.CursorColumn() == 6u && tty.CursorRow() == 0u);
  CHECK(tty.CellForeground(4, 0) == TextColor::White);
  CHECK(tty.CellBackground(5, 0) == TextColor::Accent);
  tty << "\x1b[0;33mG";
  CHECK(tty.CellForeground(6, 0) == TextColor::Accent);
  CHECK(tty.CellBackground(6, 0) == TextColor::White);
  tty << "\x1b[0;32mH";
  CHECK(tty.CellForeground(7, 0) == TextColor::Black);
  tty << "\x1b[0;91;44mI";
  CHECK(tty.Foreground() == TextColor::Accent);
  CHECK(tty.Background() == TextColor::Black);
  CHECK(tty.CodepointAt(0, 1) == 'I');
  CHECK(tty.CellForeground(0, 1) == TextColor::Accent);
  CHECK(tty.CellBackground(0, 1) == TextColor::Black);
  tty << "\x1b[mJ";
  CHECK(tty.Foreground() == TextColor::Black);
  CHECK(tty.Background() == TextColor::White);
  tty << "\x1b[?25h";
  CHECK(tty.CursorVisible());
  tty << "\x1b[?25l";
  CHECK(!tty.CursorVisible());
  tty << "\x1b[?1049hX";
  CHECK(tty.CursorVisible() == false);
  /* 未知 SGR 参数不应破坏后续字符 */
  tty << "\x1b[5;999mY";
  CHECK(tty.CodepointAt(2, 1) == 'X');
  CHECK(tty.CodepointAt(3, 1) == 'Y');
}

void TestUtf8AndEscapeStreams()
{
  FakeSink sink(32, 18);
  Terminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  /* OSC 标题（BEL 结束）与字符集选择应被静默丢弃 */
  tty << "\x1b]0;TITLE\x07Z\x1b(BQ\x1b>R";
  CHECK(tty.CodepointAt(0, 0) == 'Z');
  CHECK(tty.CodepointAt(1, 0) == 'Q');
  CHECK(tty.CodepointAt(2, 0) == 'R');
  CHECK(tty.CursorColumn() == 3u && tty.CursorRow() == 0u);

  /* OSC 以 ST (ESC \) 结束；C1 8-bit 文本不产生可见字符 */
  tty << "\x1b]2;hello\x1b\\S";
  CHECK(tty.CodepointAt(3, 0) == 'S');

  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "A\xC3\xA9\xE4\xB8\xAD";
  CHECK(tty.CodepointAt(0, 0) == 'A');
  CHECK(tty.CodepointAt(1, 0) == 0x00E9u);
  CHECK(tty.CodepointAt(2, 0) == 0x4E2Du);
  CHECK(tty.CursorColumn() == 3u);
  /* 未提供 CJK 字形时以 '?' 回退渲染 */
  CHECK(tty.Present(false) == XH_STATUS_OK);
  const Font f = Font::Builtin8x8(1u);
  const Glyph *q = f.Find('?');
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, 16u + x, y) == (GlyphBit(q, x, y) != 0u));
    }
  }

  /* 跨 Feed 的多字节 UTF-8 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  const uint8_t part1[] = {0xE4u, 0xB8u};
  const uint8_t part2[] = {0xADu};
  CHECK(tty.Feed(part1, 2u) == XH_STATUS_OK);
  CHECK(tty.CursorColumn() == 0u);
  CHECK(tty.Feed(part2, 1u) == XH_STATUS_OK);
  CHECK(tty.CodepointAt(0, 0) == 0x4E2Du);
  CHECK(tty.CursorColumn() == 1u);

  /* 非法字节 / 截断序列 → U+FFFD */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  const uint8_t bad[] = {0xFFu, 'A', 0xE4u, 0xB8u, 'B'};
  CHECK(tty.Feed(bad, sizeof(bad)) == XH_STATUS_OK);
  CHECK(tty.CodepointAt(0, 0) == 0xFFFDu);
  CHECK(tty.CodepointAt(1, 0) == 'A');
  CHECK(tty.CodepointAt(2, 0) == 0xFFFDu);
  CHECK(tty.CodepointAt(3, 0) == 'B');
  /* 溢出/代理项 / 过长编码 → U+FFFD，不进入栅格为非法码点 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  const uint8_t overlong[] = {0xC0u, 0xAFu, 0xE0u, 0x80u, 0xAFu, 0xEDu, 0xA0u, 0x80u, 0xF4u, 0x90u, 0x80u, 0x80u};
  CHECK(tty.Feed(overlong, sizeof(overlong)) == XH_STATUS_OK);
  for (uint16_t c = 0; c < 4u; ++c) {
    CHECK(tty.CodepointAt(c, 0) == 0xFFFDu);
  }

  /* CSI 分片跨 Feed */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  const uint8_t csi1[] = {0x1Bu, '[', '3'};
  const uint8_t csi2[] = {'1', 'm', 'R'};
  CHECK(tty.Feed(csi1, sizeof(csi1)) == XH_STATUS_OK);
  CHECK(tty.CursorColumn() == 0u);
  CHECK(tty.Feed(csi2, sizeof(csi2)) == XH_STATUS_OK);
  CHECK(tty.CodepointAt(0, 0) == 'R');
  CHECK(tty.CellForeground(0, 0) == TextColor::Accent);
  CHECK(tty.Feed(nullptr, 1u) == XH_STATUS_PTR_NULL);
  CHECK(tty.Feed(nullptr, 0u) == XH_STATUS_OK);
}

void TestCustomFontAndRenderErrors()
{
  static const uint16_t chinese_rows[16] = {
      0x8000u, 0x8000u, 0xFFFFu, 0x8000u, 0x8000u, 0x8000u, 0x8000u, 0x8000u,
      0x8000u, 0x8000u, 0x8000u, 0x8000u, 0x8000u, 0x8000u, 0x8000u, 0xFFFFu};
  static const Glyph glyphs[1] = {{0x4E2Du, chinese_rows}};
  const Font font(glyphs, 1, 16, 16, 1);
  FakeSink sink(64, 36); /* 4 列 x 2 行（16px 字形 + 1px line_gap = 17px 行距） */
  Terminal::Config cfg;
  cfg.font = &font;
  cfg.cursor_visible = true;
  cfg.foreground = TextColor::Black;
  cfg.background = TextColor::White;
  Terminal tty(cfg);
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  CHECK(tty.Columns() == 4u && tty.Rows() == 2u);
  CHECK(tty.CursorVisible());
  tty << "\xE4\xB8\xAD";
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 16u; ++y) {
    for (uint32_t x = 0; x < 16u; ++x) {
      const bool expected = (GlyphBit(&glyphs[0], x, y) != 0u) ||
                            (tty.CursorColumn() == 0u && false);
      if (y == 15u && x < 16u) {
        /* 可见光标在第一格底部下划线，整行仍为亮；其余行按字模 */
        CHECK(sink.Pixel(BitmapLayer::Primary, x, y));
      } else {
        CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == expected);
      }
    }
  }
  CHECK(sink.Pixel(BitmapLayer::Primary, 16u, 0u) == false);

  sink.fail_begin = true;
  CHECK(tty.Present(false) == XH_STATUS_FAILED);
  sink.fail_begin = false;
  sink.fail_commit = true;
  CHECK(tty.Present(false) == XH_STATUS_FAILED);
  CHECK(tty.Dirty()); /* 提交失败仍保持 dirty，便于重试 */
  sink.fail_commit = false;
  CHECK(tty.Present(false) == XH_STATUS_OK);
}

void TestTextStreamNumbers()
{
  FakeSink sink(256, 36); /* 32 列 x 4 行（行距 9px） */
  LightTerminal tty;
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << 0 << ' ' << -42 << ' ' << 4294967295u;
  const char expected1[] = "0 -42 4294967295";
  for (uint16_t i = 0; i < static_cast<uint16_t>(sizeof(expected1) - 1u); ++i) {
    CHECK(tty.CodepointAt(i, 0) == static_cast<uint32_t>(expected1[i]));
  }
  CHECK(!tty.Failed());
  tty.ClearScreen();
  tty << (-9223372036854775807LL - 1);
  const char expected2[] = "-9223372036854775808";
  for (uint16_t i = 0; i < 20u; ++i) {
    CHECK(tty.CodepointAt(i, 0) == static_cast<uint32_t>(expected2[i]));
  }
  tty.ClearScreen();
  tty << 18446744073709551615ULL << ' ' << 123L << ' ' << 456UL;
  const char expected3[] = "18446744073709551615 123 456";
  for (uint16_t i = 0; i < static_cast<uint16_t>(sizeof(expected3) - 1u); ++i) {
    CHECK(tty.CodepointAt(i, 0) == static_cast<uint32_t>(expected3[i]));
  }

  /* 对象自身即流：字符串、char 与全部整数重载可混合链式写入 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "a" << 'b' << ' ' << -5 << ' ' << 6u << ' ' << -7L << ' ' << 8UL << ' '
      << -9LL << ' ' << 10ULL << "\r\nnext";
  const char expected4[] = "ab -5 6 -7 8 -9 10";
  for (uint16_t i = 0; i < static_cast<uint16_t>(sizeof(expected4) - 1u); ++i) {
    CHECK(tty.CodepointAt(i, 0) == static_cast<uint32_t>(expected4[i]));
  }
  CHECK(tty.CodepointAt(0, 1) == 'n' && tty.CodepointAt(3, 1) == 't');
  CHECK(tty.CursorColumn() == 4u && tty.CursorRow() == 1u);
  CHECK(!tty.Failed());

  /* Put / Write 原始字节：UTF-8 与 TTY 转义原样进入解析器 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  static const char kRed[] = "\x1b[31mR\x1b[0m";
  tty.Put('P').Put(' ').Write(kRed, static_cast<uint32_t>(sizeof(kRed) - 1u));
  CHECK(tty.CodepointAt(0, 0) == 'P');
  CHECK(tty.CodepointAt(1, 0) == ' ');
  CHECK(tty.CodepointAt(2, 0) == 'R');
  CHECK(tty.CellForeground(2, 0) == TextColor::Accent);
  const uint8_t bytes[] = {0xC3u, 0xA9u, 'O', 'K'};
  tty.Write(bytes, static_cast<uint32_t>(sizeof(bytes)));
  CHECK(tty.CodepointAt(3, 0) == 0x00E9u);
  CHECK(tty.CodepointAt(4, 0) == 'O' && tty.CodepointAt(5, 0) == 'K');
  CHECK(!tty.Failed());

  /* 未 Begin 时写入失败置 Failed（不抛异常）；ClearError 后可再次尝试 */
  LightTerminal unbound;
  CHECK(!unbound.Failed());
  unbound << "x";
  CHECK(unbound.Failed());
  CHECK(unbound.CodepointAt(0, 0) == ' ');
  unbound.ClearError();
  CHECK(!unbound.Failed());
  unbound.Put('y');
  CHECK(unbound.Failed()); /* 仍未绑定，继续失败 */
  unbound.ClearError();
  CHECK(!unbound.Failed());
  CHECK(unbound.Begin(&sink) == XH_STATUS_OK);
  unbound << "z";
  CHECK(!unbound.Failed());
  CHECK(unbound.CodepointAt(0, 0) == 'z');

  /* 空字符串指针与 Feed 一致：置错误但不破坏终端 */
  LightTerminal null_text;
  CHECK(null_text.Begin(&sink) == XH_STATUS_OK);
  const char *no_text = nullptr;
  null_text << no_text;
  CHECK(null_text.Failed());
  null_text.ClearError();
  null_text << "ok";
  CHECK(!null_text.Failed() && null_text.CodepointAt(0, 0) == 'o');

  /* TextStream 本身仍是只依赖 TerminalCore* 的通用轻量流 */
  TerminalCore core;
  TextStream generic(&core);
  generic << "g" << 1;
  CHECK(generic.Failed());
  generic.ClearError();
  CHECK(!generic.Failed());
  CHECK(&generic.Put('p') == &generic);
}

/* 各重要字号（8/16/24/32px = 内置 8x8 整数倍 1..4）与粗体、斜体、下划线、删除线。 */
void TestSizesAndStyles()
{
  for (uint8_t scale = 1u; scale <= 4u; ++scale) {
    const Font font = Font::Builtin8x8(scale);
    const uint16_t cw = static_cast<uint16_t>(8u * scale);
    const uint16_t ch = static_cast<uint16_t>(8u * scale);
    const uint16_t pitch = static_cast<uint16_t>(ch + 1u);
    FakeSink sink(400, 300);
    Terminal tty;
    CHECK(tty.SetFont(font) == XH_STATUS_OK);
    CHECK(tty.Begin(&sink) == XH_STATUS_OK);
    CHECK(tty.RowPitch() == pitch);
    CHECK(tty.Columns() == static_cast<uint16_t>(400u / cw));
    CHECK(tty.Rows() == static_cast<uint16_t>(300u / pitch));
    CHECK(tty.SetFont(Font()) == XH_STATUS_ARG_ERR); /* 无效字体不破坏当前栅格 */
    CHECK(tty.RowPitch() == pitch);

    tty << "\x1b[0mN\x1b[0m\r\n"
           "\x1b[1mB\x1b[0m\r\n"
           "\x1b[3mI\x1b[0m\r\n"
           "\x1b[4mU\x1b[0m\r\n"
           "\x1b[9mS\x1b[0m\r\n"
           "\x1b[1;3;4;9mX\x1b[0m";
    CHECK(!tty.CellBold(0, 0) && !tty.CellItalic(0, 0) &&
          !tty.CellUnderline(0, 0) && !tty.CellStrike(0, 0));
    CHECK(tty.CellBold(0, 1) && !tty.CellItalic(0, 1) &&
          !tty.CellUnderline(0, 1) && !tty.CellStrike(0, 1));
    CHECK(!tty.CellBold(0, 2) && tty.CellItalic(0, 2) &&
          !tty.CellUnderline(0, 2) && !tty.CellStrike(0, 2));
    CHECK(!tty.CellBold(0, 3) && !tty.CellItalic(0, 3) &&
          tty.CellUnderline(0, 3) && !tty.CellStrike(0, 3));
    CHECK(!tty.CellBold(0, 4) && !tty.CellItalic(0, 4) &&
          !tty.CellUnderline(0, 4) && tty.CellStrike(0, 4));
    CHECK(tty.CellBold(0, 5) && tty.CellItalic(0, 5) &&
          tty.CellUnderline(0, 5) && tty.CellStrike(0, 5));
    /* 23/29 分别关闭斜体/删除线，不影响其它样式 */
    tty << "\r\n\x1b[1;3;4;9m\x1b[23mY\x1b[29mZ\x1b[0m";
    CHECK(tty.CellBold(0, 6) && !tty.CellItalic(0, 6) &&
          tty.CellUnderline(0, 6) && tty.CellStrike(0, 6));
    CHECK(tty.CellBold(1, 6) && !tty.CellItalic(1, 6) &&
          tty.CellUnderline(1, 6) && !tty.CellStrike(1, 6));
    CHECK(tty.Present(false) == XH_STATUS_OK);

    /* 删除线在字形中部整格贯通；下划线在底行贯通；行间 gap 为空白。 */
    const uint16_t strike_y = static_cast<uint16_t>(4u * pitch + (ch - 1u) / 2u);
    const uint16_t underline_y = static_cast<uint16_t>(3u * pitch + ch - 1u);
    for (uint16_t x = 0; x < cw; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, strike_y));
      CHECK(sink.Pixel(BitmapLayer::Primary, x, underline_y));
    }
    for (uint16_t row = 0; row < 7u; ++row) {
      const uint16_t gap_y = static_cast<uint16_t>(row * pitch + ch);
      for (uint16_t x = 0; x < 400u; ++x) {
        CHECK(!sink.Pixel(BitmapLayer::Primary, x, gap_y));
      }
    }

    /* 斜体：'I' 顶行向右倾斜 scale 像素（正常位置空白、右移后点亮）。 */
    const Glyph *gi = font.Find('I');
    CHECK(gi != nullptr);
    uint32_t first_col = 0u;
    while ((first_col < 8u) && (GlyphBit(gi, first_col, 0u) == 0u)) {
      ++first_col;
    }
    CHECK(first_col < 8u);
    const uint16_t italic_top = static_cast<uint16_t>(2u * pitch);
    CHECK(!sink.Pixel(BitmapLayer::Primary, first_col * scale, italic_top));
    CHECK(sink.Pixel(BitmapLayer::Primary, first_col * scale + scale, italic_top));
  }
}

/* 原生分辨率字库：12/16/20/24/32px 各自独立的字形，不是 8x8 放大。 */
void TestNativeFonts()
{
  struct Spec {
    uint8_t size;
    uint8_t glyph_width;
    uint8_t advance;
  };
  static const Spec specs[5] = {{12u, 6u, 9u},
                                {16u, 8u, 9u},
                                {20u, 10u, 12u},
                                {24u, 12u, 14u},
                                {32u, 16u, 17u}};
  CHECK(!Font::BuiltinMono(8u).Valid());
  CHECK(!Font::BuiltinMono(28u).Valid());
  for (uint32_t i = 0; i < 5u; ++i) {
    const Spec &sp = specs[i];
    const Font font = Font::BuiltinMono(sp.size);
    CHECK(font.Valid());
    CHECK(font.GlyphWidth() == sp.glyph_width);
    CHECK(font.GlyphHeight() == sp.size);
    CHECK(font.CellWidth() == sp.advance);
    CHECK(font.CellHeight() == sp.size);
    CHECK(font.Scale() == 1u);
    CHECK(font.IsNativeMono());
    CHECK(font.GlyphCount() == 95u);
    for (uint32_t cp = 0x20u; cp <= 0x7Eu; ++cp) {
      const Glyph *g = font.Find(cp);
      CHECK(g != nullptr && g->codepoint == cp && g->rows != nullptr);
      if ((g == nullptr) || (cp == static_cast<uint32_t>(' '))) {
        continue;
      }
      bool has_ink = false;
      for (uint32_t y = 0; y < sp.size; ++y) {
        if (g->rows[y] != 0u) {
          has_ink = true;
          break;
        }
      }
      CHECK(has_ink);
    }

    FakeSink sink(400, 300);
    Terminal tty;
    CHECK(tty.SetFont(font) == XH_STATUS_OK);
    CHECK(tty.Begin(&sink) == XH_STATUS_OK);
    CHECK(tty.RowPitch() == static_cast<uint16_t>(sp.size + 1u));
    CHECK(tty.Columns() == static_cast<uint16_t>(400u / sp.advance));
    CHECK(tty.Rows() == static_cast<uint16_t>(300u / (sp.size + 1u)));
    tty << "M";
    CHECK(tty.Present(false) == XH_STATUS_OK);
    const Glyph *m = font.Find('M');
    CHECK(m != nullptr);
    const uint8_t normal_grow = (sp.size < 32u) ? 1u : 0u;
    for (uint32_t y = 0; y < sp.size; ++y) {
      for (uint32_t x = 0; x < sp.advance; ++x) {
        bool expected = false;
        if ((x < sp.glyph_width) && (GlyphBit(m, x, y) != 0u)) {
          expected = true;
        }
        for (uint32_t k = 1u; k <= normal_grow; ++k) {
          if ((x >= k) && (x - k < sp.glyph_width) &&
              (GlyphBit(m, x - k, y) != 0u)) {
            expected = true;
          }
        }
        CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == expected);
      }
    }

    /* 粗体权重：12~24px 薄字模常规经最小笔画补偿后为2px，粗体再右扩2px成3px；
       32px 常规2px，粗体右扩2px成4px（旧实现为3px，约加厚33%）。 */
    CHECK(tty.Begin(&sink) == XH_STATUS_OK);
    tty << "\x1b[1mI\x1b[0m";
    CHECK(tty.Present(false) == XH_STATUS_OK);
    const Glyph *gi = font.Find('I');
    CHECK(gi != nullptr);
    const uint32_t stem_row = sp.size / 2u; /* 'I' 中段竖直笔画所在行 */
    const uint16_t stem_bits = gi->rows[stem_row];
    uint32_t stem_first = 0u;
    while ((stem_first < sp.glyph_width) &&
           (((stem_bits >> (15u - stem_first)) & 1u) == 0u)) {
      ++stem_first;
    }
    uint32_t stem_last = stem_first;
    while ((stem_last + 1u < sp.glyph_width) &&
           (((stem_bits >> (15u - (stem_last + 1u))) & 1u) != 0u)) {
      ++stem_last;
    }
    const uint32_t stem_width = stem_last - stem_first + 1u;
    CHECK(stem_width == (sp.size == 32u ? 2u : 1u));
    const uint32_t bold_extra = 2u;
    for (uint32_t x = 0; x < sp.advance; ++x) {
      const bool expected =
          (x >= stem_first) && (x <= stem_last + bold_extra);
      CHECK(sink.Pixel(BitmapLayer::Primary, x, stem_row) == expected);
    }

    /* 12px 高密度小写 m（竖笔间隔仅1px）：补偿/加粗不能填死字腔。 */
    if (sp.size == 12u) {
      CHECK(tty.Begin(&sink) == XH_STATUS_OK);
      tty << "m";
      CHECK(tty.Present(false) == XH_STATUS_OK);
      CHECK(sink.Pixel(BitmapLayer::Primary, 0u, 5u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 1u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 2u, 5u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 3u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 4u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 5u, 5u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 6u, 5u));
      /* 密集12px m：内竖笔保1px字腔，只允许最右笔画向右增厚，不糊成黑块。 */
      CHECK(sink.Pixel(BitmapLayer::Primary, 4u, 4u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 5u, 4u));
      CHECK(tty.Begin(&sink) == XH_STATUS_OK);
      tty << "\x1b[1mm";
      CHECK(tty.Present(false) == XH_STATUS_OK);
      CHECK(sink.Pixel(BitmapLayer::Primary, 0u, 5u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 1u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 2u, 5u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 3u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 4u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 5u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 6u, 5u));
      CHECK(!sink.Pixel(BitmapLayer::Primary, 7u, 5u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 4u, 4u));
      CHECK(sink.Pixel(BitmapLayer::Primary, 5u, 4u));

      /* X 是稀疏字形（窄间隙行数不足阈值）：整字统一增厚，三行/四行一致，
         交叉处连成实体，不因逐行限制出现白线或白洞。 */
      CHECK(tty.Begin(&sink) == XH_STATUS_OK);
      tty << "X";
      CHECK(tty.Present(false) == XH_STATUS_OK);
      for (uint32_t x = 0; x < 6u; ++x) {
        CHECK(sink.Pixel(BitmapLayer::Primary, x, 2u) ==
              ((x == 0u) || (x == 1u) || (x == 4u) || (x == 5u)));
        CHECK(sink.Pixel(BitmapLayer::Primary, x, 4u) ==
              ((x >= 1u) && (x <= 4u)));
      }
      CHECK(tty.Begin(&sink) == XH_STATUS_OK);
      tty << "\x1b[1mX";
      CHECK(tty.Present(false) == XH_STATUS_OK);
      for (uint32_t x = 0; x < 8u; ++x) {
        CHECK(sink.Pixel(BitmapLayer::Primary, x, 2u) ==
              ((x == 0u) || (x == 1u) || (x == 2u) || (x == 4u) ||
               (x == 5u) || (x == 6u)));
        CHECK(sink.Pixel(BitmapLayer::Primary, x, 4u) ==
              ((x >= 1u) && (x <= 5u)));
      }
    }

    /* 运行中切到下一档：栅格重算并清屏，旧单元不残留。 */
    const Font next = Font::BuiltinMono(sp.size == 32u ? 12u : static_cast<uint8_t>(sp.size + 4u));
    if (next.Valid()) {
      CHECK(tty.SetFont(next) == XH_STATUS_OK);
      CHECK(tty.CodepointAt(0, 0) == ' ');
      CHECK(tty.RowPitch() == static_cast<uint16_t>(next.GlyphHeight() + 1u));
      CHECK(tty.Columns() == static_cast<uint16_t>(400u / next.CellWidth()));
    }
  }

  /* 紧凑步进下的斜体溢出：8x8 满格自定义字形 + advance=8，顶行斜体右移1px，
     最右像素必须叠加到下一格 x=8，不能被单元边界截断，也不能被空白格背景擦掉。 */
  static const uint16_t full_rows[8] = {0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
                                         0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu};
  static const Glyph full_glyph[1] = {{'W', full_rows}};
  const Font tight(full_glyph, 1u, 8u, 8u, 1u, 8u);
  CHECK(tight.Valid() && tight.CellWidth() == 8u);
  FakeSink tight_sink(32, 18);
  Terminal::Config tight_cfg;
  tight_cfg.font = &tight;
  Terminal tight_tty(tight_cfg);
  CHECK(tight_tty.Begin(&tight_sink) == XH_STATUS_OK);
  tight_tty << "\x1b[3mW";
  CHECK(tight_tty.Present(false) == XH_STATUS_OK);
  CHECK(!tight_sink.Pixel(BitmapLayer::Primary, 0u, 0u));
  for (uint32_t x = 1u; x <= 8u; ++x) {
    CHECK(tight_sink.Pixel(BitmapLayer::Primary, x, 0u)); /* x=8 为邻格溢出 */
  }
}

/* 白/黑/红三色前景与背景：整体画布切换、局部选区/整行高亮、白色文字与 SGR。 */
void TestBackgroundHighlighting()
{
  FakeSink sink(128, 36); /* 16 列 x 4 行 */
  Terminal tty;
  const Font f = Font::Builtin8x8(1u);
  const Glyph *gw = f.Find('W');
  const Glyph *gr = f.Find('R');
  const Glyph *gb = f.Find('B');
  const Glyph *gh = f.Find('H');
  const Glyph *gn = f.Find('N');
  CHECK(tty.SetForeground(static_cast<TextColor>(9u)) == XH_STATUS_ARG_ERR);
  CHECK(tty.SetBackground(static_cast<TextColor>(9u)) == XH_STATUS_ARG_ERR);
  CHECK(tty.SetOutputBackground(static_cast<TextColor>(9u)) == XH_STATUS_ARG_ERR);
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);

  /* 白色文字：默认白底下天然隐形，但颜色状态真实保存；切黑底后变为白字挖空。 */
  CHECK(tty.SetForeground(TextColor::White) == XH_STATUS_OK);
  tty << "WHITE";
  for (uint32_t c = 0; c < 5u; ++c) {
    CHECK(tty.CellForeground(c, 0) == TextColor::White);
    CHECK(tty.CellBackground(c, 0) == TextColor::White);
  }
  CHECK(tty.Present(false) == XH_STATUS_OK);
  CHECK(!sink.Pixel(BitmapLayer::Primary, 0u, 0u));
  CHECK(!sink.Pixel(BitmapLayer::Accent, 0u, 0u));

  /* 整个输出区域背景切换：黑底白字。 */
  CHECK(tty.SetOutputBackground(TextColor::Black) == XH_STATUS_OK);
  CHECK(tty.Background() == TextColor::Black);
  for (uint32_t r = 0; r < 4u; ++r) {
    for (uint32_t c = 0; c < 16u; ++c) {
      CHECK(tty.CellBackground(c, r) == TextColor::Black);
    }
  }
  CHECK(tty.CellForeground(0, 0) == TextColor::White);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == (GlyphBit(gw, x, y) == 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }
  CHECK(sink.Pixel(BitmapLayer::Primary, 120u, 0u)); /* 空白区域也是黑底 */

  /* 整个输出区域背景切换：红底白字（Accent 层挖空白字，Primary 全无墨）。 */
  CHECK(tty.SetOutputBackground(TextColor::Accent) == XH_STATUS_OK);
  CHECK(tty.Background() == TextColor::Accent);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == (GlyphBit(gw, x, y) == 0u));
    }
  }
  CHECK(sink.Pixel(BitmapLayer::Accent, 120u, 0u));

  /* 切回白底：白底白字重新隐形，双层皆无墨，说明背景是真正重涂而非只改新单元。 */
  CHECK(tty.SetOutputBackground(TextColor::White) == XH_STATUS_OK);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }

  /* 写入时局部高亮：同一行内 "Hi " 白底、RED 红底白字、B 黑底白字、"!" 白底。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  CHECK(tty.SetForeground(TextColor::White) == XH_STATUS_OK);
  tty << "Hi ";
  CHECK(tty.SetBackground(TextColor::Accent) == XH_STATUS_OK);
  tty << "RED";
  CHECK(tty.SetBackground(TextColor::Black) == XH_STATUS_OK);
  tty << "B";
  CHECK(tty.SetBackground(TextColor::White) == XH_STATUS_OK);
  tty << "!";
  for (uint32_t c = 0; c < 8u; ++c) {
    CHECK(tty.CellForeground(c, 0) == TextColor::White);
  }
  for (uint32_t c = 0; c < 3u; ++c) {
    CHECK(tty.CellBackground(c, 0) == TextColor::White);
  }
  for (uint32_t c = 3u; c < 6u; ++c) {
    CHECK(tty.CellBackground(c, 0) == TextColor::Accent);
  }
  CHECK(tty.CellBackground(6, 0) == TextColor::Black);
  CHECK(tty.CellBackground(7, 0) == TextColor::White);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }
  /* 第4个单元 'R'：红底，白字在 Accent 层挖空。 */
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 24u; x < 32u; ++x) {
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) ==
            (GlyphBit(gr, x - 24u, y) == 0u));
    }
  }
  /* 第7个单元 'B'：黑底，白字在 Primary 层挖空。 */
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 48u; x < 56u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) ==
            (GlyphBit(gb, x - 48u, y) == 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }

  /* 已写文本的部分选区高亮：Hello [World] 只改第6~10列背景为红，文字仍黑。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "Hello World";
  CHECK(tty.HighlightRange(6u, 0u, 5u, TextColor::Accent) == XH_STATUS_OK);
  CHECK(tty.HighlightRange(0u, 0u, 0u, TextColor::Accent) == XH_STATUS_OK);
  CHECK(tty.HighlightRange(16u, 0u, 1u, TextColor::Accent) == XH_STATUS_OUT_OF_RANGE);
  CHECK(tty.HighlightRange(0u, 4u, 1u, TextColor::Accent) == XH_STATUS_OUT_OF_RANGE);
  CHECK(tty.HighlightRange(0u, 0u, 1u, static_cast<TextColor>(9u)) == XH_STATUS_ARG_ERR);
  CHECK(tty.HighlightRange(0u, 1u, 1u, TextColor::Black) == XH_STATUS_OK);
  /* 提交后新行的黑底回显到上一个空白行；清回白底便于独立验证第一行。 */
  CHECK(tty.HighlightLine(1u, TextColor::White) == XH_STATUS_OK);
  for (uint32_t c = 0; c < 16u; ++c) {
    const TextColor expected = (c >= 6u && c <= 10u) ? TextColor::Accent : TextColor::White;
    CHECK(tty.CellBackground(c, 0) == expected);
  }
  CHECK(tty.CellForeground(6, 0) == TextColor::Black);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  /* 'H' 仍为普通黑字白底。 */
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == (GlyphBit(gh, x, y) != 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }
  /* 第7个单元 'W'：红底黑字 -> Primary 字形，Accent 为字形补集。 */
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 48u; x < 56u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) == (GlyphBit(gw, x - 48u, y) != 0u));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == (GlyphBit(gw, x - 48u, y) == 0u));
    }
  }

  /* 已写文本整行高亮：一行为红底白字，未写字的列仍铺红底；另一行黑底。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  CHECK(tty.SetForeground(TextColor::White) == XH_STATUS_OK);
  tty << "L";
  CHECK(tty.HighlightLine(0u, TextColor::Accent) == XH_STATUS_OK);
  CHECK(tty.HighlightLine(1u, TextColor::Black) == XH_STATUS_OK);
  CHECK(tty.HighlightLine(4u, TextColor::Accent) == XH_STATUS_OUT_OF_RANGE);
  CHECK(tty.HighlightLine(0u, static_cast<TextColor>(9u)) == XH_STATUS_ARG_ERR);
  for (uint32_t c = 0; c < 16u; ++c) {
    CHECK(tty.CellBackground(c, 0) == TextColor::Accent);
    CHECK(tty.CellBackground(c, 1) == TextColor::Black);
  }
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 32u; ++x) {
      const Glyph *gl = f.Find('L');
      const uint32_t local_x = x % 8u;
      const bool glyph_on = (x < 8u) && (GlyphBit(gl, local_x, y) != 0u);
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == !glyph_on);
    }
  }
  for (uint32_t ry = 0; ry < 8u; ++ry) {
    const uint32_t y = 9u + ry; /* 第二行字形带（行距 9px） */
    for (uint32_t x = 8u; x < 128u; x += 7u) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }

  /* 等价 ANSI：白字红底仅对选中字符生效，49/39 恢复默认黑白。 */
  CHECK(tty.Begin(&sink) == XH_STATUS_OK);
  tty << "\x1b[37;41mH\x1b[49;39mN";
  CHECK(tty.CellForeground(0, 0) == TextColor::White);
  CHECK(tty.CellBackground(0, 0) == TextColor::Accent);
  CHECK(tty.CellForeground(1, 0) == TextColor::Black);
  CHECK(tty.CellBackground(1, 0) == TextColor::White);
  CHECK(tty.Present(false) == XH_STATUS_OK);
  for (uint32_t y = 0; y < 8u; ++y) {
    for (uint32_t x = 0; x < 8u; ++x) {
      CHECK(!sink.Pixel(BitmapLayer::Primary, x, y));
      CHECK(sink.Pixel(BitmapLayer::Accent, x, y) == (GlyphBit(gh, x, y) == 0u));
    }
    for (uint32_t x = 8u; x < 16u; ++x) {
      CHECK(sink.Pixel(BitmapLayer::Primary, x, y) ==
            (GlyphBit(gn, x - 8u, y) != 0u));
      CHECK(!sink.Pixel(BitmapLayer::Accent, x, y));
    }
  }
}

}  // namespace

int main()
{
  TestFont();
  TestBegin();
  TestBasicRender();
  TestColorsAndAttributes();
  TestScrollAndControl();
  TestCsiAndErase();
  TestSgrParser();
  TestUtf8AndEscapeStreams();
  TestCustomFontAndRenderErrors();
  TestTextStreamNumbers();
  TestSizesAndStyles();
  TestNativeFonts();
  TestBackgroundHighlighting();
  if (g_failures == 0) {
    std::printf("test_textlib: ALL PASS\n");
    return 0;
  }
  std::printf("test_textlib: %d FAILURE(S)\n", g_failures);
  return 1;
}
