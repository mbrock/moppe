#include <moppe/game/riga_landscape.hh>
#include <moppe/game/water_slide.hh>

#include <moppe/game/frame_view.hh>
#include <moppe/game/hola_model.hh>
#include <moppe/game/k5_house_model.hh>
#include <moppe/game/k5_wood_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/places.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/sprites.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/lawn.hh>
#include <moppe/shared/riga_model.hh>
#include <moppe/shared/riga_walk.hh>
#include <moppe/shared/sand_play.hh>
#include <moppe/shared/waterworks.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace riga_view {
    namespace mp = mesh_primitives;
    constexpr auto mm = .001f * u::m;

    render::MeshPtr pool_hall (render::Renderer& renderer) {
      render::DrawList dl;
      dl.lit (true);
      dl.fogged (true);
      const auto box =
        [&] (int x, int y, int z, int w, int h, int d, DisplayColor c) {
          mp::emit_box (dl,
                        (x - w / 2) * mm,
                        y * mm,
                        (z - d / 2) * mm,
                        (x + w / 2) * mm,
                        (y + h) * mm,
                        (z + d / 2) * mm,
                        c);
        };
      constexpr DisplayColor navy { .045f, .14f, .29f },
        white { .91f, .98f, 1.f }, teal { .04f, .59f, .69f },
        coral { 1.f, .23f, .16f }, sun { 1.f, .68f, .08f },
        aqua { .14f, 1.35f, 1.69f }, warm { 1.8f, 1.02f, .35f };
      // Enamel panels and a continuous roof. The lower panels follow
      // the splash deck down past the edges of the graded plot.
      // Wide upper gallery cantilevers over the two neighbouring yurts.
      box (-5000, 14400, -5700, 21600, 280, 14000, navy);
      for (int s : { -1, 1 }) {
        box (-5000 + s * 8370, 6350, -5700, 4560, 180, 13800, navy);

        box (-5000 + s * 10500, 6500, -5700, 180, 7900, 13800, teal);
        for (int z = -12000; z < 1000; z += 2200) {
          box (-5000 + s * 10350, 6500, z, 180, 7900, 180, white);
          dl.lit (false);
          box (-5000 + s * 10230, 6680, z, 80, 7330, 80, aqua);
          dl.lit (true);
        }
      }
      for (int z : { -12500, 1100 })
        box (-5000, 6500, z, 21000, 7900, 200, navy);
      for (int i = 0; i < 6; i++) {
        int z = -12000 + 2480 * i;
        box (-5000, 14100, z, 21000, 300, 220, white);
        dl.lit (false);
        box (-5000, 14030, z, 20800, 70, 130, i % 2 ? warm : aqua);
        dl.lit (true);
      }
      box (-5000, -1500, -12500, 12380, 8000, 200, teal);
      for (int x : { -8600, -1400 })
        box (x, -1500, 1100, 5100, 8000, 200, teal);
      box (-5000, 3300, 1100, 2100, 3200, 200, navy);
      for (int x : { -11100, 1100 }) {
        box (x, -1500, -8280, 180, 8000, 8640, teal);
        box (x, -1500, -450, 180, 8000, 3300, teal);
        box (x, 3200, -3030, 180, 3300, 1860, navy);
      }
      for (int i = 0; i < 6; ++i) {
        const int z = -12000 + i * 2480;

        for (int x : { -10910, 910 })
          box (x, -500, z, 220, 6620, 230, white);
        dl.lit (false);
        for (int s : { -1, 1 })
          box (-5000 + s * 6000, 6035, z, 160, 48, 100, i % 2 ? warm : aqua);
        dl.lit (true);
      }
      // A sunset over a mosaic of curling waves behind the flumes.
      for (int j = -10; j <= 10; ++j) {
        const int half = int (std::sqrt (110 * 110 - j * j * 100) * 10);
        box (-5000,
             4000 + 100 * j,
             -12362,
             2 * half,
             100,
             60,
             j < 0 ? coral : sun);
      }
      for (int i = 0; i < 60; ++i) {
        const int h = 2600 + int (390 * std::sin (.31f * i));
        box (-10900 + 200 * i, 0, -12300, 198, h, 120, navy);
        box (-10900 + 200 * i, h, -12300, 198, 150, 120, white);
      }
      // Each pair shares a final runout into one plunge.
      for (int lane = 0; lane < 2; ++lane) {
        const int x = hola::pools[lane];

        box (x, 0, -12010, 1610, 3810, 640, navy);
        for (int side : { -1, 1 })
          box (x + side * 710, 3750, -12010, 120, 980, 640, navy);
        for (bool fast : { false, true }) {
          const auto paint =
            fast ? (lane ? DisplayColor { .34f, .91f, .08f } : sun)
                 : (lane ? DisplayColor { .06f, .34f, .98f } : coral);
          int start = x + (lane ? 1 : -1) * (fast ? 1000 : 3600);
          int height = fast ? 9250 : 11950;
          box (start, height - 250, -600, 1850, 250, 1200, paint);
          for (int s : { -1, 1 })
            box (start + s * 805, height, -600, 110, 800, 1200, white);
          for (int i = 0; i < (fast ? 72 : 100); ++i) {
            const auto centre = [&] (int j) {
              return displacement (x * mm, {}, {}) +
                     water_park::chute (
                       lane, (j / 100.f) * proportion[one], fast);
            };
            const auto a = centre (i), b = centre (i + 1);
            const auto quad =
              [&] (int x0, int y0, int x1, int y1, DisplayColor c) {
                const auto l = displacement (x0 * mm, y0 * mm, {});
                const auto r = displacement (x1 * mm, y1 * mm, {});
                dl.color (c);
                dl.begin (render::Prim::Quads);
                dl.vertex (a + l);
                dl.vertex (b + l);
                dl.vertex (b + r);
                dl.vertex (a + r);
                dl.end ();
              };
            dl.lit (false);
            quad (-390, 0, 390, 0, { .05f, .69f, .88f });
            for (int s : { -1, 1 }) {
              quad (s * 390, 0, s * 615, 160, paint);
              quad (s * 615, 160, s * 700, 425, paint);
              quad (s * 700, 425, s * 780, 425, i % 7 == 0 ? white : sun);
              quad (s * 780, 425, s * 780, -140, paint);
              quad (s * 780, -140, 0, -140, navy);
            }
            dl.lit (true);
          }
        }
        // Three luminous hoops over the splash zones.
        for (int n = 0; n < 3; ++n) {
          dl.lit (false);
          for (int i = -10; i <= 10; ++i) {
            dl.push ();
            dl.translate (
              displacement (x * mm, 1050 * mm, (-8600 + 690 * n) * mm));
            dl.rotate (i * 9.f * u::deg, 0, 0, 1);
            box (0, 1290, 0, 235, 118, 150, n == 1 ? warm : aqua);
            dl.pop ();
          }
          dl.lit (true);
        }
      }
      dl.lit (false);
      for (int z : { 920, 1250 })
        for (int i = -5; i <= 5; ++i)
          box (-5000 + i * 320,
               3660 + int (180 * std::cos (.91f * i)),
               z,
               290,
               210,
               80,
               i % 2 ? aqua : warm);
      dl.batch_static_materials ();
      return renderer.create_mesh (dl);
    }

    proportion_t dusk (const FrameView& view) {
      return (1.f -
              smoothstep (
                .15f, .82f, view.lighting.daylight.numerical_value_in (one))) *
             proportion[one];
    }

    Mat4 axes (const RigaFrame& f) {
      return Mat4::basis (direction_value (f.across ()),
                          Vec3 (0, 1, 0),
                          direction_value (f.forward));
    }

    // The top face has long grain across the path. Set the origin of
    // each board separately so the joins show even in the shade.
    void timber (render::DrawList& dl,
                 const render::Texture* atlas,
                 int index,
                 meters_t half,
                 meters_t near,
                 meters_t far) {
      constexpr DisplayColor cuts[] { { .55f, .438f, .329f },
                                      { .50f, .424f, .353f },
                                      { .60f, .496f, .375f },
                                      { .49f, .376f, .298f },
                                      { .555f, .467f, .364f } };
      const auto paint = cuts[(index * 17 + index / 4) % std::size (cuts)];
      mp::emit_box (dl,
                    -half,
                    -68 * mm,
                    near,
                    half,
                    -6 * mm,
                    far,
                    scale_display (paint, .86f * scale_factor[one]));
      if (atlas) {
        dl.set_texture (atlas);
        dl.surface_detail (render::SurfaceDetail::Wood);
      }
      dl.color (paint);
      dl.begin (render::Prim::Quads);
      dl.normal (Vec3 (0, 1, 0));
      const auto corner = [&] (meters_t x, meters_t z) {
        dl.uv (meters_value (z) + .238f * (index % 8),
               meters_value (x) + .623f * (index % 13));
        dl.vertex (displacement (x, {}, z));
      };
      corner (-half, far);
      corner (half, far);
      corner (half, near);
      corner (-half, near);
      dl.end ();
      dl.set_texture (nullptr);
    }

    // An open timber structure, with piles driven through the bank
    // and through the water. Only its last step is fixed by the raft.
    render::MeshPtr boardwalk (render::Renderer& r,
                               std::span<const PierTread> treads,
                               const RigaFrame& root) {
      render::DrawList dl;
      const auto* atlas = render::surface_detail (r);
      dl.lit (true);
      dl.fogged (true);
      dl.material (0, .74f, .035f);
      int index = 0;
      constexpr DisplayColor joist { .312f, .253f, .181f };
      constexpr DisplayColor rail { .62f, .52f, .37f };
      constexpr DisplayColor rope { .335f, .239f, .151f };
      for (std::size_t i = 0; i < treads.size (); ++i) {
        const auto& t = treads[i];
        const auto half = t.width / 2, edge = t.depth / 2;
        const auto width = t.depth / t.boards;
        dl.push ();
        dl.translate (t.top.at - root.at);
        dl.mult (axes (t.top));
        for (int n = 0; n < t.boards; ++n)
          timber (dl,
                  atlas,
                  index++,
                  half,
                  n * width - edge + 3 * mm,
                  (n + 1) * width - edge - 3 * mm);
        const bool end =
          i + 1 == treads.size () || treads[i + 1].handrail != t.handrail;
        const auto next =
          end ? meters_t {} : y_of (treads[i + 1].top.at) - y_of (t.top.at);
        for (int side : { -1, 1 }) {
          const auto pile = (half - 198 * mm) * side;
          mp::emit_box (dl,
                        pile - 65 * mm,
                        -283 * mm,
                        -edge - 12 * mm,
                        pile + 65 * mm,
                        -61 * mm,
                        edge + 12 * mm,
                        joist);
          if (end || !(i % 3))
            mp::emit_box (dl,
                          pile - 75 * mm,
                          -3560 * mm,
                          -76 * mm,
                          pile + 75 * mm,
                          -192 * mm,
                          76 * mm,
                          joist);
          if (!t.handrail)
            continue;
          const auto x = (half - 60 * mm) * side;
          if (!i || end || i % 2 == 0) {
            mp::emit_box (dl,
                          x - 45 * mm,
                          -290 * mm,
                          -45 * mm,
                          x + 45 * mm,
                          973 * mm,
                          45 * mm,
                          joist);
            mp::emit_box (dl,
                          x - 50 * mm,
                          890 * mm,
                          -50 * mm,
                          x + 50 * mm,
                          928 * mm,
                          50 * mm,
                          rope);
          }
          // Stagger the joins over the posts. Following the slope
          // keeps the rail continuous even on a steep stair.
          const auto len =
            std::hypot (meters_value (t.depth), meters_value (next)) * u::m;
          dl.push ();
          dl.translate (displacement (x, 947 * mm, {}));
          dl.rotate (-std::atan2 (meters_value (next), meters_value (t.depth)) *
                       u::rad,
                     1,
                     0,
                     0);
          mp::emit_box (dl,
                        -34 * mm,
                        -31 * mm,
                        !i ? -edge : -10 * mm,
                        34 * mm,
                        31 * mm,
                        end ? edge : len + 10 * mm,
                        rail);
          dl.pop ();
        }
        dl.pop ();
      }
      return r.create_mesh (dl);
    }
  }

  // The bulbs follow supports on the actual assemblies. This keeps the
  // string over the footpath continuous when the river bends or drops.
  void RigaLandscape::festoons (render::Renderer& renderer,
                                const FukusimaSite& s) {
    using namespace riga_view;
    constexpr DisplayColor honey (1.f, .61f, .26f);
    constexpr DisplayColor white (1.f, .89f, .64f);
    constexpr DisplayColor rose (1.f, .17f, .38f);
    constexpr DisplayColor blue (.12f, .71f, 1.f);
    const auto at = [] (const RigaFrame& f, int x, int y, int z) {
      return f.world (displacement (x * mm, y * mm, z * mm));
    };
    const auto origin = s.sauna.at;
    const auto local = [=] (position_t p) {
      return position (displacement_value (p - origin));
    };
    render::DrawList dl;
    dl.lit (true);
    dl.fogged (true);
    dl.material (.08f, .61f, .11f);
    const auto string = [&] (position_t a,
                             position_t b,
                             int n,
                             int sag,
                             DisplayColor odd,
                             DisplayColor even) {
      auto last = local (a);
      for (int i = 1; i <= n; ++i) {
        const auto t = float (i) / n;
        const auto drop = sag * mm * libm::sin (t * PI * u::rad);
        const auto p = a + quantity_cast<isq::position_vector> (
                             (b - a) * t - displacement ({}, drop, {}));
        dl.color (.12f, .10f, .085f);
        dl.begin (render::Prim::Triangles);
        render::tube (dl, last, local (p), 12 * mm, 5);
        last = local (p);
        if (i == n) {
          dl.end ();
          continue;
        }
        const auto socket = at_height (plan (p), y_of (p) - 103 * mm);
        const auto bulb = at_height (plan (p), y_of (p) - 142 * mm);
        render::tube (dl, last, local (socket), 25 * mm, 6);
        dl.end ();
        const auto shade = i % 2 ? odd : even;
        dl.color (shade);
        dl.push ();
        dl.translate (bulb - origin);
        dl.scale (1.f, 1.24f, 1.f);
        dl.sphere (51 * mm, 8, 5);
        dl.pop ();
        // One pool of light per span. The other bulbs have their own
        // visible glass and glow without flooding the local light grid.
        m_lamps.push_back (
          { bulb, shade, i == n / 2 ? 6350 * mm : meters_t {} });
      }
    };
    const auto cloth = at (s.hammock, 3610, 4260, -135);
    const auto oak = at (s.swing, -685, 3790, -85);
    const auto stage = at (s.bus, 330, 3140, 2700);
    const auto back = at (s.bus, 4290, 3140, 2690);
    const auto counter = at (s.bar, -2780, 3150, 2380);
    const auto trail = at (s.bar, 3070, 3100, 2100);
    const auto loft = at (s.treehouse, -2070, 4660, -2740);
    string (cloth, oak, 11, 537, honey, white);
    string (oak, stage, 8, 338, blue, rose);
    string (back, counter, 12, 405, honey, white);
    string (counter, trail, 9, 370, white, rose);
    string (trail, loft, 15, 690, honey, white);
    if (s.waterfront)
      string (at (s.pier, -1990, 2490, -2040),
              at (s.pier, 1990, 2490, -2040),
              8,
              173,
              white,
              honey);
    // Practical lights in the bathhouse, the reading nook and bar.
    m_lamps.push_back ({ at (s.sauna, 1300, 2290, -3370), honey, 4720 * mm });
    m_lamps.push_back ({ at (s.sauna, 8090, 2170, -5780), honey, 3210 * mm });
    m_lamps.push_back ({ at (s.treehouse, 1900, 4110, 1560), rose, 3990 * mm });
    m_lamps.push_back ({ at (s.bar, 1100, 1950, 1440), honey, 4510 * mm });
    Part part { .frame = { origin }, .reach = 155.f * u::m };
    part.shape[0] = renderer.create_mesh (dl);
    m_parts.push_back (std::move (part));
  }

  void RigaLandscape::illuminate (SceneLights& lights,
                                  const FrameView& view) const {
    const auto strength = riga_view::dusk (view);
    if (strength < .01f * proportion[one])
      return;
    const auto eye = view.camera.position;
    for (const auto& lamp : m_lamps) {
      if (lamp.spill == meters_t {})
        continue;
      const auto at = terrain::nearest_image (lamp.at, eye, m_period);
      if ((at - eye).magnitude () < 95.f * u::m)
        lights.add (
          { at,
            unit_direction (Vec3 (0, -1, 0)),
            lamp.spill,
            lamp.glass,
            render::LocalLight::Shape::fire,
            .89f * strength.numerical_value_in (one) * scale_factor[one],
            {},
            false });
    }
  }

  void RigaLandscape::glow (render::Renderer& renderer,
                            const FrameView& view) const {
    const auto strength = riga_view::dusk (view);
    if (m_lamps.empty () || strength < .01f * proportion[one])
      return;
    const auto eye = view.camera.position;
    SpriteBatch batch (renderer);
    auto& dl = batch.list ();
    for (const auto& lamp : m_lamps) {
      const auto at = terrain::nearest_image (lamp.at, eye, m_period);
      const auto range = (at - eye).magnitude ();
      if (range < .1f * u::m || range > 154.f * u::m)
        continue;
      const auto face = at + quantity_cast<isq::position_vector> (
                               along (direction_of (eye - at), .069f * u::m));
      mesh_primitives::emit_halo (
        dl, eye, face, .126f * u::m, lamp.glass, strength);
      mesh_primitives::emit_halo (
        dl, eye, face, .36f * u::m, lamp.glass, strength * .18f);
    }
    batch.draw ();
  }

  void RigaLandscape::rebuild (render::Renderer& renderer,
                               const RigaSites& sites,
                               const RigaWalkways& walk,
                               const PlaceGround& ground) {
    begin_rebuild (renderer, sites, walk, ground).finish ();
  }

  BuildSteps RigaLandscape::begin_rebuild (render::Renderer& renderer,
                                           const RigaSites& sites,
                                           const RigaWalkways& walk,
                                           const PlaceGround& ground) {
    m_period = ground.period;
    m_parts.clear ();
    m_lamps.clear ();
    using namespace riga_model;
    using Set = std::array<model_mesh::Mesh, 3>;
    const auto put = [&] (const RigaFrame& f,
                          Set kit,
                          meters_t reach,
                          Layer layer = Layer::ordinary) {
      Part p { .frame = f, .reach = reach, .layer = layer };
      for (std::size_t i = 0; i < kit.size (); ++i) {
        const auto& mesh = kit[i];
        if (!mesh.triangle_count)
          continue;
        if (layer != Layer::follow_ground) {
          p.shape[i] = model_mesh::bake (renderer, mesh);
          continue;
        }
        // Pickets and the fallen maple carry height above the soil.
        auto panel = model_mesh::prepare (
          mesh, nullptr, render::surface_detail (renderer));
        for (auto& v : panel.vertices) {
          const auto at = f.world (displacement (Vec3 (v.px, 0, v.pz)));
          const auto base = ground.ground (plan (at));
          v.py +=
            meters_value (meters_t (base.delta_from_zero ()) - y_of (f.at));
        }
        p.shape[i] = renderer.create_indexed_mesh (panel);
      }
      m_parts.push_back (std::move (p));
    };
    // These are the three rigid meshes of an exported Blender collection.
#define MOPPE_KIT(name)                                                        \
  Set {                                                                        \
    name, name##_mid, name##_far                                               \
  }
    constexpr auto large = 730.f * u::m;
    constexpr auto yard = 345.f * u::m;
    constexpr auto small = 154.f * u::m;
    if (const auto& s = sites.fukusima) {
      put (s->sauna, MOPPE_KIT (f_sauna), large);
      put (s->sauna, MOPPE_KIT (f_brickwork), yard);
      co_await std::suspend_always {};
      put (s->sauna, MOPPE_KIT (f_hot_room), small);
      put (s->sauna, MOPPE_KIT (f_lounge), small);
      put (s->sauna, MOPPE_KIT (f_roof), large, Layer::sauna_roof);
      put (s->sauna, MOPPE_KIT (f_yard), yard);
      co_await std::suspend_always {};
      put (s->furnace, MOPPE_KIT (f_furnace), yard);
      if (s->waterfront) {
        put (s->pier, MOPPE_KIT (f_pier), large);
        put (s->pier, MOPPE_KIT (f_canopy), large, Layer::canopy);
      }
      co_await std::suspend_always {};
      put (s->bus, MOPPE_KIT (f_bus), large);
      put (s->bus, MOPPE_KIT (f_bus_art), yard);
      put (s->wall, MOPPE_KIT (f_wall), large);
      put (s->wall, MOPPE_KIT (f_murals), yard);
      co_await std::suspend_always {};
      put (s->corner, MOPPE_KIT (f_return), large);
      put (s->corner, MOPPE_KIT (f_return_art), yard);
      put (s->tail, MOPPE_KIT (f_tail), large);
      put (s->tail, MOPPE_KIT (f_tail_art), yard);
      co_await std::suspend_always {};
      put (s->container, MOPPE_KIT (f_container), large);
      put (s->container, MOPPE_KIT (f_awning), yard);
      put (s->garden, MOPPE_KIT (f_garden), yard);
      put (s->bar, MOPPE_KIT (f_bar), yard);
      put (s->fire, MOPPE_KIT (f_fire), small);
      co_await std::suspend_always {};
      put (s->treehouse, MOPPE_KIT (f_treehouse), large);
      put (s->treehouse, MOPPE_KIT (f_treehouse_roof), large, Layer::tree_roof);
      co_await std::suspend_always {};
      put (s->pallets, MOPPE_KIT (f_pallets), small);
      put (s->camp, MOPPE_KIT (f_camp), yard);
      put (s->hammock, MOPPE_KIT (f_hammock), small);
      put (s->swing, MOPPE_KIT (f_swing), small);
      put (s->picnic, MOPPE_KIT (f_picnic), yard);
      festoons (renderer, *s);
      if (walk.river_treads) {
        Part part { .frame = { s->steps.at }, .reach = large };
        part.shape[0] = riga_view::boardwalk (
          renderer,
          std::span (walk.treads).first (walk.river_treads),
          part.frame);
        m_parts.push_back (std::move (part));
      }
    }
    if (const auto& site = sites.hola) {
      using namespace hola_model;
      co_await std::suspend_always {};
      const auto& plan = site->terraces;
      const auto& reception = plan ? plan->lodge : site->plot;
      if (plan) {
        put (site->plot, { court, court_far }, yard, Layer::follow_ground);
        Part part { .frame = { site->plot.at }, .reach = yard };
        part.shape[0] = riga_view::boardwalk (
          renderer,
          std::span (walk.treads).subspan (walk.river_treads),
          part.frame);
        m_parts.push_back (std::move (part));
        // Keep the line of the jetty legible from the water after dusk.
        // The lamps sit outside the walking surface, like mooring posts.
        if (!plan->pier.empty ()) {
          render::DrawList posts;
          posts.lit (true);
          posts.fogged (true);
          for (std::size_t i = plan->pier.size () - 1; i > 0;
               i -= std::min (i, std::size_t (4))) {
            const bool tip = i == plan->pier.size () - 1;
            const SiteFrame station { plan->pier[i], site->facing };
            for (int side : { -1, 1 }) {
              if (!tip && side < 0)
                continue;
              const auto base = station.world (
                displacement (side * (tip ? 2150 : 1070) * hola::mm, {}, {}));
              posts.push ();
              posts.translate (base - site->plot.at);
              const auto box =
                [&] (int r, int bottom, int top, DisplayColor color) {
                  mesh_primitives::emit_box (posts,
                                             -r * hola::mm,
                                             bottom * hola::mm,
                                             -r * hola::mm,
                                             r * hola::mm,
                                             top * hola::mm,
                                             r * hola::mm,
                                             color);
                };
              box (78, -3560, 540, { .35f, .25f, .16f });
              box (95, 540, 585, { .16f, .15f, .14f });
              box (67, 585, 770, { 1.f, .79f, .42f });
              box (110, 770, 816, { .16f, .15f, .14f });
              posts.pop ();
              m_lamps.push_back (
                { at_height (moppe::plan (base), y_of (base) + 680 * hola::mm),
                  { 1.f, .56f, .18f },
                  3600 * hola::mm });
            }
          }
          Part markers { .frame = { site->plot.at }, .reach = yard };
          markers.shape[0] = renderer.create_mesh (posts);
          m_parts.push_back (std::move (markers));
        }
      } else {
        put (site->plot, { court, court_far }, yard);
        put (site->plot, { planting, planting_far }, yard);
        put (site->plot, { palms, palms_far }, yard);
      }
      co_await std::suspend_always {};
      put (reception, { lodge, lodge_far }, yard);
      put (site->plot, { plunge, plunge_far }, yard);
      Part hall { .frame = site->plot, .reach = yard };
      hall.shape[0] = riga_view::pool_hall (renderer);
      m_parts.push_back (std::move (hall));
      for (int x : hola::pools)
        for (int z : { -8300, -2400 })
          m_lamps.push_back ({ site->plot.world (displacement (
                                 x * hola::mm, 3900 * hola::mm, z * hola::mm)),
                               { .64f, .9f, 1.f },
                               6100 * hola::mm });
      put (site->plot, { terrace, terrace_far }, yard);
      const auto lamp = [&] (SiteFrame f, int x, int y, int z) {
        m_lamps.push_back (
          { f.world (displacement (x * hola::mm, y * hola::mm, z * hola::mm)),
            { 1.f, .63f, .16f },
            4600 * hola::mm });
      };
      lamp (site->plot, 1900, 1280, 4100);
      lamp (reception, -2060, 1240, 16530);
      lamp (site->plot, -4530, 1190, -3880);
      constexpr Set rooms[] { { yurt0, yurt0_far },
                              { yurt1, yurt1_far },
                              { yurt2, yurt2_far } };
      constexpr Set roofs[] { { canopy0, canopy0_far },
                              { canopy1, canopy1_far },
                              { canopy2, canopy2_far } };
      for (std::size_t i = 0; i < std::size (hola::tents); ++i) {
        co_await std::suspend_always {};
        const auto f = site->room (i);
        lamp (f, 0, 1350, 260 - hola::tents[i].radius);
        put (f, rooms[i], yard);
        put (f, roofs[i], yard, Layer::yurt_roof);
      }
    }
    if (const auto& k = sites.kalna) {
      co_await std::suspend_always {};
      put (k->house, MOPPE_KIT (k_house), large);
      co_await std::suspend_always {};
      put (k->gate, MOPPE_KIT (k_gate), yard);
      put (k->fences, MOPPE_KIT (k_fences), large, Layer::follow_ground);
      co_await std::suspend_always {};
      put (k->container, MOPPE_KIT (k_container), large);
      put (
        k->container, MOPPE_KIT (k_container_roof), large, Layer::store_roof);
      put (k->container, MOPPE_KIT (k_left_door), large, Layer::left_door);
      put (k->container, MOPPE_KIT (k_right_door), large, Layer::right_door);
      put (k->container, MOPPE_KIT (k_barrow), small, Layer::barrow);
      put (k->container, MOPPE_KIT (k_wheel), small, Layer::wheel);
      co_await std::suspend_always {};
      put (k->toilet, MOPPE_KIT (k_toilet), yard);
      put (k->toilet, MOPPE_KIT (k_toilet_roof), yard, Layer::toilet_roof);
      put (k->toilet, MOPPE_KIT (k_toilet_door), yard, Layer::toilet_door);
      co_await std::suspend_always {};
      put (k->platforms, MOPPE_KIT (k_slide), yard);
      put (k->tunnel, MOPPE_KIT (k_tunnel_roof), yard, Layer::tunnel_roof);
      put (k->tunnel, MOPPE_KIT (k_tunnel_door), yard, Layer::tunnel_door);
      put (k->workbench, MOPPE_KIT (k_workbench), small);
      co_await std::suspend_always {};
      if (k->water.installed ()) {
        render::DrawList dl;
        draw_waterworks (
          dl,
          *k,
          [&] (plan_position_t p) {
            return meters_t (ground.ground (p).delta_from_zero ());
          },
          render::surface_detail (renderer));
        Part pipes { .frame = { k->plot.at }, .reach = small };
        pipes.shape[0] = renderer.create_mesh (dl);
        m_parts.push_back (std::move (pipes));
      }
      {
        render::DrawList plants;
        lawn::verge (
          plants,
          plants,
          *k,
          [&] (plan_position_t p) {
            return meters_t (ground.ground (p).delta_from_zero ());
          },
          [] (plan_position_t) { return true; });
        Part verge { .frame = { k->plot.at }, .reach = 74.f * u::m };
        verge.shape[0] = renderer.create_mesh (plants);
        m_parts.push_back (std::move (verge));
      }
      put (k->playhouse, MOPPE_KIT (k5_house_model::house), yard);
      put (k->platforms, MOPPE_KIT (k_platforms), yard);
      put (k->picnic, MOPPE_KIT (k_picnic), yard);
      put (k->tunnel, MOPPE_KIT (k_tunnel), yard);
      put (k->beds, MOPPE_KIT (k_beds), yard);
      put (k->second_bed, MOPPE_KIT (k_second_bed), yard);
      // Each bed sits level across a slope. Recess the buried sleeper
      // so that it only shows below the downhill edge of the boards.
      for (int i : { 0, 1 }) {
        using namespace riga_view;
        auto base = riga::tomato_bed (*k, i);
        base.at = i ? k->second_bed.at : k->beds.at;
        const auto x = (i ? 587 : 605) * mm;
        const auto z = (i ? 392 : 408) * mm;
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        dl.material (0, .89f, .021f);
        mp::emit_box (dl,
                      -x,
                      -220 * mm,
                      -z,
                      x,
                      32 * mm,
                      z,
                      DisplayColor (.213f, .158f, .106f));
        Part bed { .frame = base, .reach = small };
        bed.shape[0] = renderer.create_mesh (dl);
        m_parts.push_back (std::move (bed));
      }
      put (k->hammock, MOPPE_KIT (k_hammock), small);
      put (k->rear_beds, MOPPE_KIT (k_rear_beds), small);
      namespace wood = k5_wood_model;
      const auto rim = [&] (const auto& near, const auto& far) {
        put (sand::frame (*k), Set { near, far, {} }, small);
      };
      rim (wood::rim_x_neg, wood::rim_x_neg_far);
      rim (wood::rim_x_pos, wood::rim_x_pos_far);
      rim (wood::rim_z_neg, wood::rim_z_neg_far);
      rim (wood::rim_z_pos, wood::rim_z_pos_far);
      put (k->branches, MOPPE_KIT (k_branches), yard, Layer::follow_ground);
      put (k->bench, MOPPE_KIT (k_bench), small);
      if (k->across_road)
        put (k->streetfront, MOPPE_KIT (k_streetfront), large);
    }
#undef MOPPE_KIT
  }

  void RigaLandscape::draw (render::Renderer& renderer,
                            const FrameView& view,
                            bool shadows,
                            const RigaSites& sites,
                            const YardPlay& play) const {
    const auto eye = view.camera.position;
    std::uint64_t id = 0x260000000ULL;
    for (const auto& part : m_parts) {
      ++id;
      auto f = part.frame;
      radians_t pitch {};
      if (const auto& plot = sites.kalna) {
        if (part.layer >= Layer::left_door && part.layer <= Layer::toilet_door)
          f = yard::leaf (
            *plot, play, unsigned (part.layer) - unsigned (Layer::left_door));
        else if (part.layer == Layer::barrow || part.layer == Layer::wheel) {
          f = yard::barrow (*plot, play);
          if (part.layer == Layer::wheel) {
            f = yard::wheel (f);
            pitch = play.wheel;
          } else {
            // Ground the wheel, then pivot the tray about its axle.
            pitch = yard::pitch (play);
            const auto c = libm::cos (pitch), s = libm::sin (pitch);
            f.at = f.world (displacement (
              {},
              yard::radius * (1.f - c) + 515 * riga_view::mm * s,
              515 * riga_view::mm * (1.f - c) - yard::radius * s));
          }
        }
        if (!shadows && view.scene == FrameSceneMode::Gameplay &&
            part.layer >= Layer::store_roof &&
            part.layer <= Layer::toilet_roof) {
          const auto door =
            yard::Door (unsigned (part.layer) - unsigned (Layer::store_roof));
          const auto p = yard::room (*plot, door)
                           .local (view.hud.subject_position, m_period);
          const auto width = door == yard::store    ? 3.04f
                             : door == yard::tunnel ? 1.57f
                                                    : .65f;
          const auto depth = door == yard::store    ? 1.24f
                             : door == yard::tunnel ? 1.f
                                                    : .62f;
          if (abs (x_of (p)) < width * u::m && abs (z_of (p)) < depth * u::m &&
              abs (y_of (p)) < 2.f * u::m)
            continue;
        }
      }
      const auto at = terrain::nearest_image (f.at, eye, m_period);
      const auto d = at - eye;
      const auto d2 = dot (d, d);
      if (d2 > part.reach * part.reach)
        continue;
      // The raft is in the open air. Lift the canvas for an overhead
      // player view, keeping its shade and the water's normal exposure.
      if (part.layer == Layer::canopy && !shadows &&
          view.scene == FrameSceneMode::Gameplay && y_of (d) < -2.57f * u::m) {
        const auto p = part.frame.local (view.hud.subject_position, m_period);
        if (abs (x_of (p)) < 2.45f * u::m && abs (z_of (p)) < 2.5f * u::m &&
            abs (y_of (p)) < 2.3f * u::m)
          continue;
      }
      if (!shadows && view.visibility.cutaway &&
          (part.layer == Layer::sauna_roof || part.layer == Layer::tree_roof ||
           part.layer == Layer::yurt_roof)) {
        const auto p = part.frame.local (view.hud.subject_position, m_period);
        const auto reach =
          part.layer == Layer::sauna_roof ? 17.f * u::m : 5.f * u::m;
        if (dot (p, p) < reach * reach)
          continue;
      }
      constexpr auto close = 71.f * u::m, middle = 171.f * u::m;
      int level = d2 < close * close ? 0 : d2 < middle * middle ? 1 : 2;
      while (level && !part.shape[level])
        --level;
      if (part.shape[level]) {
        auto axes = riga_view::axes (f);
        if (pitch != radians_t {})
          axes = axes * Mat4::rotation (pitch, Vec3 (1, 0, 0));
        renderer.draw_mesh_at (
          *part.shape[level], { axes, at }, shadows ? 0 : id);
      }
    }
  }
}
