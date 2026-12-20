/**
 * @file    xh_textlib_std.cpp
 * @brief   X-HiBer-Module-TextLib 可选真实 std::ostream 后端实现。
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 *
 * 仅在开启 XH_TEXTLIB_ENABLE_STD_STREAM 时编译；默认轻量库不包含本文件。
 */
#include "xh_textlib_std.hpp"

namespace XH {
namespace TEXT {
inline namespace v1 {

StdTerminal::StdTerminal() : StdTerminal(Config{}) {}

StdTerminal::StdTerminal(const Config &cfg)
    : TerminalCore(cfg),
      std::ostream(nullptr), /* 先占位；buf_ 构造完成后在函数体里 init(&buf_) */
      buf_(static_cast<TerminalCore *>(this))
{
  /* 必须在 buf_ 构造之后调用：init() 会绑定 rdbuf 并把流状态重置为 goodbit。 */
  init(&buf_);
}

StdTerminal::~StdTerminal() = default;

}  // namespace v1
}  // namespace TEXT
}  // namespace XH
