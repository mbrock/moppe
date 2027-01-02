#include <moppe/game/tunnel_fittings.hh>

#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace tunnel_details {
    using namespace mesh_primitives;
    using u::m;
    constexpr DisplayColor iron { .155f, .165f, .18f };
    constexpr DisplayColor rubber { .078f, .081f, .086f };
    constexpr DisplayColor zinc { .55f, .58f, .59f };
    constexpr DisplayColor alloy { .35f, .365f, .36f };
    constexpr DisplayColor amber { 1.f, .875f, .654f };
    constexpr DisplayColor vermilion { .50f, .14f, .072f };

    // The local Z axis runs down the tunnel. Panel dimensions are full
    // sizes, so fittings on opposite walls can use the same section.
    void part (render::DrawList& dl,
               meters_t x,
               meters_t y,
               meters_t z,
               meters_t width,
               meters_t height,
               meters_t depth,
               DisplayColor colour) {
      emit_box (dl,
                x - width / 2,
                y - height / 2,
                z - depth / 2,
                x + width / 2,
                y + height / 2,
                z + depth / 2,
                colour);
    }

    // One extruded luminaire. Lens, gasket and louvres end inside the
    // housing. The thin transverse bars are visible in silhouette.
    void ceiling_light (render::DrawList& dl, meters_t crown) {
      const auto y = crown - .335f * m;
      dl.material (.54f, .42f, .06f);
      part (dl, m0, y + .105f * m, m0, .51f * m, .17f * m, 1.65f * m, iron);
      part (dl, m0, y + .027f * m, m0, .47f * m, .07f * m, 1.59f * m, zinc);
      part (dl, m0, y - .009f * m, m0, .422f * m, .04f * m, 1.53f * m, rubber);
      for (int side : { -1, 1 }) {
        part (dl,
              m0,
              y + .219f * m,
              side * .61f * m,
              .78f * m,
              .063f * m,
              .08f * m,
              alloy);
        part (dl,
              m0,
              y + .44f * m,
              side * .61f * m,
              .078f * m,
              .46f * m,
              .07f * m,
              iron);
        part (dl,
              m0,
              y + .022f * m,
              side * .817f * m,
              .52f * m,
              .135f * m,
              .039f * m,
              iron);
      }
      dl.lit (false);
      part (dl, m0, y - .045f * m, m0, .358f * m, .055f * m, 1.437f * m, amber);
      dl.lit (true);
      for (int bar : { -2, -1, 0, 1, 2 })
        part (dl,
              m0,
              y - .053f * m,
              bar * .264f * m,
              .39f * m,
              .052f * m,
              .018f * m,
              iron);
    }

    void rail_light (render::DrawList& dl, int side, meters_t crown) {
      // Split porcelain insulators interrupt the metal dropper before
      // the contact wire. Its upper end disappears into the cut.
      dl.material (.48f, .46f, .08f);
      part (dl,
            m0,
            (crown + 5.86f * m) / 2,
            m0,
            .061f * m,
            crown - 5.22f * m,
            .066f * m,
            alloy);
      for (int j = 0; j < 4; ++j)
        emit_cyl_y (dl,
                    m0,
                    m0,
                    (5.88f + j * .08f) * m,
                    (5.92f + j * .08f) * m,
                    .09f * m,
                    .09f * m,
                    8,
                    DisplayColor (.22f, .36f, .37f));
      const auto y = 3.85f * m;
      const auto x = side * 3.15f * m;
      for (int k : { -1, 1 }) {
        part (dl,
              side * 3.47f * m,
              y,
              k * .37f * m,
              .72f * m,
              .087f * m,
              .064f * m,
              iron);
        part (dl, x, y, k * .47f * m, .30f * m, .28f * m, .06f * m, alloy);
      }
      part (dl, x, y, m0, .24f * m, .282f * m, .94f * m, iron);
      part (
        dl, x - side * .119f * m, y, m0, .058f * m, .231f * m, .887f * m, zinc);
      dl.lit (false);
      part (
        dl, x - side * .16f * m, y, m0, .063f * m, .166f * m, .821f * m, amber);
      dl.lit (true);
      for (int bar : { -1, 0, 1 })
        part (dl,
              x - side * .18f * m,
              y,
              bar * .233f * m,
              .043f * m,
              .21f * m,
              .017f * m,
              iron);
    }

    void reflector (render::DrawList& dl, int side, meters_t width) {
      // The plate is bent out from the wall so the lens can face an
      // approaching driver. A narrow, dark lip surrounds the cat's eye.
      dl.material (.32f, .50f, .04f);
      part (dl,
            side * (width - .022f * m),
            .832f * m,
            m0,
            .06f * m,
            .255f * m,
            .22f * m,
            iron);
      const auto x = side * (width - .104f * m);
      part (dl, x, .832f * m, m0, .132f * m, .202f * m, .093f * m, rubber);
      for (int end : { -1, 1 }) {
        const auto glass = end * side > 0 ? DisplayColor (.63f, .62f, .53f)
                                          : DisplayColor (.68f, .135f, .062f);
        dl.lit (false);
        part (dl,
              x,
              .832f * m,
              end * .052f * m,
              .082f * m,
              .132f * m,
              .016f * m,
              glass);
        dl.lit (true);
      }
    }

    void fire_station (render::DrawList& dl, int side, meters_t width) {
      // A paired cabinet with a backing plate, door returns, recessed
      // handles and short bands of retroreflective paint.
      const auto box = [&] (meters_t inset,
                            meters_t y,
                            meters_t z,
                            meters_t w,
                            meters_t h,
                            meters_t d,
                            DisplayColor c) {
        part (dl, side * (width - inset), y, z, w, h, d, c);
      };
      dl.material (.24f, .45f, .13f);
      box (.05f * m, 1.12f * m, m0, .32f * m, 1.33f * m, 1.06f * m, iron);
      box (.19f * m, 1.12f * m, m0, .12f * m, 1.25f * m, 1.f * m, vermilion);
      box (.245f * m, 1.12f * m, m0, .023f * m, 1.205f * m, .948f * m, rubber);
      for (int i : { -1, 1 }) {
        box (.254f * m,
             1.12f * m,
             i * .238f * m,
             .04f * m,
             1.181f * m,
             .454f * m,
             vermilion);
        box (.275f * m,
             1.12f * m,
             i * .072f * m,
             .02f * m,
             .216f * m,
             .076f * m,
             iron);
        box (.29f * m,
             1.12f * m,
             i * .072f * m,
             .016f * m,
             .135f * m,
             .024f * m,
             zinc);
        box (.277f * m,
             1.51f * m,
             i * .238f * m,
             .012f * m,
             .071f * m,
             .399f * m,
             zinc);
      }
      box (.18f * m, 1.80f * m, m0, .33f * m, .064f * m, 1.13f * m, alloy);
    }

    void drain_cover (render::DrawList& dl, int side, meters_t width) {
      // Recessed slots sit flush against the gutter below the kerb.
      const auto x = side * (width - .695f * m);
      dl.material (.18f, .64f, .38f);
      part (dl, x, .006f * m, m0, .27f * m, .01f * m, .66f * m, rubber);
      dl.material (.66f, .48f, .24f);
      for (int rim : { -1, 1 })
        part (dl,
              x + rim * .123f * m,
              .017f * m,
              m0,
              .024f * m,
              .022f * m,
              .66f * m,
              iron);
      for (int bar = -4; bar <= 4; ++bar)
        part (dl,
              x,
              .018f * m,
              bar * .078f * m,
              .222f * m,
              .019f * m,
              .033f * m,
              alloy);
    }

    // A reversible jet fan: a galvanised casing between two silencers,
    // flared bellmouths behind wire guards, slung from the vault on two
    // strapped hangers whose rods run on into the drill holes.
    void
    jet_fan (render::DrawList& dl, const TunnelProfile& profile, meters_t x) {
      const auto across = scalar_value (x / profile.half_width);
      const auto vault =
        profile.spring + profile.rise * (1.f - across * across);
      const auto r = .4f * m;
      const auto y = vault - .52f * m;
      const auto anchor = vault + .45f * m;
      dl.material (.62f, .42f, .05f);
      emit_cyl_z (dl, x, y, -1.05f * m, 1.05f * m, r, r, 18, zinc, iron);
      for (int end : { -1, 1 }) {
        const auto sleeve = [&] (meters_t a,
                                 meters_t b,
                                 meters_t inner,
                                 meters_t outer,
                                 DisplayColor metal,
                                 DisplayColor cap) {
          if (end < 0) {
            std::swap (a, b);
            std::swap (inner, outer);
          }
          emit_cyl_z (dl, x, y, end * a, end * b, inner, outer, 18, metal, cap);
        };
        sleeve (1.05f * m, 1.84f * m, .43f * m, .43f * m, alloy, rubber);
        sleeve (1.02f * m, 1.09f * m, .455f * m, .455f * m, iron, iron);
        // Seat the guard in a rolled rim. The blade recess is darker
        // than the galvanised bearers even under a grazing headlight.
        sleeve (1.84f * m, 1.944f * m, .43f * m, .49f * m, zinc, alloy);
        sleeve (1.943f * m, 1.947f * m, .437f * m, .437f * m, iron, rubber);
        constexpr auto radius = .45f * m;
        for (int bar = -3; bar <= 3; ++bar) {
          const auto h = bar * .12f * m;
          const auto chord = 2.f * sqrt (radius * radius - h * h);
          part (
            dl, x, y + h, end * 1.962f * m, chord, .032f * m, .036f * m, alloy);
        }
        for (int rib : { -1, 1 })
          part (dl,
                x + rib * .145f * m,
                y,
                end * 1.99f * m,
                .031f * m,
                .84f * m,
                .026f * m,
                zinc);
        // The hanger, strapped round the casing.
        const auto band = end * .72f * m;
        emit_cyl_z (dl,
                    x,
                    y,
                    band - .035f * m,
                    band + .035f * m,
                    .415f * m,
                    .415f * m,
                    18,
                    iron,
                    iron);
        part (dl, x, y + .44f * m, band, .78f * m, .06f * m, .08f * m, iron);
        for (int s : { -1, 1 })
          part (dl,
                x + s * .33f * m,
                (y + .44f * m + anchor) * .5f,
                band,
                .035f * m,
                anchor - y - .44f * m,
                .035f * m,
                alloy);
      }
      // Terminal box and its flexible conduit up to the crown cable.
      const auto inward = x > meters_t {} ? -1.f : 1.f;
      part (dl,
            x + inward * .43f * m,
            y + .12f * m,
            m0,
            .12f * m,
            .2f * m,
            .26f * m,
            iron);
      part (dl,
            x + inward * .43f * m,
            (y + .22f * m + vault) * .5f,
            m0,
            .03f * m,
            vault - y - .22f * m,
            .03f * m,
            rubber);
    }

    // Follow the grade between adjacent supports. The conduit and its
    // saddle are modelled once for each bay, with a continuous cap on
    // the cast wall. End bands conceal small changes in direction.
    void services (render::DrawList& dl,
                   const TunnelProfile& profile,
                   bool rail,
                   meters_t half) {
      const auto width = profile.half_width;
      const auto top = (profile.spring + profile.footing) * .5f;
      const auto crown = profile.spring + profile.rise;
      dl.material (.45f, .56f, .085f);
      for (int side : { -1, 1 }) {
        const auto x = side * (width - .022f * m);
        part (dl, x, top - .023f * m, m0, .17f * m, .082f * m, 2 * half, iron);
        part (dl, x, top + .017f * m, m0, .20f * m, .028f * m, 2 * half, zinc);
        if (!rail) {
          const auto cable = side * .289f * m;
          emit_cyl_z (dl,
                      cable,
                      crown - .19f * m,
                      -half,
                      half,
                      .045f * m,
                      .045f * m,
                      6,
                      alloy,
                      iron);
          part (dl,
                cable,
                crown - .06f * m,
                m0,
                .061f * m,
                .48f * m,
                .07f * m,
                iron);
        }
        // A wall-mounted handrail along the service walk, and insulated
        // supply on the road side of the crown.
        const auto y = rail ? 1.075f * m : top + .375f * m;
        const auto reach = rail ? .155f * m : .207f * m;
        const auto tube = side * (width - reach);
        const auto colour = rail ? zinc : rubber;
        emit_cyl_z (
          dl, tube, y, -half, half, .04f * m, .04f * m, 6, colour, alloy);
        part (dl,
              side * (width - .041f * m),
              y,
              m0,
              .4f * m,
              .065f * m,
              .061f * m,
              alloy);
        emit_cyl_z (dl,
                    tube,
                    y,
                    -.046f * m,
                    .046f * m,
                    .052f * m,
                    .052f * m,
                    6,
                    alloy,
                    iron);
        if (!rail && side < 0)
          emit_cyl_z (dl,
                      tube,
                      y + .115f * m,
                      -half,
                      half,
                      .027f * m,
                      .027f * m,
                      6,
                      iron,
                      iron);
      }
    }
  }

  std::vector<TunnelFixture>
  build_tunnel_fittings (render::DrawList& dl,
                         const TunnelProfile& profile,
                         std::span<const TunnelStation> stations,
                         TunnelUse use) {
    using namespace tunnel_details;
    std::vector<TunnelFixture> lights;
    if (stations.size () < 2)
      return lights;
    const bool rail = use == TunnelUse::railway;
    const meters_t length = stations.back ().along;
    const meters_t crown = profile.spring + profile.rise;
    const int count = std::max (
      1, int (std::lround (meters_value (length) / (rail ? 17.f : 15.f))));
    lights.reserve (count);
    dl.push ();
    dl.set_texture (nullptr);
    dl.state ().enclosed = true;
    const auto frame = [&] (displacement_t at, direction_t fwd, meters_t s) {
      dl.push ();
      dl.mult (model_mesh::body_frame (
        position (displacement_value (at)), fwd, world_up));
      dl.occlusion (TunnelProfile::portal_light (std::min (s, length - s)));
    };
    for (std::size_t j = 0; j + 1 < stations.size (); j += 4) {
      const auto& a = stations[j];
      const auto& b = stations[std::min (j + 4, stations.size () - 1)];
      const auto run = b.centre - a.centre;
      if (run.magnitude () <= .001f * m)
        continue;
      frame ((a.centre + b.centre) * .5f,
             direction_of (run),
             (a.along + b.along) * .5f);
      services (dl, profile, rail, run.magnitude () * .5f + .035f * m);
      dl.pop ();
    }
    const auto width = profile.half_width;
    std::size_t j = 0;
    for (int i = 0; i < count; ++i) {
      const auto s = length * ((i + .5f) / count);
      while (j + 2 < stations.size () && stations[j + 1].along < s)
        ++j;
      const auto& a = stations[j];
      const auto& b = stations[j + 1];
      const auto t = scalar_value ((s - a.along) / (b.along - a.along));
      const auto at = a.centre + (b.centre - a.centre) * t;
      if (!rail) {
        // The station heading is level on roads. Pitch the grates with
        // the gutter so the downhill end cannot float above the deck.
        frame (at, direction_of (b.centre - a.centre), s);
        for (const int verge : { -1, 1 })
          drain_cover (dl, verge, width);
        dl.pop ();
      }
      frame (at, a.forward, s);
      const int side = i % 2 == 0 ? 1 : -1;
      if (rail) {
        rail_light (dl, side, crown);
        const auto wall = side > 0 ? a.left : -a.left;
        lights.push_back (
          { at + along (wall, 2.91f * m) + along (world_up, 3.85f * m), wall });
      } else {
        ceiling_light (dl, crown);
        lights.push_back ({ at + along (world_up, crown - .48f * m), a.left });
        for (const int verge : { -1, 1 })
          reflector (dl, verge, width);
      }
      if (i % 4 == 1) {
        dl.translate (displacement (m0, m0, 2.45f * m));
        fire_station (dl, i % 8 == 1 ? 1 : -1, width);
      }
      dl.pop ();
    }
    // Longitudinal ventilation: a pair of jet fans in every 250 m of a
    // road bore over 120 m, offset from the luminaires, clear of a
    // 4 m load in either lane.
    const int fans =
      rail || length < 120.f * m
        ? 0
        : std::max (1, int (std::lround (meters_value (length) / 250.f)));
    j = 0;
    for (int f = 0; f < fans; ++f) {
      const auto s = length * ((f + .5f) / fans) + 7.5f * m;
      while (j + 2 < stations.size () && stations[j + 1].along < s)
        ++j;
      const auto& a = stations[j];
      const auto& b = stations[j + 1];
      const auto t = scalar_value ((s - a.along) / (b.along - a.along));
      frame (a.centre + (b.centre - a.centre) * t, a.forward, s);
      for (int side : { -1, 1 })
        jet_fan (dl, profile, side * 1.25f * m);
      dl.pop ();
    }
    dl.pop ();
    return lights;
  }
}
