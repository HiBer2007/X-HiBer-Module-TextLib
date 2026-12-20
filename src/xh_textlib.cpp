/**
 * @file    xh_textlib.cpp
 * @brief   X-HiBer-Module-TextLib 实现：字库、UTF-8/TTY 解析、字符栅格、流式渲染。
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 */
#include "xh_textlib.hpp"

#include <cstring>

namespace XH {
namespace TEXT {
inline namespace v1 {

namespace {

#include "xh_font8x8.inc"

constexpr uint32_t kCodepointMask = 0x1FFFFFu;
constexpr uint32_t kFgShift = 21u;
constexpr uint32_t kBgShift = 23u;
constexpr uint32_t kBoldBit = 1u << 25;
constexpr uint32_t kUnderlineBit = 1u << 26;
constexpr uint32_t kItalicBit = 1u << 27;
constexpr uint32_t kStrikeBit = 1u << 28;
constexpr uint32_t kReplacement = 0xFFFDu;
constexpr uint32_t kMaxCodepoint = 0x10FFFFu;

uint8_t ColorBits(TextColor color)
{
  return static_cast<uint8_t>(color) & 0x03u;
}

}  // namespace

/* ------------------------------------------------------------------------- */
/* Font                                                                      */
/* ------------------------------------------------------------------------- */

Font::Font(const Glyph *glyphs, uint16_t glyph_count, uint8_t glyph_width,
           uint8_t glyph_height, uint8_t scale, uint8_t advance, bool native_mono)
    : glyphs_(glyphs),
      glyph_count_(glyph_count),
      glyph_width_(glyph_width),
      glyph_height_(glyph_height),
      scale_(scale == 0u ? 1u : scale)
{
  native_mono_ = native_mono;
  if ((glyph_width_ > 16u) || (glyph_height_ == 0u) || (glyph_width_ == 0u)) {
    glyphs_ = nullptr;
    glyph_count_ = 0;
    glyph_width_ = glyph_height_ = 0;
    cell_width_ = cell_height_ = 0;
    return;
  }
  const uint32_t cw = static_cast<uint32_t>(glyph_width_) * scale_;
  const uint32_t ch = static_cast<uint32_t>(glyph_height_) * scale_;
  const uint32_t cellw = (advance == 0u) ? cw : static_cast<uint32_t>(advance);
  if ((cw > 255u) || (ch > 255u) || (cellw < cw) || (cellw > 255u)) {
    glyphs_ = nullptr;
    glyph_count_ = 0;
    glyph_width_ = glyph_height_ = 0;
    cell_width_ = cell_height_ = 0;
    return;
  }
  cell_width_ = static_cast<uint8_t>(cellw);
  cell_height_ = static_cast<uint8_t>(ch);
  sorted_ = true;
  for (uint16_t i = 1u; i < glyph_count_; ++i) {
    if (glyphs_[i - 1u].codepoint >= glyphs_[i].codepoint) {
      sorted_ = false;
      break;
    }
  }
}

Font Font::Builtin8x8(uint8_t scale)
{
  return Font(kFont8x8Glyphs, static_cast<uint16_t>(sizeof(kFont8x8Glyphs) / sizeof(kFont8x8Glyphs[0])),
              8u, 8u, scale);
}

const Glyph *Font::Find(uint32_t codepoint) const
{
  if ((glyphs_ == nullptr) || (glyph_count_ == 0u)) {
    return nullptr;
  }
  if (sorted_) {
    uint16_t lo = 0u;
    uint16_t hi = glyph_count_;
    while (lo < hi) {
      const uint16_t mid = static_cast<uint16_t>(lo + (hi - lo) / 2u);
      if (glyphs_[mid].codepoint == codepoint) {
        return &glyphs_[mid];
      }
      if (glyphs_[mid].codepoint < codepoint) {
        lo = static_cast<uint16_t>(mid + 1u);
      } else {
        hi = mid;
      }
    }
    if (codepoint == static_cast<uint32_t>('?')) {
      return nullptr;
    }
    lo = 0u;
    hi = glyph_count_;
    while (lo < hi) {
      const uint16_t mid = static_cast<uint16_t>(lo + (hi - lo) / 2u);
      if (glyphs_[mid].codepoint == static_cast<uint32_t>('?')) {
        return &glyphs_[mid];
      }
      if (glyphs_[mid].codepoint < static_cast<uint32_t>('?')) {
        lo = static_cast<uint16_t>(mid + 1u);
      } else {
        hi = mid;
      }
    }
    return nullptr;
  }
  for (uint16_t i = 0; i < glyph_count_; ++i) {
    if (glyphs_[i].codepoint == codepoint) {
      return &glyphs_[i];
    }
  }
  if (codepoint != static_cast<uint32_t>('?')) {
    for (uint16_t i = 0; i < glyph_count_; ++i) {
      if (glyphs_[i].codepoint == static_cast<uint32_t>('?')) {
        return &glyphs_[i];
      }
    }
  }
  return nullptr;
}

/* ------------------------------------------------------------------------- */
/* TextStream                                                                 */
/* ------------------------------------------------------------------------- */

TextStream &TextStream::Fail()
{
  failed_ = true;
  return *this;
}

TextStream &TextStream::Write(const uint8_t *data, uint32_t len)
{
  if ((owner_ == nullptr) || (owner_->Feed(data, len) != XH_STATUS_OK)) {
    return Fail();
  }
  return *this;
}

TextStream &TextStream::Write(const char *data, uint32_t len)
{
  return Write(reinterpret_cast<const uint8_t *>(data), len);
}

TextStream &TextStream::Put(char ch)
{
  const uint8_t byte = static_cast<uint8_t>(ch);
  return Write(&byte, 1u);
}

TextStream &TextStream::operator<<(const char *text)
{
  if (text == nullptr) {
    return Fail();
  }
  return Write(text, static_cast<uint32_t>(std::strlen(text)));
}

TextStream &TextStream::operator<<(char ch)
{
  return Put(ch);
}

namespace {

TextStream &WriteUnsigned(TextStream &stream, uint64_t value)
{
  char buf[24];
  uint32_t n = 0u;
  do {
    buf[n++] = static_cast<char>('0' + (value % 10u));
    value /= 10u;
  } while (value != 0u);
  char out[24];
  for (uint32_t i = 0u; i < n; ++i) {
    out[i] = buf[n - 1u - i];
  }
  stream.Write(out, n);
  return stream;
}

TextStream &WriteSigned(TextStream &stream, int64_t value)
{
  if (value < 0) {
    stream.Put('-');
    const uint64_t mag =
        static_cast<uint64_t>(-(value + 1)) + 1u; /* 避免 INT64_MIN 溢出 */
    return WriteUnsigned(stream, mag);
  }
  return WriteUnsigned(stream, static_cast<uint64_t>(value));
}

}  // namespace

TextStream &TextStream::operator<<(int value) { return WriteSigned(*this, value); }
TextStream &TextStream::operator<<(unsigned int value) { return WriteUnsigned(*this, value); }
TextStream &TextStream::operator<<(long value) { return WriteSigned(*this, value); }
TextStream &TextStream::operator<<(unsigned long value) { return WriteUnsigned(*this, value); }
TextStream &TextStream::operator<<(long long value) { return WriteSigned(*this, value); }
TextStream &TextStream::operator<<(unsigned long long value) { return WriteUnsigned(*this, value); }

/* ------------------------------------------------------------------------- */
/* TerminalCore: lifecycle/state                                             */
/* ------------------------------------------------------------------------- */

TerminalCore::TerminalCore() : TerminalCore(Config{}) {}

TerminalCore::TerminalCore(const Config &cfg)
    : cfg_(cfg),
      font_(cfg.font != nullptr ? *cfg.font : Font::Builtin8x8(1u)),
      fg_(cfg.foreground),
      bg_(cfg.background),
      default_fg_(cfg.foreground),
      default_bg_(cfg.background),
      cursor_visible_(cfg.cursor_visible),
      auto_wrap_(cfg.auto_wrap)
{
  if (cfg_.tab_width == 0u) {
    cfg_.tab_width = 8u;
  }
  Reset();
}

TerminalCore::~TerminalCore() = default;

void TerminalCore::Reset()
{
  fg_ = default_fg_;
  bg_ = default_bg_;
  bold_ = false;
  underline_ = false;
  italic_ = false;
  strike_ = false;
  inverse_ = false;
  cursor_col_ = 0;
  cursor_row_ = 0;
  saved_col_ = 0;
  saved_row_ = 0;
  wrap_pending_ = false;
  dirty_ = true;
  parse_state_ = ParseState::Ground;
  param_count_ = 0;
  current_param_ = 0;
  have_param_ = false;
  private_qmark_ = false;
  private_gt_ = false;
  utf8_cp_ = 0;
  utf8_min_ = 0;
  utf8_remaining_ = 0;
  const uint32_t total = static_cast<uint32_t>(cols_) * rows_;
  for (uint32_t i = 0; i < total && i < XH_TEXT_MAX_CELLS; ++i) {
    cells_[i] = Pack(static_cast<uint32_t>(' '), default_fg_, default_bg_, false, false);
  }
}

XH_Status TerminalCore::Begin(BitmapSink *sink)
{
  if (sink == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  if (!font_.Valid()) {
    return XH_STATUS_STATE_ERR;
  }
  if ((sink->Width() == 0u) || (sink->Height() == 0u)) {
    return XH_STATUS_SIZE_ERR;
  }
  const uint32_t cols = sink->Width() / font_.CellWidth();
  const uint32_t rows = sink->Height() /
                        (static_cast<uint32_t>(font_.CellHeight()) + cfg_.line_gap);
  if ((cols == 0u) || (rows == 0u) || (cols > 0xFFFFu) || (rows > 0xFFFFu)) {
    return XH_STATUS_SIZE_ERR;
  }
  if (cols * rows > XH_TEXT_MAX_CELLS) {
    return XH_STATUS_OUT_OF_RANGE;
  }
  if (((static_cast<uint32_t>(sink->Width()) + 7u) / 8u) > XH_TEXT_MAX_ROW_BYTES) {
    return XH_STATUS_OUT_OF_RANGE;
  }
  sink_ = sink;
  pixel_width_ = sink->Width();
  pixel_height_ = sink->Height();
  cols_ = static_cast<uint16_t>(cols);
  rows_ = static_cast<uint16_t>(rows);
  Reset();
  return XH_STATUS_OK;
}

XH_Status TerminalCore::SetFont(const Font &font)
{
  if (!font.Valid()) {
    return XH_STATUS_ARG_ERR;
  }
  if (sink_ == nullptr) {
    font_ = font;
    return XH_STATUS_OK;
  }
  const uint32_t cols = sink_->Width() / font.CellWidth();
  const uint32_t rows = sink_->Height() /
                        (static_cast<uint32_t>(font.CellHeight()) + cfg_.line_gap);
  if ((cols == 0u) || (rows == 0u) || (cols > 0xFFFFu) || (rows > 0xFFFFu) ||
      (cols * rows > XH_TEXT_MAX_CELLS)) {
    return XH_STATUS_OUT_OF_RANGE;
  }
  font_ = font;
  cols_ = static_cast<uint16_t>(cols);
  rows_ = static_cast<uint16_t>(rows);
  Reset();
  return XH_STATUS_OK;
}

uint32_t TerminalCore::Pack(uint32_t cp, TextColor fg, TextColor bg, bool bold,
                        bool underline, bool italic, bool strike)
{
  return (cp & kCodepointMask) | (static_cast<uint32_t>(ColorBits(fg)) << kFgShift) |
         (static_cast<uint32_t>(ColorBits(bg)) << kBgShift) |
         (bold ? kBoldBit : 0u) | (underline ? kUnderlineBit : 0u) |
         (italic ? kItalicBit : 0u) | (strike ? kStrikeBit : 0u);
}

uint32_t TerminalCore::BlankCell() const
{
  return Pack(static_cast<uint32_t>(' '), default_fg_, bg_, false, false);
}

void TerminalCore::ClearScreen()
{
  const uint32_t total = static_cast<uint32_t>(cols_) * rows_;
  for (uint32_t i = 0; i < total && i < XH_TEXT_MAX_CELLS; ++i) {
    cells_[i] = BlankCell();
  }
  cursor_col_ = 0;
  cursor_row_ = 0;
  wrap_pending_ = false;
  dirty_ = true;
}

XH_Status TerminalCore::SetForeground(TextColor color)
{
  if (static_cast<uint8_t>(color) > static_cast<uint8_t>(TextColor::Accent)) {
    return XH_STATUS_ARG_ERR;
  }
  fg_ = color;
  return XH_STATUS_OK;
}

XH_Status TerminalCore::SetBackground(TextColor color)
{
  if (static_cast<uint8_t>(color) > static_cast<uint8_t>(TextColor::Accent)) {
    return XH_STATUS_ARG_ERR;
  }
  bg_ = color;
  return XH_STATUS_OK;
}

XH_Status TerminalCore::SetOutputBackground(TextColor color)
{
  if (static_cast<uint8_t>(color) > static_cast<uint8_t>(TextColor::Accent)) {
    return XH_STATUS_ARG_ERR;
  }
  default_bg_ = color;
  bg_ = color;
  const uint32_t bg_bits = static_cast<uint32_t>(ColorBits(color)) << kBgShift;
  const uint32_t total = static_cast<uint32_t>(cols_) * rows_;
  for (uint32_t i = 0; i < total && i < XH_TEXT_MAX_CELLS; ++i) {
    cells_[i] = (cells_[i] & ~(0x3u << kBgShift)) | bg_bits;
  }
  dirty_ = true;
  return XH_STATUS_OK;
}

XH_Status TerminalCore::HighlightRange(uint16_t col, uint16_t row, uint16_t count,
                                       TextColor background)
{
  if (static_cast<uint8_t>(background) > static_cast<uint8_t>(TextColor::Accent)) {
    return XH_STATUS_ARG_ERR;
  }
  if ((cols_ == 0u) || (rows_ == 0u) || (col >= cols_) || (row >= rows_)) {
    return XH_STATUS_OUT_OF_RANGE;
  }
  if (count == 0u) {
    return XH_STATUS_OK;
  }
  uint32_t remaining = static_cast<uint32_t>(cols_ - col);
  if (count < remaining) {
    remaining = count;
  }
  const uint32_t bg_bits = static_cast<uint32_t>(ColorBits(background)) << kBgShift;
  const uint32_t base = static_cast<uint32_t>(row) * cols_ + col;
  for (uint32_t i = 0; i < remaining; ++i) {
    cells_[base + i] = (cells_[base + i] & ~(0x3u << kBgShift)) | bg_bits;
  }
  dirty_ = true;
  return XH_STATUS_OK;
}

XH_Status TerminalCore::HighlightLine(uint16_t row, TextColor background)
{
  if ((cols_ == 0u) || (rows_ == 0u) || (row >= rows_)) {
    if (static_cast<uint8_t>(background) > static_cast<uint8_t>(TextColor::Accent)) {
      return XH_STATUS_ARG_ERR;
    }
    return XH_STATUS_OUT_OF_RANGE;
  }
  return HighlightRange(0u, row, cols_, background);
}

uint16_t TerminalCore::Param(uint16_t index, uint16_t fallback) const
{
  if (index >= param_count_ || index >= 16u) {
    return fallback;
  }
  return params_[index];
}

uint32_t TerminalCore::CodepointAt(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return static_cast<uint32_t>(' ');
  }
  return cells_[static_cast<uint32_t>(row) * cols_ + col] & kCodepointMask;
}

TextColor TerminalCore::CellForeground(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return default_fg_;
  }
  const uint32_t cell = cells_[static_cast<uint32_t>(row) * cols_ + col];
  return static_cast<TextColor>((cell >> kFgShift) & 0x03u);
}

TextColor TerminalCore::CellBackground(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return default_bg_;
  }
  const uint32_t cell = cells_[static_cast<uint32_t>(row) * cols_ + col];
  return static_cast<TextColor>((cell >> kBgShift) & 0x03u);
}

bool TerminalCore::CellBold(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return false;
  }
  return (cells_[static_cast<uint32_t>(row) * cols_ + col] & kBoldBit) != 0u;
}

bool TerminalCore::CellUnderline(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return false;
  }
  return (cells_[static_cast<uint32_t>(row) * cols_ + col] & kUnderlineBit) != 0u;
}

bool TerminalCore::CellItalic(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return false;
  }
  return (cells_[static_cast<uint32_t>(row) * cols_ + col] & kItalicBit) != 0u;
}

bool TerminalCore::CellStrike(uint16_t col, uint16_t row) const
{
  if ((col >= cols_) || (row >= rows_)) {
    return false;
  }
  return (cells_[static_cast<uint32_t>(row) * cols_ + col] & kStrikeBit) != 0u;
}

void TerminalCore::ClampCursor()
{
  if (cols_ == 0u || rows_ == 0u) {
    cursor_col_ = 0;
    cursor_row_ = 0;
    return;
  }
  if (cursor_col_ >= cols_) {
    cursor_col_ = static_cast<uint16_t>(cols_ - 1u);
  }
  if (cursor_row_ >= rows_) {
    cursor_row_ = static_cast<uint16_t>(rows_ - 1u);
  }
}

/* ------------------------------------------------------------------------- */
/* TerminalCore: editing/scrolling                                               */
/* ------------------------------------------------------------------------- */

void TerminalCore::EraseCells(uint32_t start, uint32_t count)
{
  const uint32_t total = static_cast<uint32_t>(cols_) * rows_;
  if ((start >= total) || (count == 0u) || (total == 0u)) {
    return;
  }
  if (count > total - start) {
    count = total - start;
  }
  if (total > XH_TEXT_MAX_CELLS) {
    return;
  }
  const uint32_t blank = BlankCell();
  for (uint32_t i = 0; i < count; ++i) {
    cells_[start + i] = blank;
  }
  dirty_ = true;
}

void TerminalCore::ScrollUp()
{
  if ((cols_ == 0u) || (rows_ < 2u)) {
    return;
  }
  const uint32_t row_cells = cols_;
  const uint32_t moving = static_cast<uint32_t>(rows_ - 1u) * row_cells;
  std::memmove(cells_, cells_ + row_cells, moving * sizeof(uint32_t));
  const uint32_t blank = BlankCell();
  for (uint32_t i = 0; i < row_cells; ++i) {
    cells_[moving + i] = blank;
  }
  if (saved_row_ > 0u) {
    --saved_row_;
  }
  dirty_ = true;
}

void TerminalCore::ScrollDown()
{
  if ((cols_ == 0u) || (rows_ < 2u)) {
    return;
  }
  const uint32_t row_cells = cols_;
  const uint32_t moving = static_cast<uint32_t>(rows_ - 1u) * row_cells;
  std::memmove(cells_ + row_cells, cells_, moving * sizeof(uint32_t));
  const uint32_t blank = BlankCell();
  for (uint32_t i = 0; i < row_cells; ++i) {
    cells_[i] = blank;
  }
  if (saved_row_ + 1u < rows_) {
    ++saved_row_;
  }
  dirty_ = true;
}

void TerminalCore::Index()
{
  if ((cols_ == 0u) || (rows_ == 0u)) {
    return;
  }
  if (cursor_row_ + 1u < rows_) {
    ++cursor_row_;
  } else {
    ScrollUp();
  }
}

void TerminalCore::PutCodepoint(uint32_t cp)
{
  if ((cols_ == 0u) || (rows_ == 0u) || (cp > kMaxCodepoint)) {
    return;
  }
  if (wrap_pending_) {
    cursor_col_ = 0;
    Index();
    wrap_pending_ = false;
  }
  const TextColor eff_fg = inverse_ ? bg_ : fg_;
  const TextColor eff_bg = inverse_ ? fg_ : bg_;
  cells_[static_cast<uint32_t>(cursor_row_) * cols_ + cursor_col_] =
      Pack(cp, eff_fg, eff_bg, bold_, underline_, italic_, strike_);
  dirty_ = true;
  if (cursor_col_ + 1u < cols_) {
    ++cursor_col_;
  } else if (auto_wrap_) {
    wrap_pending_ = true;
  }
}

/* ------------------------------------------------------------------------- */
/* TerminalCore: input/parser                                                    */
/* ------------------------------------------------------------------------- */

XH_Status TerminalCore::Feed(const uint8_t *data, uint32_t len)
{
  if ((data == nullptr) && (len != 0u)) {
    return XH_STATUS_PTR_NULL;
  }
  if (sink_ == nullptr) {
    return XH_STATUS_STATE_ERR;
  }
  for (uint32_t i = 0; i < len; ++i) {
    ProcessByte(data[i]);
  }
  return XH_STATUS_OK;
}

void TerminalCore::ProcessByte(uint8_t byte)
{
  switch (parse_state_) {
    case ParseState::Ground:
      GroundByte(byte);
      break;
    case ParseState::Escape:
      EscapeDispatch(byte);
      break;
    case ParseState::EscapeSkip:
      parse_state_ = ParseState::Ground;
      break;
    case ParseState::CsiParam:
      CsiByte(byte);
      break;
    case ParseState::CsiIgnore:
      if ((byte >= 0x40u) && (byte <= 0x7Eu)) {
        parse_state_ = ParseState::Ground;
      }
      break;
    case ParseState::OscString:
      OscByte(byte);
      break;
    case ParseState::OscEscape:
      if (byte == static_cast<uint8_t>('\\')) {
        parse_state_ = ParseState::Ground;
      } else if (byte != 0x1Bu) {
        parse_state_ = ParseState::OscString;
      }
      break;
    case ParseState::StString:
      if (byte == 0x1Bu) {
        parse_state_ = ParseState::StEscape;
      }
      break;
    case ParseState::StEscape:
      if (byte == static_cast<uint8_t>('\\')) {
        parse_state_ = ParseState::Ground;
      } else if (byte != 0x1Bu) {
        parse_state_ = ParseState::StString;
      }
      break;
  }
}

void TerminalCore::OscByte(uint8_t byte)
{
  if (byte == 0x07u || byte == 0x9Cu) {
    parse_state_ = ParseState::Ground;
  } else if (byte == 0x1Bu) {
    parse_state_ = ParseState::OscEscape;
  }
}

void TerminalCore::OnCodepoint(uint32_t cp)
{
  if ((cp > kMaxCodepoint) || (cp >= 0xD800u && cp <= 0xDFFFu) ||
      (cp >= 0x80u && cp <= 0x9Fu)) {
    cp = kReplacement;
  }
  if (cp == 0u) {
    return;
  }
  PutCodepoint(cp);
}

void TerminalCore::GroundByte(uint8_t byte)
{
  if (utf8_remaining_ > 0u) {
    if ((byte >= 0x80u) && (byte <= 0xBFu)) {
      utf8_cp_ = (utf8_cp_ << 6) | (byte & 0x3Fu);
      --utf8_remaining_;
      if (utf8_remaining_ == 0u) {
        const uint32_t cp = utf8_cp_;
        const bool valid = (cp >= utf8_min_) && (cp <= kMaxCodepoint) &&
                           !(cp >= 0xD800u && cp <= 0xDFFFu);
        utf8_cp_ = 0;
        utf8_min_ = 0;
        OnCodepoint(valid ? cp : kReplacement);
      }
      return;
    }
    utf8_cp_ = 0;
    utf8_min_ = 0;
    utf8_remaining_ = 0;
    OnCodepoint(kReplacement);
    /* 当前字节重新作为新序列首字节处理 */
  }

  if (byte == 0x1Bu) {
    parse_state_ = ParseState::Escape;
    return;
  }
  if (byte < 0x20u) {
    Control(byte);
    return;
  }
  if (byte == 0x7Fu) {
    return;
  }
  if (byte < 0x80u) {
    OnCodepoint(byte);
    return;
  }
  if ((byte >= 0xC2u) && (byte <= 0xDFu)) {
    utf8_cp_ = byte & 0x1Fu;
    utf8_min_ = 0x80u;
    utf8_remaining_ = 1u;
    return;
  }
  if ((byte >= 0xE0u) && (byte <= 0xEFu)) {
    utf8_cp_ = byte & 0x0Fu;
    utf8_min_ = 0x800u;
    utf8_remaining_ = 2u;
    return;
  }
  if ((byte >= 0xF0u) && (byte <= 0xF4u)) {
    utf8_cp_ = byte & 0x07u;
    utf8_min_ = 0x10000u;
    utf8_remaining_ = 3u;
    return;
  }
  OnCodepoint(kReplacement);
}

void TerminalCore::Control(uint8_t byte)
{
  switch (byte) {
    case 0x08u: /* BS */
      wrap_pending_ = false;
      if (cursor_col_ > 0u) {
        --cursor_col_;
      } else if (cursor_row_ > 0u) {
        --cursor_row_;
        cursor_col_ = (cols_ == 0u) ? 0u : static_cast<uint16_t>(cols_ - 1u);
      }
      break;
    case 0x09u: { /* HT */
      if (cols_ == 0u) {
        break;
      }
      const uint16_t step = (cfg_.tab_width == 0u) ? 8u : cfg_.tab_width;
      uint32_t next = (static_cast<uint32_t>(cursor_col_) / step + 1u) * step;
      if (next >= cols_) {
        next = cols_ - 1u;
      }
      cursor_col_ = static_cast<uint16_t>(next);
      wrap_pending_ = false;
      break;
    }
    case 0x0Au: /* LF */
    case 0x0Bu: /* VT */
    case 0x0Cu: /* FF */
      Index();
      wrap_pending_ = false;
      break;
    case 0x0Du: /* CR */
      cursor_col_ = 0;
      wrap_pending_ = false;
      break;
    default:
      /* BEL/SO/SI/NUL 等忽略 */
      break;
  }
}

void TerminalCore::EscapeDispatch(uint8_t byte)
{
  switch (byte) {
    case static_cast<uint8_t>('['):
      CsiEnter();
      break;
    case static_cast<uint8_t>(']'):
      parse_state_ = ParseState::OscString;
      break;
    case static_cast<uint8_t>('P'):
    case static_cast<uint8_t>('^'):
    case static_cast<uint8_t>('_'):
      parse_state_ = ParseState::StString;
      break;
    case static_cast<uint8_t>('7'):
      saved_col_ = cursor_col_;
      saved_row_ = cursor_row_;
      parse_state_ = ParseState::Ground;
      break;
    case static_cast<uint8_t>('8'):
      cursor_col_ = saved_col_;
      cursor_row_ = saved_row_;
      ClampCursor();
      wrap_pending_ = false;
      parse_state_ = ParseState::Ground;
      break;
    case static_cast<uint8_t>('D'):
      Index();
      wrap_pending_ = false;
      parse_state_ = ParseState::Ground;
      break;
    case static_cast<uint8_t>('E'):
      cursor_col_ = 0;
      Index();
      wrap_pending_ = false;
      parse_state_ = ParseState::Ground;
      break;
    case static_cast<uint8_t>('M'):
      if ((rows_ != 0u) && (cols_ != 0u)) {
        if (cursor_row_ > 0u) {
          --cursor_row_;
        } else {
          ScrollDown();
        }
      }
      wrap_pending_ = false;
      parse_state_ = ParseState::Ground;
      break;
    case static_cast<uint8_t>('c'):
      Reset();
      parse_state_ = ParseState::Ground;
      break;
    case 0x1Bu:
      /* ESC ESC：保持 Escape */
      break;
    case static_cast<uint8_t>('('):
    case static_cast<uint8_t>(')'):
    case static_cast<uint8_t>('*'):
    case static_cast<uint8_t>('+'):
    case static_cast<uint8_t>('-'):
    case static_cast<uint8_t>('.'):
    case static_cast<uint8_t>('/'):
    case static_cast<uint8_t>('#'):
    case static_cast<uint8_t>('%'):
      parse_state_ = ParseState::EscapeSkip;
      break;
    default:
      parse_state_ = ParseState::Ground;
      break;
  }
}

void TerminalCore::CsiEnter()
{
  parse_state_ = ParseState::CsiParam;
  param_count_ = 0;
  current_param_ = 0;
  have_param_ = false;
  private_qmark_ = false;
  private_gt_ = false;
  std::memset(params_, 0, sizeof(params_));
}

void TerminalCore::CsiByte(uint8_t byte)
{
  if ((byte >= static_cast<uint8_t>('0')) && (byte <= static_cast<uint8_t>('9'))) {
    const uint32_t value = static_cast<uint32_t>(current_param_) * 10u +
                           static_cast<uint32_t>(byte - '0');
    current_param_ = static_cast<uint16_t>(value > 65535u ? 65535u : value);
    have_param_ = true;
    return;
  }
  if ((byte == static_cast<uint8_t>(';')) || (byte == static_cast<uint8_t>(':'))) {
    if (param_count_ < 16u) {
      params_[param_count_++] = have_param_ ? current_param_ : 0u;
    }
    current_param_ = 0;
    have_param_ = false;
    return;
  }
  if ((byte == static_cast<uint8_t>('?')) && !have_param_ && (param_count_ == 0u)) {
    private_qmark_ = true;
    return;
  }
  if ((byte == static_cast<uint8_t>('>')) && !have_param_ && (param_count_ == 0u)) {
    private_gt_ = true;
    return;
  }
  if ((byte >= 0x20u) && (byte <= 0x2Fu)) {
    parse_state_ = ParseState::CsiIgnore;
    return;
  }
  if ((byte >= 0x40u) && (byte <= 0x7Eu)) {
    if (have_param_ || (param_count_ > 0u)) {
      if (param_count_ < 16u) {
        params_[param_count_++] = have_param_ ? current_param_ : 0u;
      }
    }
    parse_state_ = ParseState::Ground;
    CsiDispatch(byte);
    return;
  }
  if ((byte >= 0x30u) && (byte <= 0x3Fu)) {
    /* 其他私有前缀，忽略其后的控制序列 */
    parse_state_ = ParseState::CsiIgnore;
  }
}

TextColor TerminalCore::RgbToColor(uint8_t r, uint8_t g, uint8_t b)
{
  if ((r < 64u) && (g < 64u) && (b < 64u)) {
    return TextColor::Black;
  }
  const bool red = (r > g + 50u) && (r > b + 50u);
  const bool yellow = (r > 120u) && (g > 110u) && (b + 60u < r) && (b + 60u < g);
  if (red || yellow) {
    return TextColor::Accent;
  }
  const uint32_t luma = (30u * r + 59u * g + 11u * b) / 100u;
  return (luma > 170u) ? TextColor::White : TextColor::Black;
}

TextColor TerminalCore::Ansi256ToColor(uint16_t index)
{
  static const TextColor basic[16] = {
      TextColor::Black,  TextColor::Accent, TextColor::Black, TextColor::Accent,
      TextColor::Black,  TextColor::Accent, TextColor::Black, TextColor::White,
      TextColor::Black,  TextColor::Accent, TextColor::Black, TextColor::Accent,
      TextColor::Black,  TextColor::Accent, TextColor::Black, TextColor::White};
  if (index < 16u) {
    return basic[index & 0x0Fu];
  }
  if (index < 232u) {
    const uint32_t u = static_cast<uint32_t>(index - 16u);
    const uint32_t r = u / 36u;
    const uint32_t g = (u / 6u) % 6u;
    const uint32_t b = u % 6u;
    const uint8_t rv = static_cast<uint8_t>(r == 0u ? 0u : 55u + 40u * r);
    const uint8_t gv = static_cast<uint8_t>(g == 0u ? 0u : 55u + 40u * g);
    const uint8_t bv = static_cast<uint8_t>(b == 0u ? 0u : 55u + 40u * b);
    return RgbToColor(rv, gv, bv);
  }
  const uint8_t gray = static_cast<uint8_t>((static_cast<uint32_t>(index - 232u) * 10u) + 8u);
  return RgbToColor(gray, gray, gray);
}

void TerminalCore::MapSgrColor(uint8_t code, bool bright, bool background)
{
  (void)bright;
  TextColor color = TextColor::Black;
  switch (code & 0x07u) {
    case 0u:
      color = TextColor::Black;
      break;
    case 1u:
      color = TextColor::Accent; /* red */
      break;
    case 2u:
      color = TextColor::Black; /* green -> black */
      break;
    case 3u:
      color = TextColor::Accent; /* yellow */
      break;
    case 4u:
      color = TextColor::Black; /* blue -> black */
      break;
    case 5u:
      color = TextColor::Accent; /* magenta -> accent */
      break;
    case 6u:
      color = TextColor::Black; /* cyan -> black */
      break;
    case 7u:
      color = TextColor::White;
      break;
  }
  if (background) {
    bg_ = color;
  } else {
    fg_ = color;
  }
}

void TerminalCore::Sgr()
{
  if (param_count_ == 0u) {
    fg_ = default_fg_;
    bg_ = default_bg_;
    bold_ = underline_ = italic_ = strike_ = inverse_ = false;
    return;
  }
  for (uint8_t i = 0; i < param_count_; ++i) {
    const uint16_t code = params_[i];
    if (code == 0u) {
      fg_ = default_fg_;
      bg_ = default_bg_;
      bold_ = underline_ = italic_ = strike_ = inverse_ = false;
    } else if (code == 1u) {
      bold_ = true;
    } else if (code == 3u) {
      italic_ = true;
    } else if (code == 4u) {
      underline_ = true;
    } else if (code == 7u) {
      inverse_ = true;
    } else if (code == 9u) {
      strike_ = true;
    } else if (code == 22u) {
      bold_ = false;
    } else if (code == 23u) {
      italic_ = false;
    } else if (code == 24u) {
      underline_ = false;
    } else if (code == 27u) {
      inverse_ = false;
    } else if (code == 29u) {
      strike_ = false;
    } else if ((code >= 30u) && (code <= 37u)) {
      MapSgrColor(static_cast<uint8_t>(code - 30u), false, false);
    } else if (code == 39u) {
      fg_ = default_fg_;
    } else if ((code >= 40u) && (code <= 47u)) {
      MapSgrColor(static_cast<uint8_t>(code - 40u), false, true);
    } else if (code == 49u) {
      bg_ = default_bg_;
    } else if ((code >= 90u) && (code <= 97u)) {
      MapSgrColor(static_cast<uint8_t>(code - 90u), true, false);
    } else if ((code >= 100u) && (code <= 107u)) {
      MapSgrColor(static_cast<uint8_t>(code - 100u), true, true);
    } else if (code == 38u || code == 48u) {
      const bool is_bg = (code == 48u);
      TextColor color = default_fg_;
      if ((i + 1u < param_count_) && (params_[i + 1u] == 5u) &&
          (i + 2u < param_count_)) {
        color = Ansi256ToColor(params_[i + 2u]);
        i = static_cast<uint8_t>(i + 2u);
      } else if ((i + 1u < param_count_) && (params_[i + 1u] == 2u) &&
                 (i + 4u < param_count_)) {
        color = RgbToColor(static_cast<uint8_t>(params_[i + 2u] & 0xFFu),
                           static_cast<uint8_t>(params_[i + 3u] & 0xFFu),
                           static_cast<uint8_t>(params_[i + 4u] & 0xFFu));
        i = static_cast<uint8_t>(i + 4u);
      } else {
        break;
      }
      if (is_bg) {
        bg_ = color;
      } else {
        fg_ = color;
      }
    }
  }
}

void TerminalCore::CsiDispatch(uint8_t final_byte)
{
  if ((cols_ == 0u) || (rows_ == 0u)) {
    return;
  }
  if (private_qmark_) {
    if ((final_byte == static_cast<uint8_t>('h')) ||
        (final_byte == static_cast<uint8_t>('l'))) {
      const bool enable = (final_byte == static_cast<uint8_t>('h'));
      for (uint8_t i = 0; i < param_count_; ++i) {
        if (params_[i] == 25u) {
          cursor_visible_ = enable;
          dirty_ = true;
        }
      }
    }
    return;
  }
  if (private_gt_) {
    return;
  }
  switch (final_byte) {
    case static_cast<uint8_t>('m'):
      Sgr();
      break;
    case static_cast<uint8_t>('A'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      cursor_row_ = (cursor_row_ > n) ? static_cast<uint16_t>(cursor_row_ - n) : 0u;
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('B'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      const uint32_t target = static_cast<uint32_t>(cursor_row_) + n;
      cursor_row_ = static_cast<uint16_t>(target >= rows_ ? rows_ - 1u : target);
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('C'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      const uint32_t target = static_cast<uint32_t>(cursor_col_) + n;
      cursor_col_ = static_cast<uint16_t>(target >= cols_ ? cols_ - 1u : target);
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('D'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      cursor_col_ = (cursor_col_ > n) ? static_cast<uint16_t>(cursor_col_ - n) : 0u;
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('E'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      const uint32_t target = static_cast<uint32_t>(cursor_row_) + n;
      cursor_row_ = static_cast<uint16_t>(target >= rows_ ? rows_ - 1u : target);
      cursor_col_ = 0;
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('F'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      cursor_row_ = (cursor_row_ > n) ? static_cast<uint16_t>(cursor_row_ - n) : 0u;
      cursor_col_ = 0;
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('G'):
    case static_cast<uint8_t>('`'): {
      uint16_t col = Param(0u, 1u);
      if (col == 0u) col = 1u;
      cursor_col_ = static_cast<uint16_t>((col - 1u) >= cols_ ? cols_ - 1u : col - 1u);
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('d'): {
      uint16_t row = Param(0u, 1u);
      if (row == 0u) row = 1u;
      cursor_row_ = static_cast<uint16_t>((row - 1u) >= rows_ ? rows_ - 1u : row - 1u);
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('H'):
    case static_cast<uint8_t>('f'): {
      uint16_t row = Param(0u, 1u);
      uint16_t col = Param(1u, 1u);
      if (row == 0u) row = 1u;
      if (col == 0u) col = 1u;
      cursor_row_ = static_cast<uint16_t>((row - 1u) >= rows_ ? rows_ - 1u : row - 1u);
      cursor_col_ = static_cast<uint16_t>((col - 1u) >= cols_ ? cols_ - 1u : col - 1u);
      wrap_pending_ = false;
      break;
    }
    case static_cast<uint8_t>('J'): {
      const uint16_t mode = Param(0u, 0u);
      const uint32_t pos = static_cast<uint32_t>(cursor_row_) * cols_ + cursor_col_;
      const uint32_t total = static_cast<uint32_t>(cols_) * rows_;
      if (mode == 0u) {
        EraseCells(pos, total - pos);
      } else if (mode == 1u) {
        EraseCells(0u, pos + 1u);
      } else if (mode == 2u || mode == 3u) {
        EraseCells(0u, total);
      }
      break;
    }
    case static_cast<uint8_t>('K'): {
      const uint16_t mode = Param(0u, 0u);
      const uint32_t base = static_cast<uint32_t>(cursor_row_) * cols_;
      if (mode == 0u) {
        EraseCells(base + cursor_col_, cols_ - cursor_col_);
      } else if (mode == 1u) {
        EraseCells(base, cursor_col_ + 1u);
      } else if (mode == 2u) {
        EraseCells(base, cols_);
      }
      break;
    }
    case static_cast<uint8_t>('X'): {
      uint16_t n = Param(0u, 1u);
      if (n == 0u) n = 1u;
      const uint16_t remaining = static_cast<uint16_t>(cols_ - cursor_col_);
      if (n > remaining) n = remaining;
      EraseCells(static_cast<uint32_t>(cursor_row_) * cols_ + cursor_col_, n);
      break;
    }
    case static_cast<uint8_t>('s'):
      saved_col_ = cursor_col_;
      saved_row_ = cursor_row_;
      break;
    case static_cast<uint8_t>('u'):
      cursor_col_ = saved_col_;
      cursor_row_ = saved_row_;
      ClampCursor();
      wrap_pending_ = false;
      break;
    default:
      break;
  }
}

/* ------------------------------------------------------------------------- */
/* TerminalCore: rendering                                                       */
/* ------------------------------------------------------------------------- */

void TerminalCore::RenderRow(BitmapLayer layer, uint16_t y, uint8_t *out) const
{
  const uint32_t row_bytes = (static_cast<uint32_t>(pixel_width_) + 7u) / 8u;
  std::memset(out, 0, row_bytes);
  if (!font_.Valid() || (cols_ == 0u) || (rows_ == 0u)) {
    return;
  }
  const uint8_t cw = font_.CellWidth();
  const uint8_t ch = font_.CellHeight();
  const uint8_t gw = font_.GlyphWidth();
  const uint8_t gh = font_.GlyphHeight();
  const uint8_t scale = font_.Scale();
  const uint16_t pitch = RowPitch();
  const uint16_t ry = static_cast<uint16_t>(y / pitch);
  const uint16_t gy = static_cast<uint16_t>(y % pitch);
  const bool in_glyph = gy < static_cast<uint16_t>(ch);
  if (ry >= rows_) {
    return;
  }
  const uint8_t src_row = in_glyph ? static_cast<uint8_t>(gy / scale) : 0u;
  if (in_glyph && (src_row >= gh)) {
    return;
  }
  /* 斜体：在字形单元格内做像素错切，向右倾斜；内置 8x8 字模最右列为空，
     因此 scale 1..4 的 max_slant=1..4px 不截断笔画。下划线/删除线保持水平。 */
  uint16_t slant_max = static_cast<uint16_t>(ch) / 8u;
  if (slant_max == 0u) {
    slant_max = 1u;
  }
  const uint16_t strike_row = static_cast<uint16_t>(ch - 1u) / 2u;
  const uint16_t underline_row = static_cast<uint16_t>(ch) - 1u;
  const uint16_t glyph_pixels = static_cast<uint16_t>(gw) * scale;
  /* 最小笔画补偿：12~24px 原生 Terminus Normal 为 1px 细线，电子纸小尺寸易吞笔画；
     非粗体向右补 1px → 至少 2px 实心笔画。32px 常规本身已是 2px，无需补偿。
     粗体：薄字模 1px→3px（右扩2px），32px 2px→4px（右扩2px，约为旧3px的133%）。
     经典8x8/自定义非薄原生字体保持原来的粗体+1px。 */
  const bool thin_native = font_.IsNativeMono() && (scale == 1u) &&
                           ((gh == 12u) || (gh == 16u) || (gh == 20u) || (gh == 24u));
  const uint8_t normal_grow = thin_native ? 1u : 0u;
  const uint8_t bold_extra = (thin_native || (gh >= 32u)) ? 2u : 1u;
  /* 12px 字形级密度检查：统计含“101”窄间隙的像素行数。
     达到阈值的密集字（典型 m，行内多根1px竖笔仅隔1px）使用保间隙加厚：
     只从笔画右端向外补，且不能紧贴下一段笔画，避免字腔被填成黑块。
     稀疏字（典型 X，两段斜笔之间有3px主间隙）整字统一按请求增厚，保持
     左右对称、中心连续，不产生逐行增厚差异导致的白缝/白洞。 */
  const bool row_density12 = thin_native && (gh == 12u);
  auto IsDense12 = [&](const Glyph *glyph) -> bool {
    if (!row_density12 || (glyph == nullptr) || (glyph->rows == nullptr)) {
      return false;
    }
    uint8_t tight_rows = 0u;
    for (uint8_t r = 0u; r < gh; ++r) {
      const uint16_t v = glyph->rows[r];
      bool tight = false;
      for (uint8_t c = 1u; (c + 1u) < gw; ++c) {
        const bool left = ((v >> (16u - c)) & 1u) != 0u;
        const bool mid = ((v >> (15u - c)) & 1u) != 0u;
        const bool right = ((v >> (14u - c)) & 1u) != 0u;
        if (left && !mid && right) {
          tight = true;
          break;
        }
      }
      if (tight) {
        ++tight_rows;
      }
    }
    return tight_rows >= 4u;
  };
  for (uint16_t cx = 0; cx < cols_; ++cx) {
    const uint32_t cell = cells_[static_cast<uint32_t>(ry) * cols_ + cx];
    const uint32_t cp = cell & kCodepointMask;
    const TextColor fg = static_cast<TextColor>((cell >> kFgShift) & 0x03u);
    const TextColor bg = static_cast<TextColor>((cell >> kBgShift) & 0x03u);
    const bool bold = (cell & kBoldBit) != 0u;
    const bool underline = (cell & kUnderlineBit) != 0u;
    const bool italic = (cell & kItalicBit) != 0u;
    const bool strike = (cell & kStrikeBit) != 0u;
    const Glyph *glyph = font_.Find(cp);
    const bool dense12 = IsDense12(glyph);
    const uint16_t bits =
        (in_glyph && (glyph != nullptr) && (glyph->rows != nullptr))
            ? glyph->rows[src_row]
            : 0u;
    uint16_t slant = 0u;
    if (in_glyph && italic && (ch > 1u)) {
      const uint16_t span = static_cast<uint16_t>(ch - 1u);
      slant = static_cast<uint16_t>(((span - gy) * slant_max + (span - 1u)) / span);
    }
    for (uint8_t px = 0; px < cw; ++px) {
      const uint32_t x = static_cast<uint32_t>(cx) * cw + px;
      if (x >= pixel_width_) {
        break;
      }
      const int16_t sx = static_cast<int16_t>(px) - static_cast<int16_t>(slant);
      bool on = false;
      const uint8_t grow = bold ? bold_extra : normal_grow;
      const uint16_t grow_span = static_cast<uint16_t>(grow) * scale;
      if (in_glyph && (sx >= 0) &&
          (static_cast<uint16_t>(sx) < (glyph_pixels + grow_span))) {
        const uint16_t sxp = static_cast<uint16_t>(sx);
        if (sxp < glyph_pixels) {
          const uint8_t src_col = static_cast<uint8_t>(sxp / scale);
          on = ((bits >> (15u - src_col)) & 1u) != 0u;
        }
        if (grow > 0u) {
          const uint16_t src_col = sxp / scale;
          for (uint8_t k = 1u; k <= grow; ++k) {
            if (src_col >= k) {
              const uint16_t prev_col = src_col - k;
              if (prev_col < gw) {
                bool contribute =
                    (((bits >> (15u - static_cast<uint8_t>(prev_col))) & 1u) != 0u);
                if (contribute && dense12) {
                  const bool prev_is_run_end =
                      (prev_col + 1u >= gw) ||
                      (((bits >> (15u - static_cast<uint8_t>(prev_col + 1u))) & 1u) == 0u);
                  const bool touches_next_run =
                      (src_col + 1u < gw) &&
                      (((bits >> (15u - static_cast<uint8_t>(src_col + 1u))) & 1u) != 0u);
                  contribute = prev_is_run_end && !touches_next_run;
                }
                on = on || contribute;
              }
            }
          }
        }
      }
      if (in_glyph && underline && (gy == underline_row)) {
        on = true;
      }
      if (in_glyph && strike && (gy == strike_row)) {
        on = true;
      }
      if (in_glyph && cursor_visible_ && (ry == cursor_row_) && (cx == cursor_col_) &&
          (gy == underline_row)) {
        on = true;
      }
      const TextColor pix = on ? fg : bg;
      const bool ink = (layer == BitmapLayer::Primary) ? (pix == TextColor::Black)
                                                       : (pix == TextColor::Accent);
      if (ink) {
        out[x >> 3] |= static_cast<uint8_t>(0x80u >> (x & 7u));
      }
    }
  }
  /* 紧凑步进下，粗体/斜体允许字形向右略微伸出本单元：第二遍只叠加溢出墨迹，
     不重画下一格背景，避免加粗或倾斜被单元边界硬截断。 */
  if (in_glyph) {
    for (uint16_t cx = 0; cx < cols_; ++cx) {
      const uint32_t cell = cells_[static_cast<uint32_t>(ry) * cols_ + cx];
      const bool bold = (cell & kBoldBit) != 0u;
      const bool italic = (cell & kItalicBit) != 0u;
      if (!bold && !italic) {
        continue;
      }
      const uint32_t cp = cell & kCodepointMask;
      const TextColor fg = static_cast<TextColor>((cell >> kFgShift) & 0x03u);
      const Glyph *glyph = font_.Find(cp);
      const bool dense12 = IsDense12(glyph);
      const uint16_t bits =
          ((glyph != nullptr) && (glyph->rows != nullptr)) ? glyph->rows[src_row] : 0u;
      uint16_t slant = 0u;
      if (italic && (ch > 1u)) {
        const uint16_t span = static_cast<uint16_t>(ch - 1u);
        slant = static_cast<uint16_t>(((span - gy) * slant_max + (span - 1u)) / span);
      }
      const uint8_t grow = bold ? bold_extra : normal_grow;
      const uint16_t grow_span = static_cast<uint16_t>(grow) * scale;
      const uint16_t limit = static_cast<uint16_t>(slant + grow_span);
      for (uint16_t px = cw; px < static_cast<uint16_t>(cw + limit); ++px) {
        const uint32_t x = static_cast<uint32_t>(cx) * cw + px;
        if (x >= pixel_width_) {
          break;
        }
        const int16_t sx = static_cast<int16_t>(px) - static_cast<int16_t>(slant);
        if ((sx < 0) ||
            (static_cast<uint16_t>(sx) >= (glyph_pixels + grow_span))) {
          continue;
        }
        const uint16_t sxp = static_cast<uint16_t>(sx);
        bool on = false;
        if (sxp < glyph_pixels) {
          const uint8_t src_col = static_cast<uint8_t>(sxp / scale);
          on = ((bits >> (15u - src_col)) & 1u) != 0u;
        }
        if (grow > 0u) {
          const uint16_t src_col = sxp / scale;
          for (uint8_t k = 1u; k <= grow; ++k) {
            if (src_col >= k) {
              const uint16_t prev_col = src_col - k;
              if (prev_col < gw) {
                bool contribute =
                    (((bits >> (15u - static_cast<uint8_t>(prev_col))) & 1u) != 0u);
                if (contribute && dense12) {
                  const bool prev_is_run_end =
                      (prev_col + 1u >= gw) ||
                      (((bits >> (15u - static_cast<uint8_t>(prev_col + 1u))) & 1u) == 0u);
                  const bool touches_next_run =
                      (src_col + 1u < gw) &&
                      (((bits >> (15u - static_cast<uint8_t>(src_col + 1u))) & 1u) != 0u);
                  contribute = prev_is_run_end && !touches_next_run;
                }
                on = on || contribute;
              }
            }
          }
        }
        if (!on) {
          continue;
        }
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7u));
        const bool ink = (layer == BitmapLayer::Primary) ? (fg == TextColor::Black)
                                                         : (fg == TextColor::Accent);
        if (ink) {
          out[x >> 3] |= mask;
        } else {
          out[x >> 3] &= static_cast<uint8_t>(~mask);
        }
      }
    }
  }
}

XH_Status TerminalCore::Present(bool refresh)
{
  if ((sink_ == nullptr) || !font_.Valid() || (cols_ == 0u) || (rows_ == 0u)) {
    return XH_STATUS_STATE_ERR;
  }
  const uint32_t row_bytes = (static_cast<uint32_t>(pixel_width_) + 7u) / 8u;
  if (row_bytes > XH_TEXT_MAX_ROW_BYTES) {
    return XH_STATUS_OUT_OF_RANGE;
  }
  uint8_t row[XH_TEXT_MAX_ROW_BYTES]{};
  for (uint8_t pass = 0; pass < 2u; ++pass) {
    const BitmapLayer layer = (pass == 0u) ? BitmapLayer::Primary : BitmapLayer::Accent;
    XH_Status status = sink_->BeginLayer(layer);
    if (status != XH_STATUS_OK) {
      dirty_ = true;
      return status;
    }
    for (uint16_t y = 0; y < pixel_height_; ++y) {
      RenderRow(layer, y, row);
      status = sink_->WriteRow(y, row, row_bytes);
      if (status != XH_STATUS_OK) {
        (void)sink_->EndLayer(layer);
        dirty_ = true;
        return status;
      }
    }
    status = sink_->EndLayer(layer);
    if (status != XH_STATUS_OK) {
      dirty_ = true;
      return status;
    }
  }
  const XH_Status status = sink_->Commit(refresh);
  dirty_ = (status != XH_STATUS_OK);
  return status;
}

}  // namespace v1
}  // namespace TEXT
}  // namespace XH
