#include <moppe/platform/platform.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>
#include <moppe/utf8.hh>

#include <algorithm>
#include <cmath>

namespace moppe {
  namespace render {
    void TextList::add (const GlyphSetPtr& glyphs, const GlyphQuad& quad) {
      if (m_runs.empty () || m_runs.back ().glyphs != glyphs)
        m_runs.push_back (
          { glyphs, static_cast<std::uint32_t> (m_quads.size ()), 0 });
      m_quads.push_back (quad);
      ++m_runs.back ().count;
    }

    void TextList::translate (float dx, float dy) {
      for (GlyphQuad& quad : m_quads) {
        quad.origin[0] += dx;
        quad.origin[1] += dy;
      }
    }

    void TextList::place (const Vec3& origin,
                          const Vec3& right,
                          const Vec3& up,
                          std::size_t first,
                          bool emissive) {
      place_at (origin, Vec3 (), right, up, first, emissive);
    }

    void TextList::place_at (const Vec3& anchor,
                             const Vec3& offset,
                             const Vec3& right,
                             const Vec3& up,
                             std::size_t first,
                             bool emissive) {
      const auto plane = [&] (const float v[4]) {
        return right * v[0] - up * v[1];
      };
      for (std::size_t i = first; i < m_quads.size (); ++i) {
        auto& q = m_quads[i];
        q.glyph[3] = emissive ? 2 : 0;
        const auto local = offset + plane (q.origin);
        const auto origin = anchor + local;
        const auto x = plane (q.axis_x);
        const auto y = plane (q.axis_y);
        for (int j = 0; j < 3; ++j) {
          q.origin[j] = origin[j];
          q.axis_x[j] = x[j];
          q.axis_y[j] = y[j];
        }
        // Standing labels use these lanes for an offset on the screen.
        // Surface lettering uses them for the map rounding remainder.
        const auto low = local - (origin - anchor);
        q.axis_x[3] = low[0];
        q.axis_y[3] = low[2];
      }
    }

    void TextList::stand (const Vec3& at, float height_pts, std::size_t first) {
      if (!std::isfinite (height_pts) || height_pts <= 0.0f)
        return;
      // Screen heights, y up: the offset in the axes' spare w.
      const float k = 1.0f / height_pts;
      for (std::size_t i = first; i < m_quads.size (); ++i) {
        GlyphQuad& q = m_quads[i];
        q.axis_x[3] = q.origin[0] * k;
        q.axis_y[3] = -q.origin[1] * k;
        q.axis_x[0] *= k;
        q.axis_x[1] *= -k;
        q.axis_y[0] *= k;
        q.axis_y[1] *= -k;
        q.axis_x[2] = q.axis_y[2] = 0.0f;
        q.origin[0] = at[0];
        q.origin[1] = at[1];
        q.origin[2] = at[2];
        q.glyph[3] = 1;
      }
    }

    std::u32string decode_utf8 (std::string_view utf8) {
      std::u32string out;
      out.reserve (utf8.size ());
      for (std::size_t i = 0; i < utf8.size ();)
        out.push_back (utf8::next (utf8, i));
      return out;
    }

    std::u32string_view Font::latin_repertoire () {
      static const std::u32string repertoire = [] {
        std::u32string chars;
        for (char32_t c = 0x20; c < 0x7F; ++c)
          chars.push_back (c);
        for (char32_t c = 0xA0; c <= 0xFF; ++c)
          chars.push_back (c);
        for (char32_t c : U"ĀāČčĒēĢģĪīĶķĻļŅņŠšŪūŽž"
                          U"  –—‘’“”"
                          U"•…′″‹›←↑"
                          U"→↓−·�")
          chars.push_back (c);
        return chars;
      }();
      return repertoire;
    }

    Font::Font (TrueTypeFont face, std::u32string_view repertoire)
        : m_face (std::move (face)) {
      const float em = 1.0f / m_face.units_per_em ();
      const auto prepare = [&] (std::uint16_t index) {
        std::vector<OutlineContour> contours = m_face.outline (index);
        for (OutlineContour& contour : contours)
          for (OutlineCurve& curve : contour)
            for (OutlinePoint* p : { &curve.p1, &curve.p2, &curve.p3 }) {
              p->x *= em;
              p->y *= em;
            }
        Entry entry;
        entry.index = index;
        entry.advance = m_face.advance_width (index) * em;
        entry.slug = m_builder.add (contours);
        return entry;
      };

      m_notdef = prepare (0);
      // Several codepoints often share one glyph (no-break space and
      // space); prepare each glyph once.
      std::unordered_map<std::uint16_t, Entry> by_index;
      for (char32_t codepoint : repertoire) {
        const std::uint16_t index = m_face.glyph_index (codepoint);
        if (index == 0)
          continue;
        auto found = by_index.find (index);
        if (found == by_index.end ())
          found = by_index.emplace (index, prepare (index)).first;
        m_entries[codepoint] = found->second;
      }
      std::vector<Entry*> letters;
      for (char32_t c = first_pair; c <= last_pair; ++c) {
        auto it = m_entries.find (c);
        if (it != m_entries.end ()) {
          it->second.pair_slot = static_cast<int> (letters.size ());
          letters.push_back (&it->second);
        }
      }
      m_pair_stride = static_cast<int> (letters.size ());
      m_pairs.reserve (letters.size () * letters.size ());
      for (const Entry* left : letters)
        for (const Entry* right : letters)
          m_pairs.push_back (m_face.kerning (left->index, right->index));
      for (char32_t digit = U'0'; digit <= U'9'; ++digit)
        m_digit_advance = std::max (m_digit_advance, entry (digit).advance);
    }

    std::unique_ptr<Font> Font::load (Renderer& renderer,
                                      const std::string& asset) {
      auto font = std::make_unique<Font> (
        TrueTypeFont::load (platform::asset_path (asset)));
      font->upload (renderer);
      return font;
    }

    void Font::upload (Renderer& renderer) {
      m_glyph_set = renderer.create_glyph_set (m_builder.data ());
      align_to (renderer.scale_factor () * px_per_pt);
    }

    const Font::Entry& Font::entry (char32_t codepoint) const {
      const auto found = m_entries.find (codepoint);
      return found == m_entries.end () ? m_notdef : found->second;
    }

    const SlugGlyph* Font::glyph (char32_t codepoint) const {
      const auto found = m_entries.find (codepoint);
      return found == m_entries.end () ? nullptr : &found->second.slug;
    }

    float Font::ascender (float size) const {
      return size * m_face.ascender () / m_face.units_per_em ();
    }

    float Font::descender (float size) const {
      return size * m_face.descender () / m_face.units_per_em ();
    }

    float Font::cap_height (float size) const {
      const int cap = m_face.cap_height ();
      return cap ? size * cap / m_face.units_per_em () : 0.7f * size;
    }

    float Font::x_height (float size) const {
      const int x = m_face.x_height ();
      return x ? size * x / m_face.units_per_em () : 0.5f * size;
    }

    float Font::pen_advance (const Entry& entry,
                             char32_t codepoint,
                             const TextStyle& style) const {
      const bool digit = codepoint >= U'0' && codepoint <= U'9';
      const float advance =
        style.tabular_figures && digit ? m_digit_advance : entry.advance;
      return (advance + style.tracking) * style.size;
    }

    int Font::kerning (const Entry& left, const Entry& right) const {
      if (left.pair_slot < 0 || right.pair_slot < 0)
        return m_face.kerning (left.index, right.index);
      return m_pairs[left.pair_slot * m_pair_stride + right.pair_slot];
    }

    float Font::measure (std::string_view utf8, const TextStyle& style) const {
      if (!std::isfinite (style.size) || style.size <= 0.0f)
        return 0.0f;
      const float em = style.size / m_face.units_per_em ();
      float width = 0.0f;
      const Entry* previous = nullptr;
      for (std::size_t i = 0; i < utf8.size ();) {
        const char32_t codepoint = utf8::next (utf8, i);
        const Entry& current = entry (codepoint);
        if (previous)
          width += kerning (*previous, current) * em;
        width += pen_advance (current, codepoint, style);
        previous = &current;
      }
      // Tracking belongs between glyphs, not after the last one.
      if (previous)
        width -= style.tracking * style.size;
      return width;
    }

    std::string Font::ellipsize (std::string_view text,
                                 const TextStyle& style,
                                 points_t limit) const {
      const auto room = points_value (limit);
      if (measure (text, style) <= room)
        return std::string (text);
      const auto dots = measure ("…", style);
      if (dots > room)
        return {};
      const auto& end = entry (U'…');
      const float em = style.size / m_face.units_per_em ();
      // Width of the prefix including the tracking before the ellipsis.
      const Entry* previous = nullptr;
      float width = 0;
      std::size_t fit = 0;
      for (std::size_t i = 0; i < text.size ();) {
        const auto c = utf8::next (text, i);
        const auto& glyph = entry (c);
        if (previous)
          width += kerning (*previous, glyph) * em;
        width += pen_advance (glyph, c, style);
        if (width + kerning (glyph, end) * em + dots > room)
          break;
        fit = i;
        previous = &glyph;
      }
      return std::string (text.substr (0, fit)) + "…";
    }

    std::string_view Font::visible_tail (std::string_view text,
                                         const TextStyle& style,
                                         points_t limit) const {
      if (!std::isfinite (style.size) || style.size <= 0.0f)
        return text;
      const float em = style.size / m_face.units_per_em ();
      float width = -style.tracking * style.size;
      const Entry* next = nullptr;
      auto start = text.size ();
      while (start) {
        auto i = utf8::boundary (text, start - 1);
        auto at = i;
        const auto c = utf8::next (text, at);
        const auto& glyph = entry (c);
        if (next)
          width += kerning (glyph, *next) * em;
        width += pen_advance (glyph, c, style);
        if (width > points_value (limit))
          break;
        start = i;
        next = &glyph;
      }
      return text.substr (start);
    }

    float Font::draw (TextList& list,
                      float x,
                      float y,
                      std::string_view utf8,
                      const TextStyle& style,
                      TextAlign align) const {
      if (!m_glyph_set || !std::isfinite (style.size) || style.size <= 0.0f)
        return x;
      if (align != TextAlign::Left) {
        const float width = measure (utf8, style);
        x -= align == TextAlign::Center ? 0.5f * width : width;
      }
      // Slug needs no hinting, but a baseline and starting edge on whole
      // device pixels keep horizontal stems and the line's left edge from
      // straddling two pixel rows.
      x = points_value (align_to_pixel (display_points (x), m_density));
      y = points_value (align_to_pixel (display_points (y), m_density));

      const float em = style.size / m_face.units_per_em ();
      const Entry* previous = nullptr;
      for (std::size_t i = 0; i < utf8.size ();) {
        const char32_t codepoint = utf8::next (utf8, i);
        const Entry& current = entry (codepoint);
        if (previous)
          x += kerning (*previous, current) * em;
        float offset = 0.0f;
        const bool digit = codepoint >= U'0' && codepoint <= U'9';
        if (style.tabular_figures && digit)
          offset = 0.5f * (m_digit_advance - current.advance) * style.size;
        if (!current.slug.empty ()) {
          const SlugGlyph& g = current.slug;
          GlyphQuad quad {};
          quad.origin[0] = x + offset;
          quad.origin[1] = y;
          quad.origin[3] = style.softness;
          quad.axis_x[0] = style.size;
          quad.axis_y[1] = -style.size; // font y is up, the HUD's is down
          quad.bounds[0] = g.min_x;
          quad.bounds[1] = g.min_y;
          quad.bounds[2] = g.max_x;
          quad.bounds[3] = g.max_y;
          quad.color[0] = style.red;
          quad.color[1] = style.green;
          quad.color[2] = style.blue;
          quad.color[3] = style.alpha;
          quad.glyph[0] = g.band_offset;
          quad.glyph[1] = g.horizontal_bands;
          quad.glyph[2] = g.vertical_bands;
          list.add (m_glyph_set, quad);
        }
        x += pen_advance (current, codepoint, style);
        previous = &current;
      }
      return previous ? x - style.tracking * style.size : x;
    }
  }
}
