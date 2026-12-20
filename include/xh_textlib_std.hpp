/**
 * @file    xh_textlib_std.hpp
 * @brief   可选真实 std::ostream 后端：StdTerminal（对象本身即 std::ostream）。
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 *
 * 注意：包含本头并实例化 StdTerminal 会拉入 libstdc++ iostream/locale 等大量代码；
 * STM32F103C8T6（64KB Flash）实测会超容量，默认固件不要包含，也不要开启
 * XH_TEXTLIB_ENABLE_STD_STREAM。默认使用 xh_textlib.hpp 中的 LightTerminal 即可。
 *
 * 用法（需要同时编译/链接 src/xh_textlib_std.cpp 或开启 CMake 选项）：
 * @code
 *   #include "xh_textlib_std.hpp"
 *   static XH::TEXT::v1::StdTerminal tty;
 *   tty.Begin(&display);
 *   tty << "STD " << 42 << "\r\n";      // 对象自身可写
 *   std::ostream &os = tty;             // 可传给任意接受 std::ostream& 的函数
 *   os << "also works";
 *   tty.Present(true);
 * @endcode
 *
 * 后端直通 TerminalCore::Feed()，不会写 stdout/stderr；无内部缓冲。
 */
#ifndef XH_TEXTLIB_STD_HPP
#define XH_TEXTLIB_STD_HPP

#include "xh_textlib.hpp"

#include <ostream>
#include <streambuf>

namespace XH {
namespace TEXT {
inline namespace v1 {

/**
 * @brief StdTerminal 使用的无缓冲 std::streambuf：overflow/xsputn 直接调用
 *        TerminalCore::Feed()。
 * @note 不写 stdout/stderr，也不缓存数据；每次写入立即进入 TTY 解析器。
 *       Feed() 失败时返回 eof()/0，使 std::ostream 置 badbit。
 */
class StdStreamBuf : public std::streambuf {
 public:
  explicit StdStreamBuf(TerminalCore *target) : target_(target) {}
  StdStreamBuf(const StdStreamBuf &) = delete;
  StdStreamBuf &operator=(const StdStreamBuf &) = delete;

 protected:
  int_type overflow(int_type ch) override
  {
    if (traits_type::eq_int_type(ch, traits_type::eof())) {
      return traits_type::not_eof(ch);
    }
    const char c = traits_type::to_char_type(ch);
    if ((target_ == nullptr) ||
        (target_->Feed(reinterpret_cast<const uint8_t *>(&c), 1u) != XH_STATUS_OK)) {
      return traits_type::eof();
    }
    return ch;
  }

  std::streamsize xsputn(const char *s, std::streamsize n) override
  {
    if ((s == nullptr) || (n <= 0)) {
      return 0;
    }
    if ((target_ == nullptr) ||
        (target_->Feed(reinterpret_cast<const uint8_t *>(s),
                       static_cast<uint32_t>(n)) != XH_STATUS_OK)) {
      return 0;
    }
    return n;
  }

  /** @brief 无内部缓冲，无需刷新。 */
  int sync() override { return 0; }

 private:
  TerminalCore *target_ = nullptr;
};

/**
 * @brief 可选真实 std::ostream 终端：同时继承 TerminalCore 与 std::ostream。
 *
 * 对象自身就是 std::ostream：可直接 `tty << ...`、取 `std::ostream&`、使用
 * std::hex/std::dec/std::flush 等标准操纵符。输出经内部 StdStreamBuf 进入
 * TerminalCore::Feed()，不会打印到 stdout。
 *
 * 错误语义与 std::ostream 一致：Feed() 失败会让流置 badbit，`Failed()` 等价于
 * `fail()`；错误状态下后续 << 被忽略，调用 `ClearError()`（等价于 `clear()`）
 * 后才能继续写入。终端未 Begin() 时写入即失败。
 *
 * @note 非线程安全，且体积远大于 LightTerminal；无动态分配不属于本后端的保证范围
 *       （std::ostream 本身会引入 libstdc++ iostream/locale 代码）。
 */
class StdTerminal : public TerminalCore, public std::ostream {
 public:
  StdTerminal();
  explicit StdTerminal(const Config &cfg);
  ~StdTerminal() override;
  StdTerminal(const StdTerminal &) = delete;
  StdTerminal &operator=(const StdTerminal &) = delete;

  /** @brief 与 std::ostream::fail() 相同：输出失败（badbit/failbit）后为 true。 */
  bool Failed() const { return fail(); }
  /** @brief 清除 std::ostream 错误状态（等价于 clear()），之后可继续写入。 */
  void ClearError() { clear(); }

 private:
  StdStreamBuf buf_;
};

}  // namespace v1
}  // namespace TEXT
}  // namespace XH

#endif /* XH_TEXTLIB_STD_HPP */
