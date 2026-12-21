#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

// The recorder and the note editor must agree on the exact bytes of
// the game's PNG chunk, including its length, keyword and checksum.
namespace moppe::render::png {
  inline std::uint32_t crc (const std::uint8_t* data,
                            std::size_t size,
                            std::uint32_t c = 0xffffffffu) {
    static const std::array<std::uint32_t, 256> table = [] {
      std::array<std::uint32_t, 256> t {};
      for (std::uint32_t n = 0; n < 256; ++n) {
        std::uint32_t v = n;
        for (int k = 0; k < 8; ++k)
          v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
        t[n] = v;
      }
      return t;
    }();
    for (std::size_t i = 0; i < size; ++i)
      c = table[(c ^ data[i]) & 255] ^ (c >> 8);
    return c;
  }

  inline void u32 (std::vector<std::uint8_t>& v, std::uint32_t x) {
    for (int s = 24; s >= 0; s -= 8)
      v.push_back ((x >> s) & 255);
  }

  inline std::vector<std::uint8_t> chunk (const char (&type)[5],
                                          const std::vector<std::uint8_t>& d) {
    std::vector<std::uint8_t> out;
    out.reserve (d.size () + 12);
    u32 (out, std::uint32_t (d.size ()));
    out.insert (out.end (), type, type + 4);
    out.insert (out.end (), d.begin (), d.end ());
    u32 (out, ~crc (out.data () + 4, out.size () - 4));
    return out;
  }

  inline std::vector<std::uint8_t> shot_chunk (std::string_view metadata) {
    // Uncompressed iTXt. NUL after the keyword, then zero compression
    // flag and method, empty language and translated keyword.
    std::vector<std::uint8_t> text { 'M', 'o', 'p', 'p', 'e', 0, 0, 0, 0, 0 };
    text.insert (text.end (), metadata.begin (), metadata.end ());
    return chunk ("iTXt", text);
  }
}
