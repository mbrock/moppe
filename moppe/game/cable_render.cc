#include <moppe/game/game.hh>
#include <moppe/render/tube.hh>

#include <cmath>

namespace moppe::game {
  void MoppeGame::draw_cable (render::DrawList& dl) const {
    using Object = render::DrawList::Object;
    const auto& c = logic ().m_cable;
    const auto& line = c.line;
    const auto ground = world_ground ();
    const auto frame = Mat4::basis (
      direction_value (c.right), Vec3 (0, 1, 0), direction_value (c.forward));
    constexpr DisplayColor red (.91f, .19f, .095f), honey (1, .65f, .08f),
      steel (.19f, .31f, .38f), dark (.09f, .12f, .16f),
      pine (.32f, .18f, .12f), oak (.65f, .39f, .21f), milk (.97f, .91f, .75f),
      snow (.93f, .96f, 1), blue (.06f, .38f, .72f), green (.24f, .94f, .58f);
    const auto metres = [] (auto x, auto y, auto z) {
      return displacement (Vec3 (x, y, z));
    };
    const auto box =
      [&] (DisplayColor colour, displacement_t p, displacement_t size) {
        dl.push ();
        dl.color (colour);
        dl.translate (p);
        dl.scale (displacement_value (size));
        dl.cube (1);
        dl.pop ();
      };
    const auto oval =
      [&] (DisplayColor colour, displacement_t p, displacement_t size) {
        dl.push ();
        dl.color (colour);
        dl.translate (p);
        dl.scale (displacement_value (size));
        dl.sphere (1, 12, 7);
        dl.pop ();
      };
    const auto bar = [&] (DisplayColor colour,
                          displacement_t a,
                          displacement_t b,
                          meters_t r) {
      dl.color (colour);
      dl.begin (render::Prim::Triangles);
      render::tube (dl, a, b, r, 7);
      dl.end ();
    };
    const auto place = [&] (position_t p) {
      dl.translate (p);
      dl.mult (frame);
    };
    const auto lit = [&] (displacement_t p, bool on) {
      dl.lit (false);
      oval (on ? green : red, p, metres (.12f, .12f, .12f));
      dl.lit (true);
    };
    const auto sheave = [&] (displacement_t at, radians_t spin) {
      dl.push ();
      dl.translate (at);
      dl.rotate (PI * .5f * u::rad, 0, 1, 0);
      dl.rotate (spin, 0, 0, 1);
      dl.color (dark);
      dl.torus (.07f, .43f, 7, 20);
      for (int i = 0; i < 3; ++i) {
        box (steel, metres (0, 0, 0), metres (.88f, .08f, .095f));
        dl.rotate (PI / 3.f * u::rad, 0, 0, 1);
      }
      oval (honey, metres (0, 0, 0), metres (.13f, .13f, .15f));
      dl.pop ();
    };
    const auto house = [&] (position_t at, DisplayColor walls) {
      Object house (dl);
      place (at);
      box (pine, metres (0, -1, 0), metres (5, 3, 4));
      for (int i = 0; i < 14; ++i)
        box (walls, metres (0, .12f + i * .22f, 0), metres (5, .21f, 4));
      for (const auto sign : { -1.f, 1.f }) {
        dl.push ();
        dl.translate (sign * 1.45f, 3.55f, 0);
        dl.rotate (-sign * .47f * u::rad, 0, 0, 1);
        box (dark, metres (0, 0, 0), metres (3.38f, .25f, 5.1f));
        box (snow, metres (0, .17f, 0), metres (3.42f, .18f, 5.12f));
        dl.pop ();
        for (int i = 0; i < 7; ++i)
          box (walls,
               metres (0, 3.1f + i * .175f, sign * 1.95f),
               metres (4.8f - i * .67f, .18f, .1f));
        for (const auto x : { -1.48f, 1.48f }) {
          dl.lit (false);
          box (
            honey, metres (x, 1.65f, sign * 2.01f), metres (1.1f, 1.28f, .06f));
          dl.lit (true);
          box (
            pine, metres (x, 1.65f, sign * 2.06f), metres (.095f, 1.35f, .09f));
          box (
            pine, metres (x, 1.65f, sign * 2.06f), metres (1.2f, .09f, .09f));
          box (
            snow, metres (x, .99f, sign * 2.08f), metres (1.32f, .125f, .23f));
        }
      }
      box (oak, metres (0, 1, -2.04f), metres (1, 2, .12f));
      box (pine, metres (1.6f, 4, .6f), metres (.55f, 2, .6f));
      box (dark, metres (1.6f, 5, .6f), metres (.68f, .14f, .74f));
    };
    const auto pot = [&] (displacement_t at) {
      dl.push ();
      dl.translate (at);
      oval (blue, metres (0, .13f, 0), metres (.25f, .19f, .25f));
      oval (milk, metres (0, .24f, 0), metres (.255f, .025f, .255f));
      oval (honey, metres (0, .25f, 0), metres (.22f, .025f, .22f));
      for (const auto s : { -1.f, 1.f })
        box (blue, metres (s * .27f, .18f, 0), metres (.13f, .055f, .11f));
      dl.pop ();
    };
    const auto keeper = [&] (bool carrying) {
      constexpr DisplayColor skin (.85f, .52f, .35f);
      for (const auto s : { -1.f, 1.f }) {
        bar (steel,
             metres (s * .13f, .11f, 0),
             metres (s * .11f, .86f, 0),
             .11f * u::m);
        oval (dark, metres (s * .13f, .08f, -.045f), metres (.13f, .12f, .21f));
        bar (oak,
             metres (s * .235f, 1.26f, 0),
             metres (s * .33f, .99f, -.14f),
             .095f * u::m);
        bar (oak,
             metres (s * .33f, .99f, -.14f),
             metres (s * .3f, 1, -.38f),
             .09f * u::m);
        oval (steel, metres (s * .29f, 1, -.39f), metres (.09f, .09f, .11f));
      }
      oval (oak, metres (0, 1.02f, 0), metres (.32f, .42f, .235f));
      oval (milk, metres (0, 1.19f, 0), metres (.31f, .115f, .24f));
      oval (skin, metres (0, 1.54f, 0), metres (.215f, .24f, .198f));
      oval (milk, metres (0, 1.38f, -.075f), metres (.226f, .195f, .19f));
      oval (skin, metres (0, 1.51f, -.205f), metres (.065f, .058f, .058f));
      for (const auto s : { -1.f, 1.f })
        oval (
          dark, metres (s * .08f, 1.565f, -.184f), metres (.02f, .025f, .02f));
      oval (honey, metres (0, 1.735f, 0), metres (.239f, .165f, .223f));
      oval (honey, metres (0, 1.67f, -.08f), metres (.27f, .06f, .26f));
      if (carrying)
        pot (metres (0, .89f, -.4f));
    };
    const auto offset = [&] (position_t at, meters_t x, meters_t z) {
      return ground.on_ground (
        plan (at + as_move (along (c.right, x) + along (c.forward, z))));
    };
    house (offset (c.top, -6.f * u::m, 3.f * u::m), pine);
    for (int i = 0; i < 7; ++i)
      house (offset (c.bottom,
                     ((i % 3) - 1) * 8.f * u::m,
                     (13.f + 7.f * (i / 3)) * u::m),
             i % 3 == 0   ? red
             : i % 3 == 1 ? pine
                          : steel);
    if (!line.boarded && !line.arrived ()) {
      Object host (dl);
      place (c.top);
      dl.translate (-2.35f, 1.51f, -3.1f);
      keeper (true);
    }
    // A fork of saffron flags turns off the red piste at the tool path.
    for (const auto to : { c.generator, c.path }) {
      const bool service = to == c.path;
      const auto from = service ? c.top : c.start;
      const auto count =
        std::max (2,
                  int (meters_value (length (plan (to) - plan (from))) /
                       (service ? 5 : 16)));
      for (int i = 1; i <= count; ++i) {
        const auto p = from + (to - from) * (i / static_cast<float> (count));
        for (const auto s : { -1.f, 1.f }) {
          Object post (dl);
          place (offset (p, s * (service ? 1.f : 4.5f) * u::m, {}));
          box (pine, metres (0, .85f, 0), metres (.075f, 1.9f, .075f));
          box (service ? honey : red,
               metres (s * .36f, 1.53f, 0),
               metres (.76f, .48f, .05f));
          box (milk, metres (s * .16f, 1.53f, 0), metres (.085f, .49f, .06f));
        }
      }
    }
    const auto spin = (line.travel + line.crossing) * (2.f * u::rad / u::s);
    for (auto station : { c.top, c.bottom }) {
      Object dock (dl);
      place (station);
      for (const auto s : { -1.f, 1.f }) {
        box (steel, metres (s * 2.4f, 2, 0), metres (.25f, 7, .38f));
        box (pine, metres (s * 2, 1.4f, -.6f), metres (1.4f, .22f, 6.2f));
      }
      box (steel, metres (.55f, 5.49f, 0), metres (6.35f, .38f, .63f));
      sheave (metres (0, 5.44f, 0), spin);
      sheave (metres (3.2f, 5.44f, 0), spin);
      lit (metres (2.4f, 2.7f, -.24f),
           line.repaired () || line.pulls > line.catches);
      lit (metres (2.4f, 2.35f, -.24f), line.latched & CableSignal::power);
      lit (metres (2.4f, 2.f, -.24f),
           line.repaired () || line.trims > line.catches);
    }
    {
      Object motor (dl);
      place (c.generator);
      box (steel, metres (0, .19f, 2), metres (3, .55f, 1.4f));
      box (honey, metres (0, .84f, 2), metres (2.65f, .95f, 1.2f));
      for (int j = 0; j < 7; ++j)
        box (dark,
             metres (-.95f + .12f * j, .82f, 1.39f),
             metres (.07f, .67f, .04f));
      bar (dark, metres (1, 1, 2), metres (1, 2, 2), .095f * u::m);
      oval (milk, metres (.5f, .84f, 1.39f), metres (.37f, .37f, .055f));
      dl.push ();
      dl.translate (.5f, .84f, 1.3f);
      if (line.trims <= line.catches && !line.repaired ())
        dl.rotate (2.f * c.tilt (), 0, 0, 1);
      box (red, metres (0, .135f, 0), metres (.04f, .32f, .04f));
      dl.pop ();
      lit (metres (-.5f, 1.4f, 1.75f), line.latched & CableSignal::power);
    }
    for (auto x : { 0.f, 3.2f }) {
      Object rope (dl);
      dl.translate (along (c.right, x * u::m));
      dl.color (dark);
      dl.begin (render::Prim::Triangles);
      auto last = c.cable ({});
      for (int i = 1; i <= 256; ++i) {
        const auto p = c.cable ((i / 256.f) * proportion[one], x != 0.f);
        render::tube (dl, last, p, .105f * u::m, 8);
        last = p;
      }
      dl.end ();
    }
    {
      Object tower (dl);
      place (c.cable (.5f * proportion[one]));
      const auto height =
        meters_value (y_of (c.cable (.5f * proportion[one])) - y_of (c.tower)) +
        3.f;
      box (steel, metres (.4f, .87f, 0), metres (7.6f, .51f, 2.4f));
      for (auto side : { -1.f, 1.f }) {
        box (
          honey, metres (.4f, 1.61f, side * 1.12f), metres (7.6f, .11f, .11f));
        for (int i = -3; i <= 4; ++i)
          box (
            honey, metres (i, 1.37f, side * 1.12f), metres (.09f, .57f, .09f));
        lit (metres (.4f + side * 3.7f, 1.84f, 0), line.repaired ());
      }
      for (const auto s : { -1.f, 1.f }) {
        bar (steel,
             metres (-2.6f, -height, s * 1.7f),
             metres (-2.6f, .85f, s * .98f),
             .18f * u::m);
        for (int i = 0; i < height / 3; ++i)
          bar (steel,
               metres (-2.6f, -i * 3.f, s),
               metres (-2.6f, -i * 3.f - 3, -s),
               .086f * u::m);
        for (auto x : { 0.f, 3.2f })
          sheave (metres (x, .43f, s * .65f), spin);
      }
    }
    {
      Object cradle (dl);
      place (c.trolley ());
      dl.rotate (c.tilt (), 0, 0, 1);
      box (honey, metres (0, -.13f, 0), metres (1.67f, .26f, 2.08f));
      box (dark, metres (0, -.28f, 0), metres (1.49f, .09f, 1.88f));
      oval (steel, metres (0, 3.4f, 0), metres (.25f, .25f, .44f));
      for (auto s : { -1.f, 1.f }) {
        bar (
          steel, metres (0, 3.4f, 0), metres (0, .86f, s * .9f), .105f * u::m);
        box (honey, metres (s * .72f, .86f, 0), metres (.09f, .105f, 1.94f));
        box (honey, metres (0, .86f, s * .91f), metres (1.5f, .11f, .1f));
        for (auto x : { -.72f, .72f })
          box (honey, metres (x, .42f, s * .91f), metres (.095f, .89f, .095f));
      }
      for (int i = 0; i < 3; ++i)
        lit (metres (.76f, .85f, (i - 1) * .38f), i < line.catches);
    }
    {
      Object cabin (dl);
      dl.translate (c.cabin ());
      dl.mult (c.cabin_axes ());
      box (dark, metres (0, 2.94f, 0), metres (.29f, 1, .36f));
      box (steel, metres (0, 3.4f, 0), metres (.43f, .34f, 1.42f));
      for (auto s : { -1.f, 1.f }) {
        bar (
          steel, metres (0, 3.1f, 0), metres (0, 2.45f, s * 1.2f), .09f * u::m);
        oval (honey, metres (0, 3.4f, s * .49f), metres (.28f, .23f, .23f));
        box (steel, metres (s * 1.26f, -.1f, 0), metres (.19f, .24f, 3.12f));
        dl.lit (false);
        for (auto x : { -1.f, 1.f })
          oval (
            honey, metres (x, .35f, s * 1.5f), metres (.105f, .105f, .055f));
        dl.lit (true);
      }
      box (red, metres (0, 2.27f, 0), metres (2.84f, .25f, 3.14f));
      box (milk, metres (0, 2.42f, 0), metres (2.7f, .08f, 3));
      box (dark, metres (0, -.14f, 0), metres (2.48f, .25f, 2.84f));
      for (auto s : { -1.f, 1.f }) {
        box (red, metres (s * 1.26f, .4f, 0), metres (.13f, 1, 3));
        box (red, metres (0, .4f, s * 1.43f), metres (2.5f, 1, .13f));
        box (milk, metres (0, .76f, s * 1.43f), metres (2.5f, .11f, .15f));
        box (milk, metres (s * 1.26f, .76f, 0), metres (.15f, .11f, 3));
        for (auto z : { -1.4f, 0.f, 1.4f })
          box (red, metres (s * 1.26f, 1.53f, z), metres (.11f, 1.3f, .11f));
      }
      if (line.boarded && c.supper == seconds_t {}) {
        dl.translate (0, 0, 1);
        keeper (true);
      }
    }
    {
      Object dinner (dl);
      place (c.bottom);
      dl.translate (0, 0, 6);
      box (pine, metres (0, -1.56f, 0), metres (7, 3, 7));
      for (int j = -7; j <= 7; ++j)
        box (oak, metres (0, -.07f, j * .46f), metres (7, .14f, .45f));
      box (pine, metres (0, .87f, 0), metres (1.45f, .13f, 2.8f));
      for (auto s : { -1.f, 1.f })
        for (auto v : { -1.f, 1.f }) {
          box (pine,
               metres (s * .57f, .42f, v * 1.23f),
               metres (.13f, .85f, .13f));
          oval (milk,
                metres (s * .47f, .97f, v * .64f),
                metres (.205f, .1f, .205f));
          if (c.supper > seconds_t {})
            oval (honey,
                  metres (s * .47f, 1.025f, v * .64f),
                  metres (.19f, .05f, .19f));
        }
      if (c.supper > seconds_t {}) {
        pot (metres (0, .96f, 0));
        box (dark, metres (0, .98f, -1.16f), metres (.25f, .09f, .25f));
        dl.lit (false);
        oval (honey, metres (0, 1.16f, -1.16f), metres (.11f, .18f, .11f));
        dl.lit (true);
        box (dark, metres (0, 1.34f, -1.16f), metres (.24f, .06f, .24f));
        for (int j = 0; j < 4; ++j) {
          const auto t =
            std::fmod (.5f * seconds_value (c.supper) + .25f * j, 1.f);
          oval (milk,
                metres (.08f * std::sin (9 * t), 1.25f + t * .6f, 0),
                metres (.03f, .063f, .03f));
        }
        dl.translate (0, 0, 1.68f);
        keeper (false);
      }
    }
  }
}
