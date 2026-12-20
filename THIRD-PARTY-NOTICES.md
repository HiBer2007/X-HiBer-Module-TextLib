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
