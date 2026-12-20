/**
 * @file    xh_font_mono_dispatch.cpp
 * @brief   Runtime pixel-size dispatcher for native XH Mono fonts.
 *
 * SPDX-License-Identifier: LicenseRef-OIHS-1.3
 *
 * This translation unit references all five per-size font factories. It is a
 * separate static-archive member: linking it (by calling Font::BuiltinMono())
 * pulls all fonts, while calling a specific Font::BuiltinMonoNN() directly
 * pulls only that size's member.
 */
#include "xh_textlib.hpp"

namespace XH {
namespace TEXT {
inline namespace v1 {

Font Font::BuiltinMono(uint8_t pixel_size)
{
  switch (pixel_size) {
    case 12u:
      return BuiltinMono12();
    case 16u:
      return BuiltinMono16();
    case 20u:
      return BuiltinMono20();
    case 24u:
      return BuiltinMono24();
    case 32u:
      return BuiltinMono32();
    default:
      return Font();
  }
}

}  // namespace v1
}  // namespace TEXT
}  // namespace XH
