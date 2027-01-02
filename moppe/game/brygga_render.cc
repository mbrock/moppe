#include <moppe/game/brygga_render.hh>

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/mov/boat.hh>
#include <moppe/render/mesh_occlusion.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace brygga {
    using carpentry::Bearing;
    using carpentry::Brygga;
    using mesh_primitives::building_box;
    using mesh_primitives::emit_cyl_y;
    using mesh_primitives::tau;
    using mesh_primitives::world_up;
    using spatial::moved;

    constexpr auto m = u::m;
    constexpr DisplayColor iron { .18f, .19f, .18f };
    constexpr DisplayColor rust { .42f, .22f, .11f };
    constexpr DisplayColor tar { .27f, .18f, .115f };
    constexpr DisplayColor brass { .66f, .395f, .15f };
    constexpr DisplayColor cord { .70f, .54f, .33f };
    constexpr DisplayColor oak { .57f, .40f, .23f };
    constexpr DisplayColor silver { .56f, .54f, .50f };

    position_t world (const Jetty& j, meters_t x, meters_t y, meters_t z) {
      return moved (
        moved (moved (j.root, j.out, z), spatial::left_of (j.out), x),
        world_up,
        y);
    }

    // One split, flat-topped fieldstone. The irregular skirt continues
    // below the surveyed ground. A thin timber pack levels the last gap.
    void knutsten (render::DrawList& dl,
                   const Bearing& foot,
                   const Brygga& pier,
                   BryggaMaterials materials) {
      const auto x = foot.offset;
      const auto z = foot.station;
      const auto y = pier.underside () - pier.deck;
      const auto crown = y - foot.packing;
      const auto bottom = foot.bottom - pier.deck;
      const auto shoulder = crown - (crown - bottom) * .30f;
      const auto ring = [&] (meters_t height, meters_t radius) {
        std::array<displacement_t, 9> rim;
        for (int i = 0; i < 9; ++i) {
          const auto a = i * tau / 9;
          const auto r = radius * (.96f + .068f * moppe::sin (a * 3));
          rim[i] = displacement (
            x + r * moppe::cos (a), height, z + r * moppe::sin (a));
        }
        return rim;
      };
      const auto base = ring (bottom, .194f * m);
      const auto edge = ring (shoulder, .226f * m);
      const auto top = ring (crown, .153f * m);
      dl.material (0.f, .94f, 0.f);
      dl.set_texture (materials.stone, true);
      for (int i = 0; i < 9; ++i) {
        const int j = (i + 1) % 9;
        const auto band = [&] (const auto& a, const auto& b) {
          const auto n = unit_direction (
            normalized (cross (displacement_value (b[i] - a[i]),
                               displacement_value (a[j] - a[i]))));
          mesh_primitives::building_face<4> (dl, { a[i], b[i], b[j], a[j] }, n);
        };
        dl.color (.37f, .36f, .32f);
        band (base, edge);
        dl.color (.50f, .475f, .44f);
        band (edge, top);
        mesh_primitives::building_face<3> (
          dl, { top[i], top[j], displacement (x, crown, z) }, world_up);
      }
      dl.set_texture (nullptr);
      building_box (dl,
                    x - .09f * m,
                    crown,
                    z - .096f * m,
                    x + .09f * m,
                    y,
                    z + .096f * m,
                    oak,
                    materials.timber,
                    .003f * m);
    }

    void bearing (render::DrawList& dl,
                  const Jetty& j,
                  const Bearing& foot,
                  BryggaMaterials mat,
                  std::vector<render::GroundContact>& contacts) {
      using Footprint = render::GroundContact;
      const auto& p = *j.fitted;
      const auto h = p.underside () - p.deck;
      const auto x = foot.offset, z = foot.station;
      if (foot.kind == Bearing::Kind::stone) {
        knutsten (dl, foot, p, mat);
        contacts.push_back ({ Footprint::Kind::stone,
                              world (j, x, foot.ground - p.deck, z),
                              .20f * m });
        return;
      }

      // Shear the foot under a fixed joint. Sample the section where
      // the pile emerges from the bed or water, whichever is higher.
      const auto tall = p.underside () - foot.bottom;
      const auto slope = scalar_value (foot.drift / tall);
      const auto cut = std::max (foot.ground, meters_t {});
      const auto dx = (p.underside () - cut) * slope;
      const auto r = Brygga::radius;
      contacts.push_back ({ Footprint::Kind::timber,
                            world (j, x + dx, cut - p.deck, z),
                            r,
                            j.out,
                            r });
      dl.push ();
      dl.translate (displacement (x, h, z));
      dl.mult (Mat4::basis ({ 1, 0, 0 }, { -slope, 1, 0 }, { 0, 0, 1 }));
      // The stain climbs the fibres unevenly. Share the cut between
      // courses so there's no bevel or second end cap at the waterline.
      const auto a = r - .009f * m;
      const std::array rim {
        displacement (-a, {}, -r), displacement (a, {}, -r),
        displacement (r, {}, -a),  displacement (r, {}, a),
        displacement (a, {}, r),   displacement (-a, {}, r),
        displacement (-r, {}, a),  displacement (-r, {}, -a)
      };
      const auto tide = [&] (int i) {
        const auto phase = scalar_value ((z + x * 3) / (1.f * m)) * u::rad;
        const auto ripple = moppe::sin (phase + i * tau * 3 / 8);
        return std::clamp ((.056f + .028f * ripple) * m - p.underside (),
                           -tall + .002f * m,
                           -.006f * m);
      };
      dl.set_texture (mat.timber, true);
      for (int i = 0; i < 8; ++i) {
        const auto k = (i + 1) % 8;
        const auto n = direction_of (rim[i] + rim[k]);
        const auto low = rim[i] + along (world_up, tide (i));
        const auto high = rim[k] + along (world_up, tide (k));
        dl.material (0.f, .38f, .14f);
        dl.color (.19f, .16f, .09f);
        mesh_primitives::building_face<4> (dl,
                                           { rim[i] - along (world_up, tall),
                                             low,
                                             high,
                                             rim[k] - along (world_up, tall) },
                                           n);
        dl.material (0.f, .76f, 0.f);
        dl.color (p.tended () ? tar : silver);
        mesh_primitives::building_face<4> (
          dl, { low, rim[i], rim[k], high }, n);
        mesh_primitives::building_face<3> (
          dl, { rim[i], {}, rim[k] }, world_up);
      }
      dl.pop ();
    }

    // Checks run in from end grain. Where the next gap stays wet,
    // build a low broken ridge of moss, thickest beside the stringer.
    // Keep the walker's line down the middle bare.
    void weather (render::DrawList& dl,
                  const Brygga& p,
                  int i,
                  meters_t station,
                  meters_t half) {
      if (p.tended ())
        return;
      const auto damp = 1.f - scalar_value (p.care / (.45f * proportion[one]));
      dl.material (0.f, .96f, 0.f);
      for (int sign : { -1, 1 }) {
        const auto key = unsigned (i * 43 + sign * 11 + 1961);
        const auto x = p.half_width - .023f * m;
        if (key % 4 != 0) {
          const auto split = (.083f + (key % 19) * .012f) * m;
          const auto cut = station + half * (.17f * (int (key % 7) - 3));
          const auto point = [&] (meters_t d, meters_t t) {
            return displacement (sign * (x - d), .0015f * m, cut + t);
          };
          const auto y = (.0015f + damp * .004f) * m;
          dl.color (.205f, .156f, .111f);
          mesh_primitives::building_face<3> (
            dl,
            { point ({}, y), point ({}, -y), point (split, .003f * m) },
            world_up);
        }
        if (key % 5 == 0 || i + 1 == p.boards - int (p.missing_end ()))
          continue;
        const auto z = station + half + Brygga::joint / 2;
        const auto extent = (.12f + (key % 8) * .043f) * damp * m;
        const auto at = [&] (int k, int bank) {
          const auto knob = (key + 23 * k) % 17;
          const auto bump = (k == 0 || k == 8 ? .18f : .52f + .036f * knob);
          const auto depth = (.009f + .0045f * (key % 7)) * damp * m;
          return displacement (sign * (x - k * extent / 8),
                               bank ? -.003f * m : depth * bump,
                               z + bank * (depth * bump * 1.7f + .007f * m));
        };
        for (int k = 0; k < 8; ++k) {
          dl.color (.24f + .025f * ((key + k) % 5), .33f, .082f);
          for (int bank : { -1, 1 }) {
            const auto normal =
              unit_direction (normalized (Vec3 (0, 1.f, .56f * bank)));
            mesh_primitives::building_face<4> (
              dl,
              { at (k, 0), at (k + 1, 0), at (k + 1, bank), at (k, bank) },
              normal);
          }
        }
      }
    }

    void plank (render::DrawList& dl,
                const Brygga& p,
                const render::Texture* timber,
                meters_t z,
                meters_t end,
                meters_t shift,
                DisplayColor color,
                bool fresh,
                bool fastened) {
      const auto w = p.half_width;
      const auto beam = w - Brygga::inset;
      const auto half = (p.pitch () - Brygga::joint) / 2;
      dl.material (0.f, fresh ? .49f : .81f, fresh ? .07f : 0.f);
      // V in the single-timber tile follows the fibres. Each tread
      // is sawn across the pier. Stagger the knot pattern by cut.
      dl.push ();
      dl.mult (Mat4::basis ({ 0, 0, -1 },
                            { 1, 0, 0 },
                            { 0, -1, 0 },
                            { -meters_value (shift), 0, 0 }));
      building_box (dl,
                    -z - half,
                    -w + end + shift,
                    {},
                    -z + half,
                    w + end * .61f + shift,
                    Brygga::plank,
                    fresh ? DisplayColor (.84f, .64f, .37f) : color,
                    timber,
                    fresh ? .006f * m : .005f * m,
                    fastened ? .42f * m : meters_t {});
      dl.pop ();
      if (!fastened)
        return;
      dl.material (.68f, .48f, 0.f);
      for (const auto x : { -beam, beam })
        for (const auto s : { z - half * .55f, z + half * .55f })
          emit_cyl_y (dl,
                      x,
                      s,
                      -.002f * m,
                      .002f * m,
                      .009f * m,
                      .007f * m,
                      6,
                      p.tended () || fresh ? iron : rust);
    }

    // One new board takes the place of the lost outer tread. The pairs
    // of heads mark the centres of the same two beams under every board.
    void boards (render::DrawList& dl, const Brygga& p, BryggaMaterials mat) {
      const auto w = p.half_width;
      const auto beam = w - Brygga::inset;
      const auto half = (p.pitch () - Brygga::joint) / 2;
      const auto care = p.care.numerical_value_in (one);
      const auto worn =
        mix_display (silver, { .54f, .43f, .31f }, care * blend_weight[one]);
      dl.material (0.f, .79f, 0.f);
      dl.push ();
      dl.mult (Mat4::basis ({ 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 }));
      for (const auto x : { -beam, beam })
        building_box (dl,
                      x - .064f * m,
                      {},
                      Brygga::plank,
                      x + .064f * m,
                      p.length - .119f * m,
                      p.deck - p.underside (),
                      p.tended () ? tar : worn,
                      mat.timber,
                      .004f * m);
      dl.pop ();
      const int n = p.boards - int (p.missing_end ());
      for (int i = 0; i < n; ++i) {
        const auto z = (i + .5f) * p.pitch ();
        const auto fresh = p.tended () && i == p.boards - 1;
        const auto tooth = ((i * 13 + 19) % 37 - 18) * .001f * m;
        const auto end = tooth * (1.f - care);
        const auto tone =
          (.85f + .025f * ((i * 5 + i / 3) % 13)) * scale_factor[one];
        const auto shift = ((i * 17) % 31) * .063f * m;
        plank (dl,
               p,
               mat.timber,
               z,
               end,
               shift,
               scale_display (worn, tone),
               fresh,
               true);
        weather (dl, p, i, z, half);
      }
    }

    // Sag between two old eyes on the outer bearer. Alternate the
    // planes of the links as they turn under their own weight.
    void chain (render::DrawList& dl, const Brygga& p) {
      const auto spread = p.half_width - Brygga::inset;
      const auto end = p.length + .027f * m;
      const auto hang = p.deck - .105f * m;
      const auto center = [&] (float t) {
        return displacement (t * spread, -.11f * m - hang * (1.f - t * t), end);
      };
      dl.material (.5f, .8f, 0.f);
      dl.color (rust);
      // Stay interlocked even on wider stages. The eyes pass through
      // iron washers into the face of the outer bearer.
      for (auto x : { -spread, spread }) {
        mesh_primitives::emit_cyl_z (dl,
                                     x,
                                     -.11f * m,
                                     p.length - .006f * m,
                                     end - .012f * m,
                                     .046f * m,
                                     .04f * m,
                                     10,
                                     rust,
                                     iron);
        mesh_primitives::emit_cyl_z (dl,
                                     x,
                                     -.11f * m,
                                     end - .012f * m,
                                     end + .014f * m,
                                     .012f * m,
                                     .012f * m,
                                     8,
                                     iron,
                                     rust);
      }
      const int count =
        2 *
        int (std::ceil (scalar_value (hypot (spread, hang * 2) / (.066f * m))));
      for (int j = 0; j <= count; ++j) {
        const auto t = (2.f * j) / count - 1.f;
        const auto c = center (t);
        const auto slope = direction_of (center (t + .02f) - center (t - .02f));
        const auto n = direction_value (slope);
        const auto side = j % 2 ? mesh_primitives::axis_z
                                : unit_direction (Vec3 (-n[1], n[0], 0));
        render::cord (dl, { .005f * m, 5 }, 13, [&] (std::size_t k) {
          const auto a = k * tau / 12;
          return c + along (slope, .040f * m * moppe::cos (a)) +
                 along (side, .017f * m * moppe::sin (a));
        });
      }
    }

    void head (render::DrawList& dl,
               const Jetty& j,
               BryggaMaterials mat,
               std::vector<mov::Trunk>& obstacles,
               std::vector<position_t>& lights) {
      const auto& p = *j.fitted;
      const auto x = p.half_width - .16f * m;
      const auto z = p.length - .50f * m;
      dl.material (0.f, .77f, 0.f);
      dl.push ();
      dl.mult (Mat4::basis ({ 0, 0, -1 }, { 1, 0, 0 }, { 0, -1, 0 }));
      building_box (dl,
                    -p.length,
                    -p.half_width,
                    Brygga::plank,
                    .119f * m - p.length,
                    p.half_width,
                    .18f * m,
                    p.tended () ? oak : silver,
                    mat.timber,
                    .007f * m,
                    .31f * m);
      dl.pop ();
      if (!p.tended ()) {
        chain (dl, p);
        return;
      }

      // Through bolts fasten the header to the ends of both stringers.
      dl.material (.48f, .62f, 0.f);
      for (int s : { -1, 1 }) {
        const auto bolt = s * (p.half_width - Brygga::inset);
        mesh_primitives::emit_cyl_z (dl,
                                     bolt,
                                     -.112f * m,
                                     p.length - .002f * m,
                                     p.length + .006f * m,
                                     .038f * m,
                                     .037f * m,
                                     12,
                                     iron,
                                     rust);
        mesh_primitives::emit_cyl_z (dl,
                                     bolt,
                                     -.112f * m,
                                     p.length + .006f * m,
                                     p.length + .024f * m,
                                     .023f * m,
                                     .021f * m,
                                     6,
                                     iron,
                                     iron);
      }

      // The tie of the moored boat comes to the lower bollard.
      dl.material (.57f, .46f, .16f);
      emit_cyl_y (dl, -x, z, {}, .035f * m, .14f * m, .14f * m, 16, iron);
      emit_cyl_y (
        dl, -x, z, .03f * m, .33f * m, .092f * m, .087f * m, 16, iron);
      emit_cyl_y (
        dl, -x, z, .33f * m, .38f * m, .124f * m, .115f * m, 16, iron);
      for (int i = 0; i < 4; ++i) {
        const auto a = (2 * i + 1) * tau / 8;
        emit_cyl_y (dl,
                    -x + .117f * m * moppe::cos (a),
                    z + .117f * m * moppe::sin (a),
                    .034f * m,
                    .046f * m,
                    .014f * m,
                    .012f * m,
                    6,
                    rust);
      }
      obstacles.push_back ({ .root = world (j, -x, {}, z),
                             .height = .38f * m,
                             .radius = .13f * m });
      dl.material (0.f, .91f, 0.f);
      dl.color (cord);
      render::cord (dl,
                    { .014f * m, 7, DisplayColor { .49f, .36f, .21f } },
                    129,
                    [&] (std::size_t k) {
                      const auto a = k * tau / 32;
                      return displacement (-x + .106f * m * moppe::cos (a),
                                           .062f * m + k * .0009f * m,
                                           z + .106f * m * moppe::sin (a));
                    });

      // Copper rain cap and four cage bars around a small harbour light.
      dl.material (0.f, .74f, 0.f);
      building_box (dl,
                    x - .082f * m,
                    {},
                    z - .082f * m,
                    x + .082f * m,
                    1.47f * m,
                    z + .082f * m,
                    tar,
                    mat.timber,
                    .006f * m);
      dl.material (.55f, .46f, .18f);
      emit_cyl_y (
        dl, x, z, 1.44f * m, 1.51f * m, .154f * m, .154f * m, 16, iron);
      emit_cyl_y (
        dl, x, z, 1.76f * m, 1.81f * m, .156f * m, .16f * m, 16, brass);
      emit_cyl_y (
        dl, x, z, 1.81f * m, 1.91f * m, .184f * m, .043f * m, 16, brass);
      emit_cyl_y (
        dl, x, z, 1.91f * m, 1.96f * m, .04f * m, .036f * m, 12, iron);
      for (int i = 0; i < 4; ++i) {
        const auto a = tau * i / 4;
        emit_cyl_y (dl,
                    x + .121f * m * moppe::cos (a),
                    z + .121f * m * moppe::sin (a),
                    1.51f * m,
                    1.76f * m,
                    .009f * m,
                    .009f * m,
                    6,
                    iron);
      }
      dl.material (0.f, .24f, .6f);
      emit_cyl_y (dl,
                  x,
                  z,
                  1.51f * m,
                  1.76f * m,
                  .116f * m,
                  .116f * m,
                  16,
                  { 1.f, .85f, .52f });
      lights.push_back (world (j, x, 1.635f * m, z));
      obstacles.push_back ({ .root = world (j, x, {}, z),
                             .height = 1.96f * m,
                             .radius = .13f * m });
    }
  }

  std::optional<SiteFrame> pose_plank (const ShoreRepair& state,
                                       const Jetty& pier,
                                       WalkerPose* walker,
                                       position_t eye,
                                       plan_extent_t period,
                                       const Boatyard* yard,
                                       const mov::Boat* skiff) {
    using namespace brygga;
    using Place = ShoreRepair::Place;
    if (state.place == Place::absent || !pier.fitted ||
        !pier.fitted->missing_end ())
      return std::nullopt;
    const bool raising = state.place == Place::carried;
    const auto support = state.support ();
    SiteFrame rest;
    if (support == Place::bench && yard && yard->workshop) {
      const auto site = yard->waterline ();
      const auto& bay = *yard->workshop;
      rest = { site.world (displacement (bay.bench.x - bay.side () * .185f * m,
                                         bay.bench.top + Brygga::plank,
                                         bay.bench_z)),
               bay.side () > 0 ? site.across () : -site.across () };
    } else if (support == Place::aboard && skiff) {
      // The board rides lengthwise on the gunwale, clear of the helm.
      rest = { repair::cargo (*skiff), spatial::level_dir (skiff->left ()) };
    } else {
      const auto height =
        support == Place::fastened ? meters_t {} : Brygga::plank;
      rest = { world (pier, {}, height, state.station), pier.out };
    }
    const auto on_wood = terrain::nearest_image (rest.at, eye, period);
    rest.at = on_wood;
    if (raising && !walker)
      return std::nullopt;
    if (!raising && (eye - on_wood).magnitude () > 120.f * m)
      return std::nullopt;
    if (!walker || (!raising && state.age >= WalkerPose::pick_time))
      return rest;

    // During pickup, stoop to the unmoved plank before lifting it.
    // On release the hands stay down while the plank settles in its seat.
    const auto ease = [&] (seconds_t a, seconds_t b) {
      const auto t =
        std::clamp (scalar_value ((state.age - a) / (b - a)), 0.f, 1.f);
      return t * t * (3.f - 2.f * t);
    };
    const auto lift = raising ? ease (ShoreRepair::touch, WalkerPose::pick_time)
                              : ease (ShoreRepair::touch, seconds_t {});
    auto out = spatial::level_dir (walker->heading);
    // Either end can go to port. Take the smaller turn.
    if (dot (direction_value (out), direction_value (rest.forward)) < 0.f)
      out = -out;
    const auto heading = unit_direction (
      normalized (direction_value (out) * lift +
                  direction_value (rest.forward) * (1.f - lift)));
    const auto hands = state.carried_top (*walker, pier);
    const displacement_t delta = hands - on_wood;
    const auto at = moved (on_wood, delta * lift);
    const auto reach = raising ? ease (.30f * u::s, seconds_t {})
                               : ease (.54f * u::s, WalkerPose::pick_time);
    const displacement_t grip = moved (at, delta * reach) - walker->position;
    const auto lip = (pier.fitted->pitch () - Brygga::joint) / 2;
    // Seat the palm just under the near edge in flight. As it lands
    // bring the fingers up onto the bevel, clear of the old tread.
    const auto size = state.stature.numerical_value_in (one);
    const auto hand = Brygga::plank * (.5f - lift);
    // The skeleton is solved at unit stature, then scaled for drawing.
    walker->lift = WalkerPose::Lift {
      .centre =
        (grip + along (world_up, hand) - along (walker->heading, lip)) / size -
        along (walker->heading, .014f * m),
      .age = state.age,
      .span = std::min (.27f * m, (pier.fitted->half_width - .04f * m) / size)
    };
    return SiteFrame { at, heading };
  }

  void draw_plank (render::DrawList& dl,
                   const Jetty& pier,
                   const render::Texture* timber,
                   const SiteFrame& top,
                   bool fastened,
                   const mov::Boat* aboard) {
    dl.lit (true);
    dl.fogged (true);
    dl.push ();
    dl.mult (Mat4::basis (
      direction_value (aboard ? -aboard->forward () : top.across ()),
      direction_value (aboard ? aboard->up () : brygga::world_up),
      direction_value (aboard ? aboard->left () : top.forward),
      position_value (top.at)));
    brygga::plank (
      dl, *pier.fitted, timber, {}, {}, {}, brygga::oak, true, fastened);
    dl.pop ();
  }

  void draw_brygga (render::DrawList& dl,
                    const Jetty& pier,
                    BryggaMaterials materials,
                    std::vector<render::GroundContact>& contacts,
                    std::vector<mov::SolidBox>& floors,
                    std::vector<mov::Trunk>& obstacles,
                    std::vector<position_t>& lights,
                    WorkCache& work) {
    const auto& p = *pier.fitted;
    dl.lit (true);
    dl.fogged (true);
    for (const auto& foot : p.feet)
      brygga::bearing (dl, pier, foot, materials, contacts);
    brygga::boards (dl, p, materials);
    brygga::head (dl, pier, materials, obstacles, lights);
    dl.batch_static_materials ();
    // One thread for each pier, as there are hundreds to share out.
    constexpr auto reach = .53f * u::m;
    using Occlusion = render::DrawList::Occlusion;
    WorkKey key ("pier shade", 1);
    key.mix (Occlusion::digest (dl, reach));
    Occlusion::darken (dl, work.recall_bytes (key, [&] {
      Occlusion bake (dl, reach, {});
      bake.trace (false);
      return bake.bytes ();
    }));
    const auto half = p.floor_length () / 2;
    const auto thick = carpentry::Brygga::plank / 2;
    floors.push_back ({
      .center = brygga::world (pier, {}, -thick, half),
      .x_axis = spatial::left_of (pier.out),
      .z_axis = pier.out,
      .half_extents =
        spatial_extent_in_metres (Vec3 (meters_value (p.half_width),
                                        meters_value (thick),
                                        meters_value (half))),
      .walkable_floor = true,
    });
  }
}
