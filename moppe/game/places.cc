#include <moppe/game/places.hh>
#include <moppe/game/school.hh>
#include <moppe/shared/mesh_primitives.hh>

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/basket_render.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/boatyard_render.hh>
#include <moppe/game/brygga_render.hh>
#include <moppe/game/cairn.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/market_arcade_render.hh>
#include <moppe/game/market_render.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/place_kind.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/trail_bridges.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/platform/platform.hh>
#include <moppe/profile.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/building_render.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <utility>

namespace moppe::game {
  plan_position_t Jetty::rowboat_position () const {
    using spatial::moved;
    const auto at = moved (root, out, length - 2.65f * u::m);
    return plan (
      moved (at, -spatial::left_of (out), half_width + 1.18f * u::m));
  }

  namespace {
    // The engine is a unity build: these helpers keep to a namespace of
    // their own.
    namespace places_parts {
      render::MeshPtr school_mesh (render::Renderer& renderer) {
        render::DrawList dl;
        dl.lit (true);
        dl.fogged (true);
        const auto mm = .001f * u::m;
        auto box =
          [&] (int x, int y, int z, int w, int h, int d, DisplayColor c) {
            mesh_primitives::emit_box (dl,
                                       (x - w / 2) * mm,
                                       y * mm,
                                       (z - d / 2) * mm,
                                       (x + w / 2) * mm,
                                       (y + h) * mm,
                                       (z + d / 2) * mm,
                                       c);
          };
        constexpr DisplayColor red { .74f, .16f, .09f },
          cream { .99f, .87f, .62f }, slate { .08f, .16f, .21f },
          oak { .71f, .43f, .19f }, glass { .25f, .69f, .82f },
          gold { 1, .66f, .05f };
        box (0, -500, 0, 12000, 840, 8000, oak);
        for (int i = 0; i < 6; i++)
          box (0, -240, 4160 + i * 320, 3640, 560 - i * 64, 320, oak);
        box (0, 340, -3900, 12000, 3370, 200, red);
        for (int s : { -1, 1 }) {
          box (s * 5900, 340, 0, 200, 3370, 8000, red);
          box (s * 3850, 340, 3900, 4300, 3370, 200, red);
          box (s * 1690, 340, 4010, 140, 3020, 260, cream);
          for (int x : { 2650, 4750 }) {
            box (s * x, 1100, 3900, 1520, 1820, 240, cream);
            for (int a : { -1, 1 })
              for (int b : { -1, 1 })
                box (
                  s * x + a * 350, 1610 + b * 417, 3900, 640, 760, 260, glass);
          }
          for (int z : { -2000, 0, 2000 }) {
            box (s * 3000, 1010, z, 2160, 100, 660, oak);
            for (int k : { -1, 1 }) {
              box (s * 3000 + k * 860, 340, z, 80, 670, 550, slate);
              box (s * 3000 + k * 540, 690, z + 540, 480, 100, 420, gold);
              box (s * 3000 + k * 540, 340, z + 540, 90, 350, 90, slate);
              box (s * 3000 + k * 540, 1110, z, 240, 46, 300, glass);
            }
          }
        }
        box (0, 3200, 3900, 3500, 560, 220, red);
        box (0, 3700, 0, 12700, 240, 8650, cream);
        box (0, 3940, 0, 12900, 240, 8750, slate);
        box (0, 4180, 0, 1780, 1580, 1600, red);
        box (0, 5760, 0, 2080, 180, 1850, slate);
        mesh_primitives::emit_cyl_z (dl,
                                     0 * mm,
                                     4950 * mm,
                                     800 * mm,
                                     900 * mm,
                                     610 * mm,
                                     610 * mm,
                                     32,
                                     slate,
                                     cream);
        box (0, 4920, 920, 70, 480, 50, slate);
        box (145, 4920, 920, 350, 70, 50, slate);
        box (0, 1040, -3720, 4800, 1930, 140, slate);
        box (0, 3090, 4260, 3620, 900, 120, slate);
        box (5260, 0, 6120, 88, 2490, 88, slate);
        box (5260, 1820, 6120, 960, 760, 120, gold);
        box (5260, 2010, 6200, 760, 360, 80, slate);
        for (int x : { 5020, 5260, 5500 })
          box (x, 2160, 6260, 180, 160, 50, glass);
        dl.lit (false);
        auto sign = [&] (
                      int x, int y, int z, std::initializer_list<int> glyphs) {
          for (int bits : glyphs) {
            for (int i = 0; i < 15; i++)
              if (bits & (1 << (14 - i)))
                box (x + i % 3 * 132, y - i / 3 * 132, z, 136, 136, 36, cream);
            x += 528;
          }
        };
        sign (-1452,
              3720,
              4340,
              { 074717, 074447, 055755, 075557, 075557, 044447 });
        sign (-1188, 2260, -3630, { 026227, 002720, 026227, 007070, 071747 });
        dl.batch_static_materials ();
        return renderer.create_mesh (dl);
      }

      constexpr radians_t tau = 6.2831853f * u::rad;
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      constexpr proportion_t whole = 1.0f * proportion[one];

      // A small deterministic stream, so each place is built the same way
      // on every launch of a world.
      class Random {
      public:
        explicit Random (std::uint32_t seed)
            : m_state (seed * 2654435761u + 0x6d2b79f5u) {
          if (m_state == 0)
            m_state = 1;
        }

        float unit () {
          m_state ^= m_state << 13;
          m_state ^= m_state >> 17;
          m_state ^= m_state << 5;
          return static_cast<float> (m_state & 0xffffffu) / 16777215.0f;
        }
        // Even odds between `low` and `high`, of whatever they measure.
        template <typename Value>
        Value between (Value low, Value high) {
          return low + (high - low) * unit ();
        }
        // A roll to compare with a chance.
        probability_t chance () {
          return unit () * probability[one];
        }
        // A roll that comes up within `share` of the rolls: whether a
        // piece is among the ruined share that has gone.
        bool within (proportion_t share) {
          return unit () * proportion[one] < share;
        }

      private:
        std::uint32_t m_state;
      };

      direction_t level (Vec3 v) {
        v[1] = 0.0f;
        return unit_direction (length2 (v) > 1e-10f ? normalized (v)
                                                    : Vec3 (0, 0, 1));
      }
      direction_t level (const direction_t& way) {
        return level (direction_value (way));
      }
      direction_t level (const displacement_t& way) {
        return level (displacement_value (way));
      }
      direction_t level (const plan_displacement_t& way) {
        return level (lift (plan_value (way)));
      }

      // The level direction at `angle` round from +x toward +z.
      direction_t bearing (radians_t angle) {
        return unit_direction (Vec3 (std::cos (radians_value (angle)),
                                     0.0f,
                                     std::sin (radians_value (angle))));
      }

      using spatial::moved;

      // From `from` to `to`.
      displacement_t offset (const position_t& from, const position_t& to) {
        return displacement (position_value (to) - position_value (from));
      }

      // How far across the map, measured with std::hypot.
      meters_t flat_length (const plan_displacement_t& d) {
        return std::hypot (static_cast<float> (plan_value (d).x ()),
                           static_cast<float> (plan_value (d).z ())) *
               u::m;
      }

      meters_t flat_distance (const position_t& a, const position_t& b) {
        return flat_length (plan (a) - plan (b));
      }

      square_meters_t squared (const plan_displacement_t& d) {
        return x_of (d) * x_of (d) + z_of (d) * z_of (d);
      }

      using spatial::left_of;

      terrain::SurfaceElevation elevation_of (const position_t& at) {
        return terrain::surface_elevation_point (position_value (at)[1] * u::m);
      }

      // `at`, standing at height zero, raised up to `height`.
      position_t lifted (const position_t& at,
                         terrain::SurfaceElevation height) {
        return moved (at, up, terrain::surface_elevation_value (height) * u::m);
      }

      position_t on_ground (const PlaceGround& g, const plan_position_t& at) {
        return terrain::at_elevation (at, g.ground (at));
      }

      // How long ago a place was left, as the road network rolled it.
      age_t abandoned (const terrain::RoadPlace& place) {
        return place.abandoned;
      }

      float years_value (age_t age) {
        return age.numerical_value_in (astronomy::Julian_year);
      }

      // How deep the still water stands over the ground at a point.
      terrain::ElevationChange depth_at (const PlaceGround& g,
                                         const plan_position_t& at) {
        return g.water (at) - g.ground (at);
      }

      speed_t speed_at (const PlaceGround& g, const plan_position_t& at) {
        const terrain::WaterVelocity c = g.current (at);
        return std::hypot (
                 static_cast<float> (c.numerical_value_ref_in (u::m / u::s)[0]),
                 static_cast<float> (
                   c.numerical_value_ref_in (u::m / u::s)[2])) *
               (u::m / u::s);
      }

      // How far the ground rises and falls within `radius` of a point.
      meters_t
      relief (const PlaceGround& g, const position_t& at, meters_t radius) {
        terrain::SurfaceElevation low =
          terrain::surface_elevation_point (1e30f * u::m);
        terrain::SurfaceElevation high =
          terrain::surface_elevation_point (-1e30f * u::m);
        for (int ring = 1; ring <= 2; ++ring)
          for (int i = 0; i < 12; ++i) {
            const position_t p =
              moved (at, bearing (tau * i / 12.0f), radius * ring / 2);
            const terrain::SurfaceElevation h = g.ground (plan (p));
            low = std::min (low, h);
            high = std::max (high, h);
          }
        return quantity_cast<isq::height> (high - low);
      }

      // Dry, well above any water, all the way round to `radius`.
      bool dry_round (const PlaceGround& g,
                      const position_t& at,
                      meters_t radius,
                      meters_t margin) {
        for (int ring = 0; ring <= 2; ++ring)
          for (int i = 0; i < (ring ? 12 : 1); ++i) {
            const position_t p =
              moved (at, bearing (tau * i / 12.0f), radius * ring / 2);
            if (depth_at (g, plan (p)) > -margin)
              return false;
          }
        return true;
      }

      // How far a point lies from the nearest road's line, and that road.
      terrain::RoadSample road_near (const PlaceGround& g,
                                     const position_t& at) {
        if (!g.roads || g.roads->empty ())
          return {};
        return g.roads->nearest (plan (at));
      }

      // How far a road sample lies off its line, either side.
      meters_t off_road (const terrain::RoadSample& road) {
        return std::abs (meters_value (road.across)) * u::m;
      }

      // The road's line across the ground.
      direction_t road_direction (const terrain::RoadSample& road) {
        return unit_direction (lift (plan_value (road.direction), 0.0f));
      }

      // How high a kept sanctuary's fire platform stands.
      constexpr meters_t platform_height = 0.62f * u::m;

      // How much a place's stones have tumbled after so many years left.
      proportion_t ruin_after (age_t left) {
        const float years = years_value (left);
        return (years <= 0.0f
                  ? 0.0f
                  : 0.3f + 0.7f * smoothstep (100.0f, 1400.0f, years)) *
               proportion[one];
      }
    }
  }

  // -- planning ------------------------------------------------------

  namespace {
    namespace places_parts {
      // A jetty run out from the land at `from` along `out` over water
      // whose surface is `water`: its deck stands `freeboard` over it,
      // its root where the ground comes up to the deck, and its head
      // where the water under it is `wanted` deep, within `most` metres.
      std::optional<Jetty> lay_jetty (const PlaceGround& g,
                                      const position_t& from,
                                      const direction_t& out,
                                      terrain::SurfaceElevation water,
                                      meters_t freeboard,
                                      meters_t wanted,
                                      meters_t least,
                                      meters_t most) {
        Jetty jetty;
        jetty.out = out;
        jetty.deck = water + freeboard;
        // Back up onto the land until the ground stands at the deck, and
        // then out again to where it falls under it.
        position_t at = from;
        for (int i = 0; i < 80 && g.ground (plan (at)) < jetty.deck; ++i)
          at -= quantity_cast<isq::position_vector> (along (out, 0.5f * u::m));
        for (int i = 0;
             i < 200 && g.ground (plan (at)) > jetty.deck - 0.1f * u::m;
             ++i)
          at += quantity_cast<isq::position_vector> (along (out, 0.25f * u::m));
        // It must start on the land.
        if (g.ground (plan (at) - plan (along (out, 0.5f * u::m))) <
            jetty.deck - 0.3f * u::m)
          return std::nullopt;
        jetty.root = terrain::at_elevation (plan (at), jetty.deck);
        // Out to deep water, which must stay water all the way.
        // Over the strand to the water's edge, and then over water all the
        // way.
        meters_t length = 0.0f * u::m;
        bool wet = false;
        for (; length <= most; length += 0.5f * u::m) {
          const position_t p = moved (at, out, length);
          const terrain::ElevationChange depth = water - g.ground (plan (p));
          wet = wet || depth > 0.0f * u::m;
          if ((wet && depth < -0.1f * u::m) || (!wet && length > 8.0f * u::m))
            return std::nullopt;
          if (length >= least && depth >= wanted)
            break;
        }
        if (length > most)
          return std::nullopt;
        // Its sides must be water too, for a boat to lie alongside.
        const direction_t side = left_of (out);
        for (const meters_t s : { -2.0f * u::m, 2.0f * u::m }) {
          const position_t p =
            moved (moved (at, out, length - 2.0f * u::m), side, s);
          if (water - g.ground (plan (p)) < 0.5f * wanted)
            return std::nullopt;
        }
        jetty.length = length;
        return jetty;
      }

      // The way out to the deepest water from a point on the shore: the
      // bearing along which it deepens soonest and stays water.
      std::optional<direction_t> seaward (const PlaceGround& g,
                                          const position_t& shore,
                                          terrain::SurfaceElevation water,
                                          bool want_sea) {
        terrain::ElevationChange best = -1e30f * u::m;
        std::optional<direction_t> found;
        for (int i = 0; i < 48; ++i) {
          const direction_t out = bearing (tau * i / 48.0f);
          terrain::ElevationChange score = 0.0f * u::m;
          bool through = true;
          for (const meters_t reach :
               { 8.0f * u::m, 16.0f * u::m, 26.0f * u::m, 40.0f * u::m }) {
            const position_t p = moved (shore, out, reach);
            const terrain::ElevationChange depth = water - g.ground (plan (p));
            if (reach >= 16.0f * u::m && depth < 0.3f * u::m)
              through = false;
            if (want_sea && reach >= 16.0f * u::m && !g.sea (plan (p)))
              through = false;
            score += std::min<terrain::ElevationChange> (depth, 4.0f * u::m);
          }
          if (through && score > best) {
            best = score;
            found = out;
          }
        }
        return found;
      }

      std::optional<Landing> plan_landing (const PlaceGround& g,
                                           const terrain::RoadPlace& place,
                                           std::size_t index,
                                           terrain::SurfaceElevation sea) {
        // The shore within a stone's throw of where the road ends.
        const position_t centre = on_ground (g, place.at);
        std::optional<Landing> best;
        meters_t best_score = 1e30f * u::m;
        // Out to water deep enough for any boat, or on a shallow shore to
        // what the skiff needs.
        for (const auto [wanted, most] :
             { std::pair (2.3f * u::m, 34.0f * u::m),
               std::pair (1.2f * u::m, 45.0f * u::m) }) {
          if (best)
            break;
          for (meters_t r = 0.0f * u::m; r <= 60.0f * u::m; r += 4.0f * u::m)
            for (int k = 0; k < (r > 0.0f * u::m ? 12 : 1); ++k) {
              const position_t shore =
                moved (centre, bearing (tau * k / 12.0f), r);
              // Dry, just above the water.
              const terrain::ElevationChange above =
                g.ground (plan (shore)) - sea;
              if (above < 0.0f * u::m || above > 2.5f * u::m)
                continue;
              const std::optional<direction_t> out =
                seaward (g, shore, sea, true);
              if (!out)
                continue;
              const std::optional<Jetty> jetty = lay_jetty (
                g, shore, *out, sea, 1.0f * u::m, wanted, 12.0f * u::m, most);
              if (!jetty)
                continue;
              const meters_t score = jetty->length + 0.4f * r;
              if (score >= best_score)
                continue;
              best_score = score;
              Landing landing;
              landing.place = index;
              landing.jetty = *jetty;
              best = landing;
            }
        }
        if (!best)
          return std::nullopt;
        Jetty& jetty = best->jetty;
        const age_t left = abandoned (place);
        jetty.decay =
          (years_value (left) > 0.0f
             ? 0.25f + 0.35f * smoothstep (15.0f, 150.0f, years_value (left))
             : 0.0f) *
          proportion[one];
        // The skiff lies alongside near the head, on the deeper side, its
        // bow to the land, tied to the post there.
        const direction_t side = left_of (jetty.out);
        const position_t head =
          moved (jetty.root, jetty.out, jetty.length - 3.2f * u::m);
        const auto deep = [&] (const direction_t& way) {
          const position_t p = moved (head, way, 2.0f * u::m);
          return sea - g.ground (plan (p));
        };
        const direction_t deeper = deep (side) >= deep (-side) ? side : -side;
        best->berth =
          terrain::at_elevation (
            plan (moved (head, deeper, jetty.half_width + 0.85f * u::m)), sea)
            .point_for (terrain::torus_origin, g.period);
        best->berth_forward = -jetty.out;
        best->bollard =
          moved (moved (jetty.root, jetty.out, jetty.length - 0.9f * u::m),
                 deeper,
                 jetty.half_width - 0.12f * u::m)
            .point_for (terrain::torus_origin, g.period);
        return best;
      }

      void seat_platform (Sanctuary& s, const PlaceGround& g) {
        s.centre = on_ground (g, plan (s.centre));
        auto under = elevation_of (s.centre);
        for (int k = 0; k < 12; ++k) {
          const auto p =
            moved (s.centre, bearing (tau * k / 12), s.platform_radius);
          under = std::max (under, g.ground (plan (p)));
        }
        s.hearth = terrain::at_elevation (
          plan (s.centre),
          under + meters_t (platform_height * (whole - 0.5f * s.ruin)));
      }

      // The enclosure stands on the top, or the shoulder the planner
      // chose; its gap opens on the footpath coming up.
      Sanctuary plan_sanctuary (const PlaceGround& g,
                                const terrain::RoadPlace& place,
                                std::size_t index,
                                Random& random) {
        Sanctuary s;
        s.place = index;
        s.gate = unit_direction (Vec3 (1, 0, 0));
        // The highest ground near the planned site.
        position_t top = on_ground (g, place.at);
        for (meters_t r = 1.0f * u::m; r <= 10.0f * u::m; r += 1.0f * u::m)
          for (int k = 0; k < 16; ++k) {
            const position_t p =
              moved (on_ground (g, place.at), bearing (tau * k / 16), r);
            const position_t at = on_ground (g, plan (p));
            if (elevation_of (at) > elevation_of (top))
              top = at;
          }
        s.centre = top;
        s.wall_radius = random.between (6.6f * u::m, 8.2f * u::m);
        s.platform_radius = random.between (1.35f * u::m, 1.6f * u::m);
        // The footpath's last stretch: where a ring round the wall meets
        // the path, else the gentlest way down.
        meters_t nearest = 1e30f * u::m;
        terrain::ElevationChange gentlest = 1e30f * u::m;
        direction_t gentle = unit_direction (Vec3 (1, 0, 0));
        for (int k = 0; k < 48; ++k) {
          const direction_t way = bearing (tau * k / 48.0f);
          const position_t p = moved (top, way, s.wall_radius + 5.0f * u::m);
          const terrain::ElevationChange fall =
            elevation_of (top) - g.ground (plan (p));
          if (fall < gentlest) {
            gentlest = fall;
            gentle = way;
          }
          const terrain::RoadSample road = road_near (g, p);
          if (road.found && road.kind == terrain::Road::Kind::Footpath &&
              off_road (road) < nearest) {
            nearest = off_road (road);
            s.gate = way;
          }
        }
        if (nearest > 6.0f * u::m)
          s.gate = gentle;
        const age_t left = abandoned (place);
        s.kept = years_value (left) <= 0.0f;
        s.ruin = ruin_after (left);
        seat_platform (s, g);
        return s;
      }

      // A building's site: level, dry, open of the road, within `low` to
      // `high` of `near`, the levellest such nearest the middle.
      std::optional<position_t>
      building_site (const PlaceGround& g,
                     const position_t& near,
                     meters_t low,
                     meters_t high,
                     meters_t room,
                     meters_t flat,
                     const std::vector<position_t>& taken) {
        std::optional<position_t> best;
        meters_t best_score = 1e30f * u::m;
        for (meters_t r = low; r <= high; r += 2.0f * u::m) {
          const int around = std::max (
            8,
            static_cast<int> (radians_value (tau) * meters_value (r) / 3.0f));
          for (int k = 0; k < around; ++k) {
            const position_t at =
              on_ground (g, plan (moved (near, bearing (tau * k / around), r)));
            const meters_t rough = relief (g, at, room);
            if (rough > flat ||
                !dry_round (g, at, room + 6.0f * u::m, 1.0f * u::m))
              continue;
            const terrain::RoadSample road = road_near (g, at);
            if (road.found && off_road (road) < room + 4.0f * u::m)
              continue;
            bool clear = true;
            for (const position_t& other : taken)
              clear = clear && flat_distance (other, at) > room + 7.0f * u::m;
            if (!clear)
              continue;
            const meters_t score = rough * 30.0f + (r - low) * 0.5f;
            if (score < best_score) {
              best_score = score;
              best = at;
            }
          }
        }
        return best;
      }

      // Raises a house or a barn until its floor stands clear of the
      // highest ground under its footprint, its plinth or footing reaching
      // down to the rest.
      position_t raised (const PlaceGround& g,
                         position_t at,
                         const direction_t& forward,
                         Building::Kind kind) {
        const bool barn = kind == Building::Kind::barn;
        const plan_extent_t half = footing_half_size (kind);
        const meters_t hx = x_of (half), hz = z_of (half);
        // How far under the floor the highest ground may come.
        const meters_t under = barn ? 0.27f * u::m : 0.5f * u::m;
        const direction_t f = level (forward), l = left_of (f);
        terrain::SurfaceElevation high = elevation_of (at);
        for (int i = -2; i <= 2; ++i)
          for (int j = -2; j <= 2; ++j) {
            const position_t p =
              moved (moved (at, l, hx * i / 2.0f), f, hz * j / 2.0f);
            high = std::max (high, g.ground (plan (p)));
          }
        position_value (at)[1] = terrain::surface_elevation_value (
          std::max (elevation_of (at), high - under));
        return at;
      }

      // The mill stands on the bank of the stream leaving the lake, its
      // wheel over the water a little below the outlet; the house and
      // the barn on level ground near by, facing the road.
      std::optional<Farm> plan_farm (const PlaceGround& g,
                                     const terrain::RoadPlace& place,
                                     std::size_t index,
                                     std::vector<Jetty>& stages) {
        const position_t outlet = on_ground (g, place.at);
        // The stream: running water near the outlet, and the way it
        // runs.
        terrain::WaterVelocity flow =
          Vec3 (0, 0, 0) * terrain::water_velocity[u::m / u::s];
        position_t stream = outlet;
        speed_t fastest = 0.0f * (u::m / u::s);
        for (meters_t r = 4.0f * u::m; r <= 50.0f * u::m; r += 2.0f * u::m)
          for (int k = 0; k < 24; ++k) {
            const position_t p = moved (outlet, bearing (tau * k / 24.0f), r);
            if (depth_at (g, plan (p)) < 0.15f * u::m)
              continue;
            const speed_t speed = speed_at (g, plan (p));
            if (speed > 0.2f * (u::m / u::s))
              flow += g.current (plan (p)) *
                      (1.0f / (1.0f + 0.1f * meters_value (r)));
            if (speed > fastest && r > 8.0f * u::m) {
              fastest = speed;
              stream = p;
            }
          }
        Farm farm;
        farm.place = index;
        const age_t left = abandoned (place);
        farm.kept = years_value (left) <= 0.0f;
        farm.ruined = years_value (left) > 45.0f;
        std::vector<position_t> taken;
        if (fastest > 0.2f * (u::m / u::s)) {
          const direction_t down =
            level (flow.numerical_value_ref_in (u::m / u::s));
          // Down the stream a little way, out to its bank on whichever
          // side is drier and levellest.
          for (meters_t d = 10.0f * u::m; d <= 40.0f * u::m && taken.empty ();
               d += 3.0f * u::m) {
            const position_t water = moved (outlet, down, d);
            if (depth_at (g, plan (water)) < 0.1f * u::m ||
                speed_at (g, plan (water)) < 0.15f * (u::m / u::s))
              continue;
            for (const direction_t& across :
                 { left_of (down), -left_of (down) }) {
              meters_t bank = 0.0f * u::m;
              while (bank < 12.0f * u::m &&
                     depth_at (g, plan (moved (water, across, bank))) >
                       -0.25f * u::m)
                bank += 0.5f * u::m;
              if (bank >= 12.0f * u::m)
                continue;
              // The wheel stands in the water's edge; the house's middle
              // 3.2 m back from it.
              const position_t at =
                on_ground (g, plan (moved (water, across, bank + 3.0f * u::m)));
              if (relief (g, at, 3.0f * u::m) > 1.6f * u::m)
                continue;
              const terrain::RoadSample road = road_near (g, at);
              if (road.found && off_road (road) < 5.0f * u::m)
                continue;
              // The wheel is on the model's -x: turned so that it faces
              // the stream.
              farm.buildings.push_back (
                { Building::Kind::mill,
                  at,
                  level (
                    cross (direction_value (up), -direction_value (across))) });
              taken.push_back (at);
              break;
            }
          }
        }
        // The house and the barn, facing the nearest road.
        const auto facing_road = [&] (const position_t& at) {
          const terrain::RoadSample road = road_near (g, at);
          if (!road.found)
            return level (offset (at, outlet));
          const direction_t dir = road_direction (road);
          // Toward the line: against the side it lies on.
          return level (road.across > 0.0f * u::m ? -left_of (dir)
                                                  : left_of (dir));
        };
        if (const std::optional<position_t> house = building_site (g,
                                                                   outlet,
                                                                   20.0f * u::m,
                                                                   70.0f * u::m,
                                                                   5.0f * u::m,
                                                                   0.9f * u::m,
                                                                   taken)) {
          const direction_t facing = facing_road (*house);
          farm.buildings.push_back (
            { Building::Kind::house,
              raised (g, *house, facing, Building::Kind::house),
              facing });
          taken.push_back (*house);
          if (const std::optional<position_t> barn =
                building_site (g,
                               *house,
                               16.0f * u::m,
                               32.0f * u::m,
                               7.0f * u::m,
                               0.9f * u::m,
                               taken)) {
            // The barn's doors to the house across the yard.
            const direction_t to_house = level (offset (*barn, *house));
            farm.buildings.push_back (
              { Building::Kind::barn,
                raised (g, *barn, to_house, Building::Kind::barn),
                to_house });
          }
        }
        if (farm.buildings.empty ())
          return std::nullopt;

        // A landing stage on the lake, clear of the outlet's pull, to fish
        // from.
        const terrain::SurfaceElevation lake = [&] {
          for (meters_t r = 6.0f * u::m; r <= 30.0f * u::m; r += 2.0f * u::m)
            for (int k = 0; k < 24; ++k) {
              const position_t p = moved (outlet, bearing (tau * k / 24.0f), r);
              if (depth_at (g, plan (p)) > 0.6f * u::m &&
                  speed_at (g, plan (p)) < 0.05f * (u::m / u::s))
                return g.water (plan (p));
            }
          return g.water (plan (outlet));
        }();
        std::optional<Jetty> stage;
        meters_t best = 1e30f * u::m;
        for (meters_t r = 14.0f * u::m; r <= 70.0f * u::m && !stage;
             r += 4.0f * u::m)
          for (int k = 0; k < 24; ++k) {
            const position_t shore =
              moved (outlet, bearing (tau * k / 24.0f), r);
            const terrain::ElevationChange d = depth_at (g, plan (shore));
            if (d > 0.1f * u::m || d < -0.8f * u::m)
              continue;
            const std::optional<direction_t> out =
              seaward (g, shore, lake, false);
            if (!out)
              continue;
            const position_t tip = moved (shore, *out, 10.0f * u::m);
            if (speed_at (g, plan (tip)) > 0.06f * (u::m / u::s) ||
                abs (g.water (plan (tip)) - lake) > 0.15f * u::m)
              continue;
            std::optional<Jetty> laid = lay_jetty (g,
                                                   shore,
                                                   *out,
                                                   lake,
                                                   0.45f * u::m,
                                                   1.0f * u::m,
                                                   4.0f * u::m,
                                                   11.0f * u::m);
            if (!laid)
              continue;
            bool clear = true;
            for (const position_t& other : taken)
              clear = clear && flat_distance (other, laid->root) > 9.0f * u::m;
            if (clear && laid->length < best) {
              best = laid->length;
              laid->half_width = 0.75f * u::m;
              laid->decay = (farm.ruined ? 0.35f : 0.0f) * proportion[one];
              stage = laid;
            }
          }
        if (stage)
          stages.push_back (*stage);
        return farm;
      }

      // Farmsteads along the roads still in use: of stations every 80 m
      // along them, the levellest, driest, most open ground a little off
      // the road on either side, taken best first while it keeps well
      // apart from every other place -- and one, first of all, a short
      // walk from the trailhead.
      void plan_homesteads (PlacesPlan& plan,
                            const terrain::RoadNetwork& network,
                            const PlaceGround& g,
                            const terrain::RouteGraph* routes) {
        std::vector<position_t> others;
        std::optional<position_t> trailhead;
        for (const terrain::RoadPlace& place : network.places) {
          others.push_back (on_ground (g, place.at));
          if (place.kind == terrain::RoadPlace::Kind::Trailhead)
            trailhead = others.back ();
        }
        if (routes) {
          for (const terrain::RoutePlace& place : routes->places) {
            using K = terrain::PlaceKind;
            if (place.kind == K::Village || place.kind == K::Crossroads ||
                place.kind == K::Harbor || place.kind == K::Beach ||
                place.kind == K::Campsite || place.kind == K::Waterfall)
              others.push_back (on_ground (g, place.at));
          }
        }
        for (const Farm& farm : plan.farms)
          for (const Building& b : farm.buildings)
            others.push_back (b.at);
        const meters_t period_x = plan_value (g.period).x () * u::m;
        const meters_t period_z = plan_value (g.period).z () * u::m;
        const auto wrap = [&] (meters_t v, meters_t period) {
          return period > 0.0f * u::m
                   ? v - period *
                           std::floor (meters_value (v) / meters_value (period))
                   : v;
        };
        const auto apart = [&] (const position_t& a, const position_t& b) {
          return flat_length (terrain::minimum_image (
            moppe::plan (a) - moppe::plan (b), g.period));
        };
        struct Candidate {
          position_t at;
          meters_t score;
        };
        struct Spot {
          plan_position_t near;
          meters_t penalty;
        };
        std::vector<Spot> spots;
        // Not up on the fells: below most of the way from the sea to the
        // highest sanctuary.
        terrain::SurfaceElevation ceiling =
          terrain::surface_elevation_point (1e30f * u::m);
        terrain::SurfaceElevation summit =
          terrain::surface_elevation_point (-1e30f * u::m);
        for (const terrain::RoadPlace& place : network.places)
          if (place.kind == terrain::RoadPlace::Kind::Sanctuary)
            summit = std::max (summit, place.height);
        if (summit > g.sea_level)
          ceiling = g.sea_level + 0.72f * (summit - g.sea_level);
        const auto consider =
          [&] (const Spot& spot) -> std::optional<Candidate> {
          const auto& [near, penalty] = spot;
          const position_t at =
            on_ground (g,
                       plan_position (wrap (x_of (near), period_x),
                                      wrap (z_of (near), period_z)));
          if (elevation_of (at) > ceiling ||
              depth_at (g, moppe::plan (at)) > -1.0f * u::m)
            return {};
          const meters_t rough = relief (g, at, 9.0f * u::m);
          if (rough > 1.8f * u::m)
            return {};
          const map::ForestCover trees = g.forest
                                           ? g.forest (moppe::plan (at))
                                           : 0.0f * map::forest_cover[one];
          return Candidate { at,
                             rough + meters_t (1.5f * trees * u::m) + penalty };
        };
        // Beside the cart roads, old and new, and the footpaths in use.
        for (const terrain::Road& road : network.roads) {
          if ((road.kind != terrain::Road::Kind::Road &&
               years_value (road.abandoned) > 0.0f) ||
              road.points.size () < 2)
            continue;
          const meters_t penalty =
            (road.kind == terrain::Road::Kind::Road ? 0.0f * u::m
                                                    : 0.4f * u::m) +
            (years_value (road.abandoned) > 0.0f ? 0.5f * u::m : 0.0f * u::m);
          meters_t run = 30.0f * u::m;
          for (std::size_t i = 1; i < road.points.size (); ++i) {
            const plan_position_t a = road.points[i - 1];
            const plan_position_t b = road.points[i];
            const meters_t step = flat_length (a - b);
            run += step;
            if (run < 60.0f * u::m || step < 1e-3f * u::m)
              continue;
            run = 0.0f * u::m;
            const direction_t across = left_of (level (b - a));
            for (const meters_t off :
                 { -50.0f * u::m, -28.0f * u::m, 28.0f * u::m, 50.0f * u::m })
              spots.push_back (
                { moppe::plan (moved (at_height (b, 0.0f * u::m), across, off)),
                  penalty });
          }
        }
        // When RouteGraph already populates named Villages, Crossroads, and
        // Harbors, skip the disjoint roadless grid sweep and limit legacy
        // homesteads to a few quiet roadside farms (plus the trailhead
        // neighbor).
        const bool route_governed = routes && !routes->places.empty ();
        if (!route_governed && period_x > 0.0f * u::m && period_z > 0.0f * u::m)
          for (meters_t z = 80.0f * u::m; z < period_z; z += 160.0f * u::m)
            for (meters_t x = 80.0f * u::m; x < period_x; x += 160.0f * u::m)
              spots.push_back ({ plan_position (x, z), 1.0f * u::m });
        std::vector<std::optional<Candidate>> considered (spots.size ());
        parallel_chunks (
          spots.size (), 128, [&] (std::size_t begin, std::size_t end) {
            for (auto i = begin; i < end; ++i)
              considered[i] = consider (spots[i]);
          });
        std::vector<Candidate> candidates;
        for (const auto& candidate : considered)
          if (candidate)
            candidates.push_back (*candidate);
        std::ranges::sort (candidates, {}, &Candidate::score);
        // The one by the trailhead goes first.
        if (trailhead)
          std::ranges::stable_partition (candidates, [&] (const Candidate& c) {
            const meters_t d = apart (c.at, *trailhead);
            return d > 160.0f * u::m && d < 480.0f * u::m;
          });
        const square_meters_t area = std::max (period_x, 1000.0f * u::m) *
                                     std::max (period_z, 1000.0f * u::m);
        const std::size_t most =
          route_governed
            ? 4u
            : std::clamp<std::size_t> (
                static_cast<std::size_t> (
                  (area / (1.8e6f * u::m2)).numerical_value_in (one)),
                2,
                24);
        const meters_t min_sep = route_governed ? 480.0f * u::m : 380.0f * u::m;
        std::size_t made = 0;
        for (const Candidate& c : candidates) {
          if (made >= most)
            break;
          bool clear = true;
          for (const position_t& other : others)
            clear = clear && apart (other, c.at) > min_sep;
          if (trailhead)
            clear = clear && apart (c.at, *trailhead) > 160.0f * u::m;
          if (!clear)
            continue;
          const std::vector<position_t> none;
          const std::optional<position_t> house = building_site (
            g, c.at, 0.0f * u::m, 14.0f * u::m, 5.0f * u::m, 0.8f * u::m, none);
          if (!house)
            continue;
          const std::optional<position_t> barn = building_site (g,
                                                                *house,
                                                                17.0f * u::m,
                                                                30.0f * u::m,
                                                                7.0f * u::m,
                                                                0.8f * u::m,
                                                                { *house });
          if (!barn)
            continue;
          Farm farm;
          farm.homestead = true;
          farm.place = network.places.size ();
          const terrain::RoadSample road = road_near (g, *house);
          direction_t facing = level (offset (*house, c.at));
          if (road.found)
            facing = level (road.across > 0.0f * u::m
                              ? -left_of (road_direction (road))
                              : left_of (road_direction (road)));
          farm.buildings.push_back (
            { Building::Kind::house,
              raised (g, *house, facing, Building::Kind::house),
              facing });
          const direction_t to_house = level (offset (*barn, *house));
          farm.buildings.push_back (
            { Building::Kind::barn,
              raised (g, *barn, to_house, Building::Kind::barn),
              to_house });
          plan.farms.push_back (std::move (farm));
          others.push_back (*house);
          ++made;
        }
      }

      // Kept clear of trees and loose rock: round each building, the
      // sanctuary's enclosure, and the jetty's root.
      void clear_round (PlacesPlan& plan) {
        if (plan.landing)
          plan.clearings.push_back ({ plan.landing->jetty.root, 7.0f * u::m });
        for (const Sanctuary& s : plan.sanctuaries)
          plan.clearings.push_back ({ s.centre, s.wall_radius + 2.5f * u::m });
        for (const Farm& farm : plan.farms)
          for (const Building& b : farm.buildings)
            plan.clearings.push_back (
              { b.at,
                b.kind == Building::Kind::mill    ? 7.5f * u::m
                : b.kind == Building::Kind::house ? 9.5f * u::m
                                                  : 11.5f * u::m });
        for (const Jetty& stage : plan.stages)
          plan.clearings.push_back ({ stage.root, 4.0f * u::m });
      }
    }
  }

  void fit_sanctuaries (PlacesPlan& places, const PlaceGround& ground) {
    for (auto& sanctuary : places.sanctuaries)
      places_parts::seat_platform (sanctuary, ground);
  }

  PlacesPlan plan_places (const terrain::RoadNetwork& network,
                          const PlaceGround& ground,
                          std::uint32_t seed,
                          const terrain::RouteGraph* routes) {
    using namespace places_parts;
    PlacesPlan plan;
    plan.period = ground.period;
    const terrain::SurfaceElevation sea = ground.sea_level;
    std::vector<std::size_t> sanctuary_of (network.places.size (),
                                           network.places.size ());
    using Kind = terrain::RoadPlace::Kind;
    // Each farm and enclosure searches only the ground round its own place.
    struct Site {
      std::optional<Farm> farm;
      std::vector<Jetty> stages;
      std::optional<Sanctuary> sanctuary;
    };
    std::vector<Site> sites (network.places.size ());
    parallel_chunks (
      sites.size (), 1, [&] (std::size_t begin, std::size_t end) {
        for (auto i = begin; i < end; ++i) {
          const auto& place = network.places[i];
          Random random (seed ^ static_cast<std::uint32_t> (i * 0x9e3779b9u));
          if (place.kind == Kind::LakeOutlet)
            sites[i].farm = plan_farm (ground, place, i, sites[i].stages);
          else if (place.kind == Kind::Sanctuary)
            sites[i].sanctuary = plan_sanctuary (ground, place, i, random);
        }
      });
    for (std::size_t i = 0; i < network.places.size (); ++i) {
      const terrain::RoadPlace& place = network.places[i];
      auto& site = sites[i];
      switch (place.kind) {
      case Kind::Trailhead:
        break;
      case Kind::Landing:
        if (!plan.landing)
          plan.landing = plan_landing (ground, place, i, sea);
        break;
      case Kind::LakeOutlet:
        if (site.farm)
          plan.farms.push_back (std::move (*site.farm));
        plan.stages.insert (
          plan.stages.end (), site.stages.begin (), site.stages.end ());
        break;
      case Kind::Sanctuary:
        sanctuary_of[i] = plan.sanctuaries.size ();
        plan.sanctuaries.push_back (std::move (*site.sanctuary));
        break;
      }
      std::cerr << "moppe: places: " << place_kind (place.kind).what << " at "
                << plan_value (place.at).x () << ' '
                << plan_value (place.at).z () << ", "
                << terrain::surface_elevation_value (place.height)
                << " m, founded " << years_value (place.founded)
                << " years ago";
      if (years_value (place.abandoned) > 0.0f)
        std::cerr << ", left " << years_value (place.abandoned) << " years ago";
      std::cerr << '\n';
    }
    for (const auto& [a, b] : network.sightlines) {
      if (a >= sanctuary_of.size () || b >= sanctuary_of.size () ||
          sanctuary_of[a] >= plan.sanctuaries.size () ||
          sanctuary_of[b] >= plan.sanctuaries.size ())
        continue;
      plan.sanctuaries[sanctuary_of[a]].seen_from.push_back (sanctuary_of[b]);
      plan.sanctuaries[sanctuary_of[b]].seen_from.push_back (sanctuary_of[a]);
    }
    if (plan.landing) {
      const Jetty& j = plan.landing->jetty;
      std::cerr << "moppe: places: the jetty runs " << meters_value (j.length)
                << " m out from " << position_value (j.root)[0] << ' '
                << position_value (j.root)[1] << ' '
                << position_value (j.root)[2] << " toward "
                << direction_value (j.out)[0] << ' '
                << direction_value (j.out)[2] << '\n';
    }
    for (const Sanctuary& s : plan.sanctuaries)
      std::cerr << "moppe: places: an enclosure at "
                << position_value (s.centre)[0] << ' '
                << position_value (s.centre)[1] << ' '
                << position_value (s.centre)[2] << ", its gate toward "
                << direction_value (s.gate)[0] << ' '
                << direction_value (s.gate)[2] << ", "
                << (s.kept ? "kept" : "ruined") << '\n';
    for (const Farm& farm : plan.farms)
      for (const Building& b : farm.buildings)
        std::cerr << "moppe: places: a "
                  << (b.kind == Building::Kind::mill    ? "mill"
                      : b.kind == Building::Kind::house ? "house"
                                                        : "barn")
                  << " at " << position_value (b.at)[0] << ' '
                  << position_value (b.at)[1] << ' ' << position_value (b.at)[2]
                  << '\n';
    plan_homesteads (plan, network, ground, routes);
    for (const Farm& farm : plan.farms)
      if (farm.homestead && farm.buildings.size () >= 2)
        std::cerr << "moppe: places: a farmstead at "
                  << position_value (farm.buildings[0].at)[0] << ' '
                  << position_value (farm.buildings[0].at)[1] << ' '
                  << position_value (farm.buildings[0].at)[2]
                  << ", its barn at "
                  << position_value (farm.buildings[1].at)[0] << ' '
                  << position_value (farm.buildings[1].at)[2] << '\n';
    clear_round (plan);
    std::cerr << "moppe: places: " << (plan.landing ? "a jetty, " : "")
              << plan.sanctuaries.size () << " sanctuaries, "
              << network.sightlines.size () << " sightlines, "
              << plan.farms.size () << " farms, " << plan.stages.size ()
              << " landing stages" << std::endl;
    return plan;
  }

  std::size_t PlacesPlan::track_cell (const position_t& at) const {
    const auto cell = [] (meters_t x, meters_t span) {
      return static_cast<std::size_t> (
        terrain::wrap_coordinate (x, span).numerical_value_in (u::m) / 4);
    };
    const auto width =
      static_cast<std::size_t> (x_of (period).numerical_value_in (u::m) / 4) +
      1;
    return cell (z_of (at), z_of (period)) * width +
           cell (x_of (at), x_of (period));
  }

  namespace {
    constexpr int place_bands = 128;
    constexpr meters_t floor_reach = 8.0f * u::m;
    int place_row (meters_t z, meters_t period) {
      return static_cast<int> (
               std::floor ((terrain::wrap_coordinate (z, period) / period)
                             .numerical_value_in (one) *
                           place_bands)) %
             place_bands;
    }
  }

  void PlacesPlan::index_footprints () {
    clearing_rows.clear ();
    farm_rows.clear ();
    const meters_t depth = z_of (period);
    if (depth <= 0.0f * u::m)
      return;
    clearing_rows.resize (place_bands);
    farm_rows.resize (place_bands);
    indexed_clearings = clearings.size ();
    indexed_farms = farms.size ();
    const auto add = [depth] (auto& rows,
                              std::size_t i,
                              const position_t& centre,
                              meters_t radius) {
      const int row = place_row (z_of (centre), depth);
      const int span = std::min (
        place_bands / 2,
        1 + static_cast<int> ((radius / depth).numerical_value_in (one) *
                              place_bands));
      for (int d = -span; d <= std::min (span, place_bands / 2 - 1); ++d) {
        auto& band = rows[terrain::wrap_index (row + d, place_bands)];
        // A farm can have several buildings in one band.
        if (band.empty () || band.back () != i)
          band.push_back (i);
      }
    };
    for (std::size_t i = 0; i < clearings.size (); ++i)
      add (clearing_rows, i, clearings[i].centre, clearings[i].radius);
    for (std::size_t i = 0; i < farms.size (); ++i)
      for (const Building& b : farms[i].buildings)
        add (farm_rows, i, b.at, floor_reach);
  }

  bool cleared (const PlacesPlan& plan, const position_t& at) {
    using namespace places_parts;
    if (!plan.track.empty () && plan.track[plan.track_cell (at)])
      return true;
    const auto inside = [&] (const PlacesPlan::Clearing& c) {
      const plan_displacement_t d = terrain::minimum_image (
        moppe::plan (at) - moppe::plan (c.centre), plan.period);
      return squared (d) < c.radius * c.radius;
    };
    if (plan.clearing_rows.empty () ||
        plan.indexed_clearings != plan.clearings.size ())
      return std::ranges::any_of (plan.clearings, inside);
    const int row = place_row (z_of (at), z_of (plan.period));
    for (const auto i : plan.clearing_rows[row])
      if (inside (plan.clearings[i]))
        return true;
    return false;
  }

  void place_camps (
    PlacesPlan& plan,
    const terrain::RoadNetwork& network,
    const PlaceGround& ground,
    const std::function<std::optional<position_t> (const position_t&)>&
      hammock_near) {
    using namespace places_parts;
    plan.hearths.clear ();
    for (const terrain::RoadPlace& place : network.places) {
      if (place.kind == terrain::RoadPlace::Kind::Trailhead)
        continue;
      const position_t at = on_ground (ground, place.at);
      const std::optional<position_t> middle = hammock_near (at);
      if (!middle)
        continue;
      // The ring a few steps off the hammock, on level dry ground.
      for (int k = 0; k < 12; ++k) {
        const position_t p = on_ground (
          ground,
          moppe::plan (moved (*middle, bearing (tau * k / 12), 3.0f * u::m)));
        if (relief (ground, p, 0.7f * u::m) > 0.3f * u::m ||
            !dry_round (ground, p, 1.0f * u::m, 0.4f * u::m))
          continue;
        const terrain::RoadSample road = road_near (ground, p);
        if (road.found && off_road (road) < 4.0f * u::m)
          continue;
        plan.hearths.push_back (p);
        std::cerr << "moppe: places: a camp at " << position_value (p)[0] << ' '
                  << position_value (p)[2] << ", "
                  << std::hypot (
                       position_value (p)[0] - plan_value (place.at).x (),
                       position_value (p)[2] - plan_value (place.at).z ())
                  << " m from the place" << std::endl;
        break;
      }
    }
  }

  std::optional<std::size_t> sanctuary_at_hand (const PlacesPlan& plan,
                                                const position_t& feet) {
    using namespace places_parts;
    for (std::size_t i = 0; i < plan.sanctuaries.size (); ++i) {
      const Sanctuary& s = plan.sanctuaries[i];
      const plan_displacement_t d = terrain::minimum_image (
        moppe::plan (feet) - moppe::plan (s.hearth), plan.period);
      const meters_t reach = s.platform_radius + 1.6f * u::m;
      if (squared (d) < reach * reach)
        return i;
    }
    return std::nullopt;
  }

  std::optional<position_t> hearth_at_hand (const PlacesPlan& plan,
                                            const position_t& feet) {
    using namespace places_parts;
    for (const position_t& hearth : plan.hearths) {
      const plan_displacement_t d = terrain::minimum_image (
        moppe::plan (feet) - moppe::plan (hearth), plan.period);
      if (squared (d) < (2.2f * u::m) * (2.2f * u::m))
        return at_height (moppe::plan (feet) - d,
                          position_value (hearth)[1] * u::m);
    }
    return std::nullopt;
  }

  proportion_t beacon_burn (play_time_t lit, play_time_t out, play_time_t now) {
    using namespace places_parts;
    if (lit > out)
      return smoothstep (
               0.0f, 6.0f, seconds_value (seconds_between (now, lit))) *
             proportion[one];
    return (1.0f - smoothstep (
                     0.0f, 2.5f, seconds_value (seconds_between (now, out)))) *
           smoothstep (0.0f, 6.0f, seconds_value (seconds_between (out, lit))) *
           proportion[one];
  }
}

namespace moppe::game {
  plan_extent_t footing_half_size (Building::Kind kind) {
    if (kind == Building::Kind::house)
      return plan_extent (3.7f * u::m, 2.7f * u::m);
    if (kind == Building::Kind::barn)
      return plan_extent (6.1f * u::m, 4.1f * u::m);
    return plan_extent (2.2f * u::m, 2.5f * u::m);
  }

  void add_farm_pads (terrain::SiteEarthworks& works,
                      std::span<const Farm> farms) {
    // The survey determines the plinth height before refinement. Fine
    // relief can otherwise rise right through the boards. Leave room for
    // the neighbouring terrain triangles as well as the ramp at the door.
    // Ruins have no floor, and the millwheel must keep its natural bank.
    for (const Farm& farm : farms) {
      if (farm.ruined)
        continue;
      for (const Building& b : farm.buildings) {
        if (b.kind == Building::Kind::mill)
          continue;
        const direction_t f = places_parts::level (b.forward);
        const plan_extent_t half = footing_half_size (b.kind);
        works.add ({
          .center = plan (b.at),
          .forward = plan_unit_direction (
            Vec2 (direction_value (f)[0], direction_value (f)[2])),
          .half_x = x_of (half) + 2.8f * u::m,
          .half_z = z_of (half) + 2.8f * u::m,
          .corner_radius = 2.4f * u::m,
          .elevation = places_parts::elevation_of (b.at),
          .min_batter = 5.f * u::m,
          .max_batter = 9.f * u::m,
          .apron_forward = 1.8f * u::m,
          .apron_half_x = 3.2f * u::m,
        });
      }
    }
  }

  Mat4 building_frame (const Building& b) {
    using namespace places_parts;
    const direction_t forward = level (b.forward);
    return Mat4::translation (position_value (b.at)) *
           Mat4::basis (direction_value (left_of (forward)),
                        direction_value (up),
                        direction_value (forward));
  }

  const Building* PlacesPlan::cottage_at (position_t feet) const {
    using namespace places_parts;
    const auto find = [&] (const Farm& farm) -> const Building* {
      if (!farm.ruined)
        for (const auto& b : farm.buildings)
          if (b.kind == Building::Kind::house &&
              squared (terrain::minimum_image (
                moppe::plan (feet) - moppe::plan (b.at), period)) <
                floor_reach * floor_reach)
            return &b;
      return nullptr;
    };
    if (farm_rows.empty () || indexed_farms != farms.size ()) {
      for (const auto& farm : farms)
        if (auto* b = find (farm))
          return b;
    } else {
      for (auto i : farm_rows[place_row (z_of (feet), z_of (period))])
        if (auto* b = find (farms[i]))
          return b;
    }
    return nullptr;
  }

  void PlacesLandscape::light_cottage (const Building& b) {
    const auto frame = building_frame (b);
    m_lit_houses.push_back (
      { b.at, frame, static_cast<std::uint32_t> (m_lit_houses.size ()) });
    for (const auto& lamp : { farm_model::house_lamp,
                              farm_model::house_second_lamp,
                              farm_model::house_pendant })
      m_pendants.push_back (position (frame.transform_point (lamp)));
  }

  namespace building_solids {
    // Emits one axis-aligned solid box in `frame`'s local space into `out`.
    void add_local_box (const Mat4& frame,
                        meters_t x0,
                        meters_t y0,
                        meters_t z0,
                        meters_t x1,
                        meters_t y1,
                        meters_t z1,
                        bool walkable_floor,
                        std::vector<mov::SolidBox>& out) {
      const meters_t hx = 0.5f * abs (x1 - x0);
      const meters_t hy = 0.5f * abs (y1 - y0);
      const meters_t hz = 0.5f * abs (z1 - z0);
      if (hx <= 1e-3f * u::m || hy <= 1e-3f * u::m || hz <= 1e-3f * u::m)
        return;
      const displacement_t mid =
        displacement (0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1));
      const direction_t ax =
        unit_direction (normalized (frame.transform_vector (Vec3 (1, 0, 0))));
      const direction_t ay =
        unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
      const direction_t az =
        unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
      out.push_back ({
        .center = position (frame.transform_point (displacement_value (mid))),
        .x_axis = ax,
        .y_axis = ay,
        .z_axis = az,
        .half_extents = spatial_extent_in_metres (
          Vec3 (meters_value (hx), meters_value (hy), meters_value (hz))),
        .walkable_floor = walkable_floor,
      });
    }

    void add_pitched_roof_boxes (const Mat4& frame,
                                 meters_t x_lo,
                                 meters_t x_hi,
                                 meters_t z_lo,
                                 meters_t z_hi,
                                 meters_t eave,
                                 meters_t ridge,
                                 bool ridge_along_z,
                                 meters_t thickness,
                                 std::vector<mov::SolidBox>& out) {
      const auto hx = (x_hi - x_lo) / 2, hz = (z_hi - z_lo) / 2;
      const auto run = ridge_along_z ? hx : hz;
      const auto rise = ridge - eave;
      const auto pitch =
        std::atan2 (meters_value (rise), meters_value (run)) * u::rad;
      // Extend each slab a little past the ridge to seal their join.
      const auto span = hypot (run, rise) / 2 + .08f * u::m;
      const auto x = ridge_along_z ? span : hx;
      const auto z = ridge_along_z ? hz : span;
      for (int side : { -1, 1 }) {
        const auto mid = displacement (
          x_lo + hx + (ridge_along_z ? side * run / 2 : 0.f * u::m),
          (ridge + eave) / 2,
          z_lo + hz + (ridge_along_z ? 0.f * u::m : side * run / 2));
        const auto slope =
          frame * Mat4::translation (displacement_value (mid)) *
          (ridge_along_z ? Mat4::rotation (-side * pitch, Vec3 (0, 0, 1))
                         : Mat4::rotation (side * pitch, Vec3 (1, 0, 0)));
        add_local_box (slope, -x, 0.f * u::m, -z, x, thickness, z, false, out);
      }
    }

    // Both farm.py buildings have a centred floor and a single opening
    // in the +Z wall. The lintel closes only the space above the door.
    static void shell (const Mat4& frame,
                       std::vector<mov::SolidBox>& boxes,
                       meters_t x,
                       meters_t z,
                       meters_t wall,
                       meters_t floor,
                       meters_t top,
                       meters_t left,
                       meters_t right,
                       meters_t head) {
      add_local_box (frame, -x, floor, -z, x, top, -z + wall, false, boxes);
      for (int s : { -1, 1 })
        add_local_box (
          frame, s * x, floor, -z, s * (x - wall), top, z, false, boxes);
      add_local_box (frame, -x, floor, z - wall, left, top, z, false, boxes);
      add_local_box (frame, right, floor, z - wall, x, top, z, false, boxes);
      add_local_box (frame, left, head, z - wall, right, top, z, false, boxes);
    }

    constexpr meters_t house_floor = .64f * u::m;
    constexpr meters_t ramp_half = barn_door_half + .25f * u::m;
    constexpr meters_t ramp_sill = .04f * u::m;
    constexpr meters_t ramp_foot = -.12f * u::m;
    constexpr meters_t door_x = -.9f * u::m;
    struct Tread {
      meters_t front, half_width, top;
    };
    constexpr std::array<Tread, 3> steps {
      { { 2.65f * u::m, .5f * u::m, house_floor },
        { 3.25f * u::m, .6f * u::m, .42f * u::m },
        { 3.6f * u::m, .65f * u::m, .2f * u::m } }
    };

    void add_farmhouse_solids (const Mat4& frame,
                               std::vector<mov::SolidBox>& boxes) {
      const auto box = [&] (meters_t x0,
                            meters_t y0,
                            meters_t z0,
                            meters_t x1,
                            meters_t y1,
                            meters_t z1,
                            bool floor = false) {
        add_local_box (frame, x0, y0, z0, x1, y1, z1, floor, boxes);
      };
      shell (frame,
             boxes,
             3.5f * u::m,
             2.5f * u::m,
             .12f * u::m,
             .6f * u::m,
             3.1f * u::m,
             door_x - .45f * u::m,
             door_x + .45f * u::m,
             2.6f * u::m);
      box (-3.7f * u::m,
           -.5f * u::m,
           -2.7f * u::m,
           3.7f * u::m,
           house_floor,
           2.38f * u::m,
           true);
      // Keep the plinth out of the two lower risers.
      for (int side : { -1, 1 })
        box (door_x + side * .6f * u::m,
             -.5f * u::m,
             2.38f * u::m,
             side * 3.7f * u::m,
             .6f * u::m,
             2.7f * u::m);
      auto back = 2.38f * u::m;
      for (const auto& [front, half, top] : steps) {
        box (door_x - half, -.2f * u::m, back, door_x + half, top, front, true);
        back = front;
      }
      // Ceiling, projecting loft bay, main roof and cross ridge.
      box (-3.5f * u::m,
           2.96f * u::m,
           -2.5f * u::m,
           3.5f * u::m,
           3.395f * u::m,
           2.5f * u::m);
      box (-2.09f * u::m,
           2.9f * u::m,
           .24f * u::m,
           .29f * u::m,
           3.41f * u::m,
           3.32f * u::m);
      add_pitched_roof_boxes (frame,
                              -3.98f * u::m,
                              3.98f * u::m,
                              -3.17f * u::m,
                              3.17f * u::m,
                              2.92f * u::m,
                              5.26f * u::m,
                              false,
                              .22f * u::m,
                              boxes);
      add_pitched_roof_boxes (frame,
                              -2.43f * u::m,
                              .63f * u::m,
                              .11f * u::m,
                              3.96f * u::m,
                              2.98f * u::m,
                              5.12f * u::m,
                              true,
                              .22f * u::m,
                              boxes);
      // Chimney, bed, table and bench.
      box (.22f * u::m,
           house_floor,
           -.68f * u::m,
           .98f * u::m,
           6.12f * u::m,
           .08f * u::m);
      box (-3.31f * u::m,
           house_floor,
           -2.03f * u::m,
           -1.31f * u::m,
           1.31f * u::m,
           -.97f * u::m);
      box (.9f * u::m,
           house_floor,
           -.05f * u::m,
           2.3f * u::m,
           1.41f * u::m,
           .85f * u::m);
      box (.95f * u::m,
           house_floor,
           1.09f * u::m,
           2.25f * u::m,
           1.125f * u::m,
           1.41f * u::m);
      // Porch supports and the two fittings either side of the steps.
      for (int side : { -1, 1 }) {
        const auto x = door_x + side * .94f * u::m;
        box (x - .22f * u::m,
             -.25f * u::m,
             2.79f * u::m,
             x + .22f * u::m,
             .49f * u::m,
             3.45f * u::m);
        box (x - .09f * u::m,
             .37f * u::m,
             3.115f * u::m,
             x + .09f * u::m,
             2.92f * u::m,
             3.295f * u::m);
      }
      box (-3.39f * u::m,
           0.f * u::m,
           2.8f * u::m,
           -2.71f * u::m,
           1.99f * u::m,
           3.48f * u::m);
      box (.22f * u::m,
           .12f * u::m,
           2.48f * u::m,
           3.09f * u::m,
           .8f * u::m,
           3.16f * u::m);
    }
  }

  std::optional<meters_t> farmhouse_floor (meters_t x, meters_t z) {
    using namespace building_solids;
    if (abs (x) < 3.38f * u::m && abs (z) < 2.38f * u::m)
      return house_floor;
    // The ground normal uses samples 25 cm ahead and behind. Without
    // the two risers (tools/figure/farm.py), it sees the full 64 cm at
    // the door as an unclimbable bank even with the step colliders.
    if (z >= 2.38f * u::m)
      for (const auto& [front, half, top] : steps)
        if (z <= front && abs (x - door_x) <= half)
          return top;
    return std::nullopt;
  }

  std::optional<terrain::SurfaceElevation>
  floor_at (const PlacesPlan& plan, const plan_position_t& at) {
    using namespace places_parts;
    const auto sample =
      [&] (const Farm& farm) -> std::optional<terrain::SurfaceElevation> {
      if (farm.ruined)
        return std::nullopt;
      for (const Building& b : farm.buildings) {
        if (b.kind == Building::Kind::mill)
          continue;
        const plan_displacement_t d =
          terrain::minimum_image (at - moppe::plan (b.at), plan.period);
        if (squared (d) > floor_reach * floor_reach)
          continue;
        const direction_t f = level (b.forward), l = left_of (f);
        const meters_t lx =
          x_of (d) * direction_value (l)[0] + z_of (d) * direction_value (l)[2];
        const meters_t lz =
          x_of (d) * direction_value (f)[0] + z_of (d) * direction_value (f)[2];
        if (b.kind == Building::Kind::house) {
          if (const auto height = farmhouse_floor (lx, lz))
            return elevation_of (b.at) + *height;
          continue;
        }
        const meters_t floor = farm_model::barn_floor[1] * u::m;
        if (abs (lx) < barn_inside_half_x && abs (lz) < barn_front)
          return elevation_of (b.at) + floor;
        using namespace building_solids;
        if (abs (lx) < ramp_half && lz >= barn_front &&
            lz < barn_front + barn_ramp_length)
          return elevation_of (b.at) + floor - ramp_sill -
                 (floor - ramp_sill - ramp_foot) * (lz - barn_front) /
                   barn_ramp_length;
      }
      return std::nullopt;
    };
    if (plan.farm_rows.empty () || plan.indexed_farms != plan.farms.size ()) {
      for (const Farm& farm : plan.farms)
        if (auto h = sample (farm))
          return h;
    } else {
      const int row = place_row (z_of (at), z_of (plan.period));
      for (const auto i : plan.farm_rows[row])
        if (auto h = sample (plan.farms[i]))
          return h;
    }
    if (plan.market) {
      using N = market::Neighbours;
      for (const auto& pair : plan.market->neighbours) {
        if (!pair.bench)
          continue;
        const auto& f = *pair.bench;
        const auto d =
          terrain::torus_offset (moppe::plan (f.at), at, plan.period);
        const auto p = f.ground ().local_offset (d);
        if (abs (x_of (p)) < N::half_board &&
            abs (z_of (p) - N::tread) < N::half_depth)
          return elevation_of (f.at);
      }
    }
    if (plan.footbridges)
      return plan.footbridges->floor (at);
    return std::nullopt;
  }

  namespace {
    namespace places_parts {
      // One unit box, centred at `centre`, its axes `x`, `y`, `z` scaled
      // to `size`.
      void box (render::DrawList& dl,
                const position_t& centre,
                const direction_t& x,
                const direction_t& y,
                const direction_t& z,
                const spatial_extent_t& size) {
        dl.push ();
        dl.mult (Mat4::basis (direction_value (x),
                              direction_value (y),
                              direction_value (z),
                              position_value (centre)));
        dl.scale (extent_value (size));
        dl.cube (1.0f);
        dl.pop ();
      }

      direction_t across_of (const direction_t& a, const direction_t& b) {
        return unit_direction (
          cross (direction_value (a), direction_value (b)));
      }

      void timber (render::DrawList& dl, Random& random, proportion_t tar) {
        const proportion_t grey =
          random.between (0.36f, 0.46f) * (whole - 0.55f * tar);
        dl.color ((grey * 1.02f).numerical_value_in (one),
                  (grey * 0.93f).numerical_value_in (one),
                  (grey * 0.82f).numerical_value_in (one));
      }

      constexpr meters_t rowboat_half_length = 1.95f * u::m;
      constexpr meters_t rowboat_half_beam = .74f * u::m;

      // The decorative bob is only a few centimetres. Use the hull at
      // rest rather than republishing every berth on each wave. Narrow
      // the ends to leave the water beside the stems free.
      void moored_hull (const PlacesLandscape::MooredBoat& boat,
                        std::vector<mov::SolidBox>& boxes) {
        const auto frame = Mat4::basis (direction_value (left_of (boat.out)),
                                        direction_value (up),
                                        direction_value (boat.out),
                                        position_value (boat.origin));
        const auto station = rowboat_half_length / 4;
        const auto section =
          [&] (int first, int last, meters_t beam, meters_t top) {
            building_solids::add_local_box (frame,
                                            -beam,
                                            -.2f * u::m,
                                            first * station,
                                            beam,
                                            top,
                                            last * station,
                                            false,
                                            boxes);
          };
        section (-2, 2, rowboat_half_beam, .33f * u::m);
        for (int side : { -1, 1 }) {
          section (2 * side, 3 * side, .55f * u::m, .42f * u::m);
          section (3 * side, 4 * side, .24f * u::m, .53f * u::m);
        }
      }

      // Double-ended Scandinavian clinker-built wooden rowboat (roddbåt) with
      // oiled-larch lapstrake outer planking, pale spruce floorboards and three
      // thwarts, tarred gunwales, and a pair of slender spruce oars resting
      // inside.
      render::MeshPtr bake_rowboat (render::Renderer& renderer) {
        constexpr DisplayColor hull_dark { 0.34f, 0.22f, 0.12f };
        constexpr DisplayColor hull_warm { 0.48f, 0.32f, 0.18f };
        constexpr DisplayColor gunwale_tar { 0.16f, 0.12f, 0.09f };
        constexpr DisplayColor inside_spruce { 0.66f, 0.56f, 0.41f };
        constexpr DisplayColor thwart_wood { 0.58f, 0.46f, 0.31f };
        constexpr DisplayColor oar_wood { 0.78f, 0.69f, 0.50f };

        render::DrawList dl;
        render::DrawState st;
        st.cull = false;
        dl.state (st);
        dl.lit (true);
        dl.fogged (true);
        dl.material (0.0f * proportion[one],
                     0.76f * proportion[one],
                     0.0f * proportion[one],
                     0.0f * proportion[one]);

        // 9 longitudinal stations from stern (-1.95 m) to bow (+1.95 m).
        constexpr int stations = 8;
        const auto hull_pt = [&] (int s, int ring) {
          const auto u = -1.0f + 2.0f * static_cast<float> (s) /
                                   static_cast<float> (stations);
          const auto au = std::abs (u);
          const auto shape = std::max (0.0f, 1.0f - au * au);
          const auto beam_f = std::pow (shape, 0.62f);
          const meters_t z = u * rowboat_half_length;
          const meters_t sheer = (0.33f + 0.20f * au * au) * u::m;
          const meters_t keel = (-0.20f + 0.14f * au * au * au) * u::m;
          if (ring == 0)
            return displacement (0.0f * u::m, keel, z);
          if (ring == 1)
            return displacement (0.44f * beam_f * u::m, keel + 0.16f * u::m, z);
          if (ring == 2)
            return displacement (0.68f * beam_f * u::m, keel + 0.36f * u::m, z);
          return displacement (beam_f * rowboat_half_beam, sheer, z);
        };
        const std::array<DisplayColor, 3> strakes = { {
          hull_dark,
          hull_warm,
          hull_dark,
        } };
        dl.begin (render::Prim::Quads);
        for (int s = 0; s < stations; ++s) {
          for (int band = 0; band < 3; ++band) {
            for (const auto side_sgn : { -1.0f, 1.0f }) {
              const auto mirror = [&] (displacement_t p) {
                return displacement (side_sgn * x_of (p), y_of (p), z_of (p));
              };
              const displacement_t p00 = mirror (hull_pt (s, band));
              const displacement_t p10 = mirror (hull_pt (s + 1, band));
              const displacement_t p11 = mirror (hull_pt (s + 1, band + 1));
              const displacement_t p01 = mirror (hull_pt (s, band + 1));
              const auto e1 = displacement_value (p10 - p00);
              const auto e2 = displacement_value (p01 - p00);
              const auto cr = side_sgn > 0.0f ? cross (e2, e1) : cross (e1, e2);
              const direction_t n =
                length2 (cr) > 1e-8f ? unit_direction (normalized (cr)) : up;
              dl.normal (n);
              dl.color (strakes[static_cast<std::size_t> (band)]);
              dl.vertex (displacement_value (p00));
              dl.vertex (displacement_value (p10));
              dl.vertex (displacement_value (p11));
              dl.vertex (displacement_value (p01));
            }
          }
        }
        dl.end ();

        const direction_t ax = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        const direction_t az = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
        // Keel spine and pointed bow/stern stemposts.
        dl.color (gunwale_tar);
        box (dl,
             position (Vec3 (0.0f, -0.21f, 0.0f)),
             ax,
             up,
             az,
             spatial_extent_in_metres (Vec3 (0.06f, 0.06f, 3.25f)));
        for (const auto end_s : { -1.0f, 1.0f }) {
          box (dl,
               position (Vec3 (0.0f, 0.22f, end_s * 1.92f)),
               ax,
               up,
               az,
               spatial_extent_in_metres (Vec3 (0.065f, 0.64f, 0.09f)));
        }
        // Pale weathered-spruce bottom floorboards (trall).
        dl.color (inside_spruce);
        for (const auto fx : { -0.22f, 0.0f, 0.22f }) {
          box (dl,
               position (Vec3 (fx, -0.05f, 0.0f)),
               ax,
               up,
               az,
               spatial_extent_in_metres (Vec3 (0.16f, 0.03f, 2.25f)));
        }
        // Three crosswise wooden thwarts (stern, rowing amidships, bow).
        dl.color (thwart_wood);
        box (dl,
             position (Vec3 (0.0f, 0.21f, 0.0f)),
             ax,
             up,
             az,
             spatial_extent_in_metres (Vec3 (1.32f, 0.04f, 0.28f)));
        box (dl,
             position (Vec3 (0.0f, 0.23f, -1.05f)),
             ax,
             up,
             az,
             spatial_extent_in_metres (Vec3 (0.98f, 0.04f, 0.30f)));
        box (dl,
             position (Vec3 (0.0f, 0.25f, 1.12f)),
             ax,
             up,
             az,
             spatial_extent_in_metres (Vec3 (0.86f, 0.04f, 0.32f)));
        // Pair of slender spruce oars resting naturally inside across thwarts.
        dl.color (oar_wood);
        for (const auto ox : { -0.24f, 0.24f }) {
          const direction_t oar_dir =
            unit_direction (normalized (Vec3 (ox * 0.18f, 0.02f, 1.0f)));
          const direction_t oar_side = left_of (oar_dir);
          box (dl,
               position (Vec3 (ox, 0.26f, -0.05f)),
               oar_side,
               up,
               oar_dir,
               spatial_extent_in_metres (Vec3 (0.04f, 0.035f, 2.20f)));
          box (dl,
               position (Vec3 (ox * 0.84f, 0.25f, -1.08f)),
               oar_side,
               up,
               oar_dir,
               spatial_extent_in_metres (Vec3 (0.13f, 0.02f, 0.56f)));
        }
        return renderer.create_mesh (dl);
      }

      // Radially sawn boards on two curved stringers. Work about the
      // trunk so the bevels and gaps survive far from the world origin.
      void build_tree_bench (render::DrawList& dl,
                             const TreeBench& bench,
                             std::vector<render::GroundContact>& contacts,
                             std::vector<mov::Trunk>& colliders) {
        Random wood (0x4abc1u);
        const auto top = TreeBench::height;
        const auto underside = top - .052f * u::m;
        const auto support = underside - .085f * u::m;
        const auto half = 5.f * u::deg;
        dl.push ();
        dl.translate (bench.root);
        for (int j = bench.first; j < bench.last; ++j) {
          const auto out = bench.radial ((j * 10.f + 5.f) * u::deg);
          const auto side = left_of (out);
          const auto board = [&] (meters_t inner,
                                  meters_t outer,
                                  meters_t low,
                                  meters_t high,
                                  meters_t gap,
                                  meters_t bevel) {
            const auto corner =
              [&] (meters_t r, meters_t y, meters_t inset, int sign) {
                return along (out, r * moppe::cos (half)) + along (up, y) +
                       along (side,
                              sign * (r * moppe::sin (half) - gap - inset));
              };
            const auto ring = [&] (meters_t y, meters_t inset) {
              return std::array { corner (inner + inset, y, inset, -1),
                                  corner (outer - inset, y, inset, -1),
                                  corner (outer - inset, y, inset, 1),
                                  corner (inner + inset, y, inset, 1) };
            };
            const auto bottom = ring (low, {});
            const auto edge = ring (high - bevel, {});
            const auto face = ring (high, bevel);
            dl.begin (render::Prim::Quads);
            const auto quad =
              [&] (const auto& a, const auto& b, const auto& c, const auto& d) {
                dl.normal (unit_direction (normalized (cross (
                  displacement_value (b - a), displacement_value (d - a)))));
                for (const auto& p : { a, b, c, d })
                  dl.vertex (p);
              };
            quad (face[0], face[1], face[2], face[3]);
            quad (bottom[3], bottom[2], bottom[1], bottom[0]);
            for (int k = 0; k < 4; ++k) {
              const int next = (k + 1) % 4;
              quad (bottom[k], bottom[next], edge[next], edge[k]);
              if (bevel > meters_t {})
                quad (edge[k], edge[next], face[next], face[k]);
            }
            dl.end ();
          };
          const auto stain = wood.between (.90f, 1.06f);
          dl.color (.63f * stain, .46f * stain, .28f * stain);
          board (bench.inner (),
                 bench.outer (),
                 underside,
                 top,
                 .004f * u::m,
                 .006f * u::m);
          for (auto r :
               { bench.inner () + .08f * u::m, bench.outer () - .08f * u::m }) {
            const auto here = along (out, r);
            timber (dl, wood, .64f * proportion[one]);
            board (
              r - .031f * u::m, r + .031f * u::m, support, underside, {}, {});
            if ((j - bench.first) % 5 == 0 || j == bench.last - 1) {
              contacts.push_back ({ render::GroundContact::Kind::timber,
                                    moved (bench.root, here),
                                    .052f * u::m });
              mesh_primitives::emit_cyl_y (dl,
                                           x_of (here),
                                           z_of (here),
                                           -.19f * u::m,
                                           support,
                                           .054f * u::m,
                                           .048f * u::m,
                                           8,
                                           { .31f, .22f, .15f });
            }
            mesh_primitives::emit_cyl_y (dl,
                                         x_of (here),
                                         z_of (here),
                                         top,
                                         top + .002f * u::m,
                                         .011f * u::m,
                                         .009f * u::m,
                                         6,
                                         { .27f, .18f, .12f });
          }
          if ((j - bench.first) % 2 == 0) {
            colliders.push_back ({
              .root = moved (bench.root, out, bench.inner () + .25f * u::m),
              .axis = up,
              .height = top - .22f * u::m,
              .radius = .22f * u::m,
            });
          }
        }
        dl.pop ();
      }

      // Planks across on two stringers, on pairs of posts, from the root
      // out; decay drops and tilts planks and leans posts.
      void build_jetty (render::DrawList& dl,
                        const Jetty& jetty,
                        const PlaceGround& g,
                        const render::Texture* wood,
                        std::uint32_t seed,
                        std::vector<render::GroundContact>& contacts,
                        std::vector<mov::Trunk>& colliders,
                        std::vector<position_t>* harbor_lanterns = nullptr) {
        Random random (seed);
        const direction_t out = jetty.out;
        const direction_t side = left_of (out);
        const meters_t hw = jetty.half_width;
        constexpr auto m = u::m;
        dl.push ();
        // Cut in metres before placement. One draw from the original
        // timber stream per piece keeps the same gaps in ruined decks.
        const auto stain = [&] (DisplayColor base) {
          return scale_display (
            base, random.between (.87f, 1.12f) * scale_factor[one]);
        };
        const auto frame =
          [&] (position_t at, direction_t x, direction_t y, direction_t z) {
            dl.push ();
            dl.mult (Mat4::basis (direction_value (x),
                                  direction_value (y),
                                  direction_value (z),
                                  position_value (at)));
          };
        dl.material (0, .78f, 0);
        // Posts in pairs every 2.4 m, sunk into the bed.
        for (meters_t d = 0.6f * u::m; d <= jetty.length; d += 2.4f * u::m)
          for (const direction_t& across : { -side, side }) {
            const position_t top = terrain::at_elevation (
              plan (
                moved (moved (jetty.root, out, d), across, hw - 0.06f * u::m)),
              jetty.deck - 0.05f * u::m);
            const terrain::SurfaceElevation bed =
              g.ground (plan (top)) - 0.6f * u::m;
            // Leaning by a level offset to the unit up.
            const direction_t axis = unit_direction (
              normalized (direction_value (up) +
                          direction_value (side) *
                            (jetty.decay * random.between (-0.08f, 0.08f))
                              .numerical_value_in (one)));
            const meters_t tall =
              quantity_cast<isq::height> (elevation_of (top) - bed) +
              0.15f * u::m;
            contacts.push_back ({ render::GroundContact::Kind::timber,
                                  moved (top, axis, -.27f * u::m),
                                  .08f * u::m,
                                  out,
                                  .08f * u::m });
            frame (top, side, axis, across_of (side, axis));
            const auto bottom = .15f * m - tall;
            const auto water = g.water ? g.water (plan (top)) : g.sea_level;
            const meters_t line =
              quantity_cast<isq::height> (water - elevation_of (top)) +
              .06f * m;
            const auto cut = std::clamp (line, bottom, .15f * m);
            const auto dry = stain ({ .36f, .29f, .21f });
            if (bottom < cut) {
              dl.material (0, .38f, .12f);
              mesh_primitives::building_box (dl,
                                             -.08f * m,
                                             bottom,
                                             -.08f * m,
                                             .08f * m,
                                             cut,
                                             .08f * m,
                                             { .17f, .15f, .09f },
                                             wood);
            }
            dl.material (0, .78f, 0);
            if (cut < .15f * m)
              mesh_primitives::building_box (dl,
                                             -.08f * m,
                                             cut,
                                             -.08f * m,
                                             .08f * m,
                                             .15f * m,
                                             .08f * m,
                                             dry,
                                             wood,
                                             .006f * m);
            dl.pop ();
          }
        // The stringers.
        for (const direction_t& across : { -side, side }) {
          frame (moved (jetty.root, across, hw - .12f * m), side, out, -up);
          mesh_primitives::building_box (dl,
                                         -.05f * m,
                                         {},
                                         .05f * m,
                                         .05f * m,
                                         jetty.length,
                                         .21f * m,
                                         stain ({ .32f, .24f, .16f }),
                                         wood,
                                         .005f * m,
                                         .6f * m);
          dl.pop ();
        }
        // The planks.
        for (meters_t d = 0.1f * u::m; d < jetty.length; d += 0.21f * u::m) {
          if (random.within (jetty.decay * 0.45f))
            continue;
          // Tilted by a level offset to the unit up.
          const direction_t across = unit_direction (
            normalized (direction_value (side) +
                        direction_value (up) *
                          (jetty.decay * random.between (-0.06f, 0.06f))
                            .numerical_value_in (one)));
          const auto color = stain ({ .54f, .46f, .36f });
          const auto offset = random.between (-.03f * m, .03f * m);
          const auto half = hw + random.between (-.02f * m, .03f * m);
          frame (moved (moved (jetty.root, up, -.025f * m), side, offset),
                 -out,
                 across,
                 -across_of (out, across));
          mesh_primitives::building_box (dl,
                                         -d - .09f * m,
                                         -half,
                                         -.025f * m,
                                         -d + .09f * m,
                                         half,
                                         .025f * m,
                                         color,
                                         wood,
                                         .005f * m,
                                         .48f * m);
          dl.pop ();
        }
        // Harbor mooring bollards, hemp rope coils, iron deck cleats, and a
        // warm dusk harbor lantern piling at the outer jetty head.
        if (jetty.decay < 0.35f * proportion[one] &&
            jetty.length > 3.0f * u::m) {
          constexpr DisplayColor iron_col { 0.15f, 0.16f, 0.17f };
          constexpr DisplayColor hemp_rope { 0.68f, 0.58f, 0.39f };
          constexpr DisplayColor glass_col { 0.94f, 0.87f, 0.68f };
          const meters_t head_d = jetty.length - 0.50f * u::m;
          // Mooring bollard + coiled hemp rope on the -side outer head corner.
          {
            const position_t bol = terrain::at_elevation (
              plan (moved (
                moved (jetty.root, out, head_d), -side, hw - 0.16f * u::m)),
              jetty.deck);
            timber (dl, random, 0.85f * proportion[one]);
            box (dl,
                 moved (bol, up, 0.28f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.20f, 0.58f, 0.20f)));
            dl.material (.62f, .53f, 0);
            dl.color (iron_col);
            box (dl,
                 moved (bol, up, 0.56f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.23f, 0.06f, 0.23f)));
            frame (bol, side, up, out);
            dl.material (0, .91f, 0);
            dl.color (hemp_rope);
            render::cord (dl, { .016f * m, 6 }, 65, [&] (std::size_t i) {
              const auto a = i * tau / 16;
              const auto x = moppe::cos (a), z = moppe::sin (a);
              const auto r = .116f * m / std::max (std::abs (x), std::abs (z));
              return displacement (x * r, (.025f + .002f * i) * m, z * r);
            });
            dl.pop ();
            colliders.push_back (mov::Trunk {
              .root = bol, .height = 0.62f * u::m, .radius = 0.15f * u::m });
          }
          // Iron mooring cleats along both deck edges every 5 m.
          dl.color (iron_col);
          for (meters_t d = 3.2f * u::m; d < jetty.length - 1.5f * u::m;
               d += 5.0f * u::m) {
            for (const direction_t& across : { -side, side }) {
              const position_t cl = terrain::at_elevation (
                plan (moved (
                  moved (jetty.root, out, d), across, hw - 0.14f * u::m)),
                jetty.deck);
              box (dl,
                   cl,
                   side,
                   up,
                   out,
                   spatial_extent_in_metres (Vec3 (.095f, .04f, .235f)));
              box (dl,
                   moved (cl, up, 0.04f * u::m),
                   side,
                   up,
                   out,
                   spatial_extent_in_metres (Vec3 (0.06f, 0.06f, 0.12f)));
              box (dl,
                   moved (cl, up, 0.08f * u::m),
                   side,
                   up,
                   out,
                   spatial_extent_in_metres (Vec3 (0.05f, 0.035f, 0.30f)));
            }
          }
          // Tall weathered harbor lantern piling on the +side outer head
          // corner.
          {
            const position_t pile = terrain::at_elevation (
              plan (moved (
                moved (jetty.root, out, head_d), side, hw - 0.15f * u::m)),
              jetty.deck);
            dl.material (0, .77f, 0);
            timber (dl, random, 0.78f * proportion[one]);
            box (dl,
                 moved (pile, up, 1.05f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.16f, 2.12f, 0.16f)));
            dl.material (.58f, .52f, 0);
            dl.color (iron_col);
            box (dl,
                 moved (pile, up, 2.13f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.22f, 0.05f, 0.22f)));
            box (dl,
                 moved (pile, up, 2.41f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.28f, 0.07f, 0.28f)));
            box (dl,
                 moved (pile, up, 2.47f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.16f, 0.06f, 0.16f)));
            dl.material (0, .29f, .24f);
            dl.color (glass_col);
            box (dl,
                 moved (pile, up, 2.27f * u::m),
                 side,
                 up,
                 out,
                 spatial_extent_in_metres (Vec3 (0.16f, 0.22f, 0.16f)));
            colliders.push_back (mov::Trunk {
              .root = pile, .height = 2.50f * u::m, .radius = 0.13f * u::m });
            if (harbor_lanterns)
              harbor_lanterns->push_back (moved (pile, up, 2.27f * u::m));
          }
        }
        dl.pop ();
        dl.batch_static_materials ();
        dl.bake_ambient_occlusion (.53f * m);
        // The deck to stand on: capsules lying along it, their tops at the
        // planks'.
        constexpr meters_t radius = 0.3f * u::m;
        for (const meters_t s : { -0.55f * hw, 0.0f * hw, 0.55f * hw }) {
          mov::Trunk deck;
          deck.root =
            moved (moved (moved (jetty.root, side, s), out, -0.2f * u::m),
                   up,
                   -radius);
          deck.axis = out;
          deck.height = jetty.length + 0.2f * u::m;
          deck.radius = radius;
          colliders.push_back (deck);
        }
      }

      // A ring of fieldstones round `centre`, `courses` high, with a gap
      // `gap` metres wide toward `gate`; `ruin` tumbles the upper courses
      // off it.
      void build_wall (render::DrawList& dl,
                       const Sanctuary& s,
                       const PlaceGround& g,
                       std::uint32_t seed,
                       std::vector<mov::Trunk>& colliders) {
        Random random (seed);
        const position_t centre = at_height (plan (s.centre), 0.0f * u::m);
        const int courses = s.ruin > 0.0f * proportion[one]
                              ? (s.ruin > 0.7f * proportion[one] ? 1 : 2)
                              : 3;
        const meters_t r = s.wall_radius;
        if (r <= 0.1f * u::m)
          return;
        const radians_t gate =
          std::atan2 (static_cast<float> (direction_value (s.gate)[2]),
                      static_cast<float> (direction_value (s.gate)[0])) *
          u::rad;
        const radians_t half_gap = 1.1f / meters_value (r) * u::rad;
        const auto in_gap = [&] (radians_t a) {
          const radians_t d =
            std::remainder (radians_value (a - gate), radians_value (tau)) *
            u::rad;
          return abs (d) < half_gap;
        };
        const int around = std::max (
          1, static_cast<int> (radians_value (tau) * meters_value (r) / 0.62f));
        const meters_t course_h = 0.27f * u::m;
        for (int k = 0; k < courses; ++k)
          for (int i = 0; i < around; ++i) {
            const radians_t a =
              tau * (i + 0.5f * (k % 2) + random.between (-0.15f, 0.15f)) /
              around;
            if (in_gap (a))
              continue;
            const direction_t way = bearing (a);
            const position_t at = moved (
              centre, way, r + random.between (-0.08f * u::m, 0.08f * u::m));
            const terrain::SurfaceElevation ground = g.ground (plan (at));
            const meters_t radius =
              random.between (0.32f * u::m, 0.42f * u::m) * (1.0f - 0.12f * k);
            const meters_t thick =
              k == 0 ? course_h + 0.1f * u::m
                     : random.between (0.2f * u::m, 0.28f * u::m);
            build_fieldstone (dl,
                              seed * 31u + k * 977u + i,
                              lifted (at, ground - 0.1f * u::m + course_h * k),
                              radius,
                              thick,
                              a +
                                random.between (-0.4f * u::rad, 0.4f * u::rad),
                              Vec3 (random.between (-0.08f, 0.08f),
                                    0.0f,
                                    random.between (-0.08f, 0.08f)));
          }
        // What has tumbled lies about the foot of it, inside and out.
        const int fallen =
          static_cast<int> ((around * 1.4f * s.ruin).numerical_value_in (one));
        for (int i = 0; i < fallen; ++i) {
          const radians_t a = random.between (0.0f * u::rad, tau);
          if (in_gap (a))
            continue;
          const meters_t off = random.between (-1.6f * u::m, 1.6f * u::m);
          const position_t at = moved (centre, bearing (a), r + off);
          build_fieldstone (dl,
                            seed * 53u + i,
                            lifted (at, g.ground (plan (at)) - 0.08f * u::m),
                            random.between (0.2f * u::m, 0.36f * u::m),
                            random.between (0.15f * u::m, 0.24f * u::m),
                            random.between (0.0f * u::rad, tau),
                            Vec3 (random.between (-0.3f, 0.3f),
                                  0.0f,
                                  random.between (-0.3f, 0.3f)));
        }
        // Two taller stones stand either side of the way in.
        if (s.ruin < 0.7f * proportion[one])
          for (const int side : { -1, 1 }) {
            const position_t at =
              moved (centre, bearing (gate + side * half_gap * 1.25f), r);
            build_fieldstone (dl,
                              seed * 7u + (side > 0 ? 1u : 2u),
                              lifted (at, g.ground (plan (at)) - 0.15f * u::m),
                              0.36f * u::m,
                              meters_t (1.25f * u::m * (whole - 0.4f * s.ruin)),
                              gate,
                              Vec3 ());
          }
        // A kept wall stops a body, which must go round by the gap or
        // jump it; a tumbled one is rubble to step over.
        const meters_t tall =
          courses >= 3 ? 1.35f * u::m : course_h * courses + 0.05f * u::m;
        const int posts = std::max (
          1, static_cast<int> (radians_value (tau) * meters_value (r) / 0.9f));
        for (int i = 0; i < posts; ++i) {
          const radians_t a = tau * (i + 0.5f) / posts;
          if (in_gap (a))
            continue;
          mov::Trunk stone;
          const position_t at = moved (centre, bearing (a), r);
          stone.root = terrain::at_elevation (
            plan (at), g.ground (plan (at)) - 0.1f * u::m);
          stone.axis = up;
          stone.height = std::max (0.05f * u::m, tall - 0.35f * u::m);
          stone.radius = 0.35f * u::m;
          colliders.push_back (stone);
        }
      }

      // The fire platform: a drum of coursed stones, its top laid with
      // flat slabs blackened by the fires that were lit on it, and the
      // footpath's last stretch, paved, from it out through the gate.
      void build_platform (render::DrawList& dl,
                           const Sanctuary& s,
                           const PlaceGround& g,
                           std::uint32_t seed,
                           std::vector<mov::Trunk>& colliders) {
        Random random (seed);
        const terrain::SurfaceElevation top = elevation_of (s.hearth);
        const meters_t R = s.platform_radius;
        if (R <= 0.1f * u::m)
          return;
        const position_t middle = at_height (plan (s.hearth), 0.0f * u::m);
        const int around = std::max (
          1, static_cast<int> (radians_value (tau) * meters_value (R) / 0.5f));
        for (int k = 0; k < 3; ++k) {
          const terrain::SurfaceElevation bottom = top - 0.22f * u::m * (3 - k);
          for (int i = 0; i < around; ++i) {
            const radians_t a =
              tau * (i + 0.5f * (k % 2) + random.between (-0.12f, 0.12f)) /
              around;
            const position_t at = moved (middle, bearing (a), R - 0.25f * u::m);
            const terrain::SurfaceElevation ground = g.ground (plan (at));
            // The lowest course reaches down to the ground, wherever
            // that is under it.
            const terrain::SurfaceElevation from =
              k == 0 ? std::min (bottom, ground - 0.1f * u::m) : bottom;
            if (top - 0.22f * u::m * (2 - k) < ground - 0.05f * u::m ||
                random.within (s.ruin * (0.15f + 0.2f * k)))
              continue;
            build_fieldstone (
              dl,
              seed * 17u + k * 401u + i,
              terrain::at_elevation (plan (at), from),
              0.34f * u::m,
              quantity_cast<isq::height> (top - 0.22f * u::m * (2 - k) - from +
                                          0.02f * u::m),
              a + random.between (-0.3f * u::rad, 0.3f * u::rad),
              Vec3 (random.between (-0.05f, 0.05f),
                    0.0f,
                    random.between (-0.05f, 0.05f)));
          }
        }
        // The slabs over the top.
        for (int ring = 0; ring < 2; ++ring) {
          const int count = ring == 0 ? 1 : 6;
          for (int i = 0; i < count; ++i) {
            const radians_t a =
              tau * (i + random.between (-0.1f, 0.1f)) / count;
            if (random.within (0.6f * s.ruin))
              continue;
            const position_t at =
              moved (moved (middle, bearing (a), ring * (R * 0.55f)),
                     bearing (random.between (0.0f * u::rad, tau)),
                     meters_t (0.25f * u::m * s.ruin));
            build_fieldstone (
              dl,
              seed * 29u + ring * 61u + i,
              terrain::at_elevation (plan (at), top - 0.12f * u::m),
              ring == 0 ? 0.55f * u::m : 0.5f * u::m,
              0.14f * u::m,
              random.between (0.0f * u::rad, tau),
              Vec3 (random.between (-0.03f, 0.03f),
                    0.0f,
                    random.between (-0.03f, 0.03f)));
          }
        }
        // What has fallen off it lies round its foot.
        for (int i = 0;
             i < static_cast<int> ((14 * s.ruin).numerical_value_in (one));
             ++i) {
          const position_t at =
            moved (middle,
                   bearing (random.between (0.0f * u::rad, tau)),
                   R + random.between (0.1f * u::m, 1.4f * u::m));
          build_fieldstone (dl,
                            seed * 71u + i,
                            lifted (at, g.ground (plan (at)) - 0.06f * u::m),
                            random.between (0.2f * u::m, 0.34f * u::m),
                            random.between (0.14f * u::m, 0.22f * u::m),
                            random.between (0.0f * u::rad, tau),
                            Vec3 (random.between (-0.3f, 0.3f),
                                  0.0f,
                                  random.between (-0.3f, 0.3f)));
        }
        // A shallow ash bed lies in the joints between scorched hearth slabs.
        // Sink the edge into the stone where it meets the surrounding slabs.
        dl.begin (render::Prim::Triangles);
        constexpr int rim = 20;
        const auto ash_vertex =
          [&] (int i, meters_t radius, meters_t height, DisplayColor colour) {
            const auto a = tau * (i % rim) / rim;
            const auto offset = radius * (1.0f + 0.11f * libm::sin (a * 3) +
                                          0.06f * libm::cos (a * 7));
            const auto p =
              lifted (moved (middle, bearing (a), offset), top + height);
            dl.color (colour);
            model_mesh::project_uv (
              dl,
              displacement (position_value (p) - position_value (middle)),
              up);
            dl.vertex (p);
          };
        dl.normal (up);
        for (int i = 0; i < rim; ++i) {
          ash_vertex (0, 0 * u::m, 0.032f * u::m, { 0.25f, 0.23f, 0.21f });
          ash_vertex (
            i + 1, 0.66f * u::m, 0.006f * u::m, { 0.18f, 0.15f, 0.13f });
          ash_vertex (i, 0.66f * u::m, 0.006f * u::m, { 0.18f, 0.15f, 0.13f });
        }
        dl.end ();
        // It stands up out of the summit, too high to step onto but solid
        // to jump up on: upright capsules packed under its top.
        constexpr meters_t post = 0.35f * u::m;
        for (meters_t x = -R + post; x <= R - post + 0.01f * u::m;
             x += 0.6f * u::m)
          for (meters_t z = -R + post; z <= R - post + 0.01f * u::m;
               z += 0.6f * u::m) {
            if (x * x + z * z > (R - post) * (R - post))
              continue;
            const plan_position_t foot_at =
              plan (middle) + plan_displacement (x, z);
            const terrain::SurfaceElevation foot =
              g.ground (foot_at) - 0.2f * u::m;
            mov::Trunk drum;
            drum.root = terrain::at_elevation (foot_at, foot);
            drum.axis = up;
            drum.radius = post;
            drum.height = std::max<meters_t> (
              0.01f * u::m, quantity_cast<isq::height> (top - post - foot));
            colliders.push_back (drum);
          }

        // Flat stones laid along the way in from the platform out through
        // the gate and on down the last of the path.
        const direction_t gate = s.gate;
        const direction_t side = left_of (gate);
        for (meters_t d = R + 0.6f * u::m; d < s.wall_radius + 14.0f * u::m;
             d += 0.85f * u::m) {
          if (d > s.wall_radius + 2.0f * u::m &&
              random.within (0.25f * proportion[one] + s.ruin * 0.3f))
            continue;
          for (const meters_t w : { -0.38f * u::m, 0.38f * u::m }) {
            if (random.chance () < 0.15f * probability[one])
              continue;
            const position_t at =
              moved (moved (middle, gate, d),
                     side,
                     w + random.between (-0.08f * u::m, 0.08f * u::m));
            build_fieldstone (
              dl,
              seed * 41u + static_cast<std::uint32_t> (meters_value (d) * 10) +
                (w > 0.0f * u::m ? 1u : 0u),
              lifted (at, g.ground (plan (at)) - 0.06f * u::m),
              random.between (0.3f * u::m, 0.4f * u::m),
              0.1f * u::m,
              random.between (0.0f * u::rad, tau),
              Vec3 ());
          }
        }
      }

      // A point in a building's frame (tools/figure/farm.py's metres).
      position_t model_point (meters_t x, meters_t y, meters_t z) {
        return position (
          Vec3 (meters_value (x), meters_value (y), meters_value (z)));
      }

      void barn_colliders (const Mat4& frame,
                           bool school,
                           bool kept,
                           std::vector<mov::Trunk>& colliders,
                           std::vector<mov::SolidBox>& boxes) {
        const auto lying = [&] (const position_t& a,
                                const position_t& b,
                                meters_t radius) {
          mov::Trunk t;
          t.root = position (frame.transform_point (position_value (a)));
          const displacement_t to =
            displacement (frame.transform_point (position_value (b)) -
                          position_value (t.root));
          t.height = length (displacement_value (to)) * u::m;
          if (t.height < 1e-3f * u::m)
            return;
          t.axis =
            unit_direction (displacement_value (to) / meters_value (t.height));
          t.radius = radius;
          colliders.push_back (t);
        };
        const auto upright =
          [&] (meters_t x, meters_t z, meters_t top, meters_t radius) {
            lying (
              model_point (x, 0.0f * u::m, z), model_point (x, top, z), radius);
          };
        const meters_t fl = farm_model::barn_floor[1] * u::m;
        const meters_t ix = barn_inside_half_x, iz = barn_inside_half_z;
        const meters_t door = barn_door_half;
        using namespace building_solids;
        const auto wall = barn_front - iz;
        const auto hx = ix + wall;
        constexpr auto head = 3.25f * u::m;
        shell (frame,
               boxes,
               hx,
               barn_front,
               wall,
               fl - ramp_sill,
               4.3f * u::m,
               -door,
               door,
               head);
        add_local_box (frame,
                       -hx - .1f * u::m,
                       -1.f * u::m,
                       -barn_front - .1f * u::m,
                       hx + .1f * u::m,
                       fl,
                       barn_front,
                       true,
                       boxes);
        add_local_box (
          frame, -ix, 3.5f * u::m, -iz, ix, 3.6f * u::m, iz, false, boxes);
        add_pitched_roof_boxes (frame,
                                -6.4f * u::m,
                                6.4f * u::m,
                                -4.5f * u::m,
                                4.5f * u::m,
                                3.945f * u::m,
                                7.32f * u::m,
                                false,
                                .1f * u::m,
                                boxes);
        add_local_box (frame,
                       -.59f * u::m,
                       7.f * u::m,
                       -.51f * u::m,
                       .59f * u::m,
                       8.59f * u::m,
                       .51f * u::m,
                       false,
                       boxes);
        // Both leaves stand open, square to the wall.
        for (int s : { -1, 1 }) {
          const auto x = s * (door + .17f * u::m);
          add_local_box (frame,
                         x - .04f * u::m,
                         fl + .02f * u::m,
                         barn_front + .1f * u::m,
                         x + .04f * u::m,
                         head - .04f * u::m,
                         barn_front + door + .06f * u::m,
                         false,
                         boxes);
        }
        // Rotate about the top edge at the sill so the upper face follows
        // floor_at all the way down to the buried end of the ramp.
        const auto drop = fl - ramp_sill - ramp_foot;
        const auto pitch =
          std::atan2 (meters_value (drop), meters_value (barn_ramp_length)) *
          u::rad;
        const auto ramp = frame *
                          Mat4::translation (displacement_value (displacement (
                            0.f * u::m, fl - ramp_sill, barn_front))) *
                          Mat4::rotation (pitch, Vec3 (1, 0, 0));
        add_local_box (ramp,
                       -ramp_half,
                       -.5f * u::m,
                       0.f * u::m,
                       ramp_half,
                       0.f * u::m,
                       hypot (barn_ramp_length, drop),
                       true,
                       boxes);
        if (school) {
          for (int x : { -3, 3 })
            for (int z : { -2, 0, 2 })
              lying (model_point ((x - .8f) * u::m, .91f * u::m, z * u::m),
                     model_point ((x + .8f) * u::m, .91f * u::m, z * u::m),
                     .31f * u::m);
          return;
        }
        // The stalls' partitions and the pen's walls (farm.py's
        // BARN_STALLS and BARN_PEN), and the posts at their fronts.
        constexpr std::array<std::array<meters_t, 3>, 4> partitions { {
          { 4.06f * u::m, -0.8f * u::m, 1.4f * u::m },
          { 2.26f * u::m, -1.4f * u::m, 1.4f * u::m },
          { 0.91f * u::m, -1.4f * u::m, 1.2f * u::m },
          { -0.44f * u::m, -1.4f * u::m, 1.2f * u::m },
        } };
        for (const auto& [x, front, tall] : partitions) {
          add_local_box (frame,
                         x - .05f * u::m,
                         fl,
                         -iz,
                         x + .05f * u::m,
                         fl + tall,
                         front,
                         false,
                         boxes);
          upright (x, front, 3.4f * u::m, 0.09f * u::m);
        }
        add_local_box (frame,
                       -3.4f * u::m,
                       fl,
                       -1.25f * u::m,
                       -.44f * u::m,
                       fl + .95f * u::m,
                       -1.15f * u::m,
                       false,
                       boxes);
        add_local_box (frame,
                       -3.45f * u::m,
                       fl,
                       -iz,
                       -3.35f * u::m,
                       fl + .95f * u::m,
                       -1.2f * u::m,
                       false,
                       boxes);
        // The nest shelf, the churns, and the tub.
        lying (
          model_point (-ix + 0.45f * u::m, fl + 0.3f * u::m, -3.85f * u::m),
          model_point (-ix + 0.45f * u::m, fl + 0.3f * u::m, -1.6f * u::m),
          0.08f * u::m);
        lying (
          model_point (-ix + 0.45f * u::m, fl + 0.75f * u::m, -3.85f * u::m),
          model_point (-ix + 0.45f * u::m, fl + 0.75f * u::m, -1.6f * u::m),
          0.08f * u::m);
        upright (-5.1f * u::m, 3.38f * u::m, fl + 0.6f * u::m, 0.3f * u::m);
        upright (-5.2f * u::m, 2.4f * u::m, fl + 0.4f * u::m, 0.36f * u::m);
        // The wheelbarrow, the feed bin, and the milking stool
        // (farm.py's barn_things).
        lying (model_point (3.15f * u::m, fl + 0.35f * u::m, 2.75f * u::m),
               model_point (1.9f * u::m, fl + 0.35f * u::m, 2.75f * u::m),
               0.3f * u::m);
        lying (model_point (-5.53f * u::m, fl + 0.35f * u::m, 0.0f * u::m),
               model_point (-5.53f * u::m, fl + 0.35f * u::m, 0.7f * u::m),
               0.32f * u::m);
        upright (1.25f * u::m, -0.7f * u::m, fl + 0.4f * u::m, 0.17f * u::m);
        // The beasts at their mangers: a body lying down each stall.
        struct Stall {
          meters_t x0, x1, front;
          bool horse;
        };
        if (kept)
          for (const auto& [x0, x1, front, horse] : std::array<Stall, 4> { {
                 { 5.86f * u::m, 4.06f * u::m, -0.8f * u::m, true },
                 { 4.06f * u::m, 2.26f * u::m, -0.8f * u::m, true },
                 { 2.26f * u::m, 0.91f * u::m, -1.4f * u::m, false },
                 { 0.91f * u::m, -0.44f * u::m, -1.4f * u::m, false },
               } }) {
            const meters_t x = 0.5f * (x0 + x1);
            lying (model_point (x, fl + 1.0f * u::m, -3.0f * u::m),
                   model_point (x, fl + 1.0f * u::m, front - 0.35f * u::m),
                   horse ? 0.4f * u::m : 0.36f * u::m);
          }
      }

      void building_colliders (const Building& b,
                               bool school,
                               bool ruined,
                               bool kept,
                               std::vector<mov::Trunk>& colliders,
                               std::vector<mov::SolidBox>& boxes) {
        meters_t hx = 2.2f * u::m, hz = 2.5f * u::m, tall = 3.4f * u::m;
        if (b.kind == Building::Kind::house)
          hx = 3.6f * u::m, hz = 2.6f * u::m, tall = 3.0f * u::m;
        else if (b.kind == Building::Kind::barn)
          hx = 4.5f * u::m, hz = 3.0f * u::m, tall = 3.8f * u::m;
        if (ruined)
          tall = 0.4f * u::m;
        const Mat4 frame = building_frame (b);
        if (b.kind == Building::Kind::house && !ruined) {
          building_solids::add_farmhouse_solids (frame, boxes);
          return;
        }
        if (b.kind == Building::Kind::barn && !ruined) {
          barn_colliders (frame, school, kept, colliders, boxes);
          return;
        }
        constexpr meters_t radius = 0.55f * u::m;
        const auto post = [&] (meters_t x, meters_t z) {
          mov::Trunk wall;
          wall.root = position (frame.transform_point (
            position_value (model_point (x, -0.5f * u::m, z))));
          wall.axis = up;
          wall.height = tall;
          wall.radius = radius;
          colliders.push_back (wall);
        };
        for (meters_t x = -hx + radius; x <= hx - radius + 0.01f * u::m;
             x += 0.9f * u::m)
          for (const meters_t z : { -hz + radius, hz - radius })
            post (x, z);
        for (meters_t z = -hz + radius + 0.9f * u::m; z < hz - radius;
             z += 0.9f * u::m)
          for (const meters_t x : { -hx + radius, hx - radius })
            post (x, z);
      }

      struct BuildingMeshes {
        std::array<model_mesh::Mesh, 3> walls;
        std::array<model_mesh::Mesh, 2> footing, ruin;
      };

      const BuildingMeshes& building_meshes (Building::Kind kind) {
        using namespace farm_model;
        static constexpr BuildingMeshes cottage {
          { house, house_mid, house_far },
          { house_base, house_base_far },
          { house_ruin, house_ruin_far }
        };
        static constexpr BuildingMeshes byre { { barn, barn_mid, barn_far },
                                               { barn_base, barn_base_far },
                                               { barn_ruin, barn_ruin_far } };
        static constexpr BuildingMeshes watermill {
          { mill, mill_mid, mill_far },
          { mill_base, mill_base_far },
          { mill_ruin, mill_ruin_far }
        };
        switch (kind) {
        case Building::Kind::mill:
          return watermill;
        case Building::Kind::house:
          return cottage;
        case Building::Kind::barn:
          return byre;
        }
        std::unreachable ();
      }

      const model_mesh::Mesh& wheel_mesh (int tier) {
        return tier == 0   ? farm_model::mill_wheel
               : tier == 1 ? farm_model::mill_wheel_mid
                           : farm_model::mill_wheel_far;
      }

      // The finest parts of a building's near tier (battens, glazing
      // bars, coursed stones); its middle tier's are twice that.
      constexpr meters_t building_detail = 0.05f * u::m;

      // How the mill's wheel turns while the mill is kept.
      constexpr radians_per_second_t wheel_turn = -0.9f * u::rad / u::s;

      // How far apart two places are, squared.
      square_meters_t distance2 (const position_t& a, const position_t& b) {
        return length2 (displacement_value (offset (b, a))) * u::m2;
      }
    }
  }

  position_t PlacesLandscape::near_copy (const position_t& at,
                                         const position_t& camera) const {
    position_t out = at;
    const plan_displacement_t gap = plan (camera) - plan (at);
    position_value (out)[0] += terrain::whole_periods (
      plan_value (gap).x (), plan_value (m_period).x ());
    position_value (out)[2] += terrain::whole_periods (
      plan_value (gap).z (), plan_value (m_period).z ());
    return out;
  }

  void PlacesLandscape::rebuild (render::Renderer& renderer,
                                 const PlacesPlan& plan,
                                 const PlaceGround& ground,
                                 StructureShading* shading,
                                 WorkCache* work) {
    using namespace places_parts;
    m_shading.reset ();
    m_pieces.clear ();
    m_lit_houses.clear ();
    m_boats.clear ();
    m_harbor_lanterns.clear ();
    m_pendants.clear ();
    m_rowboat.reset ();
    m_colliders.clear ();
    m_contacts.clear ();
    m_floors.clear ();
    m_beacons.clear ();
    m_period = plan.period;
    const auto bake =
      [&] (const position_t& origin, meters_t reach, const auto& record) {
        render::DrawList dl;
        render::DrawState solid;
        solid.cull = false;
        dl.state (solid);
        dl.lit (true);
        dl.fogged (true);
        record (dl);
        dl.state (render::DrawState ());
        if (dl.empty ())
          return;
        Piece piece;
        piece.mesh = renderer.create_mesh (dl);
        piece.origin = origin;
        piece.reach = reach;
        m_pieces.push_back (std::move (piece));
      };
    std::uint32_t seed = 0x51ac7u;
    const bool markets = plan.market && !plan.market->halls.empty ();
    if (markets || plan.landing || !plan.stages.empty ())
      m_timber = load_tiled_tga (renderer, "textures/weathered-timber.tga");
    if (plan.landing) {
      const Jetty& jetty = plan.landing->jetty;
      bake (jetty.root, 2500.0f * u::m, [&] (render::DrawList& dl) {
        build_jetty (dl,
                     jetty,
                     ground,
                     m_timber.get (),
                     seed++,
                     m_contacts,
                     m_colliders,
                     &m_harbor_lanterns);
        // The post the painter is tied to.
        Random post (seed);
        timber (dl, post, 0.7f * proportion[one]);
        const auto foot = plan.landing->bollard.point_for (
          terrain::world_origin, jetty.root, plan.period);
        const auto centre = moved (foot, up, .25f * u::m);
        const auto size = spatial_extent_in_metres (Vec3 (.18f, .6f, .18f));
        box (dl, centre, left_of (jetty.out), up, jetty.out, size);
        m_floors.push_back ({ .center = centre,
                              .x_axis = left_of (jetty.out),
                              .y_axis = up,
                              .z_axis = jetty.out,
                              .half_extents = size / 2 });
      });
    }
    if (plan.market) {
      using N = market::Neighbours;
      for (const auto& pair : plan.market->neighbours) {
        for (const auto& home : { pair.gate, pair.door }) {
          const auto q = home.ground ().world (N::hook_side + .228f * u::m, {});
          m_colliders.push_back (
            { .root = terrain::at_elevation (q, ground.ground (q)),
              .axis = up,
              .height = 1.21f * u::m,
              .radius = .083f * u::m });
        }
        if (!pair.bench)
          continue;
        const auto& f = *pair.bench;
        render::DrawList dl;
        market::draw_footboard (dl);
        if (const auto& roof = pair.roof) {
          market::draw_seat_roof (dl, *roof);
          for (int i = 0; i < 2; ++i) {
            const auto x = (i ? 1 : -1) * roof->radius;
            const auto h = roof->feet[i];
            m_colliders.push_back (
              { .root = f.world (displacement (x, h, roof->post)),
                .axis = up,
                .height = roof->top (x) - h,
                .radius = .103f * u::m });
          }
          // Three shallow boxes follow the vault and leave the seat
          // open below. Neither edge occupies the lane.
          for (int i : { -1, 0, 1 }) {
            const auto x = i * (2 * roof->half_width / 3);
            m_floors.push_back (
              { .center = f.world (displacement (
                  x, roof->top (x) - .08f * u::m, roof->middle ())),
                .x_axis = f.across (),
                .y_axis = up,
                .z_axis = f.forward,
                .half_extents = spatial_extent_in_metres (
                  Vec3 (meters_value (roof->half_width / 3),
                        .087f,
                        meters_value (roof->depth () / 2))) });
          }
        }
        m_pieces.push_back (
          { .mesh = renderer.create_mesh (dl),
            .origin = f.at,
            .reach = 138.f * u::m,
            .frame = Mat4::basis (direction_value (f.across ()),
                                  direction_value (up),
                                  direction_value (f.forward),
                                  position_value (f.at)) });
        m_floors.push_back (
          { .center = f.world (displacement ({}, -.023f * u::m, N::tread)),
            .x_axis = f.across (),
            .y_axis = up,
            .z_axis = f.forward,
            .half_extents =
              spatial_extent_in_metres (Vec3 (meters_value (N::half_board),
                                              .023f,
                                              meters_value (N::half_depth))),
            .walkable_floor = true });
      }
    }
    if (!plan.farms.empty () || markets)
      m_materials.load (renderer,
                        markets || (plan.boatyard && plan.boatyard->workshop));
    const bool works =
      markets || std::ranges::any_of (plan.stages, [] (const Jetty& pier) {
        return bool (pier.fitted);
      });
    if (works || !plan.sanctuaries.empty ())
      m_fieldstone = load_tiled_tga (renderer, "textures/fieldstone.tga");
    m_market_boards.reset ();
    if (markets) {
      if (!m_sign_paint)
        m_sign_paint =
          render::Font::load (renderer, "fonts/Geomini-SemiBold.ttf");
      render::TextList lettering;
      for (const auto& h : plan.market->halls) {
        if (const auto& lane = h.arcade) {
          render::DrawList street;
          market::draw_arcade (street,
                               *lane,
                               { m_timber.get (), m_fieldstone.get () },
                               m_contacts,
                               m_floors,
                               m_pendants);
          const auto& start = lane->bents.front ().frame.at;
          m_pieces.push_back (
            { .mesh = renderer.create_mesh (street),
              .origin = start,
              .reach = 510.f * u::m,
              .frame = Mat4::translation (position_value (start)) });
        }
        render::DrawList dl;
        draw_market_bay (dl,
                         h.frame,
                         h.bay,
                         { m_timber.get (), m_fieldstone.get () },
                         m_materials.folded_sheet.get (),
                         m_contacts,
                         m_floors,
                         m_pendants);
        market::furnish (dl, h, *plan.market, m_sign_paint.get (), lettering);
        m_pieces.push_back (
          { .mesh = renderer.create_mesh (dl),
            .origin = h.frame.at,
            .reach = 610.f * u::m,
            .frame = Mat4::basis (direction_value (h.frame.across ()),
                                  direction_value (up),
                                  direction_value (h.frame.forward),
                                  position_value (h.frame.at)) });
      }
      for (const auto& p : plan.market->suppers) {
        if (!p.cupboard)
          continue;
        const auto& f = p.cupboard->shelf;
        render::DrawList dl;
        market::draw_cupboard (dl);
        m_pieces.push_back (
          { .mesh = renderer.create_mesh (dl),
            .origin = f.at,
            .reach = 198.f * u::m,
            .frame = Mat4::basis (direction_value (f.across ()),
                                  direction_value (up),
                                  direction_value (f.forward),
                                  position_value (f.at)) });
        for (int i : { -1, 1 })
          m_colliders.push_back (
            { .root = f.world (
                displacement (i * .203f * u::m, -.961f * u::m, .027f * u::m)),
              .axis = up,
              .height = 1.198f * u::m,
              .radius = .217f * u::m });
      }
      if (!lettering.empty ())
        m_market_boards = renderer.create_world_text (lettering);
    }
    // A large land has a pier on every lake, each joined plank by plank.
    // Draw them side by side, then set them out in their planned order.
    struct Pier {
      render::DrawList dl;
      std::vector<render::GroundContact> contacts;
      std::vector<mov::SolidBox> floors;
      std::vector<mov::Trunk> colliders;
      std::vector<position_t> lanterns, pendants;
    };
    const auto working_berth = [&] (const Jetty& stage) {
      return plan.boatyard && stage.fitted == plan.boatyard->jetty.fitted;
    };
    WorkCache forgetful;
    std::vector<Pier> piers (plan.stages.size ());
    {
      MOPPE_PROFILE_ZONE ("startup.draw_piers");
      parallel_chunks (
        piers.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i) {
            const Jetty& stage = plan.stages[i];
            if (!stage.fitted)
              continue;
            Pier pier;
            if (working_berth (stage))
              draw_work_bay (pier.dl,
                             *plan.boatyard,
                             { m_timber.get (), m_fieldstone.get () },
                             m_materials.folded_sheet.get (),
                             pier.contacts,
                             pier.floors,
                             pier.pendants);
            draw_brygga (pier.dl,
                         stage,
                         { m_timber.get (), m_fieldstone.get () },
                         pier.contacts,
                         pier.floors,
                         pier.colliders,
                         pier.lanterns,
                         work ? *work : forgetful);
            piers[i] = std::move (pier);
          }
        });
    }
    MOPPE_PROFILE_ZONE ("startup.set_out_places");
    for (std::size_t i = 0; i < plan.stages.size (); ++i) {
      const Jetty& stage = plan.stages[i];
      if (stage.fitted) {
        const Pier pier = std::move (piers[i]);
        const render::DrawList& dl = pier.dl;
        const bool yard = working_berth (stage);
        const auto add = [] (auto& all, const auto& some) {
          all.insert (all.end (), some.begin (), some.end ());
        };
        add (m_contacts, pier.contacts);
        add (m_floors, pier.floors);
        add (m_colliders, pier.colliders);
        add (m_harbor_lanterns, pier.lanterns);
        add (m_pendants, pier.pendants);
        // Once a tread is about two pixels wide, keep the silhouette
        // without drawing every nail, link and seam across the lake.
        // The work bay shares the near mesh, so never substitute it.
        render::MeshPtr far;
        const auto& p = *stage.fitted;
        if (!yard) {
          using mesh_primitives::emit_box;
          constexpr auto m = u::m;
          render::DrawList distant;
          distant.lit (true);
          distant.fogged (true);
          distant.material (0, .8f, 0);
          const auto w = p.half_width;
          const auto under = p.underside () - p.deck;
          const auto deck =
            mix_display ({ .56f, .54f, .50f },
                         { .54f, .43f, .31f },
                         p.care.numerical_value_in (one) * blend_weight[one]);
          constexpr DisplayColor dark { .25f, .19f, .14f };
          emit_box (distant,
                    -w,
                    -carpentry::Brygga::plank,
                    {},
                    w,
                    {},
                    p.floor_length (),
                    deck);
          for (int s : { -1, 1 }) {
            const auto x = s * (w - carpentry::Brygga::inset);
            emit_box (distant,
                      x - .064f * m,
                      under,
                      {},
                      x + .064f * m,
                      -carpentry::Brygga::plank,
                      p.length,
                      dark);
          }
          for (const auto& foot : p.feet) {
            const auto r = foot.kind == carpentry::Bearing::Kind::stone
                             ? .18f * m
                             : carpentry::Brygga::radius;
            emit_box (distant,
                      foot.offset - r,
                      foot.bottom - p.deck,
                      foot.station - r,
                      foot.offset + r,
                      under,
                      foot.station + r,
                      dark);
          }
          if (p.tended ()) {
            const auto x = w - .16f * m, z = p.length - .50f * m;
            emit_box (distant,
                      -x - .12f * m,
                      {},
                      z - .12f * m,
                      -x + .12f * m,
                      .38f * m,
                      z + .12f * m,
                      dark);
            emit_box (distant,
                      x - .082f * m,
                      {},
                      z - .082f * m,
                      x + .082f * m,
                      1.51f * m,
                      z + .082f * m,
                      dark);
            emit_box (distant,
                      x - .14f * m,
                      1.51f * m,
                      z - .14f * m,
                      x + .14f * m,
                      1.91f * m,
                      z + .14f * m,
                      { .75f, .57f, .32f });
          }
          far = renderer.create_mesh (distant);
        }
        m_pieces.push_back ({
          .mesh = renderer.create_mesh (dl),
          .coarser = { far, far },
          // Distance is measured at the root. Keep even an 80 m wharf
          // detailed at its outer end on a small screen.
          .detail = std::max (p.pitch () / 2, p.length / 180),
          .origin = stage.root,
          .reach = 1800.f * u::m,
          .frame = Mat4::basis (direction_value (left_of (stage.out)),
                                direction_value (up),
                                direction_value (stage.out),
                                position_value (stage.root)),
        });
        // The working berth is for the playable skiff.
        if (!stage.fitted->tended () || yard)
          continue;
      } else {
        bake (stage.root, 1800.0f * u::m, [&] (render::DrawList& dl) {
          build_jetty (dl,
                       stage,
                       ground,
                       m_timber.get (),
                       seed++,
                       m_contacts,
                       m_colliders,
                       &m_harbor_lanterns);
        });
      }
      if (stage.decay < 0.35f * proportion[one] &&
          stage.length >= 5.5f * u::m) {
        const direction_t side = left_of (stage.out);
        const plan_position_t boat_xy = stage.rowboat_position ();
        const terrain::SurfaceElevation water_y =
          ground.water ? ground.water (boat_xy) : (stage.deck - 0.52f * u::m);
        const terrain::SurfaceElevation bed_y =
          ground.ground ? ground.ground (boat_xy) : (water_y - 1.0f * u::m);
        if (water_y - bed_y >= 0.25f * u::m) {
          const position_t tie = terrain::at_elevation (
            moppe::plan (
              moved (moved (stage.root, stage.out, stage.length - 0.50f * u::m),
                     -side,
                     stage.half_width - 0.16f * u::m)),
            stage.deck + 0.16f * u::m);
          m_boats.push_back ({
            .origin = terrain::at_elevation (boat_xy, water_y),
            .tie = tie,
            .out = stage.out,
            .seed = seed++,
          });
          moored_hull (m_boats.back (), m_floors);
          if (!m_rowboat)
            m_rowboat = bake_rowboat (renderer);
        }
      }
    }
    if (const auto& bench = plan.tree_bench)
      bake (bench->root, 220.f * u::m, [&] (render::DrawList& dl) {
        build_tree_bench (dl, *bench, m_contacts, m_colliders);
      });
    m_refits.clear ();
    m_summits.clear ();
    for (const Sanctuary& s : plan.sanctuaries) {
      auto& summit = m_summits.emplace_back ();
      summit.piece = m_pieces.size ();
      summit.seed = seed;
      seed += 2;
      m_pieces.emplace_back ();
      m_beacons.push_back (s.hearth);
      record_summit (renderer, s, ground, summit, shading);
    }
    const auto record_lit = [] (render::DrawList& dl) {
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
    };
    // Geometry and surface coordinates live in building space. Every
    // occupied farm shares the three LODs, as do the surviving plinths.
    using Tiers = std::array<render::MeshPtr, 3>;
    std::map<std::pair<Building::Kind, bool>, Tiers> buildings;
    Tiers wheels, classroom;
    const auto* school = school_at (plan);
    for (const Farm& farm : plan.farms)
      for (const Building& b : farm.buildings) {
        const bool roofless = farm.ruined;
        const Mat4 frame = building_frame (b);
        const bool house = !roofless && b.kind == Building::Kind::house;
        auto& tiers =
          &b == school ? classroom : buildings[{ b.kind, roofless }];
        if (house)
          light_cottage (b);
        if (!tiers.front ()) {
          if (&b == school)
            tiers.fill (school_mesh (renderer));
          else {
            const auto& meshes = building_meshes (b.kind);
            const auto& footing = roofless ? meshes.ruin : meshes.footing;
            for (int t = 0; t < 3; ++t) {
              render::DrawList dl;
              record_lit (dl);
              m_materials.record_farm (dl, footing[t == 0 ? 0 : 1]);
              if (!roofless)
                m_materials.record_farm (dl, meshes.walls[t]);
              dl.batch_static_materials ();
              tiers[t] = renderer.create_mesh (dl);
            }
          }
        }
        Piece piece;
        piece.frame = frame;
        piece.mesh = tiers[0];
        piece.coarser = { tiers[1], tiers[2] };
        piece.detail = building_detail;
        piece.origin = b.at;
        piece.reach = 3000.0f * u::m;
        m_pieces.push_back (std::move (piece));
        building_colliders (
          b, &b == school, roofless, farm.kept, m_colliders, m_floors);
        if (b.kind == Building::Kind::mill && !roofless) {
          if (!wheels.front ())
            for (int t = 0; t < 3; ++t) {
              render::DrawList dl;
              dl.lit (true);
              dl.fogged (true);
              model_mesh::record (dl, wheel_mesh (t));
              wheels[t] = renderer.create_mesh (dl);
            }
          Piece wheel;
          wheel.mesh = wheels[0];
          wheel.coarser = { wheels[1], wheels[2] };
          wheel.detail = building_detail;
          wheel.origin =
            position (frame.transform_point (farm_model::mill_axle));
          wheel.reach = 1500.0f * u::m;
          wheel.wheel = true;
          wheel.turning = farm.kept;
          wheel.frame = frame;
          // The paddles sweep a disc about local X (farm.py). Four
          // overlapping diameters cover the swept spokes and rim without
          // a square corner blocking the stream outside the wheel.
          const auto axle = frame * Mat4::translation (farm_model::mill_axle);
          constexpr auto radius = 1.89f * u::m;
          const auto half = radius * moppe::sin (tau / 16);
          for (int i = 0; i < 4; ++i)
            building_solids::add_local_box (
              axle * Mat4::rotation (i * tau / 8, Vec3 (1, 0, 0)),
              -.35f * u::m,
              -radius,
              -half,
              .35f * u::m,
              radius,
              half,
              false,
              m_floors);
          building_solids::add_local_box (axle,
                                          -.4f * u::m,
                                          -.16f * u::m,
                                          -.16f * u::m,
                                          .95f * u::m,
                                          .16f * u::m,
                                          .16f * u::m,
                                          false,
                                          m_floors);
          m_pieces.push_back (std::move (wheel));
        }
      }
    m_static_colliders = m_colliders.size ();
    collect_summit_colliders ();
  }

  const render::Mesh& PlacesLandscape::tier (const Piece& piece,
                                             meters_t distance,
                                             float focal) const {
    // A part `detail` across spans detail * focal / distance pixels; the
    // near tier stands while its finest span a pixel, the middle while
    // its own (twice as coarse) do.
    if (piece.detail <= 0.0f * u::m || !piece.coarser[0] || focal <= 0.0f)
      return *piece.mesh;
    const magnitude_t pixels =
      piece.detail * focal / std::max (distance, 0.5f * u::m);
    if (pixels >= 1.0f)
      return *piece.mesh;
    return 2.0f * pixels >= 1.0f ? *piece.coarser[0] : *piece.coarser[1];
  }

  void PlacesLandscape::draw (render::Renderer& renderer,
                              const position_t& camera,
                              seconds_t time,
                              std::uint64_t motion_base) const {
    using namespace places_parts;
    std::uint64_t id = motion_base;
    const float focal = renderer.scene_focal_pixels ();
    for (const Piece& piece : m_pieces) {
      ++id;
      if (!piece.mesh)
        continue;
      const position_t at = near_copy (piece.origin, camera);
      const auto squared = distance2 (at, camera);
      if (squared > piece.reach * piece.reach)
        continue;
      const displacement_t shift = offset (piece.origin, at);
      const meters_t distance = sqrt (squared);
      const render::Mesh& mesh = tier (piece, distance, focal);
      Mat4 model = Mat4::translation (displacement_value (shift));
      if (piece.frame)
        model = model * *piece.frame;
      if (piece.wheel) {
        const radians_t angle =
          piece.turning ? wheel_turn * time : 0.4f * u::rad;
        model = model * Mat4::translation (farm_model::mill_axle) *
                Mat4::rotation (angle, Vec3 (1, 0, 0));
      }
      renderer.draw_mesh (mesh, model, id);
    }
    // The paint is blended over the completed opaque gables.
    if (m_market_boards)
      renderer.draw_world_text (*m_market_boards);
    if (m_rowboat && !m_boats.empty ()) {
      constexpr meters_t boat_reach = 550.0f * u::m;
      const square_meters_t boat_reach2 = boat_reach * boat_reach;
      constexpr DisplayColor hemp_line { 0.68f, 0.58f, 0.39f };
      render::DrawList rope_dl;
      render::DrawState rope_st;
      rope_st.cull = false;
      rope_dl.state (rope_st);
      rope_dl.lit (true);
      rope_dl.fogged (true);
      rope_dl.color (hemp_line);
      for (const MooredBoat& boat : m_boats) {
        ++id;
        const position_t at = near_copy (boat.origin, camera);
        if (distance2 (at, camera) > boat_reach2)
          continue;
        const auto ph = static_cast<float> ((boat.seed * 73u) & 255u) * 0.0245f;
        const auto t = seconds_value (time);
        const meters_t bob = (0.032f * std::sin (t * 1.85f + ph) +
                              0.014f * std::sin (t * 3.10f + ph * 1.7f)) *
                             u::m;
        const radians_t roll =
          (0.044f * std::sin (t * 1.45f + ph * 1.3f)) * u::rad;
        const radians_t pitch =
          (0.022f * std::cos (t * 2.15f + ph * 0.8f)) * u::rad;
        const radians_t yaw_drift =
          (0.06f * std::sin (t * 0.55f + ph)) * u::rad;
        const direction_t lft = left_of (boat.out);
        const Mat4 base =
          Mat4::translation (position_value (moved (at, up, bob))) *
          Mat4::basis (direction_value (lft),
                       direction_value (up),
                       direction_value (boat.out));
        const Mat4 model = base *
                           Mat4::rotation (yaw_drift, Vec3 (0.0f, 1.0f, 0.0f)) *
                           Mat4::rotation (pitch, Vec3 (1.0f, 0.0f, 0.0f)) *
                           Mat4::rotation (roll, Vec3 (0.0f, 0.0f, 1.0f));
        renderer.draw_mesh (*m_rowboat, model, id);
        // Gentle sagging hemp painter line from the bow stem to the pier
        // bollard.
        const auto mid_of = [] (const position_t& a, const position_t& b) {
          return position (0.5f * (position_value (a) + position_value (b)));
        };
        const position_t bow =
          position (model.transform_point (Vec3 (0.0f, 0.44f, 1.90f)));
        const position_t bollard = near_copy (boat.tie, at);
        const position_t mid = moved (mid_of (bow, bollard), up, -0.14f * u::m);
        const auto emit_rope = [&] (const position_t& a, const position_t& b) {
          const displacement_t d = offset (a, b);
          const meters_t len = length (displacement_value (d)) * u::m;
          if (len < 0.05f * u::m)
            return;
          const direction_t dir =
            unit_direction (displacement_value (d) / meters_value (len));
          const direction_t side_r = left_of (dir);
          const direction_t up_r = across_of (dir, side_r);
          box (rope_dl,
               mid_of (a, b),
               side_r,
               up_r,
               dir,
               spatial_extent_in_metres (
                 Vec3 (0.026f, 0.026f, meters_value (len))));
        };
        emit_rope (bow, mid);
        emit_rope (mid, bollard);
      }
      if (!rope_dl.empty ())
        renderer.draw_list (rope_dl);
    }
  }

  void SiteFootprint::include (plan_position_t p) {
    if (m_empty) {
      m_first = m_last = p;
      m_empty = false;
      return;
    }
    m_first = plan_position (std::min (x_of (m_first), x_of (p)),
                             std::min (z_of (m_first), z_of (p)));
    m_last = plan_position (std::max (x_of (m_last), x_of (p)),
                            std::max (z_of (m_last), z_of (p)));
  }

  SiteFootprint::Heights
  SiteFootprint::heights (const terrain::FineTerrainSnapshot& fine) const {
    // A fitted point uses the three surrounding mesh vertices, each
    // with its own bilinear taps. Include the vertices across a seam.
    const auto dx = fine.coarse_domain.spacing_x () / 4;
    const auto dz = fine.coarse_domain.spacing_z () / 4;
    return fine.height_revision (
      plan_position (x_of (m_first) - dx, z_of (m_first) - dz),
      plan_position (x_of (m_last) + dx, z_of (m_last) + dz));
  }

  void SiteFootprint::remember (const PlaceGround& ground) {
    if (ground.refinement && !m_empty)
      m_heights = heights (*ground.refinement);
    else
      m_heights.reset ();
  }

  bool SiteFootprint::unchanged (const PlaceGround& ground) const {
    return ground.refinement && m_heights &&
           *m_heights == heights (*ground.refinement);
  }

  // The wall, hearth and approach can straddle fine terrain tile boundaries.
  // Read each side before deciding whether its fitted masonry needs rebuilding.
  static std::array<terrain::SurfaceElevation, 10> summit_ground (
    const Sanctuary& s, const PlaceGround& ground, SiteFootprint& footprint) {
    using namespace places_parts;
    std::array<terrain::SurfaceElevation, 10> samples;
    footprint = {};
    const auto sample = [&] (plan_position_t p) {
      footprint.include (p);
      return ground.ground (p);
    };
    samples[0] = sample (plan (s.centre));
    for (int i = 0; i < 8; ++i)
      samples[i + 1] =
        sample (plan (moved (s.centre, bearing (tau * i / 8), s.wall_radius)));
    samples.back () =
      sample (plan (moved (s.centre, s.gate, s.wall_radius + 14 * u::m)));
    footprint.remember (ground);
    return samples;
  }

  static std::unique_ptr<render::DrawList>
  summit_masonry (const Sanctuary& s,
                  const PlaceGround& ground,
                  std::uint32_t seed,
                  const render::Texture* fieldstone,
                  std::vector<mov::Trunk>& colliders) {
    using namespace places_parts;
    auto dl = std::make_unique<render::DrawList> ();
    dl->state ().cull = false;
    dl->lit (true);
    dl->fogged (true);
    dl->material (0.0f, 0.91f, 0.0f);
    dl->set_texture (fieldstone, true);
    build_wall (*dl, s, ground, seed, colliders);
    build_platform (*dl, s, ground, seed + 1, colliders);
    return dl;
  }

  void PlacesLandscape::record_summit (render::Renderer& renderer,
                                       const Sanctuary& s,
                                       const PlaceGround& ground,
                                       Summit& summit,
                                       StructureShading* shading) {
    summit.colliders.clear ();
    auto dl = summit_masonry (
      s, ground, summit.seed, m_fieldstone.get (), summit.colliders);
    auto& piece = m_pieces[summit.piece];
    const bool shade_later = bool (piece.mesh);
    if (!shade_later) {
      // More pieces may follow this one before publication. Keep the
      // index, never a reference into the growing vector.
      StructureShading::record (
        renderer,
        shading,
        std::move (*dl),
        1.15f * u::m,
        platform::cache_path ("ao-summit-" + std::to_string (summit.piece) +
                              ".bin"),
        [this, i = summit.piece] (render::MeshPtr mesh) {
          m_pieces[i].mesh = std::move (mesh);
        });
    } else {
      dl->batch_static_materials ();
      piece.mesh = renderer.create_mesh (*dl);
      summit.pending = std::move (dl);
    }
    piece.origin = s.centre;
    piece.reach = 4000 * u::m;
    if (!shade_later)
      summit.ground = summit_ground (s, ground, summit.footprint);
  }

  void PlacesLandscape::poll_shading (render::Renderer& renderer) {
    if (m_shading && !m_shading->poll (renderer))
      return;
    m_shading.reset ();
    for (auto& summit : m_summits) {
      if (!summit.pending)
        continue;
      auto source = std::move (summit.pending);
      auto& piece = m_pieces[summit.piece];
      m_shading =
        std::make_unique<StructureShading> (StructureShading::Phase::refit);
      // The collections are complete. A rebuild retires this job before
      // replacing them. If a newer fit arrives, it owns the picture.
      StructureShading::record (renderer,
                                m_shading.get (),
                                std::move (*source),
                                1.15f * u::m,
                                {},
                                [&summit, &piece] (render::MeshPtr mesh) {
                                  if (!summit.pending)
                                    piece.mesh = std::move (mesh);
                                });
      m_shading->start ();
      break;
    }
  }

  void PlacesLandscape::collect_summit_colliders () {
    m_colliders.resize (m_static_colliders);
    for (const Summit& summit : m_summits)
      m_colliders.insert (
        m_colliders.end (), summit.colliders.begin (), summit.colliders.end ());
  }

  bool PlacesLandscape::settle_summits (render::Renderer& renderer,
                                        PlacesPlan& plan,
                                        const PlaceGround& ground,
                                        std::optional<Stream> stream) {
    bool changed = false;
    const std::size_t count = std::min (
      { m_summits.size (), plan.sanctuaries.size (), m_beacons.size () });
    for (std::size_t i = 0; i < count; ++i) {
      auto& summit = m_summits[i];
      auto& sanctuary = plan.sanctuaries[i];
      if (summit.footprint.unchanged (ground))
        continue;
      const auto samples = summit_ground (sanctuary, ground, summit.footprint);
      if (summit.ground == samples)
        continue;
      summit.ground = samples;
      const auto near = [&] (const position_t& p) {
        constexpr meters_t reach = 150 * u::m;
        return places_parts::distance2 (near_copy (sanctuary.centre, p), p) <
               reach * reach;
      };
      if (stream && stream->batch.parallel () && !near (stream->camera) &&
          !near (stream->player)) {
        auto& next = m_refits.emplace_back (std::make_unique<Refit> ());
        next->index = i;
        next->site = sanctuary;
        // The worker touches only its private result. The copied height
        // sampler retains the snapshot and borrows the world for this batch.
        stream->batch.submit ([work = next.get (),
                               ground,
                               seed = summit.seed,
                               stone = m_fieldstone.get ()] {
          places_parts::seat_platform (work->site, ground);
          work->recording =
            summit_masonry (work->site, ground, seed, stone, work->colliders);
          work->recording->batch_static_materials ();
          work->mesh = render::index_mesh (*work->recording);
        });
        continue;
      }
      places_parts::seat_platform (sanctuary, ground);
      m_beacons[i] = sanctuary.hearth;
      record_summit (renderer, sanctuary, ground, summit);
      changed = true;
    }
    if (changed)
      collect_summit_colliders ();
    return changed;
  }

  bool PlacesLandscape::finish_summits (render::Renderer& renderer,
                                        PlacesPlan& plan) {
    if (m_refits.empty ())
      return false;
    // Publish the fire, masonry, and collision together, without a tick
    // or draw between them. Drop older shading work for this summit.
    for (auto& next : m_refits) {
      const auto i = next->index;
      auto& summit = m_summits[i];
      auto& piece = m_pieces[summit.piece];
      piece.mesh = renderer.create_indexed_mesh (next->mesh);
      piece.origin = next->site.centre;
      summit.colliders = std::move (next->colliders);
      summit.pending = std::move (next->recording);
      m_beacons[i] = next->site.hearth;
      plan.sanctuaries[i] = std::move (next->site);
    }
    m_refits.clear ();
    collect_summit_colliders ();
    return true;
  }

  void PlacesLandscape::cast_shadows (render::Renderer& renderer,
                                      const position_t& camera) const {
    using namespace places_parts;
    for (const Piece& piece : m_pieces) {
      if (!piece.mesh)
        continue;
      const position_t at = near_copy (piece.origin, camera);
      if (piece.wheel ||
          distance2 (at, camera) > (160.0f * u::m) * (160.0f * u::m))
        continue;
      // The sun's near texels are some eight centimetres: a building
      // shades the ground by its massing alone.
      Mat4 model =
        Mat4::translation (displacement_value (offset (piece.origin, at)));
      if (piece.frame)
        model = model * *piece.frame;
      renderer.draw_mesh (piece.coarser[1] ? *piece.coarser[1] : *piece.mesh,
                          model);
    }
    if (m_rowboat) {
      for (const MooredBoat& boat : m_boats) {
        const position_t at = near_copy (boat.origin, camera);
        if (distance2 (at, camera) > (160.0f * u::m) * (160.0f * u::m))
          continue;
        const direction_t lft = left_of (boat.out);
        const Mat4 model = Mat4::translation (position_value (at)) *
                           Mat4::basis (direction_value (lft),
                                        direction_value (up),
                                        direction_value (boat.out));
        renderer.draw_mesh (*m_rowboat, model);
      }
    }
  }

  void
  PlacesLandscape::draw_beacons (render::DrawList& dl,
                                 const position_t& camera,
                                 std::span<const proportion_t> burn) const {
    using namespace places_parts;
    for (std::size_t i = 0; i < m_beacons.size (); ++i) {
      const position_t at = near_copy (m_beacons[i], camera);
      if (distance2 (at, camera) > (300.0f * u::m) * (300.0f * u::m))
        continue;
      draw_hearth (dl, at, i < burn.size () ? burn[i] : 0.0f * proportion[one]);
    }
  }

  void PlacesLandscape::draw_beacon_fires (render::Renderer& renderer,
                                           const position_t& camera,
                                           std::span<const proportion_t> burn,
                                           proportion_t daylight,
                                           seconds_t time) const {
    for (std::size_t i = 0; i < m_beacons.size () && i < burn.size (); ++i)
      if (burn[i] > 0.01f * proportion[one])
        draw_beacon (renderer,
                     near_copy (m_beacons[i], camera),
                     camera,
                     burn[i],
                     daylight,
                     time);
  }

  void PlacesLandscape::draw_window_glows (render::Renderer& renderer,
                                           const position_t& camera,
                                           proportion_t daylight,
                                           seconds_t time) const {
    using namespace places_parts;
    const auto bulbs = m_harbor_lanterns.size () + m_pendants.size ();
    if (m_lit_houses.empty () && bulbs == 0)
      return;
    const auto day_n =
      std::clamp (daylight.numerical_value_in (one), 0.0f, 1.0f);

    // Gently curling birch woodsmoke plumes rising from every kept cottage
    // chimney in both daytime and twilight (visible as warm village landmarks
    // from ridge overlooks and across valleys).
    if (!m_lit_houses.empty ()) {
      SpriteBatch smoke (renderer, SpriteBatch::Kind::smoke);
      auto& sdl = smoke.list ();

      constexpr meters_t smoke_reach = 1200.0f * u::m;
      const square_meters_t smoke_reach2 = smoke_reach * smoke_reach;
      const direction_t breeze = WildfireSystem::wind_direction (time);
      const direction_t cross_breeze = across_of (breeze, up);
      const DisplayColor smoke_col (
        0.28f + 0.58f * day_n, 0.31f + 0.56f * day_n, 0.37f + 0.52f * day_n);
      // Keep the column narrow at the pot. Let it break over the birches
      // before thinning: across a valley the roof itself can be hidden.
      constexpr meters_t plume_height = 31.f * u::m;
      constexpr meters_t drift = 18.f * u::m;
      constexpr seconds_t lifetime = 24.f * u::s;
      constexpr int puffs = 48;
      const auto peak_alpha = 0.16f + 0.29f * day_n;

      for (const LitHouse& house : m_lit_houses) {
        const position_t at = near_copy (house.origin, camera);
        if (distance2 (at, camera) > smoke_reach2)
          continue;
        const Mat4 model =
          Mat4::translation (displacement_value (offset (house.origin, at))) *
          house.frame;
        const position_t flue =
          position (model.transform_point (Vec3 (0.60f, 6.14f, -0.30f)));
        const auto h_phase = (house.seed * 137u % 256u) / 256.f;
        const auto phase = scalar_value (time / lifetime) + h_phase;
        for (int p = 0; p < puffs; ++p) {
          const auto raw = phase + static_cast<float> (p) / puffs;
          const auto age = raw - std::floor (raw);
          const meters_t rise = plume_height * age;
          const meters_t downwind = drift * age * age;
          const radians_t gust = (12.57f * phase - 23.f * age) * u::rad;
          const auto eddy =
            libm::sin (gust * 2.3f + .7f * libm::cos (gust) * u::rad);
          const meters_t curl =
            age * u::m * (2.4f * libm::sin (gust) + .82f * eddy);
          const position_t pos =
            flue + quantity_cast<isq::position_vector> (
                     along (up, rise) + along (breeze, downwind) +
                     along (cross_breeze, curl));
          const meters_t rad = (.49f + age * (4.2f + eddy)) * u::m;
          const auto fade_in = smoothstep (0.0f, 0.05f, age);
          const auto fade_out = 1.0f - smoothstep (0.42f, 1.0f, age);
          const proportion_t alpha =
            std::clamp (peak_alpha * fade_in * fade_out, 0.0f, 1.0f) *
            proportion[one];
          if (alpha <= 0.004f * proportion[one])
            continue;
          mesh_primitives::emit_halo (sdl, camera, pos, rad, smoke_col, alpha);
        }
      }
      smoke.draw ();
      SpriteBatch flames (renderer, SpriteBatch::Kind::pane, camera);
      auto& dl = flames.list ();
      dl.end ();
      dl.set_texture (flame_texture (renderer));
      dl.begin (render::Prim::Quads);
      for (const auto& house : m_lit_houses) {
        const auto at = near_copy (house.origin, camera);
        if (distance2 (at, camera) > 30.f * u::m * 30.f * u::m)
          continue;
        dl.push ();
        dl.translate (offset (house.origin, at));
        dl.mult (house.frame);
        for (int i = 0; i < 9; ++i) {
          const auto wave =
            time * (6.f + .5f * i) * u::rad / u::s + i * 2.4f * u::rad;
          const auto x = (.4f + .05f * i) * u::m;
          const auto height = (.29f + .105f * libm::sin (wave)) * u::m;
          const auto tip = x + .035f * u::m * libm::cos (wave);
          const auto v = .31f * i - seconds_value (time);
          dl.color (1.f, .82f, .35f);
          dl.uv (0, v);
          dl.vertex (displacement (x - .08f * u::m, .802f * u::m, .11f * u::m));
          dl.uv (1, v);
          dl.vertex (displacement (x + .08f * u::m, .802f * u::m, .11f * u::m));
          dl.color (1.f, .35f, .02f, 0.f);
          dl.uv (1, v + .6f);
          dl.vertex (displacement (
            tip + .026f * u::m, .802f * u::m + height, .11f * u::m));
          dl.uv (0, v + .6f);
          dl.vertex (displacement (
            tip - .026f * u::m, .802f * u::m + height, .11f * u::m));
        }
        dl.pop ();
      }
      flames.draw ();
    }

    const proportion_t dusk =
      (1.0f - smoothstep (0.14f, 0.72f, daylight.numerical_value_in (one))) *
      proportion[one];
    if (dusk <= 0.02f * proportion[one])
      return;

    struct WindowSpec {
      meters_t cx {};
      meters_t cy {};
      meters_t cz {};
      meters_t hw {};
      meters_t hh {};
      direction_t normal;
      direction_t side;
      bool loft = false;
    };
    const direction_t px = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    const direction_t nx = unit_direction (Vec3 (-1.0f, 0.0f, 0.0f));
    const direction_t pz = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    const direction_t nz = unit_direction (Vec3 (0.0f, 0.0f, -1.0f));
    const std::array<WindowSpec, 10> windows { {
      { -2.5f * u::m,
        2.0f * u::m,
        2.5f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        pz,
        px,
        false },
      { 0.6f * u::m,
        2.0f * u::m,
        2.5f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        pz,
        px,
        false },
      { 2.3f * u::m,
        2.0f * u::m,
        2.5f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        pz,
        px,
        false },
      { -2.5f * u::m,
        2.0f * u::m,
        -2.5f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        nz,
        nx,
        false },
      { 0.6f * u::m,
        2.0f * u::m,
        -2.5f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        nz,
        nx,
        false },
      { 2.3f * u::m,
        2.0f * u::m,
        -2.5f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        nz,
        nx,
        false },
      { 3.5f * u::m,
        2.0f * u::m,
        0.0f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        px,
        nz,
        false },
      { -3.5f * u::m,
        2.0f * u::m,
        0.0f * u::m,
        0.39f * u::m,
        0.46f * u::m,
        nx,
        pz,
        false },
      { 3.5f * u::m,
        3.8f * u::m,
        0.0f * u::m,
        0.24f * u::m,
        0.24f * u::m,
        px,
        nz,
        true },
      { -3.5f * u::m,
        3.8f * u::m,
        0.0f * u::m,
        0.24f * u::m,
        0.24f * u::m,
        nx,
        pz,
        true },
    } };

    SpriteBatch panes (renderer, SpriteBatch::Kind::pane);
    auto& dl = panes.list ();

    constexpr meters_t reach = 1400.0f * u::m;
    const square_meters_t reach2 = reach * reach;
    const auto dusk_n = dusk.numerical_value_in (one);
    constexpr meters_t pane_out = 0.063f * u::m;

    for (const LitHouse& house : m_lit_houses) {
      const position_t at = near_copy (house.origin, camera);
      if (distance2 (at, camera) > reach2)
        continue;
      const Mat4 model =
        Mat4::translation (displacement_value (offset (house.origin, at))) *
        house.frame;
      for (std::size_t wi = 0; wi < windows.size (); ++wi) {
        const WindowSpec& w = windows[wi];
        const std::uint32_t h = (house.seed * 2654435761u) ^
                                (static_cast<std::uint32_t> (wi) * 2246822519u);
        if (w.loft && ((h >> 16) & 1u) == 0u)
          continue;
        if (!w.loft && ((h >> 20) & 7u) == 0u)
          continue;
        const radians_t phase =
          static_cast<float> ((h >> 8) & 255u) * 0.025f * u::rad;
        const scale_factor_t warmth =
          (0.76f + 0.22f * static_cast<float> ((h >> 12) & 15u) / 15.0f +
           0.025f *
             std::sin (seconds_value (time) * 4.7f + radians_value (phase))) *
          scale_factor[one];
        const auto intensity =
          std::clamp (dusk_n * warmth.numerical_value_in (one), 0.0f, 1.0f);
        const displacement_t centre =
          displacement (w.cx, w.cy, w.cz) + along (w.normal, pane_out);
        const displacement_t sx = along (w.side, w.hw);
        const displacement_t sy = along (up, w.hh);
        const auto pt = [&] (const displacement_t& local) {
          return model.transform_point (displacement_value (local));
        };
        const DisplayColor low_col (
          1.0f * intensity, 0.66f * intensity, 0.22f * intensity);
        const DisplayColor high_col (
          1.0f * intensity, 0.86f * intensity, 0.52f * intensity);
        dl.color (low_col, 0.92f * proportion[one]);
        dl.vertex (pt (centre - sx - sy));
        dl.vertex (pt (centre + sx - sy));
        dl.color (high_col, 0.82f * proportion[one]);
        dl.vertex (pt (centre + sx + sy));
        dl.vertex (pt (centre - sx + sy));
      }
    }
    panes.draw ();

    // The piling lanterns and shaded bulbs share their glow sprites.
    // Only the piling lanterns compete for the single warm fill light.
    if (bulbs) {
      SpriteBatch lamps (renderer);
      auto& hdl = lamps.list ();
      for (std::size_t i = 0; i < bulbs; ++i) {
        const auto n = m_harbor_lanterns.size ();
        const auto& light = i < n ? m_harbor_lanterns[i] : m_pendants[i - n];
        const position_t near = near_copy (light, camera);
        if (distance2 (near, camera) > reach2)
          continue;
        const radians_t phase = static_cast<float> (i) * 2.13f * u::rad;
        const scale_factor_t flicker =
          (1.0f +
           0.035f *
             std::sin (seconds_value (time) * 6.4f + radians_value (phase)) +
           0.02f * std::sin (seconds_value (time) * 10.9f +
                             radians_value (phase) * 1.5f)) *
          scale_factor[one];
        const auto fl = flicker.numerical_value_in (one);
        const displacement_t to_cam = offset (near, camera);
        const position_t lit_pos =
          length2 (displacement_value (to_cam)) > 1e-4f
            ? near + quantity_cast<isq::position_vector> (
                       along (direction_of (to_cam), 0.13f * u::m))
            : near;
        mesh_primitives::emit_halo (
          hdl,
          camera,
          lit_pos,
          (0.13f + 0.04f * dusk_n) * u::m,
          DisplayColor (1.0f, 0.94f, 0.72f),
          std::clamp (0.85f * dusk_n * fl, 0.0f, 1.0f) * proportion[one]);
        mesh_primitives::emit_halo (
          hdl,
          camera,
          lit_pos,
          (0.30f + 0.14f * dusk_n) * u::m,
          DisplayColor (1.0f, 0.74f, 0.34f),
          std::clamp (0.18f * dusk_n * fl, 0.0f, 1.0f) * proportion[one]);
        mesh_primitives::emit_halo (
          hdl,
          camera,
          lit_pos,
          (0.58f + 0.24f * dusk_n) * u::m,
          DisplayColor (1.0f, 0.62f, 0.22f),
          std::clamp (0.07f * dusk_n * fl, 0.0f, 1.0f) * proportion[one]);
      }
      lamps.draw ();
    }
  }
}
