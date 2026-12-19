#include <moppe/render/text.hh>
#include <moppe/render/truetype.hh>
#include <moppe/utf8.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>
#include <string>
#include <string_view>

using namespace moppe;
using render::Font;
using render::TrueTypeFont;

namespace {
  const TrueTypeFont& geomini () {
    static const TrueTypeFont face = TrueTypeFont::load (
      std::string (MOPPE_TEST_SOURCE_DIR) + "/fonts/Geomini-Regular.ttf");
    return face;
  }

  const Font& geomini_font () {
    static const Font font (geomini ());
    return font;
  }

  bool outline_closed (const std::vector<render::OutlineContour>& contours) {
    for (const render::OutlineContour& contour : contours)
      for (std::size_t i = 0; i < contour.size (); ++i) {
        const render::OutlinePoint end = contour[i].p3;
        const render::OutlinePoint next = contour[(i + 1) % contour.size ()].p1;
        if (end.x != next.x || end.y != next.y)
          return false;
      }
    return !contours.empty ();
  }
}

MOPPE_TEST (truetype_reads_the_bundled_face_metrics) {
  const TrueTypeFont& face = geomini ();
  MOPPE_CHECK (face.units_per_em () == 1000);
  MOPPE_CHECK (face.cap_height () == 730);
  MOPPE_CHECK (face.x_height () == 582);
  MOPPE_CHECK (face.ascender () == 1048);
  MOPPE_CHECK (face.descender () == -152);
  MOPPE_CHECK (face.glyph_count () == 323);
  MOPPE_CHECK (face.glyph_index (U'A') != 0);
  for (char32_t c : std::u32string_view (U"Fukušima Ķīpsala Rīga")) {
    MOPPE_CHECK (Font::latin_repertoire ().contains (c));
    MOPPE_CHECK (face.glyph_index (c) != 0);
  }
  MOPPE_CHECK (face.glyph_index (U'A') != face.glyph_index (U'B'));
  MOPPE_CHECK (face.glyph_index (U'\U0010FFFD') == 0);
  MOPPE_CHECK (face.advance_width (face.glyph_index (U'm')) > 0);
}

MOPPE_TEST (truetype_kerns_pairs_from_gpos_classes_and_lists) {
  // The face kerns only in GPOS. The values are HarfBuzz's, shaping each
  // pair with and without the kern feature.
  const TrueTypeFont& face = geomini ();
  const auto kern = [&] (char32_t a, char32_t b) {
    return face.kerning (face.glyph_index (a), face.glyph_index (b));
  };
  MOPPE_CHECK (kern (U'A', U'V') == -78);
  MOPPE_CHECK (kern (U'T', U'o') == -32);
  MOPPE_CHECK (kern (U'F', U'a') == -63);
  MOPPE_CHECK (kern (U'V', U'a') == 0);
}

MOPPE_TEST (truetype_outlines_are_closed_quadratic_contours) {
  const TrueTypeFont& face = geomini ();
  for (char32_t c : U"AOgå&@3%") {
    if (!c)
      continue;
    const auto contours = face.outline (face.glyph_index (c));
    MOPPE_CHECK (outline_closed (contours));
  }
  // O has a counter; i a dot; space is blank.
  MOPPE_CHECK (face.outline (face.glyph_index (U'O')).size () == 2);
  MOPPE_CHECK (face.outline (face.glyph_index (U'i')).size () == 2);
  MOPPE_CHECK (face.outline (face.glyph_index (U' ')).empty ());
  // An accented letter carries at least its base letter's contours,
  // whether the face composes it or draws it whole.
  MOPPE_CHECK (face.outline (face.glyph_index (U'å')).size () >
               face.outline (face.glyph_index (U'a')).size ());
}

MOPPE_TEST (font_glyph_coverage_matches_the_letterform) {
  const Font& font = geomini_font ();
  const render::SlugGlyph* o = font.glyph (U'O');
  MOPPE_CHECK (o != nullptr);
  MOPPE_CHECK (!o->empty ());
  const float cx = 0.5f * (o->min_x + o->max_x);
  const float cy = 0.5f * (o->min_y + o->max_y);
  const render::OutlinePoint scale { 200.0f, 200.0f };
  // The counter is empty, the stroke solid, the outside clear.
  MOPPE_CHECK_NEAR (
    render::slug_coverage (font.data (), *o, { cx, cy }, scale), 0.0f, 1e-4f);
  const float stroke_x = o->min_x + 0.02f;
  MOPPE_CHECK_NEAR (
    render::slug_coverage (font.data (), *o, { stroke_x, cy }, scale),
    1.0f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    render::slug_coverage (font.data (), *o, { o->max_x + 0.05f, cy }, scale),
    0.0f,
    1e-4f);
}

MOPPE_TEST (font_layout_advances_and_aligns) {
  const Font& font = geomini_font ();
  render::TextStyle style;
  style.size = 20.0f;
  const float i = font.measure ("i", style);
  MOPPE_CHECK (i > 0.0f);
  MOPPE_CHECK_NEAR (font.measure ("iii", style), 3.0f * i, 1e-4f);
  // Tracking falls between glyphs, not after the last.
  render::TextStyle tracked = style;
  tracked.tracking = 0.1f;
  MOPPE_CHECK_NEAR (font.measure ("iii", tracked), 3.0f * i + 4.0f, 1e-4f);

  render::TextStyle tabular = style;
  tabular.tabular_figures = true;
  MOPPE_CHECK_NEAR (
    font.measure ("111", tabular), font.measure ("888", tabular), 1e-4f);
  MOPPE_CHECK_NEAR (font.cap_height (20.0f), 14.6f, 1e-4f);
  // Kerning draws a kerned pair closer than its letters' advances.
  MOPPE_CHECK_NEAR (font.measure ("AV", style),
                    font.measure ("A", style) + font.measure ("V", style) -
                      78.0f * 20.0f / 1000.0f,
                    1e-3f);
  // Unknown characters fall back to .notdef rather than vanishing.
  MOPPE_CHECK (font.measure ("\xE2\x98\x83", style) > 0.0f);
}

MOPPE_TEST (font_draws_nothing_without_an_uploaded_glyph_set) {
  const Font& font = geomini_font ();
  render::TextList list;
  render::TextStyle style;
  const float end = font.draw (list, 10.0f, 20.0f, "Ride", style);
  MOPPE_CHECK (list.empty ());
  MOPPE_CHECK_NEAR (end, 10.0f, 0.0f);
}

MOPPE_TEST (slug_tracks_the_display_grid_without_another_upload) {
  struct Display : test::RecordingRenderer {
    int uploads = 0;
    render::GlyphSetPtr
    create_glyph_set (const render::SlugGlyphData&) override {
      ++uploads;
      return std::make_shared<render::GlyphSet> ();
    }
  } display;

  Font font (geomini (), U"R");
  font.upload (display);
  render::TextList text;
  auto write = [&] { font.draw (text, 10.37f, 20.62f, "R", {}); };
  write ();
  font.align_to (2.f * render::px_per_pt);
  write ();
  font.align_to (1.f * render::px_per_pt);
  write ();
  MOPPE_CHECK (display.uploads == 1 && text.runs ().size () == 1);
  MOPPE_CHECK (text.quads ().size () == 3);
  const auto& q = text.quads ();
  MOPPE_CHECK (q[0].origin[0] == 10.f && q[0].origin[1] == 21.f);
  MOPPE_CHECK (q[1].origin[0] == 10.5f && q[1].origin[1] == 20.5f);
  MOPPE_CHECK (q[2].origin[0] == 10.f && q[2].origin[1] == 21.f);
  MOPPE_CHECK (q[1].axis_x[0] == q[0].axis_x[0]);
}

MOPPE_TEST (text_list_groups_runs_by_glyph_set) {
  render::TextList list;
  const render::GlyphSetPtr a = std::make_shared<render::GlyphSet> ();
  const render::GlyphSetPtr b = std::make_shared<render::GlyphSet> ();
  render::GlyphQuad quad {};
  list.add (a, quad);
  list.add (a, quad);
  list.add (b, quad);
  list.add (a, quad);
  MOPPE_CHECK (list.runs ().size () == 3);
  MOPPE_CHECK (list.runs ()[0].count == 2);
  MOPPE_CHECK (list.runs ()[2].first == 3);
  list.translate (5.0f, -2.0f);
  MOPPE_CHECK_NEAR (list.quads ()[3].origin[0], 5.0f, 0.0f);
  MOPPE_CHECK_NEAR (list.quads ()[3].origin[1], -2.0f, 0.0f);
}

MOPPE_TEST (text_list_places_a_line_upright_on_a_world_plane) {
  // A line laid out as Font::draw lays one, y down, then placed on a
  // plane facing +x: the glyph's em up must come out the world's up.
  render::TextList list;
  const render::GlyphSetPtr set = std::make_shared<render::GlyphSet> ();
  render::GlyphQuad quad {};
  quad.origin[0] = 10.0f;
  quad.origin[1] = 20.0f;
  quad.axis_x[0] = 3.0f;
  quad.axis_y[1] = -3.0f;
  list.add (set, quad);
  list.add (set, quad);
  list.place (
    Vec3 (1, 2, 3), Vec3 (0, 0, 0.5f), Vec3 (0, 0.25f, 0), /* first */ 1);
  const render::GlyphQuad& kept = list.quads ()[0];
  MOPPE_CHECK_NEAR (kept.origin[0], 10.0f, 0.0f);
  MOPPE_CHECK_NEAR (kept.origin[1], 20.0f, 0.0f);
  const render::GlyphQuad& placed = list.quads ()[1];
  MOPPE_CHECK_NEAR (placed.origin[0], 1.0f, 1e-6f);
  MOPPE_CHECK_NEAR (placed.origin[1], -3.0f, 1e-6f);
  MOPPE_CHECK_NEAR (placed.origin[2], 8.0f, 1e-6f);
  MOPPE_CHECK_NEAR (placed.axis_x[2], 1.5f, 1e-6f);
  MOPPE_CHECK_NEAR (placed.axis_x[1], 0.0f, 1e-6f);
  MOPPE_CHECK_NEAR (placed.axis_y[1], 0.75f, 1e-6f);
  MOPPE_CHECK_NEAR (placed.axis_y[2], 0.0f, 1e-6f);
}

MOPPE_TEST (map_ink_and_standing_labels_keep_separate_offset_units) {
  const auto set = std::make_shared<render::GlyphSet> ();
  render::TextList list;
  render::GlyphQuad q {};
  q.origin[0] = 4;
  q.origin[1] = 3;
  q.origin[3] = 1.5f;
  const auto anchor = Vec3 (79000, 25, 70500);
  list.add (set, q);
  list.place_at (anchor,
                 Vec3 (0, 0, -.002f),
                 Vec3 (.0005f, 0, 0),
                 Vec3 (0, .001f, 0),
                 0,
                 true);
  list.add (set, q);
  list.stand (anchor, 100, 1);
  const auto& ink = list.quads ()[0];
  MOPPE_CHECK (ink.glyph[3] == 2 && ink.origin[3] == 1.5f);
  MOPPE_CHECK_NEAR (ink.origin[0] - anchor[0] + ink.axis_x[3], .002f, 1e-7f);
  MOPPE_CHECK_NEAR (ink.origin[2] - anchor[2] + ink.axis_y[3], -.002f, 1e-7f);
  const auto& label = list.quads ()[1];
  MOPPE_CHECK (label.glyph[3] == 1);
  MOPPE_CHECK_NEAR (label.axis_x[3], .04f, 1e-7f);
  MOPPE_CHECK_NEAR (label.axis_y[3], -.03f, 1e-7f);
}

MOPPE_TEST (utf8_decoding_handles_multibyte_and_malformed_input) {
  MOPPE_CHECK (render::decode_utf8 ("a\xC3\xA5\xE2\x80\x94") ==
               std::u32string (U"aå—"));
  MOPPE_CHECK (render::decode_utf8 ("\xF0\x9F\x8F\x8D") ==
               std::u32string (U"\U0001F3CD"));
  MOPPE_CHECK (render::decode_utf8 ("x\xC3") == std::u32string (U"x�"));
  MOPPE_CHECK (render::decode_utf8 ("\x80y") == std::u32string (U"�y"));
  // Reject overlong encodings, UTF-16 surrogates, and codepoints past U+10FFFF.
  MOPPE_CHECK (render::decode_utf8 ("\xC0\xAF") ==
               std::u32string (U"\uFFFD\uFFFD"));
  MOPPE_CHECK (render::decode_utf8 ("\xED\xA0\x80") ==
               std::u32string (U"\uFFFD\uFFFD\uFFFD"));
  MOPPE_CHECK (render::decode_utf8 ("\xF4\x90\x80\x80") ==
               std::u32string (U"\uFFFD\uFFFD\uFFFD\uFFFD"));

  // TextList::stand ignores NaN/non-positive heights without corrupting quads.
  render::TextList list;
  render::GlyphQuad quad {};
  quad.origin[0] = 5.0f;
  quad.origin[1] = 7.0f;
  list.add (std::make_shared<render::GlyphSet> (), quad);
  list.stand (Vec3 (1, 2, 3), std::numeric_limits<float>::quiet_NaN ());
  list.stand (Vec3 (1, 2, 3), -4.0f);
  MOPPE_CHECK_NEAR (list.quads ()[0].origin[0], 5.0f, 0.0f);
  MOPPE_CHECK_NEAR (list.quads ()[0].origin[1], 7.0f, 0.0f);
}

MOPPE_TEST (text_input_edits_whole_codepoints_with_a_byte_budget) {
  std::string input;
  utf8::pop (input);
  utf8::append_line (input, "  A\n\tš🍎X", 7, true);
  MOPPE_CHECK (input == "Aš🍎");
  utf8::pop (input);
  MOPPE_CHECK (input == "Aš");
  utf8::append_line (input, "🍎X", 6);
  MOPPE_CHECK (input == "Aš");
  utf8::truncate (input, 2);
  MOPPE_CHECK (input == "A");
  utf8::append_line (input, "\xf0\x80\x80\x80\x80ä\xc3\n", 12);
  MOPPE_CHECK (input == "Aä");
  utf8::append_line (input, "�", 12);
  MOPPE_CHECK (input == "Aä�");
  MOPPE_CHECK (utf8::first ("🍎X") == "🍎");
}

MOPPE_TEST (font_fits_variable_width_labels_and_input_on_utf8_boundaries) {
  const auto& face = geomini_font ();
  render::TextStyle style { .size = 19, .tracking = .04f };
  const std::string label = "AVāņi • Dārzs 108";
  auto width = [&] (std::string_view text) {
    return face.measure (text, style) * u::pt;
  };
  MOPPE_CHECK (face.ellipsize (label, style, width (label)) == label);
  MOPPE_CHECK (face.ellipsize (label, style, width ("AVā…") + .01f * u::pt) ==
               "AVā…");
  MOPPE_CHECK (
    face.visible_tail (label, style, width ("ārzs 108") + .01f * u::pt) ==
    "ārzs 108");
  for (int i = 0; i <= 230; ++i) {
    const auto room = static_cast<float> (i) * u::pt;
    for (auto line : { face.ellipsize (label, style, room),
                       std::string (face.visible_tail (label, style, room)) }) {
      MOPPE_CHECK (render::decode_utf8 (line).find (U'�') ==
                   std::u32string::npos);
      MOPPE_CHECK (width (line) <= room + .001f * u::pt);
    }
  }
}
