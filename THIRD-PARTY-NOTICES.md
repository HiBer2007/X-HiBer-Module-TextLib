# Third-Party Notices

## font8x8_basic (ASCII 8×8 bitmap font)

- File: `src/xh_font8x8.inc`
- Original: `font8x8_basic.h` from <https://github.com/dhepper/font8x8>
- Author: Daniel Hepper <daniel@hepper.net>
- License stated by upstream: **Public Domain**
- Upstream attribution: based on `font8x8.h` by Marcel Sondaar, derived from
  International Business Machines (IBM) public-domain VGA fonts.
- Modification in this repository: extracted ASCII glyphs U+0020..U+007E (95 glyphs);
  each original row byte (LSB = leftmost pixel) converted to a `uint16_t` row with
  bit 15 = leftmost pixel, and wrapped in `Glyph` entries. No glyph shapes changed.

This third-party font data is **not** licensed under OIHS; it remains under its
public-domain status. Project code and documentation otherwise use OIHS 1.3
(see `LICENSE` / `LICENSE.CN`).

## Terminus Font 4.49.1 — derived XH Mono native bitmap fonts

- Original: Terminus Font Normal (12/16/20/24/32 pixel heights) by Dimitar Toshkov Zhekov,
  obtained from the FreeBSD source tree `contrib/terminus/ter-u12n.bdf` … `ter-u32n.bdf`
  (upstream <https://terminus-font.sourceforge.net/>).
- License: **SIL Open Font License, Version 1.1**, full text vendored at
  `src/fonts/OFL-Terminus.txt`. Copyright (C) 2020 Dimitar Toshkov Zhekov, with Reserved
  Font Name "Terminus Font".
- Files in this repository: `src/fonts/xh_font_mono{12,16,20,24,32}.cpp` — pre-extracted
  C++ tables from the BDF sources by the maintainers; normal builds need no generator.
  Only ASCII glyphs U+0020..U+007E (95 glyphs) are extracted from each BDF into native
  `uint16_t` row arrays, with the glyph bounding box positioned inside the native font cell.
  Source glyph widths remain 6/8/10/12/16 px; TextLib lays them out at 9/9/12/14/17 px
  to hold minimum-stroke compensation and spacing. Synthetic weight/italic overhang is
  handled by the renderer rather than by changing source glyph bitmaps. The derived
  bitmap fonts are renamed **XH Mono** in this project
  to comply with the OFL Reserved Font Name; they remain under OFL 1.1, not OIHS.

## GNU Unifont 16.0.04 — derived XH Han 16px Chinese/common glyph pack

- Original: GNU Unifont 16.0.04 BDF hex build <https://unifoundry.com/pub/unifont/unifont-16.0.04/>
  by Roman Czyborra, Paul Hardy and contributors.
- License: **SIL Open Font License, Version 1.1** and GPLv2-or-later with font embedding
  exception. Full texts are vendored at `fonts/OFL-Unifont-1.1.txt` and
  `fonts/LICENSE-Unifont.txt`. The derived bitmap pack is renamed **XH Han** under OFL terms.
- Files: `fonts/xh_zh_common16.xhzp` is a compact binary pack (130,264 bytes, 3618 glyphs)
  built by the C++17 tool `tools/xhfontpack.cpp` from the Unifont `.hex` source using
  `fonts/zh_common_charset.txt` (3500 level-1 common Han characters from the 2013
  《通用规范汉字表》 + common fullwidth punctuation) plus printable ASCII U+0020..U+007E.
  It is a host-side source resource, not linked as a whole into the MCU. The C++ tool at
  build/link stage extracts only characters actually referenced; generated subset files
  remain OFL/GPL font-derived data, not OIHS.
- Character-list provenance: the 3500 common simplified Chinese characters follow the public
  《通用规范汉字表(2013)》一级字表 list (cross-checked from public GitHub datasets
  `ben-hua/general_standard_chinese` and `lqfeng/ChineseCharacters`). The national character
  standard itself is factual reference; only the list of characters was used.
