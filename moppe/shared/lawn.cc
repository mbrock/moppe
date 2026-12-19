#include <moppe/shared/lawn.hh>
#include <moppe/shared/random.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/flower_meshes.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::lawn {
  namespace shoots {
    using render::DrawList;
    using Species = render::FlowerSpecies;
    using u::m;
    constexpr auto mm = .001f * m;
    constexpr auto tau = PI2 * u::rad;
    const auto up = unit_direction (Vec3 (0, 1, 0));

    // Independent of the terrain RNG and of the order of the other beds.
    struct Seed {
      std::uint32_t state;
      proportion_t next () {
        return next_share (state);
      }
      float unit () {
        return next ().numerical_value_in (one);
      }
      radians_t bearing () {
        return tau * unit ();
      }
    };

    DisplayColor tint (DisplayColor colour, float gain) {
      return scale_display (colour, gain * scale_factor[one]);
    }

    // One small coordinate frame per rosette. Use the same vertices on
    // both sides so a low raking view can see the folded leaf margins.
    void enter (DrawList& dl, position_t foot, radians_t angle) {
      dl.push ();
      dl.translate (foot);
      dl.rotate (angle, 0, 1, 0);
      dl.begin (render::Prim::Triangles);
    }

    void leave (DrawList& dl) {
      dl.end ();
      dl.pop ();
    }

    void prepare (DrawList& dl) {
      dl.lit (true);
      dl.fogged (true);
      dl.state ().cull = false;
      dl.material (.008f, .84f, .021f, .12f);
    }

    void side (DrawList& dl,
               displacement_t a,
               displacement_t b,
               displacement_t c,
               DisplayColor colour) {
      dl.color (colour);
      dl.vertex (a);
      dl.vertex (b);
      dl.vertex (c);
    }

    displacement_t radial (radians_t a, meters_t radius, meters_t high) {
      return displacement (
        radius * libm::cos (a), high, radius * libm::sin (a));
    }

    void stalk (DrawList& dl,
                displacement_t top,
                meters_t radius,
                DisplayColor green) {
      auto a = displacement (radius, {}, {});
      auto b = displacement ({}, {}, radius);
      const auto root = displacement ({}, -7 * mm, {});
      dl.normal (up);
      for (auto across : { a, b }) {
        side (dl, root - across, root + across, top + across, green);
        side (dl, top + across, top - across, root - across, green);
      }
    }

    void leaflet (DrawList& dl,
                  displacement_t node,
                  radians_t angle,
                  meters_t reach,
                  DisplayColor leaf,
                  bool detailed) {
      const auto ahead = radial (angle, reach, reach * .29f);
      const auto sideway = radial (angle + tau / 4, reach * .38f, {});
      const auto edge = node + ahead * .65f;
      const auto root = node + ahead * .06f;
      const auto tip = node + ahead;
      auto arch = displacement ({}, reach * .108f, {});
      const auto vein = edge + arch;
      for (int sign : { -1, 1 }) {
        auto wing = sideway * sign;
        auto cheek = edge + wing;
        auto shoulder = tip + wing * .56f - ahead * .081f;
        dl.normal (direction_of (displacement ({}, reach, {}) + wing * .61f));
        side (dl, root, cheek, vein, tint (leaf, .79f));
        side (dl, cheek, shoulder, vein, leaf);
        side (dl, vein, shoulder, tip, tint (leaf, 1.07f));
        if (detailed) {
          // A pale crescent spanning the central vein on each leaflet.
          auto light = tint (leaf, 1.42f);
          const auto centre = vein - ahead * .054f + arch * .26f;
          side (dl,
                centre,
                centre - ahead * .069f,
                cheek - wing * .27f - ahead * .143f + arch * .61f,
                light);
        }
      }
    }

    // White clover heads open from the base. The older florets droop
    // beneath the creamy new ones. Vary height separately from leaf size.
    void puff (DrawList& dl,
               position_t at,
               radians_t bearing,
               meters_t rise,
               bool pink) {
      enter (dl, at, bearing);
      const auto crown = displacement (.14f * rise, rise, {});
      stalk (dl, crown, 1.58f * mm, { .37f, .51f, .158f });
      const auto width = std::clamp (.111f * rise, 12 * mm, 23 * mm);
      for (int j = 0; j < 22; ++j) {
        const auto angle = j * 2.399963f * u::rad;
        const auto t = j / 21.f;
        const auto h = width * (1.45f * t - .39f);
        const auto r = width * (1.24f - .84f * t);
        const auto base = crown + radial (angle, r * .25f, h * .44f);
        const auto point = crown + radial (angle, r, h);
        auto edge = radial (angle + tau / 4, width * .32f, {});
        const auto centre = point + displacement ({}, width * .38f, {});
        const auto pigment = pink       ? DisplayColor (.961f, .60f, .668f)
                             : t < .24f ? DisplayColor (.82f, .655f, .559f)
                                        : DisplayColor (.988f, .966f, .864f);
        dl.normal (direction_of (radial (angle, r * .65f, width * (.32f + t))));
        side (dl, base, point - edge, centre, pigment);
        side (dl, centre, point + edge, base, tint (pigment, .94f));
      }
      leave (dl);
    }

    void clover (DrawList& green,
                 DrawList& flowers,
                 Seed& seed,
                 position_t at,
                 meters_t size,
                 bool bloom,
                 bool marks) {
      const auto yaw = seed.bearing ();
      enter (green, at, yaw);
      const auto head = displacement (.22f * size, .69f * size, {});
      const auto leaf =
        tint ({ .298f, .536f, .194f }, .84f + .32f * seed.unit ());
      stalk (green, head, 1.52f * mm, tint (leaf, .72f));
      const auto span = std::clamp (size * .279f, 19 * mm, 59 * mm);
      for (int i = 0; i < 3; ++i)
        leaflet (green, head, tau * i / 3, span, leaf, marks);
      leave (green);
      if (bloom)
        puff (flowers, at, yaw + tau * .43f, size * 1.12f, seed.unit () < .09f);
    }

    // Broad ground rosettes with arching leaf tips. A few old seed
    // spikes stand above the leaves at the less frequently cut edges.
    void herbs (DrawList& dl, Seed& seed, position_t foot, meters_t size) {
      enter (dl, foot, seed.bearing ());
      const auto colour =
        tint ({ .398f, .539f, .192f }, .78f + seed.unit () * .34f);
      const auto root = displacement ({}, -6 * mm, {});
      for (int i = 0; i < 10; ++i) {
        const auto yaw = i * 2.39996f * u::rad;
        const auto reach = size * (.36f + .71f * seed.unit ());
        const auto arch = size * (.53f + seed.unit () * .44f);
        const auto fold = radial (yaw, reach * .52f, arch * .84f);
        const auto edge = radial (yaw + tau * .25f, size * .102f, {});
        const auto tip =
          radial (yaw, reach, arch * (.31f + seed.unit () * .67f));
        const auto vein = fold + displacement ({}, size * .058f, {});
        for (auto wing : { edge, -edge }) {
          dl.normal (direction_of (radial (yaw, reach * .5f, arch) + wing * 3));
          side (dl, root, fold + wing, vein, tint (colour, .71f));
          side (dl, vein, fold + wing, tip, colour);
        }
      }
      if (seed.unit () < .48f) {
        auto head = radial (seed.bearing (), .33f * size, size * 1.68f);
        stalk (dl, head, 1.6f * mm, tint (colour, .93f));
        const auto spike = head + displacement ({}, .281f * size, {});
        const auto stem = displacement (7 * mm, {}, {});
        side (dl, head, spike + stem, spike - stem, { .656f, .541f, .293f });
      }
      leave (dl);
    }

    // Reuse the game's meadow meshes and their reduced outlines.
    // These local patches bypass the procedural grass exclusion around
    // a building. The imported survey has no procedural grass pass at all.
    void bloom (DrawList& dl,
                position_t at,
                radians_t yaw,
                Species kind,
                meters_t high,
                bool detailed,
                float tone) {
      static const auto lib = render::build_flower_meshes ();
      constexpr int heights[] { 493, 416, 436, 492, 261 };
      const auto i = std::size_t (kind);
      const auto& part =
        lib.slices[i + (detailed ? 0 : render::flower_species_count)];
      const auto scale = scalar_value (high / (heights[i] * mm));
      const auto width = std::max (.59f, scale * 1.26f);
      enter (dl, at, yaw);
      for (unsigned j = 0; j < part.index_count; ++j) {
        const auto& v = lib.vertices[lib.indices[part.first_index + j]];
        const auto& p = v.pos_part;
        const auto& c = v.color_flex;
        const auto& n = v.norm_ao;
        dl.normal (normalized (Vec3 (n[0], n[1] * width / scale, n[2])));
        dl.color (tint ({ c[0], c[1], c[2] }, tone * (.7f + .3f * n[3])));
        dl.vertex (
          displacement (p[0] * width * m, p[1] * scale * m, p[2] * width * m));
      }
      leave (dl);
    }
  }

  void verge (render::DrawList& leaves,
              render::DrawList& flowers,
              const KalnaSite& k,
              Ground ground,
              Clear clear) {
    using namespace shoots;
    // Drifts in the rough grass beside the fence, behind the hammock,
    // around the fallen maple and out in the orchard. The gaps leave the
    // worn tracks, deck, hose points and service cover accessible.
    struct Drift {
      int east, south, across, along;
      Species kind;
    };
    using enum render::FlowerSpecies;
    constexpr Drift groups[] { { -6310, 29630, 1380, 1250, Buttercup },
                               { -4610, 24920, 1880, 2220, OxeyeDaisy },
                               { -2320, 21620, 890, 1870, RedCampion },
                               { 4160, 30550, 2010, 910, Harebell },
                               { 7200, 26910, 1710, 2100, OxeyeDaisy },
                               { 9850, 24510, 2050, 840, Buttercup },
                               { 15630, 21800, 3220, 2700, OxeyeDaisy },
                               { 3460, 23100, 1280, 920, Buttercup },
                               { 2250, 18500, 1050, 1820, OxeyeDaisy },
                               { 5200, 15440, 1410, 1120, RedCampion },
                               { -5000, 16800, 1540, 1520, Harebell },
                               { -2930, 14470, 990, 710, Buttercup },
                               { -7300, 10200, 740, 2820, OxeyeDaisy },
                               { -5070, 7510, 1230, 1070, RedCampion },
                               { -2620, 6160, 1120, 950, Harebell },
                               { 1660, 11800, 970, 1240, OxeyeDaisy },
                               { 8970, 8250, 1530, 2010, WoodAnemone },
                               { 13100, 10830, 3110, 1910, Buttercup },
                               { 17210, 4610, 3200, 2070, Harebell },
                               { 2230, 4350, 900, 740, Buttercup },
                               { 7720, 2510, 1400, 2250, WoodAnemone },
                               { -7210, 1930, 780, 3170, Harebell },
                               { -4170, 1050, 900, 1830, OxeyeDaisy },
                               { 2880, -1450, 2080, 1600, WoodAnemone },
                               { 8900, -4890, 1170, 2010, WoodAnemone },
                               { 13000, -6360, 1760, 3090, OxeyeDaisy },
                               { 3840, -8870, 1890, 1080, Harebell },
                               { 2550, -13110, 1560, 2160, RedCampion },
                               { 7090, -14950, 2290, 1580, OxeyeDaisy },
                               { -5680, -10130, 980, 810, Buttercup },
                               { -7180, -13670, 630, 800, WoodAnemone },
                               { -4380, -13910, 940, 1020, Harebell },
                               { 15330, -13700, 1670, 2230, RedCampion },
                               { -7530, -22250, 770, 1920, Harebell },
                               { -3610, -23620, 2210, 1620, OxeyeDaisy },
                               { 4310, -20250, 2390, 2050, Buttercup },
                               { 9960, -24520, 2330, 2550, RedCampion },
                               { 15450, -26410, 2140, 3300, OxeyeDaisy },
                               { -6100, -29320, 1940, 2530, Buttercup },
                               { 1390, -28850, 1150, 2650, OxeyeDaisy },
                               { 7830, -32610, 2260, 1450, Harebell },
                               { 12800, -32010, 1870, 880, Buttercup } };
    prepare (leaves);
    prepare (flowers);
    Seed seed { 182747u };
    for (auto drift : groups) {
      auto count = 15 + std::min (32, drift.across * drift.along / 185000);
      for (int i = 0; i < count; ++i) {
        const auto angle = seed.bearing ();
        const auto radius = std::sqrt (seed.unit ());
        const auto local = radial (angle, radius * m, {});
        auto p = k.plot.world (displacement (
          x_of (local) * (.001f * drift.across) + drift.east * mm,
          {},
          z_of (local) * (.001f * drift.along) + drift.south * mm));
        if (!clear (plan (p)))
          continue;
        auto at =
          position (position_value (at_height (plan (p), ground (plan (p)))) -
                    position_value (k.plot.at));
        const auto style = seed.unit ();
        const auto high =
          (.76f + .43f * seed.unit ()) * (1.12f - .24f * radius);
        if (style < .29f) {
          const auto yaw = seed.bearing ();
          bloom (flowers,
                 at,
                 yaw,
                 drift.kind,
                 (drift.kind == WoodAnemone ? 224 : 382) * mm * high,
                 false,
                 .92f + .17f * seed.unit ());
        } else if (style < .56f)
          herbs (leaves, seed, at, high * 203 * mm);
        else
          clover (
            leaves, flowers, seed, at, high * 165 * mm, style > .908f, false);
      }
    }
  }

  void tufts (render::DrawList& leaves,
              render::DrawList& flowers,
              int tile_x,
              int tile_z,
              Ground ground,
              GroundCover cover) {
    using namespace shoots;
    const auto key = lattice_hash (tile_x, tile_z, 11971u);
    const auto start = plan_position (tile_x * tile_size, tile_z * tile_size);
    const auto place = [&] (Seed& random) {
      auto x = random.unit () * tile_size;
      auto z = random.unit () * tile_size;
      return start + plan_displacement (x, z);
    };
    leaves.state ().cull = false;
    leaves.begin (render::Prim::Triangles);
    // The blades lean in threes, with the tips taking most of the sun.
    // Seed each tuft before the clearance test. Moving a bench never
    // shuffles the leaves around it.
    for (unsigned i = 0; i < 1560; ++i) {
      Seed seed { lattice_hash (key, i, 101u) };
      const auto p = place (seed);
      const auto cut = cover (p);
      if (cut == Cover::bare)
        continue;
      const auto root = at_height (p, ground (p) - 7 * mm);
      const bool rough = cut == Cover::rough;
      const bool dry = cut == Cover::stubble;
      const auto height = (44.f + 69.f * seed.unit ()) * mm *
                          (rough ? 3.65f
                           : dry ? 1.65f
                                 : 1.f);
      const auto angle = seed.bearing ();
      const auto tone = seed.unit ();
      const auto leaf = mix_display (
        dry ? DisplayColor (.49f, .37f, .21f) : DisplayColor (.31f, .49f, .20f),
        dry || rough ? DisplayColor (.81f, .71f, .43f)
                     : DisplayColor (.62f, .65f, .31f),
        tone * blend_weight[one]);
      const auto blades = rough ? 6 : 3;
      for (int j = 0; j < blades; ++j) {
        const auto yaw = angle + (j + .15f * seed.unit ()) * tau / blades;
        const auto width = (7.f + 10.f * seed.unit ()) * mm;
        const auto edge = radial (yaw, rough ? width * 1.65f : width, {});
        const auto tilt = yaw + tau / 4;
        const auto rise = height * (.7f + .44f * seed.unit ());
        const auto top = radial (tilt,
                                 (.25f + .62f * seed.unit ()) * rise *
                                   (dry     ? .36f
                                    : rough ? .8f
                                            : 1.f),
                                 rise);
        const auto base = root + as_move (radial (tilt, 19 * mm, {}));
        leaves.normal (direction_of (radial (tilt, 3 * mm, 8 * mm)));
        leaves.color (tint (leaf, .65f));
        leaves.vertex (base - as_move (edge));
        leaves.vertex (base + as_move (edge));
        leaves.color (tint (leaf, 1.16f));
        leaves.vertex (base + as_move (top));
      }
    }
    leaves.end ();
    prepare (leaves);
    prepare (flowers);
    using enum render::FlowerSpecies;
    for (unsigned i = 0; i < 10; ++i) {
      Seed patch { lattice_hash (key, i, 263u) };
      const auto centre = place (patch);
      auto kind = patch.unit () < .44f ? Buttercup : OxeyeDaisy;
      for (unsigned j = 0; j < 9; ++j) {
        Seed seed { lattice_hash (key, 9 * i + j, 431u) };
        const auto angle = seed.bearing ();
        auto p = centre + plan (radial (angle, 570 * mm * seed.unit (), {}));
        // Keep every plant in the tile whose clearance mask owns it.
        const auto d = p - start;
        if (x_of (d) < meters_t {} || x_of (d) >= tile_size ||
            z_of (d) < meters_t {} || z_of (d) >= tile_size)
          continue;
        const auto cut = cover (p);
        if (cut == Cover::bare || cut == Cover::stubble)
          continue;
        const auto foot = at_height (p, ground (p));
        const auto high = (83.f + 57.f * seed.unit ()) * mm *
                          (cut == Cover::rough ? 2.45f : 1.f);
        if (i < 5 && j < 4)
          bloom (flowers, foot, angle, kind, high * 1.42f, false, 1.f);
        else if (j < 2)
          herbs (leaves, seed, foot, high);
        else
          clover (leaves, flowers, seed, foot, high, j == 4, false);
      }
    }
  }

  void sow (render::DrawList& leaves,
            render::DrawList& flowers,
            const Sowing& patch,
            Ground ground) {
    using namespace shoots;
    auto angle = radians_t (patch.heading);
    const auto c = libm::cos (angle), s = libm::sin (angle);
    auto place = [&] (meters_t x, meters_t z) {
      auto p = patch.centre + plan_displacement (x * c - z * s, x * s + z * c);
      return at_height (p, ground (p));
    };
    const bool lawn = patch.mix == Mix::clover;
    // Seed from position only. Editing the size moves each existing shoot
    // with its patch and extends the same sequence of new seeds.
    auto cell = [] (meters_t a) {
      return std::uint32_t (std::lround (meters_value (a) * 16.f));
    };
    Seed seed { 111019u ^ cell (x_of (patch.centre)) * 17713u ^
                cell (z_of (patch.centre)) * 31469u };
    const auto area = scalar_value (patch.width * patch.depth / (m * m));
    const auto rise =
      std::clamp (patch.height, 55 * mm, lawn ? 265 * mm : 920 * mm);
    const auto count =
      std::clamp (int (area * (lawn ? 156 : 61)), 9, lawn ? 3380 : 1510);
    prepare (leaves);
    prepare (flowers);
    using enum render::FlowerSpecies;
    constexpr Species mix[] { Buttercup,  RedCampion, OxeyeDaisy, Harebell,
                              OxeyeDaisy, Buttercup,  Harebell };
    // Small groups of a species seed adjacent to one another.
    constexpr int clump = 11;
    meters_t x {}, z {};
    for (int i = 0; i < count; ++i) {
      if (i % clump == 0) {
        x = (seed.unit () - .5f) * .952f * patch.width;
        z = (seed.unit () - .5f) * .952f * patch.depth;
      }
      auto draw = [&] (meters_t origin, meters_t span) {
        const auto t =
          origin + (seed.unit () - .5f) * std::min (.67f * span, .86f * m);
        return t < -span / 2 ? -span - t : t > span / 2 ? span - t : t;
      };
      const auto dx = draw (x, patch.width), dz = draw (z, patch.depth);
      auto at = place (dx, dz);
      const auto size = rise * (.68f + .48f * seed.unit ());
      const auto roll = seed.unit ();
      if (lawn)
        clover (leaves, flowers, seed, at, size, roll < .116f, count < 1600);
      else if (roll < .29f) {
        const auto yaw = seed.bearing ();
        bloom (flowers,
               at,
               yaw,
               mix[(i / clump) % std::size (mix)],
               size,
               count < 590,
               .90f + .20f * seed.unit ());
      } else if (roll < .64f)
        herbs (leaves, seed, at, std::min (242 * mm, size * .64f));
      else
        clover (leaves,
                flowers,
                seed,
                at,
                std::min (185 * mm, size * .42f),
                roll > .93f,
                false);
    }
  }
}
