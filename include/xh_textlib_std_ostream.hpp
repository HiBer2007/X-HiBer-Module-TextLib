/**
 * @file    xh_textlib_std_ostream.hpp
 * @brief   可选适配：把轻量 TextStream 包装为 std::ostream（仅大 Flash 目标/主机使用）。
 *
 * 注意：包含本头并实例化 std::ostream 会拉入 libstdc++ iostream/locale 等大量代码；
 * STM32F103C8T6（64KB Flash）实测会超容量，默认固件不要包含。默认直接使用
 * Terminal::out() 的轻量 TextStream 即可。
 */
#ifndef XH_TEXTLIB_STD_OSTREAM_HPP
#define XH_TEXTLIB_STD_OSTREAM_HPP

#include "xh_textlib.hpp"

#include <ostream>
#include <streambuf>

namespace XH {
namespace TEXT {
inline namespace v1 {

class StdOStreamBuf : public std::streambuf {
 public:
  explicit StdOStreamBuf(TextStream &target) : target_(&target) {}

 protected:
  int_type overflow(int_type ch) override
  {
    if (traits_type::eq_int_type(ch, traits_type::eof())) {
      return traits_type::not_eof(ch);
    }
    target_->Put(traits_type::to_char_type(ch));
    return target_->Failed() ? traits_type::eof() : ch;
  }

  std::streamsize xsputn(const char *s, std::streamsize n) override
  {
    if ((s == nullptr) || (n <= 0)) {
      return 0;
    }
    target_->Write(s, static_cast<uint32_t>(n));
    return target_->Failed() ? 0 : n;
  }

  int sync() override { return target_->Failed() ? -1 : 0; }

 private:
  TextStream *target_;
};

/** @brief 持有 std::ostream 的轻量包装；stream() 返回可写 std::ostream&。 */
class StdOStream {
 public:
  explicit StdOStream(TextStream &target) : buf_(target), out_(&buf_) {}
  StdOStream(const StdOStream &) = delete;
  StdOStream &operator=(const StdOStream &) = delete;
  std::ostream &stream() { return out_; }

 private:
  StdOStreamBuf buf_;
  std::ostream out_;
};

}  // namespace v1
}  // namespace TEXT
}  // namespace XH

#endif /* XH_TEXTLIB_STD_OSTREAM_HPP */
