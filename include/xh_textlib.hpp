/**
 * @file    xh_textlib.hpp
 * @brief   X-HiBer-Module-TextLib：位图字库 + UTF-8 + TTY/ANSI 转义 + 轻量文本流。
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 *
 * 设计目标（适配 STM32F103C8T6 + 400x300 三色电子纸）：
 *   - 只保存字符栅格（默认 8x8、line_gap=1px 时 400x300 为 50x33 单元），不保存整屏 30 KB 双平面；
 *   - Present() 以两遍流式渲染输出 1-bit 双平面（Primary=黑墨，Accent=红/黄墨），
 *     硬件驱动逐行接收，SRAM 峰值仅一行 50 字节 + 行缓冲；
 *   - 正常路径无动态分配、无异常、无 RTTI；
 *   - 默认后端 LightTerminal 对象本身即可直接 <<，基于轻量 TextStream（不依赖
 *     <iostream>/libstdc++）：F103C8 仅 64KB Flash，libstdc++ iostream/locale 会带入
 *     >150KB。Flash 充足的目标可选真实 std::ostream 后端 StdTerminal
 *     （include/xh_textlib_std.hpp + 开启 XH_TEXTLIB_ENABLE_STD_STREAM）。
 *   - 字库可替换：内置公有领域 8x8 ASCII 字体，支持 1..4 倍整数缩放；
 *     其它 Unicode/汉字点阵由调用方提供 Glyph 表。
 *
 * 典型用法（默认轻量后端）：
 * @code
 *   static XH::TEXT::v1::LightTerminal tty;     // 约 7.5KB，建议 static/全局
 *   tty.Begin(&display);                        // 硬件屏幕作为输出目标（BitmapSink）
 *   tty << "\x1b[2J\x1b[H\x1b[31mRED\x1b[0m\r\nHello " << 123;
 *   tty.Present(true);                          // 流式渲染 + 通知屏幕刷新
 * @endcode
 *
 * TTY 支持：CR/LF/BS/TAB/BEL；CSI A/B/C/D/E/F/G/d/H/f/J/K/m/s/u/X；
 * SGR 0/1/4/7/22/24/27/30-37/39/40-47/49/90-97/100-107/38;5;n/48;5;n；
 * 私有模式 ?25h/?25l 光标显隐；ESC 7/8 保存恢复；ESC D/E/M/c；OSC/ST 等静默丢弃。
 */
#ifndef XH_TEXTLIB_HPP
#define XH_TEXTLIB_HPP

#include "xh_def.h"

#include <cstdint>

#ifndef XH_TEXTLIB_VERSION_STRING
#define XH_TEXTLIB_VERSION_STRING "0.5.0"
#endif
#ifndef XH_TEXT_MAX_CELLS
#define XH_TEXT_MAX_CELLS 1850u
#endif
#ifndef XH_TEXT_MAX_ROW_BYTES
#define XH_TEXT_MAX_ROW_BYTES 80u
#endif

namespace XH {
namespace TEXT {
inline namespace v1 {

/** @brief 三色语义：白=无墨，黑=Primary 墨，Accent=红/黄 Accent 墨。 */
enum class TextColor : uint8_t {
  Black = 0,
  White = 1,
  Accent = 2
};

/** @brief 双位平面输出的图层语义（bit=1 表示该层有墨）。 */
enum class BitmapLayer : uint8_t {
  Primary = 0, /**< 黑色墨：黑字/黑底为 1 */
  Accent = 1   /**< 强调色墨：红或黄字/底为 1 */
};

/** @brief 单个字形：rows 指向 height 个 uint16_t，每行 bit15 为最左像素。 */
struct Glyph {
  uint32_t codepoint = 0;
  const uint16_t *rows = nullptr;
};

/** @brief 轻量字形表视图 + 整数缩放；不拥有数据。 */
class Font {
 public:
  Font() = default;
  Font(const Glyph *glyphs, uint16_t glyph_count, uint8_t glyph_width,
       uint8_t glyph_height, uint8_t scale = 1, uint8_t advance = 0,
       bool native_mono = false);

  /** @brief 内置 8x8 ASCII（0x20..0x7E，公有领域 font8x8_basic）。 */
  static Font Builtin8x8(uint8_t scale = 1);
  /**
   * @brief 原生分辨率等宽点阵 ASCII 分字号工厂（推荐直接调用以节省 Flash）。
   *
   * 每个 BuiltinMonoNN() 位于独立静态库成员，只链接被引用到的字号：
   * 例如仅调用 BuiltinMono24() 不会带入 12/16/20/32px 数据。
   * 数据来自 Terminus Font 4.49.1 Normal ASCII 子集，派生字形按 OFL 改名 XH Mono。
   */
  static Font BuiltinMono12();
  static Font BuiltinMono16();
  static Font BuiltinMono20();
  static Font BuiltinMono24();
  static Font BuiltinMono32();
  /**
   * @brief 按像素高度 12/16/20/24/32 动态选择字号的兼容分派器。
   *        它会引用全部五档工厂，因此会链接全部原生字库（不是省 Flash 的路径）；
   *        固定字号请用 BuiltinMonoNN()，其它高度返回无效 Font。
   */
  static Font BuiltinMono(uint8_t pixel_size);

  bool Valid() const { return (glyphs_ != nullptr) && (cell_width_ != 0u) && (cell_height_ != 0u); }
  uint8_t CellWidth() const { return cell_width_; }
  uint8_t CellHeight() const { return cell_height_; }
  uint8_t GlyphWidth() const { return glyph_width_; }
  uint8_t GlyphHeight() const { return glyph_height_; }
  uint8_t Scale() const { return scale_; }
  bool IsNativeMono() const { return native_mono_; }
  uint16_t GlyphCount() const { return glyph_count_; }
  /** @brief 查找字形；未知码点回退到 '?'（如存在），再没有则 nullptr。 */
  const Glyph *Find(uint32_t codepoint) const;

 private:
  const Glyph *glyphs_ = nullptr;
  uint16_t glyph_count_ = 0;
  uint8_t glyph_width_ = 0;
  uint8_t glyph_height_ = 0;
  uint8_t scale_ = 1;
  uint8_t cell_width_ = 0;
  uint8_t cell_height_ = 0;
  bool native_mono_ = false;
  bool sorted_ = false;
};

/**
 * @brief 文本渲染输出目标接口。
 *
 * TerminalCore::Present() 的调用顺序固定：
 *   BeginLayer(Primary) → WriteRow(y, ...) × Height → EndLayer(Primary)
 *   BeginLayer(Accent)  → WriteRow(y, ...) × Height → EndLayer(Accent)
 *   Commit(refresh)
 * WriteRow 的 bits 为 MSB 在左的行位图，末尾补 0；Primary bit1=黑墨，Accent bit1=强调色墨。
 * 硬件实现可用固定小行缓冲边收边写，不需要整屏 RAM。
 */
class BitmapSink {
 public:
  virtual ~BitmapSink() = default;
  virtual uint16_t Width() const = 0;
  virtual uint16_t Height() const = 0;
  virtual XH_Status BeginLayer(BitmapLayer layer) = 0;
  virtual XH_Status WriteRow(uint16_t y, const uint8_t *bits,
                             uint32_t byte_count) = 0;
  virtual XH_Status EndLayer(BitmapLayer layer) = 0;
  virtual XH_Status Commit(bool refresh) = 0;
};

class TerminalCore;

/**
 * @brief 轻量同步文本流：<< "text" / 字符 / 十进制整数，不依赖 libstdc++ iostream。
 *        成功写入返回自身，错误置 Failed()（不抛异常）；格式与 TTY 解析由 TerminalCore 完成。
 * @note  只持有 TerminalCore*，不拥有任何终端状态；自己的错误标志独立于终端栅格。
 *        LightTerminal 同时继承 TerminalCore 与 TextStream，因此对象本身可直接 <<。
 */
class TextStream {
 public:
  TextStream() = delete;
  explicit TextStream(TerminalCore *owner) : owner_(owner) {}
  TextStream(const TextStream &) = delete;
  TextStream &operator=(const TextStream &) = delete;

  TextStream &operator<<(const char *text);
  TextStream &operator<<(char ch);
  TextStream &operator<<(int value);
  TextStream &operator<<(unsigned int value);
  TextStream &operator<<(long value);
  TextStream &operator<<(unsigned long value);
  TextStream &operator<<(long long value);
  TextStream &operator<<(unsigned long long value);
  /** @brief 原始字节写入（UTF-8 / TTY 转义序列原样送入解析器）。 */
  TextStream &Write(const uint8_t *data, uint32_t len);
  TextStream &Write(const char *data, uint32_t len);
  TextStream &Put(char ch);
  bool Failed() const { return failed_; }
  void ClearError() { failed_ = false; }

 private:
  TextStream &Fail();
  TerminalCore *owner_ = nullptr;
  bool failed_ = false;
};

/**
 * @brief 字符终端核心：接收 UTF-8/TTY 字节流并维护字符栅格，可渲染到任意 BitmapSink。
 *        不含任何流对象；轻量/标准流后端只在其上增加输入接口。
 * @note  非线程安全；多个任务写入同一终端时由调用方加锁。
 */
class TerminalCore {
 public:
  struct Config {
    const Font *font = nullptr;      /**< nullptr 用内置 8x8；对象生命周期需覆盖终端对象 */
    TextColor foreground = TextColor::Black;
    TextColor background = TextColor::White;
    bool cursor_visible = false;
    bool auto_wrap = true;
    uint8_t tab_width = 8;
    /** 每行字符单元之后保留的垂直间隙像素；默认 1px，避免下划线/字底贴住下一行。 */
    uint8_t line_gap = 1;
  };

  TerminalCore();
  explicit TerminalCore(const Config &cfg);
  ~TerminalCore();
  TerminalCore(const TerminalCore &) = delete;
  TerminalCore &operator=(const TerminalCore &) = delete;

  /** @brief 绑定输出目标并按其像素尺寸计算行列栅格；同时复位终端状态。 */
  XH_Status Begin(BitmapSink *sink);
  /** @brief 直接喂原始字节（UTF-8 + TTY 转义）。 */
  XH_Status Feed(const uint8_t *data, uint32_t len);
  /** @brief 切换字体（内置 8x8 的 scale 1..4 即 8/16/24/32px）；已 Begin 时重算栅格并清屏。 */
  XH_Status SetFont(const Font &font);
  /** @brief 把当前栅格渲染到绑定目标；refresh=true 时提交后请求屏幕刷新。 */
  XH_Status Present(bool refresh = true);

  /** @brief RIS 风格硬复位：清屏、光标回原点、恢复默认色与属性、清解析状态。 */
  void Reset();
  /** @brief 清屏并回原点（使用当前背景色填充）。 */
  void ClearScreen();
  /** @brief 设置后续写入的前景色（黑/白/红-Accent）；不改已写单元。 */
  XH_Status SetForeground(TextColor color);
  /** @brief 设置后续写入的背景色（局部高亮/整行高亮的画笔）；不改已写单元。 */
  XH_Status SetBackground(TextColor color);
  /** @brief 切换整个输出区域背景（白/黑/红）：重涂全部单元背景并设为默认/当前背景，
   *         保留现有字形、前景与样式。黑/红底白字请同时 SetForeground(White)。 */
  XH_Status SetOutputBackground(TextColor color);
  /** @brief 把已有文本的 [col, col+count) 单元背景改成指定颜色（部分选中高亮）。 */
  XH_Status HighlightRange(uint16_t col, uint16_t row, uint16_t count,
                           TextColor background);
  /** @brief 把已有文本的整行（全部列）背景改成指定颜色。 */
  XH_Status HighlightLine(uint16_t row, TextColor background);

  uint16_t Columns() const { return cols_; }
  uint16_t Rows() const { return rows_; }
  /** 当前行距（像素）= 字形单元格高度 + Config::line_gap。 */
  uint16_t RowPitch() const
  {
    return static_cast<uint16_t>(font_.CellHeight()) + cfg_.line_gap;
  }
  uint16_t CursorColumn() const { return cursor_col_; }
  uint16_t CursorRow() const { return cursor_row_; }
  TextColor Foreground() const { return fg_; }
  TextColor Background() const { return bg_; }
  bool CursorVisible() const { return cursor_visible_; }
  BitmapSink *Sink() const { return sink_; }
  const Font &FontRef() const { return font_; }
  bool Dirty() const { return dirty_; }
  void ClearDirty() { dirty_ = false; }
  /** @brief 只读访问栅格单元（调试/测试）：0 基行列，越界返回空格。 */
  uint32_t CodepointAt(uint16_t col, uint16_t row) const;
  TextColor CellForeground(uint16_t col, uint16_t row) const;
  TextColor CellBackground(uint16_t col, uint16_t row) const;
  bool CellBold(uint16_t col, uint16_t row) const;
  bool CellUnderline(uint16_t col, uint16_t row) const;
  bool CellItalic(uint16_t col, uint16_t row) const;
  bool CellStrike(uint16_t col, uint16_t row) const;

  static const char *Version() { return XH_TEXTLIB_VERSION_STRING; }

 private:

  void ProcessByte(uint8_t byte);
  void GroundByte(uint8_t byte);
  void OnCodepoint(uint32_t cp);
  void Control(uint8_t byte);
  void EscapeDispatch(uint8_t byte);
  void CsiEnter();
  void CsiByte(uint8_t byte);
  void CsiDispatch(uint8_t final_byte);
  void OscByte(uint8_t byte);
  void Sgr();
  void MapSgrColor(uint8_t code, bool bright, bool background);
  static TextColor Ansi256ToColor(uint16_t index);
  static TextColor RgbToColor(uint8_t r, uint8_t g, uint8_t b);

  static uint32_t Pack(uint32_t cp, TextColor fg, TextColor bg, bool bold,
                       bool underline, bool italic = false, bool strike = false);
  uint32_t BlankCell() const;
  void EraseCells(uint32_t start, uint32_t count);
  void ScrollUp();
  void ScrollDown();
  void Index();
  void PutCodepoint(uint32_t cp);
  void ClampCursor();
  uint16_t Param(uint16_t index, uint16_t fallback) const;
  void RenderRow(BitmapLayer layer, uint16_t y, uint8_t *out) const;

  Config cfg_{};
  Font font_{};
  BitmapSink *sink_ = nullptr;
  uint16_t pixel_width_ = 0;
  uint16_t pixel_height_ = 0;
  uint16_t cols_ = 0;
  uint16_t rows_ = 0;
  uint32_t cells_[XH_TEXT_MAX_CELLS]{};
  uint16_t cursor_col_ = 0;
  uint16_t cursor_row_ = 0;
  uint16_t saved_col_ = 0;
  uint16_t saved_row_ = 0;
  TextColor fg_ = TextColor::Black;
  TextColor bg_ = TextColor::White;
  TextColor default_fg_ = TextColor::Black;
  TextColor default_bg_ = TextColor::White;
  bool bold_ = false;
  bool underline_ = false;
  bool italic_ = false;
  bool strike_ = false;
  bool inverse_ = false;
  bool cursor_visible_ = false;
  bool auto_wrap_ = true;
  bool wrap_pending_ = false;
  bool dirty_ = false;

  enum class ParseState : uint8_t {
    Ground,
    Escape,
    EscapeSkip,
    CsiParam,
    CsiIgnore,
    OscString,
    OscEscape,
    StString,
    StEscape
  };
  ParseState parse_state_ = ParseState::Ground;
  uint16_t params_[16]{};
  uint8_t param_count_ = 0;
  uint16_t current_param_ = 0;
  bool have_param_ = false;
  bool private_qmark_ = false;
  bool private_gt_ = false;

  uint32_t utf8_cp_ = 0;
  uint32_t utf8_min_ = 0;
  uint8_t utf8_remaining_ = 0;
};

/**
 * @brief 默认轻量终端：对象本身就是可写的文本流（TerminalCore + TextStream）。
 *
 * 支持 `tty << "text" << 123 << '\r'`、`tty.Write(...)`、`tty.Put(...)`、
 * `tty.Failed()`、`tty.ClearError()`，以及 TerminalCore 的全部方法（Begin/Present/...）。
 * `operator<<` 来自 TextStream，返回 `TextStream&`，不依赖 <iostream>/libstdc++。
 * @note 无动态分配；对象约 7.5KB，建议 static/全局，勿放任务栈。
 */
class LightTerminal : public TerminalCore, public TextStream {
 public:
  LightTerminal() : TerminalCore(), TextStream(static_cast<TerminalCore *>(this)) {}
  explicit LightTerminal(const Config &cfg)
      : TerminalCore(cfg), TextStream(static_cast<TerminalCore *>(this)) {}
  ~LightTerminal() = default;
  LightTerminal(const LightTerminal &) = delete;
  LightTerminal &operator=(const LightTerminal &) = delete;
};

/** @brief 兼容旧名字：默认轻量后端。真实 std::ostream 后端见 xh_textlib_std.hpp。 */
using Terminal = LightTerminal;

}  // namespace v1
}  // namespace TEXT
}  // namespace XH

#endif /* XH_TEXTLIB_HPP */
