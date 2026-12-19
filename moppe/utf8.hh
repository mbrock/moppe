#pragma once

#include <string>
#include <string_view>

namespace moppe::utf8 {
  constexpr char32_t replacement = U'\uFFFD';

  // Start at i < size. Consume one scalar value, or a single bad byte
  // so that a broken sequence never swallows a following valid one.
  inline char32_t next (std::string_view utf8, std::size_t& i) {
    const unsigned char lead = utf8[i];
    const int length = lead < 0x80           ? 1
                       : (lead >> 5) == 0x06 ? 2
                       : (lead >> 4) == 0x0E ? 3
                       : (lead >> 3) == 0x1E ? 4
                                             : 0;
    char32_t codepoint = length == 1   ? lead
                         : length == 2 ? (lead & 0x1F)
                         : length == 3 ? (lead & 0x0F)
                                       : (lead & 0x07);
    bool valid = length > 0 && i + length <= utf8.size ();
    for (int k = 1; valid && k < length; ++k) {
      const unsigned char next = utf8[i + k];
      valid = (next & 0xC0) == 0x80;
      codepoint = (codepoint << 6) | (next & 0x3F);
    }
    if (valid) {
      const char32_t minimum = length == 1   ? 0x0u
                               : length == 2 ? 0x80u
                               : length == 3 ? 0x800u
                                             : 0x10000u;
      valid = codepoint >= minimum && codepoint <= 0x10FFFFu &&
              (codepoint < 0xD800u || codepoint > 0xDFFFu);
    }
    i += valid ? static_cast<std::size_t> (length) : 1u;
    return valid ? codepoint : replacement;
  }

  inline std::string_view first (std::string_view text,
                                 std::string_view fallback = {}) {
    if (text.empty ())
      return fallback;
    std::size_t i = 0;
    next (text, i);
    return text.substr (0, i);
  }

  // Move back to a codepoint boundary in an existing UTF-8 string.
  inline std::size_t boundary (std::string_view text, std::size_t at) {
    if (at >= text.size ())
      return text.size ();
    while (at && (text[at] & 0xC0) == 0x80)
      --at;
    return at;
  }

  inline void truncate (std::string& text, std::size_t limit) {
    text.resize (boundary (text, limit));
  }

  inline void pop (std::string& text) {
    if (!text.empty ())
      truncate (text, text.size () - 1);
  }

  // The byte budget belongs to the file or wire format. Keep the
  // longest complete prefix when pasting into a single-line field.
  inline void append_line (std::string& text,
                           std::string_view input,
                           std::size_t limit,
                           bool trim_leading_spaces = false) {
    for (std::size_t i = 0; i < input.size ();) {
      auto start = i;
      const auto c = next (input, i);
      if (c < 32 || (c >= 127 && c < 160) ||
          (c == replacement && i - start == 1) ||
          (trim_leading_spaces && text.empty () && c == U' '))
        continue;
      if (text.size () + i - start > limit)
        break;
      text.append (input.substr (start, i - start));
    }
  }
}
