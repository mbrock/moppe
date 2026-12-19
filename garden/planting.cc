#include "planting.hh"

#include <moppe/render/surface_detail.hh>
#include <moppe/render/tube.hh>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace moppe::garden {
  Stage crop_stage (Crop crop, unsigned month) {
    if (crop == Crop::soil || month < 4 || month > 10)
      return Stage::resting;
    switch (crop) {
    case Crop::sisters:
    case Crop::tomatoes:
      if (month == 4 || month == 10)
        return Stage::resting;
      if (month == 5)
        return Stage::seedling;
      return month == 6 ? Stage::flowering : Stage::ripe;
    case Crop::berries:
      if (month == 5)
        return Stage::flowering;
      return month == 6 || month == 7 ? Stage::ripe : Stage::foliage;
    case Crop::carrots:
      return month < 6 ? Stage::seedling : Stage::ripe;
    case Crop::greens:
      return month == 4 ? Stage::seedling : Stage::ripe;
    case Crop::soil:
      break;
    }
    return Stage::resting;
  }

  namespace {
    using namespace render;
    using u::m;
    constexpr float tau = 2.f * std::numbers::pi_v<float>;

    // Mesh coordinates below are local to the root, in metres. A folded
    // midrib gives each blade a lit and a shaded side, including from below.
    Vec3 radial (float a) {
      return Vec3 (std::cos (a), 0.f, std::sin (a));
    }
    const Vec3 up (0, 1, 0);

    DisplayColor tint (DisplayColor c, float weight) {
      return DisplayColor (c.red * weight, c.green * weight, c.blue * weight);
    }

    void blade (DrawList& dl,
                Vec3 root,
                Vec3 tip,
                float breadth,
                float arch,
                DisplayColor green) {
      const auto d = tip - root;
      const auto across = normalized (cross (up, d)) * breadth;
      const auto rib = root + d * .56f + up * arch;
      for (float side : { -1.f, 1.f }) {
        const auto edge = rib + across * side - up * (breadth * .36f);
        const auto n = normalized (cross (d, edge - root) * side);
        dl.normal (n);
        dl.color (tint (green, .57f));
        dl.vertex (root);
        dl.color (tint (green, 1.15f));
        dl.vertex (rib);
        dl.color (green);
        dl.vertex (edge);
        dl.vertex (edge);
        dl.color (tint (green, 1.15f));
        dl.vertex (rib);
        dl.color (tint (green, .94f));
        dl.vertex (tip);
      }
    }

    void stick (DrawList& dl, Vec3 a, Vec3 b, float radius, DisplayColor c) {
      dl.color (c);
      render::tube (dl, position (a), position (b), radius * m, 6);
    }

    void fruit (DrawList& dl, Vec3 at, Vec3 diameters, DisplayColor c) {
      dl.push ();
      dl.translate (at);
      dl.scale (diameters);
      dl.color (c);
      dl.sphere (.5f, 9, 6);
      dl.pop ();
    }

    void flower (DrawList& dl, Vec3 centre, float r, DisplayColor colour) {
      for (int k = 0; k < 5; ++k) {
        const auto tip = centre + radial (k * tau / 5.f) * r;
        blade (dl, centre, tip + up * (r * .34f), r * .42f, r * .23f, colour);
      }
    }

    // A mound of maize, beans climbing the stalk, and trailing squash.
    // Reuse the same leaf, stem and fruit primitives as single-crop beds.
    void sisters (DrawList& dl, float phase, Stage stage) {
      const bool ripe = stage == Stage::ripe;
      const float size = stage == Stage::seedling ? .22f : ripe ? 1.f : .78f;
      constexpr DisplayColor corn (.35f, .56f, .12f);
      constexpr DisplayColor bean (.12f, .37f, .14f);
      constexpr DisplayColor gold (.98f, .72f, .16f);
      const auto top = up * (1.79f * size);
      dl.begin (Prim::Triangles);
      stick (dl, {}, top, .017f * size, corn);
      Vec3 last {};
      for (int i = 0; i < 22; ++i) {
        const float a = phase + i * .78f;
        const auto side = radial (a);
        const auto base = top * ((i + 1) / 26.f);
        if (i % 2 == 0) {
          const auto tip = base + (side * .39f + up * .082f) * size;
          blade (dl, base, tip, .047f * size, .148f * size, corn);
        }
        const auto vine = base * .84f + side * (.038f * size);
        stick (dl, last, vine, .005f * size, bean);
        last = vine;
        if (i % 3 == 0)
          blade (dl,
                 vine,
                 vine + side * (.195f * size),
                 .071f * size,
                 .05f * size,
                 bean);
      }
      for (int i = 0; i < 7; ++i) {
        const auto side = radial (phase + .89f * i);
        const auto node = (side * .178f + up * .172f) * size;
        stick (dl, {}, node, .01f * size, bean);
        blade (dl,
               node,
               node + (side * .244f - up * .041f) * size,
               .131f * size,
               .048f * size,
               DisplayColor (.25f, .46f, .14f));
        if (ripe)
          stick (dl, top, top + (up + side) * .104f, .005f, gold);
        if (stage == Stage::flowering && i % 3 == 0)
          flower (dl, node + up * .067f, .051f, gold);
      }
      dl.end ();
      if (ripe) {
        fruit (dl,
               top * .64f + radial (phase) * .043f,
               Vec3 (.079f, .247f, .079f),
               gold);
        fruit (dl,
               up * .082f + radial (phase) * .205f,
               Vec3 (.21f, .168f, .21f),
               DisplayColor (.91f, .39f, .075f));
      }
    }

    void tomatoes (DrawList& dl, float phase, Stage stage) {
      const auto lean = radial (phase);
      constexpr auto stem = DisplayColor (.28f, .43f, .13f);
      constexpr auto red = DisplayColor (.88f, .16f, .055f);
      // Hazel stake, three ties, side shoots, serrated compound leaves.
      dl.begin (Prim::Triangles);
      stick (dl,
             lean * .039f,
             up * 1.16f + lean * .058f,
             .013f,
             DisplayColor (.68f, .51f, .31f));
      Vec3 last {};
      const auto nodes = stage == Stage::seedling    ? 3
                         : stage == Stage::flowering ? 8
                                                     : 11;
      for (int j = 0; j < nodes; ++j) {
        const auto a = phase + 2.4f * j;
        const auto left = radial (a);
        const auto stem_tip = up * (.12f + j * .083f) + left * .011f;
        stick (dl, last, stem_tip, .0071f - .0003f * j, stem);
        last = stem_tip;
        if (j % 4 == 2)
          stick (dl,
                 stem_tip - lean * .02f,
                 stem_tip + lean * .07f,
                 .009f,
                 DisplayColor (.74f, .68f, .5f));
        const float reach = nodes == 3 ? .079f : .205f - .008f * j;
        const auto arm = (left + up * .26f) * reach;
        stick (dl, last, last + arm, .003f, stem);
        for (int k = 0; k < 7; ++k) {
          const auto offset = k == 6 ? 0.f : k % 2 ? .98f : -.98f;
          const auto start = last + arm * (.3f + .115f * k);
          const auto spread = radial (a + offset);
          const auto end =
            start + spread * (.098f - .004f * k) - up * (.045f - .005f * j);
          blade (dl,
                 start,
                 end,
                 .025f,
                 .028f,
                 DisplayColor (.28f + .04f * std::sin (a), .49f, .13f));
        }
      }
      dl.end ();
      if (stage == Stage::seedling)
        return;
      for (int j = 0; j < 3; ++j) {
        const auto bearing = phase + j * 2.4f;
        const auto side = radial (bearing);
        const bool early = stage == Stage::flowering;
        const auto start = up * (.32f + j * (early ? .145f : .195f));
        const auto tip = start + side * .14f - up * .065f;
        dl.begin (Prim::Triangles);
        stick (dl, start, tip + up * .052f, .004f, stem);
        dl.end ();
        for (int i = 0; i < 3; ++i) {
          const auto tomato =
            tip + radial (bearing + i * 2.1f) * .046f - up * (.046f * i);
          const float r = early ? .034f : .083f - .009f * j;
          dl.begin (Prim::Triangles);
          stick (dl, tip + up * .052f, tomato, .0028f, stem);
          if (early && j != 0) {
            flower (dl, tomato, .021f, { 1.f, .79f, .075f });
            dl.end ();
            continue;
          }
          for (int k = 0; k < 5; ++k) {
            auto centre = tomato + up * (r * .48f);
            blade (dl,
                   centre,
                   centre + radial (k * tau / 5.f) * .027f - up * .009f,
                   .005f,
                   .003f,
                   stem);
          }
          dl.end ();
          fruit (dl,
                 tomato,
                 Vec3 (r, .85f * r, r),
                 early || j == 2 ? DisplayColor (.55f, .68f, .16f)
                 : i == 2        ? DisplayColor (.98f, .43f, .06f)
                                 : red);
        }
      }
    }

    void rosette (DrawList& dl, Crop kind, float phase, Stage stage) {
      dl.begin (Prim::Triangles);
      if (kind == Crop::carrots) {
        for (int i = 0; i < 7; ++i) {
          const auto a = phase + 2.4f * i;
          const auto stem =
            radial (a) * (.04f + i * .008f) + up * (.275f - .014f * i);
          const auto green = DisplayColor (.32f, .5f + .02f * i, .12f);
          stick (dl, Vec3 {}, stem, .002f, green);
          for (int j = 0; j < 8; ++j) {
            const auto leaf = stem * (.42f + .076f * j);
            blade (dl,
                   leaf,
                   leaf +
                     radial (a + (j % 2 ? 1.f : -1.f)) * (.037f - .0025f * j) +
                     up * .023f,
                   .006f,
                   .004f,
                   green);
          }
        }
        dl.end ();
        fruit (dl,
               Vec3 {},
               Vec3 (.052f, .049f, .052f),
               DisplayColor (.93f, .37f, .056f));
        return;
      }
      if (kind == Crop::berries) {
        for (int i = 0; i < 7; ++i) {
          const auto a = phase + 2.4f * i;
          const auto stem = radial (a) * .074f + up * (.135f - .012f * i);
          stick (dl, Vec3 {}, stem, .003f, DisplayColor (.35f, .43f, .1f));
          for (int j = -1; j <= 1; ++j)
            blade (dl,
                   stem,
                   stem + radial (a + j) * .072f - up * .012f,
                   .028f,
                   .027f,
                   DisplayColor (.21f, .47f, .18f));
        }
        dl.end ();
        if (stage == Stage::ripe || stage == Stage::flowering)
          for (int i = 0; i < 4; ++i) {
            const auto tip = radial (phase + i * 1.57f) * .095f +
                             up * (stage == Stage::ripe ? .055f : .13f);
            dl.begin (Prim::Triangles);
            stick (dl, {}, tip, .002f, DisplayColor (.35f, .43f, .1f));
            if (stage == Stage::flowering)
              flower (dl, tip, .02f, { 1.f, .96f, .89f });
            dl.end ();
            if (stage == Stage::ripe)
              fruit (dl,
                     tip - up * .014f,
                     Vec3 (.034f, .048f, .034f),
                     DisplayColor (.89f, .09f, .04f));
          }
        return;
      }
      for (int i = 0; i < 22; ++i) {
        const auto a = phase + 2.4f * i;
        const float k = float (i) / 22;
        const auto d = radial (a) * (.16f - .13f * k);
        const auto tip = d + up * (.047f + .13f * k + .013f * std::sin (a));
        blade (dl,
               Vec3 {},
               tip,
               .063f - .027f * k,
               .076f - .035f * k,
               DisplayColor (.3f + .33f * k, .55f + .18f * k, .175f));
      }
      dl.end ();
    }

  }

  void
  draw_crops (DrawList& dl, const Survey& s, const Proposal& p, Stage stage) {
    if (p.kind != Kind::bed || p.crop == Crop::soil || stage == Stage::resting)
      return;
    const auto step = (p.crop == Crop::sisters    ? .78f
                       : p.crop == Crop::tomatoes ? .57f
                       : p.crop == Crop::carrots  ? .155f
                                                  : .322f) *
                      m;
    // A very large planting remains one editable object. Limit the
    // number of stems submitted in a single preview.
    const auto rows = [&] (meters_t extent) {
      return std::clamp (
        int (scalar_value ((extent - .09f * m) / step) + .35f), 1, 14);
    };
    const int cols = rows (p.width), count = rows (p.depth);
    const auto level = s.level (p.at);
    dl.state ().cull = false;
    for (int z = 0; z < count; ++z)
      for (int x = 0; x < cols; ++x) {
        const auto at = p.point (((x + .5f) / cols - .5f) * .94f,
                                 ((z + .5f) / count - .5f) * .94f);
        const float phase = (x + z * cols) * 2.4f + .31f;
        dl.push ();
        dl.translate (at_height (at, level + p.height - .004f * m));
        const auto width = std::min (p.width / cols, p.depth / count);
        const auto size = std::min (1.f, scalar_value (width / step));
        dl.scale (size, .92f + .11f * std::cos (phase), size);
        if (p.crop == Crop::sisters)
          sisters (dl, phase, stage);
        else if (p.crop == Crop::tomatoes)
          tomatoes (dl, phase, stage);
        else {
          if (stage == Stage::seedling)
            dl.scale (.34f, .42f, .34f);
          rosette (dl, p.crop, phase, stage);
        }
        dl.pop ();
      }
    dl.state ().cull = true;
  }

  namespace {
    void box (DrawList& dl,
              const Survey& site,
              Proposal p,
              DisplayColor color,
              meters_t base = {},
              std::optional<meters_t> datum = {}) {
      auto pt = [&] (float u, float v, float h) {
        auto at = p.point (u, v);
        auto ground = site.level (at);
        auto y = datum.value_or (ground) + base + h * p.height;
        if (datum && !h && base < .03f * m)
          y = std::min (y, ground - .01f * m);
        return position_value (at_height (at, y));
      };
      dl.color (color);
      const auto a = pt (-.5f, -.5f, 1), b = pt (-.5f, .5f, 1),
                 c = pt (.5f, .5f, 1), d = pt (.5f, -.5f, 1);
      const auto e = pt (-.5f, -.5f, 0), f = pt (-.5f, .5f, 0),
                 g = pt (.5f, .5f, 0), h = pt (.5f, -.5f, 0);
      auto face = [&] (Vec3 x, Vec3 y, Vec3 z, Vec3 w) {
        dl.normal (normalized (cross (y - x, z - x)));
        const auto width = length (y - x);
        const auto depth = length (w - x);
        dl.uv (0.f, 0.f);
        dl.vertex (x);
        dl.uv (width, 0.f);
        dl.vertex (y);
        dl.uv (width, depth);
        dl.vertex (z);
        dl.uv (0.f, depth);
        dl.vertex (w);
      };
      dl.begin (Prim::Quads);
      face (a, b, c, d);
      face (e, f, b, a);
      face (f, g, c, b);
      face (g, h, d, c);
      face (h, e, a, d);
      dl.end ();
    }

    void raised_bed (DrawList& dl,
                     const Survey& s,
                     const Proposal& p,
                     const Texture* materials) {
      auto part = p;
      const auto rim = Proposal::rim;
      const bool compost = p.kind == Kind::compost;
      // All parts share one level rim. Only the bottom course extends
      // down to meet the slope. The height is measured at the centre.
      const auto datum =
        compost ? std::nullopt : std::optional (s.level (p.at));
      const auto boards =
        std::clamp (int (std::ceil (meters_value (p.height) / .173f)), 1, 16);
      const auto step = p.height / boards;
      // Leave the bottom in the soil even on a slight slope.
      part.width = p.soil_width ();
      part.depth = p.soil_depth ();
      part.height = p.height * (compost ? .72f : 1.f);
      box (dl, s, part, DisplayColor (.256f, .17f, .128f), {}, datum);
      dl.material (0.f, .82f, 0.f);
      dl.set_texture (materials);
      dl.surface_detail (SurfaceDetail::Wood);
      for (int j = 0; j < boards; ++j) {
        const auto lift = j * step;
        part.height = step * (compost ? .81f : .973f);
        const auto c = tint (DisplayColor (.61f, .415f, .258f),
                             .89f + .065f * std::sin (j * 2.45f));
        for (auto sign : { -.5f, .5f }) {
          part.width = p.width;
          part.depth = rim;
          part.at = p.point (0.f, sign * (1.f - scalar_value (rim / p.depth)));
          box (dl, s, part, c, lift + .022f * m, datum);
          part.width = rim;
          part.depth = p.depth - 2 * rim;
          part.at = p.point (sign * (1.f - scalar_value (rim / p.width)), 0.f);
          box (dl, s, part, c, lift + .022f * m, datum);
        }
      }
      dl.surface_detail (SurfaceDetail::Metal);
      dl.material (.38f, .62f, 0.f);
      part.height = p.height + .039f * m;
      part.width = part.depth = .067f * m;
      for (auto x : { -.5f, .5f })
        for (auto z : { -.5f, .5f }) {
          part.at = p.point (x * (1.f - scalar_value (rim / p.width)),
                             z * (1.f - scalar_value (rim / p.depth)));
          box (dl, s, part, DisplayColor (.24f, .25f, .245f), {}, datum);
        }
      dl.set_texture (nullptr);
      dl.plain ();
      // The centre label doubles as a marker for the planted side.
      if (p.crop != Crop::soil) {
        part.at = p.point (.33f, .41f);
        part.height = .19f * m;
        part.width = .021f * m;
        part.depth = .012f * m;
        box (dl, s, part, DisplayColor (.67f, .51f, .31f), p.height, datum);
        part.width = .15f * m;
        part.height = .072f * m;
        box (dl,
             s,
             part,
             DisplayColor (.94f, .86f, .64f),
             p.height + .125f * m,
             datum);
      }
    }

    void hedge_foliage (DrawList& dl,
                        const Survey& s,
                        const Proposal& p,
                        float leaf) {
      // Join slightly irregular sections down the length of the row.
      // A rounded rectangle leaves room for taller shoots along the top.
      const auto width = meters_value (p.width);
      const auto height = meters_value (p.height);
      const auto depth = meters_value (p.depth);
      const int n = std::clamp (int (std::ceil (width / .137f)), 4, 380);
      constexpr int sides = 38;
      std::minstd_rand rng (1522);
      auto noise = [&] () {
        return 2.f * (float (rng ()) / float (rng.max ())) - 1.f;
      };
      auto curve = [] (float a) {
        return std::copysign (std::sqrt (std::abs (a)), a);
      };
      using Section = std::array<Vec3, sides>;
      Section prev;
      dl.push ();
      dl.translate (s.on_ground (p.at));
      dl.rotate (-radians_t (p.angle), up);
      dl.begin (Prim::Triangles);
      auto facet = [&] (Vec3 a, Vec3 b, Vec3 c, DisplayColor col) {
        dl.normal (normalized (cross (b - a, c - a)));
        dl.color (col);
        dl.vertex (a);
        dl.vertex (b);
        dl.vertex (c);
      };
      for (int i = 0; i <= n; ++i) {
        const auto u = float (i) / n - .5f;
        const auto level =
          meters_value (s.level (p.point (u, 0)) - s.level (p.at));
        auto centre = Vec3 (u * width, level + .55f * height, 0.f);
        const auto scale =
          .8f + .2f * std::min (1.f, std::min (i, n - i) * .5f);
        Section next;
        for (int k = 0; k < sides; ++k) {
          float a = k * (tau / sides);
          float r = scale * (.422f + .036f * noise () +
                             .017f * std::cos (i * .67f - k * .81f));
          next[k] = centre + Vec3 (0,
                                   height * r * curve (std::sin (a)),
                                   depth * r * curve (std::cos (a)));
        }
        for (int k = 0; k < sides; ++k) {
          int l = (k + 1) % sides;
          float a = k * (tau / sides);
          float phase = tau * noise ();
          auto tone = DisplayColor (.25f, .386f, .132f);
          auto colour =
            tint (tone, .78f + .26f * std::sin (a) + .19f * std::cos (phase));
          if (i == 0) {
            facet (centre, next[k], next[l], colour);
            continue;
          }
          if (i == n)
            facet (centre, next[l], next[k], colour);
          facet (prev[k], next[k], next[l], colour);
          facet (prev[k], next[l], prev[l], tint (colour, .92f));
          auto origin = prev[k] + (next[l] - prev[k]) * (.5f + .28f * noise ());
          // Two folded leaves break up the surface, more loosely on top.
          for (float side : { -1.f, 1.f }) {
            auto d = Vec3 (side * (.684f + .16f * noise ()),
                           .4f * std::sin (a) + .38f * std::cos (phase),
                           .58f * std::cos (a));
            blade (dl,
                   origin,
                   origin + d * leaf,
                   .313f * leaf,
                   .31f * leaf,
                   tint (colour, 1.29f + .22f * side * std::sin (phase)));
          }
        }
        prev = next;
      }
      dl.end ();
      dl.pop ();
    }

    void hedge (DrawList& dl, const Survey& s, const Proposal& p) {
      // Separate stools follow the slope. A dark inner canopy under the
      // shoots also keeps a long trimmed hedge opaque from across the yard.
      const auto count =
        std::clamp (int (std::ceil (meters_value (p.width) / .48f)), 1, 96);
      auto width = meters_value (p.width) / count;
      auto depth = meters_value (p.depth);
      auto height = meters_value (p.height);
      auto leaf =
        std::min ({ width * .22f, depth * .13f, height * .11f, .118f });
      constexpr DisplayColor twig (.29f, .22f, .13f);
      dl.state ().cull = false;
      hedge_foliage (dl, s, p, leaf);
      for (int j = 0; j < count; ++j) {
        dl.push ();
        dl.translate (s.on_ground (p.point ((j + .5f) / count - .5f, 0.f)));
        dl.rotate (-radians_t (p.angle), up);
        const auto phase = j * 2.4f + .5f;
        const auto h = height * (.96f + .04f * std::sin (phase));
        auto green = tint (DisplayColor (.32f, .461f, .143f),
                           .98f + .08f * std::cos (phase));
        dl.begin (Prim::Triangles);
        auto fork = up * (.23f * h);
        stick (dl, {}, fork, .32f * leaf, twig);
        for (int k = 0; k < 30; ++k) {
          float a = phase + 2.4f * k;
          float level = (.5f + k) / 30.f;
          auto outward = Vec3 (
            .47f * width * std::cos (a), 0.f, .43f * depth * std::sin (a));
          auto start = up * (h * (.09f + .78f * level)) + outward * .57f;
          auto end =
            start + outward * (level > .88f ? .18f : .45f) + up * (.08f * h);
          if (k % 5 == 0)
            stick (dl, fork, start, leaf * .112f, twig);
          stick (dl, start, end, leaf * .037f, twig);
          for (int n = 0; n < 7; ++n) {
            auto base = start + (end - start) * ((n + 1.f) / 7);
            float orientation = a + 1.4f * std::sin (n * 2.4f + k);
            auto top = base + leaf * (radial (orientation) * .9f +
                                      up * (.43f + .37f * std::sin (a + n)));
            blade (dl,
                   base,
                   top,
                   leaf * .316f,
                   leaf * .18f,
                   tint (green, .79f + .34f * level + .14f * std::cos (a + n)));
          }
        }
        dl.end ();
        dl.pop ();
      }
      dl.state ().cull = true;
    }

    void water_butt (DrawList& dl, const Survey& s, const Proposal& p) {
      dl.push ();
      dl.translate (s.on_ground (p.at));
      const auto y = meters_value (p.height), r = .5f * meters_value (p.width);
      dl.begin (Prim::Triangles);
      const auto body = DisplayColor (.18f, .36f, .36f);
      const auto rim = DisplayColor (.15f, .26f, .27f);
      auto band = [&] (float lo, float hi, float radius) {
        render::tube (dl,
                      position (up * (y * lo)),
                      position (up * (y * hi)),
                      radius * m,
                      26);
      };
      auto draw = [&] (float lo, float hi, float size, DisplayColor color) {
        dl.color (color);
        band (lo, hi, r * size);
      };
      draw (.0f, .98f, 1.f, body);
      draw (.10f, .14f, 1.032f, rim);
      draw (.79f, .83f, 1.032f, rim);
      draw (.97f, 1.f, 1.046f, rim);
      draw (1.f, 1.008f, .9f, body);
      const auto tap = Vec3 (0, meters_value (p.tap_height ()), r);
      const auto end = tap + Vec3 (0, 0, .084f);
      stick (dl, tap, end, .016f, DisplayColor (.68f, .52f, .27f));
      stick (dl,
             end + up * .024f,
             end - up * .041f,
             .013f,
             DisplayColor (.68f, .52f, .27f));
      stick (dl,
             end + Vec3 (-.035f, .025f, 0),
             end + Vec3 (.035f, .025f, 0),
             .009f,
             DisplayColor (.79f, .21f, .091f));
      dl.end ();
      dl.pop ();
    }
  }

  void draw_planting (render::DrawList& dl,
                      const Survey& site,
                      const Proposal& p,
                      const render::Texture* materials) {
    if (p.kind == Kind::patio) {
      const auto nx = std::clamp (
        int (std::round (scalar_value (p.width / (.6f * m)))), 1, 60);
      const auto nz = std::clamp (
        int (std::round (scalar_value (p.depth / (.6f * m)))), 1, 60);
      auto stone = p;
      stone.width = p.width / nx - .009f * m;
      stone.depth = p.depth / nz - .009f * m;
      for (int j = 0; j < nz; ++j)
        for (int i = 0; i < nx; ++i) {
          stone.at = p.point ((i + .5f) / nx - .5f, (j + .5f) / nz - .5f);
          box (
            dl,
            site,
            stone,
            tint ({ .72f, .68f, .59f }, .89f + .024f * ((i * 3 + j * 5) % 7)));
        }
    } else if (p.kind == Kind::path) {
      const auto n = std::clamp (int (meters_value (p.width) / .32f), 1, 70);
      auto plank = p;
      plank.width = p.width / n * .974f;
      for (int j = 0; j < n; ++j) {
        plank.at = p.point ((j + .5f) / n - .5f, 0.f);
        box (dl,
             site,
             plank,
             tint (DisplayColor (.74f, .6f, .431f),
                   .92f + .076f * std::sin (j * 6.7f)));
      }
    } else if (p.cover ()) {
      // The separate flowering pass follows the season in Scene.
      return;
    } else if (p.kind == Kind::hedge) {
      hedge (dl, site, p);
    } else if (p.kind == Kind::barrel) {
      water_butt (dl, site, p);
    } else if ((p.kind == Kind::bed || p.kind == Kind::compost) && !p.existing)
      raised_bed (dl, site, p, materials);
  }
}
