/**
 * @file    xhfontpack.cpp
 * @brief   C++17 host tool: build a Unicode glyph pack and prune it at link stage.
 *
 * No Python / external libraries. Build with any host C++17 compiler, e.g.
 *   g++ -std=c++17 -O2 tools/xhfontpack.cpp -o xhfontpack
 *
 * Modes:
 *   build --hex unifont.hex --charset common.txt [--include-ascii] --out font.xhzp
 *   make  --pack font.xhzp --out generated_font.cpp [--function MakeZhFont]
 *         [--scan app.cpp ...] [--chars-file text.txt ...]
 *
 * `make` is intended to run as a CMake custom command in the build/link stage:
 * it lexes C++ string literals (comments ignored), keeps only UTF-8 characters
 * actually present in the UI, extracts just those glyphs from the pack and emits
 * a small C++ translation unit linked into the firmware. Missing glyphs fall
 * back to '?' (always included when available).
 */
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct Entry {
  uint32_t cp = 0;
  std::vector<uint16_t> rows;
};

struct Pack {
  uint8_t width = 16;
  uint8_t height = 16;
  uint8_t advance = 16;
  std::vector<Entry> entries;
};

uint32_t ReadLe32(const std::vector<uint8_t> &b, size_t off)
{
  return static_cast<uint32_t>(b[off]) |
         (static_cast<uint32_t>(b[off + 1]) << 8) |
         (static_cast<uint32_t>(b[off + 2]) << 16) |
         (static_cast<uint32_t>(b[off + 3]) << 24);
}

void AppendLe32(std::vector<uint8_t> &b, uint32_t v)
{
  b.push_back(static_cast<uint8_t>(v & 0xFFu));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
  b.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
  b.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void AppendLe16(std::vector<uint8_t> &b, uint16_t v)
{
  b.push_back(static_cast<uint8_t>(v & 0xFFu));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

std::vector<uint8_t> ReadFile(const std::string &path)
{
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    throw std::runtime_error("cannot open " + path);
  }
  f.seekg(0, std::ios::end);
  const std::streamoff n = f.tellg();
  f.seekg(0, std::ios::beg);
  std::vector<uint8_t> data(static_cast<size_t>(n < 0 ? 0 : n));
  if (!data.empty()) {
    f.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  return data;
}

void WriteFile(const std::string &path, const std::vector<uint8_t> &data)
{
  std::ofstream f(path, std::ios::binary);
  if (!f) {
    throw std::runtime_error("cannot write " + path);
  }
  if (!data.empty()) {
    f.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
  }
}

int HexVal(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

/* Decode one UTF-8 sequence at s[i]. Returns codepoint or 0xFFFFFFFF on error. */
uint32_t DecodeUtf8(const std::vector<uint8_t> &s, size_t &i)
{
  const uint8_t b0 = s[i];
  if (b0 < 0x80u) {
    ++i;
    return b0;
  }
  uint32_t cp = 0;
  size_t need = 0;
  if ((b0 & 0xE0u) == 0xC0u) {
    cp = b0 & 0x1Fu;
    need = 1;
  } else if ((b0 & 0xF0u) == 0xE0u) {
    cp = b0 & 0x0Fu;
    need = 2;
  } else if ((b0 & 0xF8u) == 0xF0u) {
    cp = b0 & 0x07u;
    need = 3;
  } else {
    ++i;
    return 0xFFFFFFFFu;
  }
  if (i + need >= s.size()) {
    ++i;
    return 0xFFFFFFFFu;
  }
  for (size_t k = 1; k <= need; ++k) {
    const uint8_t c = s[i + k];
    if ((c & 0xC0u) != 0x80u) {
      i += k;
      return 0xFFFFFFFFu;
    }
    cp = (cp << 6) | (c & 0x3Fu);
  }
  i += need + 1;
  return cp;
}

void EncodeUtf8(uint32_t cp, std::string &out)
{
  if (cp < 0x80u) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800u) {
    out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else if (cp < 0x10000u) {
    out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else {
    out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  }
}

void AddFileCodepoints(const std::string &path, bool non_ascii_only,
                       std::set<uint32_t> &out)
{
  const std::vector<uint8_t> data = ReadFile(path);
  size_t i = 0;
  while (i < data.size()) {
    const uint32_t cp = DecodeUtf8(data, i);
    if (cp == 0xFFFFFFFFu) continue;
    if (!non_ascii_only || cp >= 0x80u) {
      if (cp >= 0x20u) out.insert(cp);
    }
  }
}

/* Collect UTF-8 codepoints appearing inside ordinary "..." C++ string literals.
 * // and block comments are ignored; escapes are skipped. Raw string literals are
 * not parsed (pass --chars-file for those). */
void ScanCppLiterals(const std::string &path, std::set<uint32_t> &out)
{
  const std::vector<uint8_t> s = ReadFile(path);
  enum State { Normal, LineComment, BlockComment, String, Char };
  State st = Normal;
  size_t i = 0;
  while (i < s.size()) {
    const uint8_t c = s[i];
    if (st == Normal) {
      if ((c == '/') && (i + 1 < s.size()) && (s[i + 1] == '/')) {
        st = LineComment;
        i += 2;
      } else if ((c == '/') && (i + 1 < s.size()) && (s[i + 1] == '*')) {
        st = BlockComment;
        i += 2;
      } else if (c == '"') {
        st = String;
        ++i;
      } else if (c == '\'') {
        st = Char;
        ++i;
      } else {
        ++i;
      }
    } else if (st == LineComment) {
      if (c == '\n') st = Normal;
      ++i;
    } else if (st == BlockComment) {
      if ((c == '*') && (i + 1 < s.size()) && (s[i + 1] == '/')) {
        st = Normal;
        i += 2;
      } else {
        ++i;
      }
    } else if (st == Char) {
      if (c == '\\') i += 2;
      else if (c == '\'') { st = Normal; ++i; }
      else ++i;
    } else { /* String */
      if (c == '\\') {
        i += 2;
      } else if (c == '"') {
        st = Normal;
        ++i;
      } else if (c >= 0x80u) {
        const uint32_t cp = DecodeUtf8(s, i);
        if (cp != 0xFFFFFFFFu) out.insert(cp);
      } else {
        ++i;
      }
    }
  }
}

void LoadHex(const std::string &path,
             std::map<uint32_t, std::vector<uint16_t>> &out, uint8_t height)
{
  std::ifstream f(path);
  if (!f) throw std::runtime_error("cannot open " + path);
  std::string line;
  while (std::getline(f, line)) {
    if (line.empty() || line[0] == '#') continue;
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    const uint32_t cp = static_cast<uint32_t>(std::stoul(line.substr(0, colon), nullptr, 16));
    const std::string hex = line.substr(colon + 1);
    if ((hex.size() % 2u) != 0u) continue;
    std::vector<uint8_t> bytes;
    bytes.reserve(hex.size() / 2u);
    bool ok = true;
    for (size_t i = 0; i < hex.size(); i += 2) {
      const int hi = HexVal(hex[i]);
      const int lo = HexVal(hex[i + 1]);
      if (hi < 0 || lo < 0) { ok = false; break; }
      bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    if (!ok) continue;
    std::vector<uint16_t> rows;
    if ((bytes.size() == height) || (bytes.size() == static_cast<size_t>(height) * 2u)) {
      rows.resize(height, 0u);
      if (bytes.size() == height) {
        /* 8-pixel-wide halfwidth glyph in a 16-pixel-wide cell: left aligned. */
        for (size_t r = 0; r < height; ++r) rows[r] = static_cast<uint16_t>(bytes[r]) << 8;
      } else {
        for (size_t r = 0; r < height; ++r) {
          rows[r] = static_cast<uint16_t>((bytes[r * 2u] << 8) | bytes[r * 2u + 1u]);
        }
      }
      out[cp] = rows;
    }
  }
}

Pack ReadPack(const std::string &path)
{
  const std::vector<uint8_t> b = ReadFile(path);
  if ((b.size() < 16u) || (std::memcmp(b.data(), "XHZPACK1", 8u) != 0)) {
    throw std::runtime_error("invalid pack magic: " + path);
  }
  Pack p;
  p.width = b[8];
  p.height = b[9];
  p.advance = b[10];
  const uint32_t count = ReadLe32(b, 12u);
  const size_t stride = 4u + static_cast<size_t>(p.height) * 2u;
  if (b.size() != 16u + static_cast<size_t>(count) * stride) {
    throw std::runtime_error("invalid pack size/count");
  }
  p.entries.resize(count);
  for (uint32_t i = 0; i < count; ++i) {
    const size_t off = 16u + static_cast<size_t>(i) * stride;
    Entry &e = p.entries[i];
    e.cp = ReadLe32(b, off);
    e.rows.resize(p.height);
    for (uint8_t r = 0; r < p.height; ++r) {
      e.rows[r] = static_cast<uint16_t>(b[off + 4u + r * 2u] |
                                       (b[off + 4u + r * 2u + 1u] << 8));
    }
  }
  return p;
}

int Usage()
{
  std::cerr
      << "xhfontpack - C++17 Unicode bitmap packer / link-stage subsetter\n"
      << "  xhfontpack build --hex unifont.hex --charset file.txt [--include-ascii]\n"
      << "                   [--width 16] [--height 16] [--advance 16] --out font.xhzp\n"
      << "  xhfontpack make --pack font.xhzp --out subset_font.cpp [--function Name]\n"
      << "                  [--scan source.cpp ...] [--chars-file text.txt ...]\n"
      << "  xhfontpack info --pack font.xhzp\n";
  return 2;
}

}  // namespace

int main(int argc, char **argv)
{
  try {
    if (argc < 2) return Usage();
    const std::string mode = argv[1];
    if (mode == "info") {
      std::string path;
      for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--pack" && i + 1 < argc) path = argv[++i];
      }
      if (path.empty()) return Usage();
      const Pack p = ReadPack(path);
      std::cout << "pack: " << path << " glyphs=" << p.entries.size()
                << " cell=" << int(p.width) << "x" << int(p.height)
                << " advance=" << int(p.advance) << "\n";
      return 0;
    }
    if (mode == "build") {
      std::string hex_path, charset_path, out_path;
      uint8_t width = 16, height = 16, advance = 16;
      bool ascii = false;
      for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--hex" && i + 1 < argc) hex_path = argv[++i];
        else if (a == "--charset" && i + 1 < argc) charset_path = argv[++i];
        else if (a == "--out" && i + 1 < argc) out_path = argv[++i];
        else if (a == "--include-ascii") ascii = true;
        else if (a == "--width" && i + 1 < argc) width = static_cast<uint8_t>(std::stoul(argv[++i]));
        else if (a == "--height" && i + 1 < argc) height = static_cast<uint8_t>(std::stoul(argv[++i]));
        else if (a == "--advance" && i + 1 < argc) advance = static_cast<uint8_t>(std::stoul(argv[++i]));
      }
      if (hex_path.empty() || charset_path.empty() || out_path.empty() || height != 16 || width != 16) {
        return Usage();
      }
      std::set<uint32_t> wanted;
      AddFileCodepoints(charset_path, false, wanted);
      if (ascii) {
        for (uint32_t cp = 0x20u; cp <= 0x7Eu; ++cp) wanted.insert(cp);
      }
      wanted.insert(0x3Fu); /* '?' fallback */
      std::map<uint32_t, std::vector<uint16_t>> hex;
      LoadHex(hex_path, hex, height);
      std::vector<Entry> entries;
      size_t missing = 0;
      for (uint32_t cp : wanted) {
        const auto it = hex.find(cp);
        if (it == hex.end()) {
          ++missing;
          continue;
        }
        entries.push_back(Entry{cp, it->second});
      }
      std::vector<uint8_t> blob;
      blob.insert(blob.end(), {'X', 'H', 'Z', 'P', 'A', 'C', 'K', '1'});
      blob.push_back(width);
      blob.push_back(height);
      blob.push_back(advance);
      blob.push_back(0u);
      AppendLe32(blob, static_cast<uint32_t>(entries.size()));
      for (const Entry &e : entries) {
        AppendLe32(blob, e.cp);
        for (uint16_t row : e.rows) AppendLe16(blob, row);
      }
      WriteFile(out_path, blob);
      std::cout << "xhfontpack: packed " << entries.size() << " glyphs (" << blob.size()
                << " bytes), missing from source=" << missing << " -> " << out_path << "\n";
      return entries.empty() ? 1 : 0;
    }
    if (mode == "make") {
      std::string pack_path, out_path, function = "MakeSubsetFont";
      std::vector<std::string> scans, char_files;
      for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--pack" && i + 1 < argc) pack_path = argv[++i];
        else if (a == "--out" && i + 1 < argc) out_path = argv[++i];
        else if (a == "--function" && i + 1 < argc) function = argv[++i];
        else if (a == "--scan" && i + 1 < argc) scans.push_back(argv[++i]);
        else if (a == "--chars-file" && i + 1 < argc) char_files.push_back(argv[++i]);
      }
      if (pack_path.empty() || out_path.empty()) return Usage();
      const Pack pack = ReadPack(pack_path);
      std::set<uint32_t> wanted;
      for (const std::string &f : scans) ScanCppLiterals(f, wanted);
      for (const std::string &f : char_files) AddFileCodepoints(f, false, wanted);
      /* Blank cells use U+0020; '?' is the fallback for unknown codepoints.
         Both must exist in a subset or trailing spaces turn into fallback '?'. */
      wanted.insert(0x20u);
      wanted.insert(0x3Fu);
      std::vector<const Entry *> selected;
      size_t missing = 0;
      std::string missing_list;
      for (uint32_t cp : wanted) {
        const auto it = std::lower_bound(
            pack.entries.begin(), pack.entries.end(), cp,
            [](const Entry &e, uint32_t value) { return e.cp < value; });
        if ((it == pack.entries.end()) || (it->cp != cp)) {
          if (cp != 0x3Fu) {
            ++missing;
            EncodeUtf8(cp, missing_list);
          }
          continue;
        }
        selected.push_back(&(*it));
      }
      if (selected.empty()) {
        std::cerr << "xhfontpack: no glyphs selected (pack has no '?' and no requested char)\n";
        return 1;
      }
      if (missing != 0u) {
        std::cerr << "xhfontpack: warning: " << missing
                  << " requested char(s) not in pack, fallback '?': " << missing_list << "\n";
      }
      std::string out;
      out += "/* Generated by xhfontpack (C++17) at build/link stage. Do not edit.\n"
             " * Glyphs: Unifont-derived XH Han pack, SIL OFL 1.1 / GPLv2+font exception.\n"
             " * SPDX-License-Identifier: OFL-1.1 (embedded font data) */\n";
      out += "#include \"xh_textlib.hpp\"\n\n";
      out += "namespace XH {\nnamespace TEXT {\ninline namespace v1 {\nnamespace {\n\n";
      for (const Entry *e : selected) {
        char name[32];
        std::snprintf(name, sizeof(name), "kRows_%04X", static_cast<unsigned>(e->cp));
        out += "constexpr uint16_t ";
        out += name;
        out += "[" + std::to_string(pack.height) + "] = {\n";
        for (size_t r = 0; r < e->rows.size(); ++r) {
          if ((r % 8u) == 0u) out += "    ";
          char value[16];
          std::snprintf(value, sizeof(value), "0x%04Xu", static_cast<unsigned>(e->rows[r]));
          out += value;
          out += ((r % 8u) == 7u || r + 1u == e->rows.size()) ? ",\n" : ", ";
        }
        out += "};\n";
      }
      out += "\nconst Glyph kGlyphs[" + std::to_string(selected.size()) + "] = {\n";
      for (const Entry *e : selected) {
        char line[96];
        std::snprintf(line, sizeof(line), "    {0x%04Xu, kRows_%04X}, // U+%04X\n",
                      static_cast<unsigned>(e->cp), static_cast<unsigned>(e->cp),
                      static_cast<unsigned>(e->cp));
        out += line;
      }
      out += "};\n\n}  // namespace\n\n";
      out += "Font " + function + "()\n{\n";
      out += "  return Font(kGlyphs, " + std::to_string(selected.size()) + "u, " +
             std::to_string(pack.width) + "u, " + std::to_string(pack.height) + "u, 1u, " +
             std::to_string(pack.advance) + "u, false);\n";
      out += "}\n\n}  // namespace v1\n}  // namespace TEXT\n}  // namespace XH\n";
      WriteFile(out_path, std::vector<uint8_t>(out.begin(), out.end()));
      std::cout << "xhfontpack: " << selected.size() << " glyphs -> " << out_path
                << " (" << out.size() << " bytes source)\n";
      return 0;
    }
    return Usage();
  } catch (const std::exception &e) {
    std::cerr << "xhfontpack: error: " << e.what() << "\n";
    return 1;
  }
}
