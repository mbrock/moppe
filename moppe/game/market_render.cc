#include <moppe/game/market_render.hh>

#include <moppe/game/basket_render.hh>
#include <moppe/game/bus_render.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/market_craft_render.hh>
#include <moppe/game/market_driver.hh>
#include <moppe/game/pickup_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/garments.hh>
#include <moppe/shared/hand_over.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::market {
  namespace grocer {
    void fish (List& dl) {
      block (dl,
             {},
             .133f * m,
             {},
             .5f * m,
             .09f * m,
             .31f * m,
             { .655f, .779f, .746f });
      for (int i = -1; i <= 1; ++i) {
        dl.push ();
        dl.translate (displacement (i * .015f * m, .19f * m, i * .095f * m));
        dl.rotate ((i * .083f + (i ? 0.f : 3.14f)) * u::rad, world_up);
        dl.material (.57f, .37f, .12f);
        oval (dl,
              {},
              {},
              {},
              .17f * m,
              .038f * m,
              .046f * m,
              { .675f, .764f, .755f });
        oval (dl,
              {},
              .017f * m,
              .01f * m,
              .161f * m,
              .03f * m,
              .031f * m,
              { .17f, .332f, .357f });
        for (int side : { -1, 1 }) {
          oval (dl,
                -.17f * m,
                {},
                side * .017f * m,
                .046f * m,
                .008f * m,
                .016f * m,
                blue);
          oval (dl,
                .122f * m,
                .028f * m,
                side * .02f * m,
                .008f * m,
                .008f * m,
                .008f * m,
                tar);
        }
        dl.pop ();
      }
      dl.material (0, .8f, 0);
    }

    void harvest (List& dl) {
      for (int j : { -1, 1 })
        for (int i = -1; i <= 1; ++i) {
          dl.push ();
          dl.translate (displacement (i * .158f * m, .16f * m, j * .075f * m));
          dl.rotate ((i * 1.41f + j * .97f) * u::rad, world_up);
          oval (dl,
                {},
                {},
                {},
                .073f * m,
                .08f * m,
                .071f * m,
                i == -1 ? rust
                : i     ? moss
                        : leaf);
          for (int k = 0; k < 4; ++k) {
            dl.rotate (1.57f * u::rad, world_up);
            dl.push ();
            dl.rotate ((k * .14f + .18f) * u::rad, axis_z);
            oval (dl,
                  .048f * m,
                  .079f * m,
                  {},
                  .02f * m,
                  (k % 2 ? .054f : .083f) * m,
                  .044f * m,
                  k % 2 ? leaf : moss);
            dl.pop ();
          }
          dl.pop ();
        }
    }
  }

  void crate (render::DrawList& dl, Goods g, bool filled) {
    using namespace grocer;
    const auto stripe = g == Goods::herring ? blue : bottle;
    const auto x = crate_width / 2, z = crate_depth / 2;
    block (dl, {}, .012f * m, {}, crate_width, .024f * m, crate_depth, fir);
    for (int i : { -1, 1 }) {
      for (int j : { -1, 1 })
        block (dl,
               i * (x - .033f * m),
               crate_height / 2,
               j * (z - .033f * m),
               .032f * m,
               crate_height,
               .032f * m,
               birch);
      for (int k = 0; k < 3; ++k) {
        const auto y = (.058f + .076f * k) * m;
        const auto col = k == 1 ? stripe : birch;
        block (dl,
               {},
               y,
               i * (z - .009f * m),
               crate_width,
               .065f * m,
               .018f * m,
               col);
        const auto end = i * (x - .008f * m);
        if (k == 2) {
          // A slot under the lip for a gloved hand.
          for (int j : { -1, 1 })
            block (
              dl, end, y, j * .116f * m, .016f * m, .065f * m, .102f * m, col);
          block (
            dl, end, y + .02f * m, {}, .016f * m, .025f * m, .134f * m, col);
        } else
          block (
            dl, end, y, {}, .016f * m, .065f * m, crate_depth - .034f * m, col);
      }
      block (dl, {}, .135f * m, i * z, .117f * m, .043f * m, .004f * m, linen);
    }
    if (!filled)
      return;
    if (g == Goods::herring)
      fish (dl);
    else
      harvest (dl);
  }

  namespace grocer {
    // Waxed linen, a coloured woollen band from the supplier,
    // a crossed string and the two ends of the knot.
    void parcel (List& dl, Goods kind, bool casting, bool both = false) {
      const auto wool = kind == Goods::herring ? blue : bottle;
      constexpr auto mm = .001f * m;
      block (dl, {}, 66 * mm, {}, 368 * mm, 119 * mm, 253 * mm, linen);
      if (casting)
        return;
      for (const int s : { -1, 1 }) {
        oval (dl, s * 165 * mm, 65 * mm, {}, 33 * mm, 61 * mm, 127 * mm, linen);
        block (dl,
               s * 126 * mm,
               66 * mm,
               {},
               49 * mm,
               126 * mm,
               260 * mm,
               both ? (s > 0 ? blue : bottle) : wool);
        block (
          dl, s * 126 * mm, 66 * mm, {}, 6 * mm, 129 * mm, 264 * mm, linen);
      }
      block (dl, {}, 66 * mm, {}, 395 * mm, 134 * mm, 13 * mm, rust);
      block (dl, {}, 66 * mm, {}, 15 * mm, 136 * mm, 266 * mm, rust);
      oval (dl, {}, 145 * mm, {}, 22 * mm, 17 * mm, 18 * mm, rust);
      for (const int s : { -1, 1 }) {
        dl.push ();
        dl.translate (displacement ({}, 139 * mm, {}));
        dl.rotate (s * .28f * u::rad, axis_z);
        block (dl, s * 41 * mm, {}, {}, 76 * mm, 11 * mm, 25 * mm, rust);
        dl.pop ();
      }
    }

    // Turn the wall back in on itself. The same blue rim is visible from
    // above when the bowls are full and from the path when washed up.
    void bowl (List& dl,
               DisplayColor rim,
               bool full,
               Goods trade,
               bool mixed,
               bool with_spoon = true) {
      constexpr auto mm = .001f * m;
      constexpr auto china = DisplayColor { .983f, .918f, .785f };
      constexpr auto broth = DisplayColor { .827f, .382f, .093f };
      dl.material (0, .35f, .05f);
      const auto ring = [&] (meters_t y0,
                             meters_t r0,
                             meters_t y1,
                             meters_t r1,
                             DisplayColor colour) {
        dl.color (colour);
        dl.begin (render::Prim::Quads);
        const auto corner = [&] (int i, meters_t y, meters_t r) {
          const auto angle = tau * i / 24;
          const auto x = libm::cos (angle), z = libm::sin (angle);
          dl.normal (direction_of (
            displacement ((y1 - y0) * x, r0 - r1, (y1 - y0) * z)));
          dl.vertex (displacement (r * x, y, r * z));
        };
        for (int i = 0; i < 24; ++i) {
          corner (i, y0, r0);
          corner (i, y1, r1);
          corner (i + 1, y1, r1);
          corner (i + 1, y0, r0);
        }
        dl.end ();
      };
      emit_cyl_y (dl, {}, {}, {}, 11 * mm, 53 * mm, 56 * mm, 24, china);
      ring (6 * mm, 54 * mm, 23 * mm, 81 * mm, china);
      ring (23 * mm, 81 * mm, 61 * mm, 106 * mm, china);
      ring (61 * mm, 106 * mm, 68 * mm, 108 * mm, rim);
      ring (68 * mm, 108 * mm, 70 * mm, 103 * mm, rim);
      ring (70 * mm, 103 * mm, 65 * mm, 101 * mm, rim);
      ring (65 * mm, 101 * mm, 24 * mm, 76 * mm, china);
      ring (24 * mm, 76 * mm, 11 * mm, 52 * mm, china);
      if (full) {
        emit_cyl_y (dl, {}, {}, 44 * mm, 54 * mm, 82 * mm, 95 * mm, 24, broth);
        for (int j = 0; j < 5; ++j) {
          bool fish = (mixed && j % 2) || (!mixed && trade == Goods::herring);
          block (dl,
                 (22 + j * 9) * mm,
                 54 * mm,
                 7 * mm,
                 36 * mm,
                 14 * mm,
                 23 * mm,
                 fish ? linen : leaf);
          oval (dl, 54 * mm, 55 * mm, -18 * mm, 9 * mm, 5 * mm, 16 * mm, moss);
          dl.rotate (tau * .2f, world_up);
        }
      }
      dl.material (0, .8f, 0);
      if (!with_spoon)
        return;
      dl.push ();
      dl.translate (displacement (-42 * mm, 51 * mm, 18 * mm));
      dl.rotate (.44f * u::rad, axis_z);
      block (dl, 99 * mm, {}, {}, 184 * mm, 7 * mm, 16 * mm, birch);
      oval (dl, {}, {}, {}, 37 * mm, 9 * mm, 22 * mm, fir);
      dl.pop ();
    }

    // A seat and a serving board, both made of the return boxes.
    void fireside (List& dl,
                   const Homecoming& scene,
                   Goods kind,
                   bool mixed,
                   position_t eye,
                   plan_extent_t period,
                   bool casting) {
      const auto start = [&] (const SiteFrame& top) {
        const auto p = terrain::nearest_image (top.at, eye, period);
        dl.push ();
        dl.translate (p);
        dl.mult (Mat4::basis (direction_value (top.across ()),
                              direction_value (world_up),
                              direction_value (top.forward)));
        dl.translate (displacement ({}, -2 * crate_height, {}));
        if (casting || length (plan (eye) - plan (p)) > 52.f * m)
          block (dl,
                 {},
                 crate_height,
                 {},
                 crate_width,
                 2 * crate_height,
                 crate_depth,
                 fir);
        else {
          crate (dl, kind, false);
          dl.translate (displacement ({}, crate_height, {}));
          crate (dl, kind, false);
          dl.translate (displacement ({}, -crate_height, {}));
        }
        dl.translate (displacement ({}, 2 * crate_height, {}));
      };
      start (scene.stool);
      block (dl, {}, -.011f * m, {}, .606f * m, .04f * m, .401f * m, rust);
      for (int i : { -1, 1 })
        block (dl,
               .235f * m * i,
               -.011f * m,
               {},
               .035f * m,
               .045f * m,
               .406f * m,
               linen);
      dl.pop ();

      start (scene.tray);
      block (dl, {}, -.006f * m, {}, .631f * m, .024f * m, .443f * m, birch);
      const auto serving =
        scene.parcel &&
        length (terrain::torus_offset (
          plan (scene.tray.at), plan (scene.parcel->at), period)) < .61f * m;
      if (!casting && !serving && (scene.laid || scene.guest)) {
        for (int i = 0; i < 2; ++i) {
          const auto age = i ? scene.guest_age : scene.meal.age;
          if ((i && !scene.guest) || (!i && !scene.laid) ||
              Spoonful { age }.lifted ())
            continue;
          const auto offset =
            scene.guest ? (i ? .149f : -.149f) * m : meters_t {};
          dl.push ();
          dl.translate (displacement (offset, .008f * m, {}));
          dl.rotate ((i ? -1.02f : 2.67f) * u::rad, world_up);
          const bool full =
            scene.laid && (!i || scene.helped) && age < seconds_t {};
          bowl (dl, i ? rust : blue, full, kind, mixed);
          dl.pop ();
        }
      }
      dl.pop ();
    }

    // All four feet of the table have already been cut to the ground
    // by the carpenter. Two empty hands' widths flank the scale.
    displacement_t scale_base (const carpentry::WorkBay& b) {
      const auto x = b.bench.x + b.side () * .06f * m;
      return displacement (x, b.bench.top, b.bench_z + .81f * m);
    }

    void scale (List& dl, const carpentry::WorkBay& b) {
      dl.push ();
      dl.translate (scale_base (b));
      dl.rotate (-b.side () * 1.5707963f * u::rad, world_up);
      block (dl, {}, .026f * m, {}, .386f * m, .052f * m, .298f * m, bottle);
      block (dl, {}, .16f * m, {}, .202f * m, .239f * m, .153f * m, bottle);
      dl.material (.4f, .48f, 0);
      emit_cyl_z (dl,
                  {},
                  .203f * m,
                  .028f * m,
                  .178f * m,
                  .154f * m,
                  .164f * m,
                  28,
                  bottle,
                  brass);
      emit_cyl_z (dl,
                  {},
                  .203f * m,
                  .176f * m,
                  .185f * m,
                  .146f * m,
                  .146f * m,
                  28,
                  brass,
                  linen);
      dl.push ();
      dl.translate (displacement ({}, .203f * m, .186f * m));
      for (int i = 0; i < 32; ++i) {
        block (dl,
               {},
               .125f * m,
               {},
               .005f * m,
               (i % 4 ? .013f : .025f) * m,
               .002f * m,
               tar);
        dl.rotate (tau / 32, axis_z);
      }
      dl.rotate (.23f * u::rad, axis_z);
      block (
        dl, {}, .045f * m, .002f * m, .009f * m, .152f * m, .003f * m, rust);
      emit_cyl_z (
        dl, {}, {}, {}, .012f * m, .018f * m, .018f * m, 12, brass, brass);
      dl.pop ();
      emit_cyl_y (
        dl, {}, {}, .255f * m, .439f * m, .036f * m, .026f * m, 12, brass);
      emit_cyl_y (
        dl, {}, {}, .41f * m, .491f * m, .097f * m, .224f * m, 18, brass);
      dl.material (0, .8f, 0);
      dl.pop ();
    }

    // Striped weather skirt, one drop for each bay. The open side
    // always faces the guest seat. Keep the lamp over the worktop.
    void awning (List& dl, const carpentry::WorkBay& b, DisplayColor colour) {
      const int s = -b.side ();
      const auto x = s * (b.span / 2 + .24f * m);
      const auto y = b.tie - .045f * m;
      constexpr int stripes = 6;
      const auto w = b.module / stripes;
      // Both sides are visible from the benches. Fold the canvas over
      // the pole, then bind each scallop with a contrasting linen tape.
      dl.material (0, .88f, 0, .26f);
      const auto cloth = [&] (displacement_t a,
                              displacement_t b,
                              displacement_t c,
                              displacement_t d) {
        const auto n = unit_direction (normalized (
          cross (displacement_value (b - a), displacement_value (d - a))));
        building_face<4> (dl, { a, b, c, d }, n);
        building_face<4> (dl, { d, c, b, a }, -n);
      };
      for (std::size_t k = 1; k < b.bents.size (); ++k)
        for (int j = 0; j < stripes; ++j) {
          const auto z = b.bents[k].station + w * j;
          const auto c = j % 2 ? linen : colour;
          const auto at = [&] (meters_t reach, meters_t drop) {
            return displacement (x + s * reach, y - drop, z);
          };
          const auto step = displacement ({}, {}, w);
          auto last = at (-.24f * m, {});
          dl.color (c);
          const auto fold = [&] (displacement_t p) {
            cloth (last, p, p + step, last + step);
            last = p;
          };
          dl.occlusion (.62f * proportion[one]);
          fold (at (.22f * m, .159f * m));
          dl.occlusion (1.f * proportion[one]);
          fold (at (.619f * m, .252f * m));
          fold (at (.989f * m, .306f * m));
          fold (at (1.032f * m, .345f * m));
          constexpr int cuts = 6;
          const auto hem = [&] (int i) {
            const auto angle = tau * i / (2 * cuts);
            return at (1.032f * m, (.469f + .126f * moppe::sin (angle)) * m) +
                   step * (.5f - .5f * moppe::cos (angle));
          };
          const auto tape = displacement ({}, .025f * m, {});
          for (int i = 0; i < cuts; ++i) {
            const auto a = hem (i), end = hem (i + 1);
            const auto top = [&] (displacement_t p) {
              return last + displacement ({}, {}, z_of (p) - z);
            };
            dl.color (c);
            cloth (top (a), top (end), end + tape, a + tape);
            dl.color (j % 2 ? colour : linen);
            cloth (a + tape, end + tape, end, a);
          }
        }
      dl.material (0, .73f, 0);
      for (auto rail : { x - s * .24f * m, x + s * 1.003f * m }) {
        const auto h = rail == x - s * .24f * m ? y - .037f * m : y - .345f * m;
        emit_cyl_z (dl,
                    rail,
                    h,
                    b.back () - .06f * m,
                    b.front + .06f * m,
                    .028f * m,
                    .028f * m,
                    10,
                    fir,
                    brass);
      }
      for (const auto& post : b.bents) {
        const auto dz = post.station;
        dl.color (fir);
        dl.begin (render::Prim::Triangles);
        render::tube (dl,
                      displacement (s * 2.52f * m, y - .74f * m, dz),
                      displacement (x + s * 1.01f * m, y - .349f * m, dz),
                      .034f * m,
                      8);
        dl.end ();
      }
    }

    std::string destination (const Hall& h, const MarketDay& day) {
      const auto& run = day.traffic.runs[h.stop.run];
      const auto km = int (std::lround (meters_value (h.by_road) / 100.f));
      std::string line = run.from == h.stop.node ? "Till " : "Från ";
      return line + h.other_end + "   ·   " + std::to_string (km / 10) + "," +
             std::to_string (km % 10) + " km";
    }

    void sign (List& dl,
               const Hall& h,
               const MarketDay& day,
               const render::Font* font,
               render::TextList& list) {
      const auto run = destination (h, day);
      const auto& b = h.bay;
      const auto y = b.tie + .041f * m;
      for (int face : { -1, 1 }) {
        const auto z = (face > 0 ? b.front : b.back ()) + face * .128f * m;
        const auto paint = [&] (std::string_view text,
                                meters_t rise,
                                meters_t letter,
                                proportion_t ink) {
          if (!font)
            return;
          render::TextStyle style;
          style.size = meters_value (letter) * 1000.f;
          const auto brightness = ink.numerical_value_in (one);
          style.tracking = .047f;
          style.red = brightness;
          style.green = brightness * .965f;
          style.blue = brightness * .865f;
          const auto wide = font->measure (text, style);
          if (wide > 2400.f)
            style.size *= 2400.f / wide;
          const auto offset = along (h.frame.forward, z + face * .045f * m) +
                              along (world_up, rise);
          const auto first = list.quads ().size ();
          font->draw (list,
                      0,
                      .5f * font->cap_height (style.size),
                      text,
                      style,
                      render::TextAlign::Center);
          list.place_at (position_value (h.frame.at),
                         displacement_value (offset),
                         direction_value (h.frame.across ()) * (face * .001f),
                         direction_value (world_up) * .001f,
                         first);
        };
        // Fanlight over the nameboard. The rays terminate in the sloping
        // rafters and leave open sky between the painted timbers.
        const auto sill = y + .248f * m;
        const auto peak = 1.23f * m;
        const auto pitch = 1.26f * m / (b.span / 2 + b.overhang);
        dl.material (0, .52f, .17f);
        // A painted rake covers the cut ends, even from the side aisle.
        const auto reach = peak / pitch;
        for (int side : { -1, 1 }) {
          dl.push ();
          dl.translate (displacement ({}, sill + peak, z));
          dl.rotate (-side * libm::atan2 (reach * pitch, reach), axis_z);
          const auto length = hypot (reach, reach * pitch);
          block (
            dl, side * length / 2, {}, {}, length, .112f * m, .08f * m, bottle);
          dl.pop ();
        }
        for (int i = -3; i <= 3; ++i) {
          const auto run = i * .614f * m;
          const auto rise = peak - abs (run) * pitch;
          dl.push ();
          dl.translate (displacement ({}, sill, z - face * .051f * m));
          dl.rotate (-libm::atan2 (run, rise), axis_z);
          building_box (dl,
                        -.041f * m,
                        {},
                        -.038f * m,
                        .041f * m,
                        hypot (run, rise),
                        .038f * m,
                        linen,
                        nullptr,
                        .009f * m);
          dl.pop ();
        }
        building_box (dl,
                      -reach,
                      sill - .026f * m,
                      z - .05f * m,
                      reach,
                      sill + .069f * m,
                      z + .05f * m,
                      bottle,
                      nullptr,
                      .012f * m);
        dl.material (.67f, .39f, .09f);
        emit_cyl_z (dl,
                    {},
                    sill + .153f * m,
                    z - .069f * m,
                    z + .069f * m,
                    .183f * m,
                    .183f * m,
                    24,
                    brass,
                    brass);
        dl.material (0, .51f, .14f);
        building_box (dl,
                      -1.385f * m,
                      y - .252f * m,
                      z - .0385f * m,
                      1.385f * m,
                      y + .252f * m,
                      z + .0385f * m,
                      bottle,
                      nullptr,
                      .016f * m);
        const auto trim = z + face * .039f * m;
        for (int s : { -1, 1 }) {
          block (dl,
                 {},
                 y + s * .222f * m,
                 trim,
                 2.718f * m,
                 .011f * m,
                 .009f * m,
                 linen);
          block (dl,
                 s * 1.352f * m,
                 y,
                 trim,
                 .011f * m,
                 .454f * m,
                 .009f * m,
                 linen);
          block (dl,
                 s * 1.07f * m,
                 y - .277f * m,
                 z,
                 .048f * m,
                 .156f * m,
                 .049f * m,
                 tar);
        }
        paint (h.name, y, .387f * m, 1.f * proportion[one]);
        block (dl,
               {},
               y - .444f * m,
               z,
               2.588f * m,
               .273f * m,
               .077f * m,
               { .996f, .715f, .296f });
        paint (run, y - .444f * m, .22f * m, .159f * proportion[one]);
      }
      dl.material (0, .8f, 0);
    }

    void returns (List& dl, const Hall& h) {
      const auto& b = h.bay;
      const auto s = b.side ();
      const auto base =
        std::max (b.bents[1].ground[s > 0], b.bents[2].ground[s > 0]);
      const auto z = b.bench_z - b.module;
      const auto x = b.bench.x;
      for (int i : { -1, 1 })
        for (int j : { -1, 1 })
          block (dl,
                 x + i * .24f * m,
                 base - .12f * m,
                 z + j * .86f * m,
                 .093f * m,
                 .79f * m,
                 .088f * m,
                 tar);
      for (int k = -2; k <= 2; ++k)
        block (dl,
               x + k * .135f * m,
               base + .30f * m,
               z,
               .129f * m,
               .059f * m,
               1.94f * m,
               fir);
      const int count = std::min (10, int (h.stop.transfers.size ()));
      for (int i = 0; i < count; ++i) {
        const auto kind = i < h.stop.greens ? Goods::greens : Goods::herring;
        dl.push ();
        dl.translate (displacement (x,
                                    base + .33f * m + i / 4 * crate_height,
                                    z + (i % 4 - 1.5f) * .456f * m));
        dl.rotate ((i % 3 - 1) * .046f * u::rad, world_up);
        crate (dl, kind, false);
        dl.pop ();
      }
    }

    mov::SolidBox solid (const SiteFrame& frame,
                         meters_t y,
                         meters_t width,
                         meters_t height,
                         meters_t depth) {
      return { frame.world (displacement ({}, y, {})),
               frame.across (),
               world_up,
               frame.forward,
               spatial_extent_in_metres ({ meters_value (width / 2),
                                           meters_value (height / 2),
                                           meters_value (depth / 2) }) };
    }

    mov::SolidBox load (const SiteFrame& base) {
      return solid (
        base, crate_height / 2, crate_width, crate_height, crate_depth);
    }

    void stalls (mov::TrunkField& field,
                 const MarketDay& day,
                 plan_extent_t period,
                 const GroundLevel& ground) {
      std::vector<mov::SolidBox> boxes;
      // The landscape owns the bay, both benches (including the stack
      // of returns), arcade, cupboard supports and neighbours' seats.
      for (const auto& h : day.halls) {
        const auto& b = h.bay;
        const SiteFrame scale { h.frame.world (scale_base (b)),
                                h.frame.forward };
        boxes.push_back (
          solid (scale, .19f * m, .30f * m, .38f * m, .386f * m));
        boxes.push_back (
          solid (scale, .445f * m, .448f * m, .092f * m, .448f * m));
        if (!b.bents.empty ())
          for (int face : { -1, 1 }) {
            const auto z = (face > 0 ? b.front : b.back ()) + face * .128f * m;
            const SiteFrame board { h.frame.world (
                                      displacement ({}, b.tie + .041f * m, z)),
                                    h.frame.forward };
            boxes.push_back (
              solid (board, {}, 2.77f * m, .504f * m, .077f * m));
            boxes.push_back (
              solid (board, -.444f * m, 2.588f * m, .273f * m, .077f * m));
          }
        for (std::size_t i = 0; i < 2; ++i)
          if (stock_shelf (day, h, i))
            boxes.push_back (load (company::counter (h, i).frame));
      }
      for (const auto& p : day.suppers) {
        // Both stacks stay put, even while the keeper walks to the hall.
        const auto scene = keeper (p, {}, {}, period, ground);
        for (const auto& top : { scene.stool, scene.tray })
          boxes.push_back (solid (
            top, -crate_height, crate_width, 2 * crate_height, crate_depth));
        boxes.push_back (
          solid (scene.stool, -.011f * m, .606f * m, .04f * m, .401f * m));
        boxes.push_back (
          solid (scene.tray, -.006f * m, .631f * m, .024f * m, .443f * m));
      }
      field.append_boxes (boxes);
    }
  }

  void Obstacles::sync (mov::TrunkField& field,
                        std::uint64_t key,
                        const MarketDay& day,
                        const WorldGround& site,
                        play_time_t clock) {
    sync (
      field,
      key,
      day,
      site.period (),
      [&] (plan_position_t p) {
        return mov::mesh_contact (site.surface (), p).height;
      },
      clock);
  }

  void Obstacles::sync (mov::TrunkField& field,
                        std::uint64_t key,
                        const MarketDay& day,
                        plan_extent_t period,
                        const GroundLevel& ground,
                        play_time_t clock) {
    if (!m_settled) {
      grocer::stalls (field, day, period, ground);
      m_sources.resize (day.errands.size ());
      m_settled = true;
    }
    // Only resting loads are scenery. A carried box belongs to its
    // walker, and the pickup (including its bed) belongs to traffic.
    const auto now = phase (clock);
    m_cargo.clear ();
    for (std::size_t i = 0; i < day.errands.size (); ++i) {
      const auto& e = day.errands[i];
      if (now >= e.depart)
        continue;
      // Outside the short lifts and set-downs, skip the full walker pose.
      // Inside those windows visit owns the exact transition instants.
      constexpr auto margin = 2.f * u::s;
      if (now < e.leave - margin) {
        auto& source = m_sources[i];
        if (!source)
          source = visit (day, e, now, period, ground).box;
        m_cargo.push_back (*source);
        continue;
      }
      if (now < e.arrive + margin) {
        if (now > e.leave && now < e.arrive)
          continue;
        const auto pose = visit (day, e, now, period, ground);
        if (pose.support == Support::source)
          m_cargo.push_back (*pose.box);
        if (pose.support != Support::table)
          continue;
      }
      if (!handed_over (day, e, now))
        m_cargo.push_back ({ e.shelf, e.facing });
    }
    for (const auto& job : day.hauls)
      for (std::size_t i = 0; i < job.errands.size (); ++i)
        if (now >= job.unload.release (i)) {
          const auto& hall = day.halls[job.unload.hall];
          const auto slot = day.errands[job.errands[i]].slot;
          m_cargo.push_back (company::counter (hall, slot).frame);
        }
    // Replacing a tile refreshes resident cells and invalidates vehicle
    // ground patches. Do it only when a load changes support.
    if (std::ranges::equal (
          m_cargo, m_published, [] (const SiteFrame& a, const SiteFrame& b) {
            return a.at == b.at && a.forward == b.forward;
          }))
      return;
    std::vector<mov::SolidBox> boxes;
    for (const auto& frame : m_cargo)
      boxes.push_back (grocer::load (frame));
    field.set_tile_boxes (key, boxes);
    m_published.swap (m_cargo);
  }

  // The little house borrows the parcel's red string and the blue
  // ends of a herring box. The two rims on the backboard face the path.
  // Local zero is the *top* of the board the hands reach for.
  void draw_cupboard (render::DrawList& dl) {
    using namespace grocer;
    constexpr auto mm = .001f * m;
    for (int i : { -1, 1 }) {
      block (
        dl, i * 314 * mm, -602 * mm, 98 * mm, 94 * mm, 1112 * mm, 94 * mm, tar);
      block (
        dl, i * 314 * mm, -89 * mm, 14 * mm, 82 * mm, 102 * mm, 454 * mm, fir);
      dl.push ();
      dl.translate (displacement (i * 314 * mm, -274 * mm, -25 * mm));
      dl.rotate (-.65f * u::rad, axis_x);
      block (dl, {}, {}, {}, 55 * mm, 397 * mm, 56 * mm, birch);
      dl.pop ();
    }
    block (dl, {}, -583 * mm, 157 * mm, 706 * mm, 104 * mm, 51 * mm, fir);
    for (int j = -3; j <= 3; ++j) {
      block (dl,
             j * 102 * mm,
             (271 - 17 * std::abs (j)) * mm,
             216 * mm,
             100 * mm,
             (542 - 34 * std::abs (j)) * mm,
             32 * mm,
             birch);
    }
    for (int j = -1; j <= 1; ++j)
      block (
        dl, {}, -21 * mm, j * 153 * mm, 782 * mm, 42 * mm, 151 * mm, birch);
    block (dl, {}, -24 * mm, -234 * mm, 793 * mm, 52 * mm, 15 * mm, rust);
    for (int i : { -1, 1 }) {
      for (int j = -1; j <= 1; ++j)
        block (dl,
               i * 359 * mm,
               204 * mm,
               j * 141 * mm,
               34 * mm,
               408 * mm,
               139 * mm,
               j ? blue : bottle);
      block (dl,
             i * 358 * mm,
             209 * mm,
             -211 * mm,
             52 * mm,
             421 * mm,
             34 * mm,
             linen);
      block (
        dl, i * 279 * mm, -24 * mm, -244 * mm, 27 * mm, 46 * mm, 7 * mm, brass);
      // The white fascia and the wavy edge of two overlapping sheets.
      dl.push ();
      dl.translate (displacement ({}, 563 * mm, {}));
      dl.rotate (-i * .397f * u::rad, axis_z);
      block (dl, i * 237 * mm, {}, {}, 494 * mm, 36 * mm, 691 * mm, rust);
      block (dl,
             i * 237 * mm,
             -37 * mm,
             -294 * mm,
             478 * mm,
             58 * mm,
             41 * mm,
             linen);
      for (int j = -3; j <= 3; ++j)
        block (dl,
               i * 237 * mm,
               21 * mm,
               j * 103 * mm,
               493 * mm,
               14 * mm,
               21 * mm,
               rust);
      dl.pop ();
    }
    block (dl, {}, 574 * mm, {}, 68 * mm, 55 * mm, 704 * mm, tar);
    block (dl, {}, 336 * mm, 186 * mm, 687 * mm, 148 * mm, 38 * mm, tar);
    for (int i : { -1, 1 }) {
      block (dl,
             i * 124 * mm,
             368 * mm,
             158 * mm,
             161 * mm,
             19 * mm,
             23 * mm,
             i > 0 ? rust : blue);
      block (dl,
             i * 124 * mm,
             343 * mm,
             158 * mm,
             133 * mm,
             32 * mm,
             22 * mm,
             linen);
      block (
        dl, i * 124 * mm, 315 * mm, 158 * mm, 88 * mm, 24 * mm, 22 * mm, linen);
    }
  }

  void furnish (render::DrawList& dl,
                const Hall& h,
                const MarketDay& day,
                const render::Font* font,
                render::TextList& list) {
    using namespace grocer;
    const auto& b = h.bay;
    grocer::scale (dl, b);
    sign (dl, h, day, font, list);
    returns (dl, h);
    awning (dl, b, h.stop.mixed () ? rust : h.stop.fish ? blue : bottle);
    // Leave space for the suppliers who are coming to this table.
    for (std::size_t i = 0; i < 2; ++i) {
      if (!stock_shelf (day, h, i))
        continue;
      dl.push ();
      dl.translate (displacement (b.bench.x - b.side () * .177f * m,
                                  b.bench.top,
                                  b.bench_z - int (i) * .692f * m));
      dl.rotate (b.side () * 1.5707963f * u::rad, world_up);
      crate (dl, i ? Goods::herring : Goods::greens, true);
      dl.pop ();
    }
  }

  void serve (render::DrawList& dl, const AvatarSkeleton& k, Spoonful meal) {
    using namespace grocer;
    if (!meal.lifted ())
      return;
    dl.push ();
    dl.translate (bowl_in_hand (k));
    dl.mult (Mat4::basis (direction_value (k.right),
                          direction_value (world_up),
                          direction_value (k.forward)));
    bowl (dl,
          meal.guest ? rust : blue,
          meal.age < 6.26f * u::s,
          meal.fish ? Goods::herring : Goods::greens,
          meal.mixed,
          false);
    dl.pop ();
  }

  void draw_visits (render::Renderer& renderer,
                    render::DrawList& dl,
                    const MarketDay& day,
                    const Hospitality& help,
                    const FrameActors& actors,
                    const WorldGround& site,
                    play_time_t clock,
                    position_t eye,
                    BlobShadow* shadow,
                    bool casting,
                    std::span<const BusRider> passengers) {
    using namespace grocer;
    const auto period = site.period ();
    const auto time = phase (clock);
    const auto ground = [&] (plan_position_t p) {
      return mov::mesh_contact (site.surface (), p).height;
    };
    constexpr auto reach = 120.f * m;
    // Keep an identity through the lift, the walk and the drive.
    // The car is queried for tyre heights only near the camera.
    const auto person = [&] (WalkerPose w,
                             std::uint32_t slot,
                             Outfit coat,
                             const AvatarCustomization& style,
                             bool covered,
                             bool deck,
                             const Homecoming* host = nullptr,
                             const Receiver* fellow = nullptr) {
      w.position = terrain::nearest_image (w.position, eye, period);
      if (length (plan (w.position) - plan (eye)) >= reach)
        return;
      const figure::ScopedAvatar guard (&style);
      const figure::ScopedGarments garments (
        slot, time, w.position, false, covered, false);
      const Footing footing { .surface = deck ? nullptr : &site.surface (),
                              .obstacles = deck ? nullptr : &site.trunks,
                              .origin = w.position };
      const auto local = local_walker (w, w.position);
      const auto skeleton = [&] {
        if (host && host->sitting > proportion_t {}) {
          const auto seat =
            terrain::nearest_image (host->stool.at, w.position, period);
          const auto rest = PlaceRest {
            .kind = PlaceRest::Kind::bench,
            // pose_sitting takes the ground at the seat.
            .seat = at_height (plan (position (Vec3 ()) + (seat - w.position)),
                               y_of (seat) - y_of (w.position) - .484f * m),
            .forward = host->stool.forward
          };
          return pose_sitting (
            rest, {}, {}, time, local, host->sitting, footing);
        }
        return pose_avatar (local, time, false, footing);
      };
      auto k = skeleton ();
      if (host && host->sitting >= .97f * proportion[one])
        eat_from_bowl (k, host->meal);
      if (fellow)
        for (int i = 0; i < 2; ++i)
          take_handle (k, i, fellow->grip[i], fellow->grasp[i]);
      k.loose_pack.reset ();
      k.wearing_pack = false;
      if (casting) {
        figure::cast_shadow (renderer, k, w.position, time);
      } else {
        const figure::ScopedStream wear (renderer, slot, time);
        render_walker (dl, w, time, {}, coat, footing, shadow, {}, &k);
        if (host && k.spoon) {
          dl.push ();
          dl.translate (w.position);
          serve (dl, k, host->meal);
          dl.pop ();
        }
      }
    };
    const auto show_box =
      [&] (const SiteFrame& f, direction_t up, const Errand& e) {
        const auto at = terrain::nearest_image (f.at, eye, period);
        if (length (plan (at) - plan (eye)) > reach)
          return;
        dl.push ();
        dl.translate (at);
        const auto normal = direction_value (up);
        const auto forward = direction_value (f.forward);
        dl.mult (
          Mat4::basis (normalized (cross (normal, forward)), normal, forward));
        if (casting)
          block (dl,
                 {},
                 crate_height / 2,
                 {},
                 crate_width,
                 crate_height,
                 crate_depth,
                 fir);
        else
          crate (dl, e.goods, true);
        for (const auto& p : day.suppers)
          if (p.errand && &day.errands[*p.errand] == &e && time < p.ready) {
            dl.translate (displacement ({}, crate_height, {}));
            parcel (dl, e.goods, casting);
          }
        dl.pop ();
      };
    const auto show_portion = [&] (SiteFrame f, Goods goods, bool both) {
      f.at = terrain::nearest_image (f.at, eye, period);
      if (length (plan (eye) - plan (f.at)) > reach)
        return;
      dl.push ();
      dl.translate (f.at);
      dl.mult (Mat4::basis (direction_value (f.across ()),
                            direction_value (world_up),
                            direction_value (f.forward)));
      parcel (dl, goods, casting, both);
      dl.pop ();
    };
    for (const auto& pair : day.neighbours) {
      const auto gap =
        terrain::torus_offset (plan (eye), plan (pair.gate.at), period);
      if (length (gap) > pair.walk.distance + reach + 2.f * m)
        continue;
      const auto scene = exchange (pair, time, ground);
      for (int i = 0; i < 2; ++i) {
        const auto coat = i ? Outfit::plum_jacket : Outfit::pine_jacket;
        auto style = AvatarCustomization::from_outfit (coat);
        style.kind = i ? AvatarKind::Hiker : AvatarKind::Gardener;
        style.physique = i ? Physique::Broad : Physique::Lean;
        style.hairstyle = i ? HairStyle::Cap : HairStyle::Tied;
        style.neckerchief = i ? Neckerchief::Honey : Neckerchief::Ember;
        style.facial_hair = i ? FacialHair::Beard : FacialHair::Shaven;
        const auto slot =
          0x87000000u + 2 * static_cast<std::uint32_t> (pair.garden) + i;
        const auto& fellow = scene.people[i];
        person (fellow.walker,
                slot,
                coat,
                style,
                pair.covered (fellow.walker.position, period),
                false,
                nullptr,
                &fellow);
      }
      draw_gifts (dl, scene, eye, period, casting);
    }
    const auto& carried = actors.parcel;
    std::optional<position_t> visitor;
    if (actors.walker && actors.active_mode == Doing::on_foot ())
      visitor = actors.walker->position;
    for (const auto& p : day.suppers) {
      const auto& d = day.traffic.deliveries[p.delivery];
      if (carried && help.carrying && help.carrying->delivery == p.delivery)
        show_portion (*carried,
                      d.goods,
                      p.second &&
                        phase (help.carrying->collected) >= p.second_ready);
      const auto range =
        length (terrain::torus_offset (plan (eye), plan (p.fire.at), period));
      if (range > reach + p.walk.distance + 4.f * m)
        continue;
      auto host = keeper (p, help, clock, period, ground, visitor);
      host.meal.fish = d.goods == Goods::herring;
      const auto& w = host.walker;
      const auto coat = p.second ? Outfit::berry_jacket : Outfit::teal_jacket;
      auto style = AvatarCustomization::from_outfit (coat);
      style.physique = Physique::Lean;
      style.hairstyle = d.destination % 2 ? HairStyle::Swept : HairStyle::Tied;
      style.neckerchief = Neckerchief::Honey;
      style.facial_hair = FacialHair::Shaven;
      const auto slot = 0x86000000u + static_cast<std::uint32_t> (p.delivery);
      person (w,
              slot,
              coat,
              style,
              day.halls[p.hall].covered (w.position, period),
              false,
              &host);
      if (range < reach)
        fireside (dl, host, d.goods, host.meal.mixed, eye, period, casting);
      if (host.parcel)
        show_portion (*host.parcel, d.goods, host.packed);
      if (host.extra && p.second)
        show_portion (
          *host.extra, day.traffic.deliveries[*p.second].goods, false);
    }
    for (const auto& e : day.errands) {
      const auto range =
        length (terrain::torus_offset (plan (eye), plan (e.shelf), period));
      if (range > reach + e.walk.distance + 2.f * m)
        continue;
      const auto scene = visit (day, e, time, period, ground);
      const auto& w = scene.walker;
      const bool fish = e.goods == Goods::herring;
      const auto coat = fish ? Outfit::ochre_jacket : Outfit::green_jacket;
      auto style = AvatarCustomization::from_outfit (coat);
      style.kind = fish ? AvatarKind::Hiker : AvatarKind::Gardener;
      style.physique = fish ? Physique::Broad : Physique::Lean;
      style.hairstyle = fish ? HairStyle::Cap : HairStyle::Tied;
      style.neckerchief = fish ? Neckerchief::Spruce : Neckerchief::Ember;
      style.facial_hair = fish ? FacialHair::Beard : FacialHair::Shaven;
      const auto slot = 0x84000000u + static_cast<std::uint32_t> (e.delivery);
      person (w,
              slot,
              coat,
              style,
              day.halls[e.hall].covered (w.position, period),
              scene.on_deck);
      if (scene.box && !handed_over (day, e, time))
        show_box (*scene.box, world_up, e);
    }
    for (const auto& job : day.hauls) {
      const auto& run = day.traffic.runs[job.run];
      const auto motor = job.at (run, time);
      const auto range =
        length (terrain::torus_offset (plan (eye), motor.frame.at, period));
      if (range > (casting ? 172.f : 412.f) * m) {
        // The driver can be long gone while the boxes stay here.
        if (time >= job.unload.back)
          for (auto k : job.errands) {
            const auto& e = day.errands[k];
            const auto b =
              company::counter (day.halls[job.unload.hall], e.slot);
            show_box (b.frame, b.up, e);
          }
        continue;
      }
      auto scene = service (day, job, time, period, ground);
      auto& car = scene.pickup;
      car.position = terrain::nearest_image (car.position, eye, period);
      const auto id = static_cast<std::uint32_t> (job.run);
      const auto slot = 0x85000000u + id;
      constexpr auto coat = Outfit::rust_jacket;
      auto driver = AvatarCustomization::from_outfit (coat);
      driver.hairstyle = HairStyle::Cap;
      driver.neckerchief = Neckerchief::Spruce;
      if (scene.walking) {
        const auto& h =
          day.halls[time < run.depart ? job.load.hall : job.unload.hall];
        person (*scene.walking,
                slot,
                coat,
                driver,
                h.covered (scene.walking->position, period),
                false);
      }
      const bool seated = !casting && !scene.walking && range < reach;
      JeepRiders seats { .driver = seated, .driver_outfit = coat };
      for (const auto& guest : passengers)
        if (guest.bus == std::size_t (&job - day.hauls.data ()) && guest.seen) {
          seats.passenger = true;
          seats.passenger_outfit = guest.outfit;
          seats.passenger_avatar = guest.avatar;
          seats.passenger_headless = guest.headless;
          seats.passenger_body = guest.body;
          break;
        }
      const auto draw = [&] {
        render_pickup (renderer, dl, car, seats, 0x850000000ULL + id * 64);
      };
      if (seated || seats.passenger) {
        const figure::ScopedAvatar guard (&driver);
        const figure::ScopedStream body (renderer, slot, time);
        draw ();
      } else {
        draw ();
      }
      if (range < reach) {
        const auto up = direction_value (car.up);
        const auto forward = direction_value (car.forward);
        dl.push ();
        dl.translate (car.position);
        dl.mult (Mat4::basis (normalized (cross (up, forward)), up, forward));
        // A batten stops the stack sliding towards the cab. The
        // return boxes are there even on the way home empty.
        block (dl,
               {},
               bed_bottom + crate_height,
               load_station + crate_depth / 2 + .036f * m,
               1.17f * m,
               2 * crate_height,
               .061f * m,
               fir);
        for (auto k : job.errands) {
          const auto& e = day.errands[k];
          dl.push ();
          dl.translate (
            displacement (bay_offset (e.slot), bed_bottom, load_station));
          if (casting)
            block (dl,
                   {},
                   crate_height,
                   {},
                   crate_width,
                   crate_height * 2,
                   crate_depth,
                   fir);
          else {
            crate (dl, e.goods, false);
            dl.translate (displacement ({}, crate_height, {}));
            crate (dl, e.goods, false);
          }
          dl.pop ();
        }
        dl.pop ();
      }
      for (auto k : job.errands) {
        const auto& e = day.errands[k];
        const auto& b = scene.box[e.slot];
        if (b.by != Custody::supplier)
          show_box (b.frame, b.up, e);
      }
    }
  }
}
