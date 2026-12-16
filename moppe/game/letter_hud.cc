#include <moppe/game/game.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  // The lens and the notebook share the same little 40-unit woodcut.
  void Hud::postmark (render::CurveList& ink,
                      Letter letter,
                      points_t cx,
                      points_t cy,
                      points_t size,
                      opacity_t alpha,
                      bool on_paper) {
    const auto brass = on_paper ? DisplayColor (.49f, .31f, .18f)
                                : DisplayColor (1.f, .792f, .439f);
    const auto paper = on_paper ? DisplayColor (.08f, .21f, .23f)
                                : DisplayColor (1.f, .937f, .786f);
    const auto red = on_paper ? DisplayColor (.68f, .19f, .08f)
                              : DisplayColor (.986f, .31f, .129f);
    const auto g = size / 40.f;
    const auto curve = [&] (points_t x0,
                            points_t y0,
                            points_t mx,
                            points_t my,
                            points_t x1,
                            points_t y1,
                            points_t half,
                            DisplayColor tint) {
      ink.add_quadratic (points_value (cx + x0),
                         points_value (cy + y0),
                         points_value (cx + mx),
                         points_value (cy + my),
                         points_value (cx + x1),
                         points_value (cy + y1),
                         points_value (half),
                         points_value (half),
                         tint,
                         opacity_value (alpha));
    };
    for (int i = 0; i < 8; ++i) {
      const auto a = i * .78539816f;
      const auto b = a + .755f;
      const auto c = (a + b) * .5f;
      curve (18.f * g * std::cos (a),
             18.f * g * std::sin (a),
             19.36f * g * std::cos (c),
             19.36f * g * std::sin (c),
             18.f * g * std::cos (b),
             18.f * g * std::sin (b),
             .54f * g,
             brass);
    }
    switch (letter) {
    case Letter::cork:
      curve (-2 * g, 6 * g, {}, -2 * g, 2 * g, -10 * g, .72f * g, paper);
      curve (
        -.6f * g, .4f * g, -.4f * g, -.8f * g, {}, -2.15f * g, 3.2f * g, red);
      curve (-10 * g, 5 * g, -8 * g, 4 * g, -5 * g, 5 * g, .76f * g, paper);
      curve (2 * g, 5 * g, 6 * g, 4 * g, 10 * g, 5 * g, .76f * g, paper);
      curve (-6 * g, 9 * g, -.5f * g, 10 * g, 5 * g, 9 * g, .51f * g, brass);
      break;
    case Letter::pan:
      curve (-10 * g, -1 * g, -8 * g, 3 * g, 5 * g, -1 * g, 1.24f * g, paper);
      curve (4 * g, -1 * g, 8 * g, -3 * g, 12 * g, -6 * g, .84f * g, brass);
      curve (-5 * g, -4 * g, -7 * g, -6 * g, -4 * g, -9 * g, .7f * g, paper);
      curve ({}, -4 * g, -2 * g, -6 * g, 1 * g, -9 * g, .7f * g, paper);
      curve (-5 * g, 9 * g, -4 * g, 5 * g, -2 * g, 4 * g, 1.1f * g, red);
      curve ({}, 9 * g, {}, 7 * g, 3 * g, 5 * g, 1.1f * g, red);
      break;
    case Letter::postcard:
      curve ({}, 11 * g, {}, {}, {}, -11 * g, .86f * g, paper);
      curve (-6 * g, -6 * g, 1 * g, -6 * g, 8 * g, -6 * g, 1.52f * g, red);
      curve (7 * g, -8 * g, 9 * g, -7 * g, 11 * g, -6 * g, .98f * g, red);
      curve (7 * g, -4 * g, 9 * g, -5 * g, 11 * g, -6 * g, .98f * g, red);
      curve (6 * g, 1 * g, -1 * g, 1 * g, -8 * g, 1 * g, 1.52f * g, brass);
      curve (-7 * g, -1 * g, -9 * g, {}, -11 * g, 1 * g, .94f * g, brass);
      curve (-7 * g, 3 * g, -9 * g, 2 * g, -11 * g, 1 * g, .94f * g, brass);
      curve (-8 * g, 10 * g, {}, 7 * g, 9 * g, 10 * g, .8f * g, paper);
      break;
    case Letter::dawn:
      curve (-11 * g, -1 * g, 1 * g, 12 * g, 11 * g, -1 * g, 1.26f * g, paper);
      curve (-9 * g, -9 * g, -10 * g, {}, -10 * g, 7 * g, .85f * g, brass);
      curve (9 * g, -9 * g, 10 * g, {}, 10 * g, 7 * g, .85f * g, brass);
      curve (-4 * g, -1 * g, {}, -10 * g, 4 * g, -1 * g, 1.12f * g, red);
      curve ({}, -8 * g, {}, -10 * g, {}, -12 * g, .57f * g, paper);
      break;
    }
  }

  namespace {
    constexpr auto reading_time = 4.7f * u::s;
    points_t letter_unit (const render::Renderer& r) {
      const auto w = r.width_pts () * 1.f * u::pt;
      const auto h = r.height_pts () * 1.f * u::pt;
      return std::clamp (
        std::min (w / 800.f, h / 485.f), .69f * u::pt, 1.85f * u::pt);
    }
  }

  // Keep the label attached to its world point. Ease the lettering
  // clear while a note is visible, including the stop's timetable.
  points_t MoppeGame::letter_margin (const render::Renderer& r) const {
    const auto t = m_letters.note_age ();
    if (m_letters.reel () || t >= reading_time)
      return {};
    return 54.f * letter_unit (r) *
           (band (seconds_t {}, .22f * u::s, t) *
            band (reading_time, reading_time - .32f * u::s, t))
             .numerical_value_in (one);
  }

  void MoppeGame::draw_letter (render::Renderer& r, points_t top) {
    auto& ui = m_heads_up;
    const auto& book = m_letters;
    const auto video = book.reel ();
    const auto letter = *book.carried ();
    const auto age = book.note_age ();
    if (!ui.hud.font () || (!video && age >= reading_time))
      return;
    const auto w = r.width_pts () * 1.f * u::pt;
    const auto h = r.height_pts () * 1.f * u::pt;
    const auto unit = letter_unit (r);
    constexpr auto opaque = 1.f * opacity[one];
    const auto fade = [=] (seconds_t t, seconds_t end) {
      return opaque * (band (seconds_t {}, .38f * u::s, t) *
                       band (end, end - .56f * u::s, t))
                        .numerical_value_in (one);
    };
    ui.text.clear ();
    ui.dl.clear ();
    ui.curves.clear ();
    auto& dl = ui.dl;
    render::DrawState state;
    state.depth_test = state.depth_write = state.cull = false;
    state.blend = true;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);
    const auto shade =
      [&] (points_t from, points_t to, opacity_t a, opacity_t b) {
        dl.begin (render::Prim::Quads);
        dl.color (.012f, .026f, .028f, opacity_value (a));
        dl.vertex (0, points_value (from));
        dl.vertex (points_value (w), points_value (from));
        dl.color (.012f, .026f, .028f, opacity_value (b));
        dl.vertex (points_value (w), points_value (to));
        dl.vertex (0, points_value (to));
        dl.end ();
      };
    const auto safe = platform::safe_insets ();
    const auto room = video ? w : w - safe.left - safe.right;
    if (room <= points_t {})
      return;
    const auto style_for = [] (points_t size, opacity_t a, bool gold) {
      return render::TextStyle {
        .size = points_value (size),
        .red = 1.f,
        .green = gold ? .796f : .959f,
        .blue = gold ? .488f : .859f,
        .alpha = opacity_value (a),
        .tracking = gold ? .165f : .014f,
      };
    };
    const auto title = [&] (points_t x,
                            points_t y,
                            std::string_view words,
                            points_t size,
                            opacity_t a,
                            bool gold,
                            bool center) {
      auto style = style_for (size, a, gold);
      const std::string line (words);
      const auto width = ui.hud.font ()->measure (line, style) * u::pt;
      if (width > .92f * room)
        style.size *= scalar_value (.92f * room / width);
      ui.hud.draw_shaded (ui.text,
                          x,
                          y,
                          line,
                          style,
                          center ? render::TextAlign::Center
                                 : render::TextAlign::Left);
    };

    if (video) {
      const auto bar = .061f * h;
      shade ({}, bar, opaque, opaque);
      shade (h - bar, h, opaque, opaque);
      const bool card = letter == Letter::postcard && book.finished ();
      const auto opening = card ? fade (book.age (), 6.52f * u::s)
                                : fade (book.elapsed (), 3.06f * u::s);
      if (opening > opacity_t {}) {
        const auto left = .062f * w;
        const auto h0 = h - bar - (46.f + 5.f * opacity_value (opening)) * unit;
        shade (h - bar - 136.f * unit, h - bar, {}, .79f * opening);
        Hud::postmark (ui.curves,
                       letter,
                       left + 23.f * unit,
                       h0,
                       46.f * unit,
                       opening,
                       false);
        const auto label = left + 59.f * unit;
        static constexpr const char* number[] = {
          "LETTERS FROM SIGNE   /   I",
          "LETTERS FROM SIGNE   /   II",
          "LETTERS FROM SIGNE   /   III",
          "LETTERS FROM SIGNE   /   IV",
        };
        static_assert (std::size (number) == letter_count);
        title (label,
               h0 - 8.f * unit,
               card ? book.caption () : number[int (letter)],
               10.1f * unit,
               opening,
               true,
               false);
        title (label,
               h0 + 20.f * unit,
               card ? book.destination () : book.title (),
               28.7f * unit,
               opening,
               false,
               false);
      } else if (!card && !book.caption ().empty ()) {
        const auto a =
          std::min (fade (book.caption_age (), 4.95f * u::s),
                    fade (book.elapsed () - 3.06f * u::s, 900.f * u::s));
        if (a > opacity_t {}) {
          shade (h - bar - 93.f * unit, h - bar, {}, .65f * a);
          title (.5f * w,
                 h - bar - 21.f * unit,
                 book.caption (),
                 17.f * unit,
                 a,
                 false,
                 true);
        }
      }
    } else {
      const auto a = fade (age, reading_time);
      if (a <= opacity_t {})
        return;
      // Light through a canopy can be brighter than the letters. Keep
      // the shade dense behind both baselines, feathering at the edges
      // of the note so the rest of the sky stays open.
      const bool card = letter == Letter::postcard && book.finished ();
      const auto heading = card               ? book.note ()
                           : book.finished () ? "REPLY TO SIGNE"
                                              : "FROM SIGNE";
      const auto words = card ? book.caption () : book.note ();
      const auto head = 10.5f * unit;
      const auto body = 15.5f * unit;
      const auto& face = *ui.hud.font ();
      const auto line =
        std::max (face.measure (heading, style_for (head, a, true)),
                  face.measure (words, style_for (body, a, false))) *
        u::pt;
      const auto middle = safe.left + .5f * room;
      const auto seal = line + 52.f * unit <= .92f * room;
      const auto width = line + (seal ? 52.f : 0.f) * unit;
      const auto half = .5f * width + 15.f * unit;
      const auto edge = half + 123.f * unit;
      const auto wash =
        [&] (points_t y0, points_t y1, opacity_t dark, opacity_t light) {
          const auto vertex = [&] (points_t x, points_t y, opacity_t alpha) {
            dl.color (.012f,
                      .039f,
                      .044f,
                      abs (x) > half ? 0.f : opacity_value (alpha));
            dl.vertex (points_value (middle + x), points_value (y));
          };
          dl.begin (render::Prim::Quads);
          const auto span = [&] (points_t x0, points_t x1) {
            vertex (x0, y0, dark);
            vertex (x1, y0, dark);
            vertex (x1, y1, light);
            vertex (x0, y1, light);
          };
          span (-edge, -half);
          span (-half, half);
          span (half, edge);
          dl.end ();
        };
      const auto end = top + 46.f * unit;
      wash ({}, end, .90f * a, .76f * a);
      wash (end, end + 37.f * unit, .76f * a, .12f * a);
      wash (end + 37.f * unit, end + 60.f * unit, .12f * a, {});
      const auto left = middle - .5f * width;
      if (seal)
        Hud::postmark (ui.curves,
                       letter,
                       left + 20.f * unit,
                       top + 30.f * unit,
                       38.f * unit,
                       a,
                       false);
      const auto x = seal ? left + 52.f * unit : middle;
      title (x, top + 23.f * unit, heading, head, a, true, !seal);
      title (x, top + 43.f * unit, words, body, a, false, !seal);
    }
    r.draw_hud_text (ui.text);
    r.draw_hud (dl);
    if (!ui.curves.empty ())
      r.draw_hud_curves (ui.curves);
  }
}
